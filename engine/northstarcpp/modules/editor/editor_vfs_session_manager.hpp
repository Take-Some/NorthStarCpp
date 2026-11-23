// NorthStarCpp editor VFS session registry.
// Retain provider contexts across independent preview jobs while preserving
// project/content mount precedence and the lifetime of in-flight readers.
#pragma once
#include <northstarcpp/assets.hpp>
#include "../shared/console_diagnostics.hpp"
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <optional>
#include <vector>
#include <cwctype>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <tuple>

namespace northstarcpp::editor {

class EditorVfsSessionManager final {
public:
    enum class Scope : std::uint8_t { content, project };
    struct Stats {
        std::uint64_t created=0;
        std::uint64_t reused=0;
        std::uint64_t invalidated=0;
        std::uint64_t evicted=0;
        std::uint64_t failed=0;
        std::uint64_t archive_refreshes=0;
        std::uint64_t archive_mounts=0; // Successful provider calls, not attempts.
        std::uint64_t nsp_mounts=0; // Subset of archive_mounts.
        std::uint64_t directory_mounts=0;
        std::uint64_t process_archive_mounts=0; // Includes unmanaged stores.
        std::uint64_t process_nsp_mounts=0;
        std::uint64_t process_directory_mounts=0;
        std::size_t cached=0;
        std::size_t active=0; // At least one external shared_ptr lease.
    };

    static EditorVfsSessionManager& instance() {
        static EditorVfsSessionManager registry;
        return registry;
    }

    std::shared_ptr<AssetStore> acquire_content(
        std::filesystem::path const& content_root,
        std::filesystem::path const& shared_root={}) {
        return acquire(Scope::content,content_root,shared_root);
    }
    std::shared_ptr<AssetStore> acquire_project(
        std::filesystem::path const& project_root,
        std::filesystem::path const& shared_root={}) {
        return acquire(Scope::project,project_root,shared_root);
    }

    std::shared_ptr<AssetStore> acquire(
        Scope scope,std::filesystem::path const& root,
        std::filesystem::path const& shared_root={}) {
        auto const physical_root=canonical_root(root);
        auto const physical_shared=shared_root.empty()?
            std::filesystem::path{}:canonical_shared(shared_root);
        Key const key{scope,fold(physical_root),fold(physical_shared)};
        // Serializing new sessions also coalesces simultaneous first requests
        // from QtConcurrent workers, without ever returning a half-mounted VFS.
        // The registry lock is never held during asset decoding or reads.
        std::lock_guard<std::mutex> lock(mutex_);
        refresh_archives_locked();
        auto found=entries_.find(key);
        if(found!=entries_.end()) {
            ++stats_.reused;
            found->second.touch=++clock_;
            if((stats_.reused&(stats_.reused-1))==0)
                diagnostics::console::logf(
                    "[INFO] [engine.editor.vfs] action=reuse count=%llu contexts_created=%llu archive_mounts=%llu nsp_mounts=%llu cached=%zu",
                    static_cast<unsigned long long>(stats_.reused),
                    static_cast<unsigned long long>(stats_.created),
                    static_cast<unsigned long long>(stats_.archive_mounts),
                    static_cast<unsigned long long>(stats_.nsp_mounts),
                    entries_.size());
            return found->second.store;
        }
        try {
            auto store=std::make_shared<AssetStore>();
            if(scope==Scope::content)
                store->mount_content_assets(physical_root,physical_shared);
            else
                store->mount_project_assets(physical_root,physical_shared);
            auto const mounts=store->mount_stats();
            ++stats_.created;
            stats_.archive_mounts+=mounts.archive_mounts;
            stats_.nsp_mounts+=mounts.nsp_mounts;
            stats_.directory_mounts+=mounts.directory_mounts;
            auto const id=++clock_;
            entries_.emplace(key,Entry{store,id});
            trim_idle_locked();
            diagnostics::console::logf(
                "[INFO] [engine.editor.vfs] action=create scope=%s root=%s archive_mounts=%llu nsp_mounts=%llu directory_mounts=%llu",
                scope==Scope::content?"content":"project",
                physical_root.u8string().c_str(),
                static_cast<unsigned long long>(mounts.archive_mounts),
                static_cast<unsigned long long>(mounts.nsp_mounts),
                static_cast<unsigned long long>(mounts.directory_mounts));
            return store;
        } catch(...) {
            ++stats_.failed;
            throw;
        }
    }

    // Future acquisitions get a fresh provider context; existing leases stay
    // alive until their readers finish. Useful after NSP rebuild/project reload.
    std::size_t invalidate(Scope scope,std::filesystem::path const& root) {
        auto const canonical=fold(canonical_root(root));
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t count=0;
        for(auto it=entries_.begin();it!=entries_.end();) {
            if(it->first.scope==scope && it->first.root==canonical) {
                it=entries_.erase(it);
                ++count;
            } else ++it;
        }
        stats_.invalidated+=count;
        if(count)
            diagnostics::console::logf(
                "[INFO] [engine.editor.vfs] action=invalidate count=%zu cached=%zu",
                count,entries_.size());
        return count;
    }

    std::size_t clear_idle() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t count=0;
        for(auto it=entries_.begin();it!=entries_.end();) {
            if(it->second.store.use_count()==1) {
                it=entries_.erase(it);
                ++count;
            } else ++it;
        }
        stats_.evicted+=count;
        if(count)
            diagnostics::console::logf(
                "[INFO] [engine.editor.vfs] action=clear_idle count=%zu cached=%zu",
                count,entries_.size());
        return count;
    }

    Stats stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto result=stats_;
        result.cached=entries_.size();
        auto const process=AssetStore::process_mount_stats();
        result.process_archive_mounts=process.archive_mounts;
        result.process_nsp_mounts=process.nsp_mounts;
        result.process_directory_mounts=process.directory_mounts;
        for(auto const& item:entries_)
            if(item.second.store.use_count()>1)++result.active;
        return result;
    }

private:
    struct ArchiveStamp {
        std::wstring filename;
        std::uintmax_t size=0;
        std::filesystem::file_time_type modified{};
        bool operator==(ArchiveStamp const& other) const noexcept {
            return filename==other.filename && size==other.size &&
                   modified==other.modified;
        }
    };
    // Polling is bounded to four metadata scans per second. NSP publishing is
    // atomic, so no partial replacement is visible; old leases remain valid.
    void refresh_archives_locked() {
        auto const now=std::chrono::steady_clock::now();
        if(archive_initialized_ && now<next_archive_check_)return;
        next_archive_check_=now+std::chrono::milliseconds(250);
        auto const directory=AssetStore::runtime_archives_directory();
        std::vector<ArchiveStamp> current;
        std::error_code ec;
        if(!directory.empty() && std::filesystem::is_directory(directory,ec) && !ec) {
            std::filesystem::directory_iterator it(directory,
                std::filesystem::directory_options::skip_permission_denied,ec);
            auto const end=std::filesystem::directory_iterator{};
            for(;it!=end && !ec;it.increment(ec)) {
                auto name=it->path().filename().wstring();
                std::transform(name.begin(),name.end(),name.begin(),
                    [](wchar_t c) {return static_cast<wchar_t>(std::towlower(c));});
                bool const pointer=name==L"northstar_shared.active";
                bool const versioned=name.rfind(L"northstar_shared.",0)==0 &&
                    name.size()>4 && name.substr(name.size()-4)==L".nsp";
                if(versioned)continue;
                if(!pointer && (name.size()<5 ||
                    name.substr(name.size()-4)!=L".nsp"))continue;
                if(name==L"northstar_shared.nsp" &&
                   std::filesystem::exists(directory/"northstar_shared.active"))
                    continue;
                if(it->is_symlink(ec) || ec)break;
                if(!it->is_regular_file(ec) || ec)break;
                auto const size=it->file_size(ec);
                if(ec)break;
                auto const modified=it->last_write_time(ec);
                if(ec)break;
                current.push_back({std::move(name),size,modified});
            }
        }
        if(ec)return; // Transient filesystem error: keep the previous session.
        std::sort(current.begin(),current.end(),
            [](auto const& a,auto const& b){return a.filename<b.filename;});
        if(!archive_initialized_) {
            archive_stamps_=std::move(current);
            archive_initialized_=true;
            return;
        }
        if(current==archive_stamps_)return;
        archive_stamps_=std::move(current);
        auto const released=entries_.size();
        entries_.clear(); // Only registry-owned leases; readers retain old data.
        stats_.invalidated+=released;
        ++stats_.archive_refreshes;
        diagnostics::console::logf(
            "[INFO] [engine.editor.vfs] action=archive_changed archive_refreshes=%llu invalidated=%zu detected_packs=%zu",
            static_cast<unsigned long long>(stats_.archive_refreshes),
            released,archive_stamps_.size());
    }
    struct Key {
        Scope scope;
        std::wstring root;
        std::wstring shared;
        bool operator<(Key const& rhs) const noexcept {
            return std::tie(scope,root,shared)<
                   std::tie(rhs.scope,rhs.root,rhs.shared);
        }
    };
    struct Entry {
        std::shared_ptr<AssetStore> store;
        std::uint64_t touch=0;
    };
    static std::wstring fold(std::filesystem::path const& path) {
        auto result=path.native();
#ifdef _WIN32
        std::transform(result.begin(),result.end(),result.begin(),
            [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
#endif
        return result;
    }
    static std::filesystem::path canonical_root(std::filesystem::path const& path) {
        if(path.empty())throw std::invalid_argument("Empty editor VFS root");
        std::error_code ec;
        auto absolute=std::filesystem::weakly_canonical(
            std::filesystem::absolute(path),ec);
        if(ec || !std::filesystem::is_directory(absolute,ec) || ec)
            throw std::invalid_argument("Invalid editor VFS directory: "+path.u8string());
        return absolute;
    }
    static std::filesystem::path canonical_shared(std::filesystem::path const& path) {
        std::error_code ec;
        auto absolute=std::filesystem::weakly_canonical(
            std::filesystem::absolute(path),ec);
        if(ec || !std::filesystem::exists(absolute,ec) || ec)
            throw std::invalid_argument("Invalid editor VFS shared source: "+path.u8string());
        return absolute;
    }
    void trim_idle_locked() {
        constexpr std::size_t max_cached=8;
        while(entries_.size()>max_cached) {
            auto oldest=entries_.end();
            for(auto it=entries_.begin();it!=entries_.end();++it) {
                if(it->second.store.use_count()!=1)continue;
                if(oldest==entries_.end() || it->second.touch<oldest->second.touch)
                    oldest=it;
            }
            if(oldest==entries_.end())break; // Every session is still leased.
            entries_.erase(oldest);
            ++stats_.evicted;
        }
    }

    EditorVfsSessionManager()=default;
    EditorVfsSessionManager(EditorVfsSessionManager const&)=delete;
    EditorVfsSessionManager& operator=(EditorVfsSessionManager const&)=delete;
    mutable std::mutex mutex_;
    std::map<Key,Entry> entries_;
    Stats stats_;
    std::uint64_t clock_=0;
    bool archive_initialized_=false;
    std::chrono::steady_clock::time_point next_archive_check_{};
    std::vector<ArchiveStamp> archive_stamps_;
};

} // namespace northstarcpp::editor
