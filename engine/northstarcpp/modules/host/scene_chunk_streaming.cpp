// Async NEF8 v2 streaming-cell residency coordinated with SceneWorld.
// Copyright (C) 2026 Kayla's Systems - Kayla Verner.
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_world.hpp>
#include <northstarcpp/assets.hpp>
#include <northstarcpp/runtime_task_graph.hpp>
#include <stdexcept>
#include <utility>

namespace northstarcpp {
namespace {
constexpr std::size_t working_byte_target = 32u * 1024u * 1024u;

std::size_t checked_inflight(std::size_t value)
{
    if (value == 0 || value > 16)
        throw std::invalid_argument("Scene cell in-flight budget must be 1..16");
    return value;
}
} // namespace

struct SceneCellAsyncResidency::ReadPayload {
    std::shared_ptr<SceneChunkReader::PackedChunk> packed;
    std::vector<SceneChunkRecord> records;
};

SceneCellAsyncResidency::SceneCellAsyncResidency(
    std::filesystem::path file, std::size_t max_in_flight)
    : max_in_flight_(checked_inflight(max_in_flight))
{
    set_source(std::make_shared<SceneChunkReader>(std::move(file)));
}

SceneCellAsyncResidency::SceneCellAsyncResidency(
    AssetStore const& assets, std::string virtual_path, std::size_t max_in_flight)
    : assets_(&assets), virtual_path_(std::move(virtual_path)),
      asset_generation_(assets.mount_generation()),
      max_in_flight_(checked_inflight(max_in_flight))
{
    set_source(std::make_shared<SceneChunkReader>(assets,virtual_path_));
}

void SceneCellAsyncResidency::set_source(std::shared_ptr<SceneChunkReader> source)
{
    auto available=source->chunks();
    decltype(lookup_) lookup;
    lookup.reserve(available.size());
    for(std::size_t i=0;i<available.size();++i)
        lookup.emplace(available[i].cell,i);
    source_=std::move(source);
    available_.swap(available);
    lookup_.swap(lookup);
}

SceneCellAsyncResidency::~SceneCellAsyncResidency() {cancel_pending();}
SceneCellAsyncResidency::SceneCellAsyncResidency(SceneCellAsyncResidency&&) noexcept = default;
SceneCellAsyncResidency& SceneCellAsyncResidency::operator=(SceneCellAsyncResidency&&) noexcept = default;

void SceneCellAsyncResidency::cancel_pending() noexcept
{
    for(auto& [cell,work]:pending_) {
        work.obsolete=true;
        work.graph->cancel();
    }
}

bool SceneCellAsyncResidency::schedule(SceneChunkInfo const& info,
                                       core::RuntimeFrameEpoch const& epoch)
{
    using namespace task_scheduler;
    const auto& cell=info.cell;
    if(resident_.count(cell) || pending_.count(cell) || errors_.count(cell))
        return true;

    const auto bytes=static_cast<std::size_t>(info.compressed_bytes)+info.expanded_bytes;
    // A large legal chunk can always run by itself.
    if(pending_.size()>=max_in_flight_ ||
       (!pending_.empty() && (pending_bytes_>=working_byte_target ||
                              bytes>working_byte_target-pending_bytes_)))
        return false;

    try {
        auto payload=std::make_shared<ReadPayload>();
        auto graph=std::make_unique<RuntimeTaskGraph>(asset_tasks(),1);
        // Chunk records are authored data. An origin shift or an ordinary
        // streaming tick does not change the bytes; VFS remounts do.
        graph->bind_epoch(epoch,core::EpochRequirement::assets);
        const auto priority=cell.empty()?Priority::high:Priority::normal;
        const auto read=graph->add("read scene cell",GraphPhase::io,priority,{},{},
            [source=source_,cell,payload] {
                payload->packed=source->read_packed(cell);
                if(!payload->packed)
                    throw std::runtime_error("Indexed scene cell is missing");
            });
        graph->add("decode scene cell",GraphPhase::decode,priority,{read},{},
            [payload] {
                payload->records=SceneChunkReader::decode_packed(*payload->packed);
                payload->packed.reset();
            });
        auto& work=pending_.try_emplace(cell,PendingRead{
            std::move(graph),std::move(payload),bytes}).first->second;
        (void)work.graph->tick(GraphPhase::io,epoch);
        pending_bytes_+=bytes;
    } catch(std::exception const& error) {
        pending_.erase(cell);
        errors_.insert_or_assign(cell,error.what());
    }
    return true;
}

void SceneCellAsyncResidency::apply(SceneWorld const& world)
{
    apply(world,16);
}

void SceneCellAsyncResidency::apply(SceneWorld const& world,std::size_t max_new_starts)
{
    // Bound new I/O submissions only; always finish/cancel completed tasks.
    max_new_starts=std::max<std::size_t>(1,std::min<std::size_t>(max_new_starts,16));
    last_issued_=last_deferred_=0;
    changes_.clear();
    const auto current_asset_generation=assets_?assets_->mount_generation():0;
    const auto epoch=world.frame_epoch(0,current_asset_generation);
    const auto origin=world.world_origin();
    const bool changed_world=last_world_!=&world ||
        last_world_origin_.lock()!=origin;
    const bool changed_assets=current_asset_generation!=asset_generation_;
    const bool skipped_update=!changed_world &&
        epoch.scene_generation!=last_generation_ &&
        epoch.scene_generation-last_generation_!=1;
    if(changed_world || changed_assets) {
        cancel_pending();
        for(auto const& [cell,records]:resident_)changes_.push_back(cell);
        resident_.clear();
        errors_.clear();
        settled_=false;
    }
    if(changed_assets) {
        asset_generation_=current_asset_generation;
        source_.reset();
        try {
            set_source(std::make_shared<SceneChunkReader>(*assets_,virtual_path_));
        } catch(std::exception const& error) {
            errors_.insert_or_assign("",error.what());
        }
    }
    if(skipped_update || (epoch.scene_generation!=last_generation_ &&
                         !world.cell_transitions().empty()))
        settled_=false;
    last_world_=&world;
    last_world_origin_=origin;
    last_generation_=epoch.scene_generation;

    const auto desired = [&](std::string const& cell) {
        return cell.empty() || world.cell_loaded(cell);
    };
    if (!settled_) {
        for (auto it=resident_.begin(); it!=resident_.end();) {
            if (desired(it->first)) {
                ++it;
            } else {
                changes_.push_back(it->first);
                it=resident_.erase(it);
            }
        }
        for (auto it=errors_.begin(); it!=errors_.end();) {
            if (desired(it->first)) ++it;
            else it=errors_.erase(it);
        }
    }

    for (auto it=pending_.begin(); it!=pending_.end();) {
        auto& [cell,work]=*it;
        if(!desired(cell) || (skipped_update && !cell.empty())) {
            work.obsolete=true;
            work.graph->cancel();
        }
        auto const stats=work.graph->tick(task_scheduler::GraphPhase::decode,epoch);
        if(stats.queued || stats.running) {
            ++it;
            continue;
        }
        if(work.obsolete || (assets_ && assets_->mount_generation()!=epoch.asset_generation)) {
            settled_=false;
        } else if(stats.failed) {
            errors_.insert_or_assign(cell,work.graph->last_error());
        } else if(stats.complete==2) {
            resident_.insert_or_assign(cell,std::move(work.payload->records));
            changes_.push_back(cell);
        }
        pending_bytes_ -= work.bytes;
        it=pending_.erase(it);
    }

    if(!source_ || settled_ || pending_.size()>=max_in_flight_)
        return;
    // Root is always requested first. Prioritize the current transition
    // order, then drain older desired chunks in stable file order.
    // A budget denial is not a permanent missing cell. Keep the residency
    // unsettled so the next frame drains the remaining desired tasks.
    const auto admit=[&](SceneChunkInfo const& chunk)->bool {
        if(resident_.count(chunk.cell)||pending_.count(chunk.cell)||
           errors_.count(chunk.cell))return true;
        if(last_issued_>=max_new_starts) {
            ++last_deferred_;
            return false;
        }
        const auto pending_before=pending_.size();
        if(!schedule(chunk,epoch)) {
            ++last_deferred_;
            return false;
        }
        if(pending_.size()>pending_before)++last_issued_;
        return true;
    };
    const auto root=lookup_.find("");
    if(root!=lookup_.end() && !admit(available_[root->second]))
        return;
    for(auto const& transition:world.cell_transitions()) {
        if(!transition.loaded || !desired(transition.name))
            continue;
        const auto index=lookup_.find(transition.name);
        if(index!=lookup_.end()&&!admit(available_[index->second]))
            return;
    }
    for(auto const& chunk:available_)
        if(desired(chunk.cell)&&!admit(chunk))
            return;
    settled_=true;
}

bool SceneCellAsyncResidency::loaded(std::string const& cell) const {
    return resident_.count(cell)!=0;
}

bool SceneCellAsyncResidency::has_chunk(std::string const& cell) const {
    return lookup_.count(cell)!=0;
}

std::vector<SceneChunkRecord> const*
SceneCellAsyncResidency::records(std::string const& cell) const {
    auto it=resident_.find(cell);
    return it==resident_.end()?nullptr:&it->second;
}

std::string SceneCellAsyncResidency::error(std::string const& cell) const {
    auto it=errors_.find(cell);
    return it==errors_.end()?std::string{}:it->second;
}
} // namespace northstarcpp
