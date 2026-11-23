// Public, snapshot-based read-only editor asset API.
// AssetRecord preserves NEF8 children and engine-api:// references.
#pragma once
#include <northstarcpp/editor_asset_catalog.hpp>
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace northstarcpp::editor {

class IAssetCatalogReader {
public:
    virtual ~IAssetCatalogReader() = default;
    virtual std::size_t count() const noexcept = 0;
    // Native zero-copy query. Keep the service shared_ptr alive while
    // iterating; these references are NOT exported through V8/C ABI.
    virtual std::vector<AssetRecord> const& records() const noexcept = 0;
    virtual AssetRecord const* find(std::string const& virtual_path) const noexcept = 0;
    // Value-only boundary for script bindings and detached queries.
    virtual bool get(std::string const& virtual_path,AssetRecord& out) const = 0;
    virtual std::vector<AssetRecord> list(std::string const& virtual_prefix={}) const = 0;
};

class AssetCatalogSnapshot final : public IAssetCatalogReader {
public:
    explicit AssetCatalogSnapshot(AssetCatalog const& catalog)
        : AssetCatalogSnapshot(catalog.entries()) {}
    explicit AssetCatalogSnapshot(std::vector<AssetRecord> records)
        : records_(std::move(records)) {
        index_.reserve(records_.size());
        for(std::size_t i=0;i<records_.size();++i)
            index_.emplace(records_[i].virtual_path,i);
    }
    std::size_t count() const noexcept override {return records_.size();}
    std::vector<AssetRecord> const& records() const noexcept override {return records_;}
    AssetRecord const* find(std::string const& virtual_path) const noexcept override {
        auto it=index_.find(virtual_path);
        return it==index_.end()?nullptr:&records_[it->second];
    }
    bool get(std::string const& virtual_path,AssetRecord& out) const override {
        auto const* record=find(virtual_path);
        if(!record)return false;
        out=*record;
        return true;
    }
    std::vector<AssetRecord> list(std::string const& virtual_prefix={}) const override {
        if(virtual_prefix.empty())return records_;
        std::vector<AssetRecord> result;
        auto prefix=virtual_prefix;
        while(!prefix.empty() && prefix.back()=='/')prefix.pop_back();
        if(prefix.empty())return records_;
        prefix.push_back('/');
        for(auto const& record:records_)
            if(record.virtual_path.compare(0,prefix.size(),prefix)==0)
                result.push_back(record);
        return result;
    }
private:
    std::vector<AssetRecord> records_;
    std::unordered_map<std::string,std::size_t> index_;
};

} // namespace northstarcpp::editor
