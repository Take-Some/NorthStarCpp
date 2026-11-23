#pragma once
// Independent lane-level road topology for NorthStarCpp. No engine-specific
// runtime state, third-party game code, Jolt types or renderer dependency.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>
namespace northstarcpp::vehicle_traffic {
struct RoadNode {
    std::uint32_t id=0;
    float x=0.f,z=0.f;
};
struct RoadLink {
    std::uint32_t from=0,to=0;
    float speed_limit_mps=0.f;
    bool enabled=true;
    std::uint32_t signal_id=0; // optional traffic light governing entry
    std::uint32_t lane_id=0; // authored lane identity, 0=not specified
    std::uint8_t lane_change=0; // 0=forward, 1=left, 2=right
    float lane_width_m=3.5f;
};
struct RoadSignal {
    std::uint32_t id=0;
    float green_s=18.f,yellow_s=3.f,red_s=16.f,offset_s=0.f;
};
struct RoadRoute {
    std::vector<std::uint32_t> nodes;
    float estimated_seconds=0.f;
    bool reachable=false;
};
class RoadGraph {
public:
    void add_node(std::uint32_t id,float x,float z) {
        if(!std::isfinite(x)||!std::isfinite(z)||nodes_.size()>=100000u||
           nodes_.count(id))
            throw std::invalid_argument("Invalid or duplicate road node");
        nodes_.emplace(id,RoadNode{id,x,z});
    }
    void add_link(std::uint32_t from,std::uint32_t to,
                  float speed_limit_mps,bool enabled=true,
                  std::uint32_t signal_id=0,
                  std::uint32_t lane_id=0,
                  std::uint8_t lane_change=0,float lane_width_m=3.5f) {
        if(from==to || !nodes_.count(from)||!nodes_.count(to)||
           !std::isfinite(speed_limit_mps) || speed_limit_mps<.1f ||
           lane_change>2u || lane_id>1000000u ||
           !std::isfinite(lane_width_m)||lane_width_m<2.2f||lane_width_m>7.f ||
           speed_limit_mps>90.f || link_count_>=500000u)
            throw std::invalid_argument("Invalid directed road link");
        auto const& a=nodes_.at(from);auto const& b=nodes_.at(to);
        if(std::hypot(a.x-b.x,a.z-b.z)<.01f)
            throw std::invalid_argument("Road link length must be nonzero");
        for(auto const& link:outgoing_[from])
            if(link.from==from&&link.to==to)
                throw std::invalid_argument("Duplicate directed road link");
        outgoing_[from].push_back({from,to,speed_limit_mps,enabled,
                                  signal_id,lane_id,lane_change,lane_width_m});
        ++link_count_;
    }
    void add_signal(RoadSignal def) {
        if(def.id==0u || signals_.size()>=4096u ||
           !std::isfinite(def.green_s)||!std::isfinite(def.yellow_s)||
           !std::isfinite(def.red_s)||!std::isfinite(def.offset_s)||
           def.green_s<1.f||def.yellow_s<1.f||def.red_s<1.f||
           def.green_s>300.f||def.yellow_s>30.f||def.red_s>300.f||
           std::abs(def.offset_s)>1.e5f)
            throw std::invalid_argument("Invalid road signal definition");
        for(auto const& prev:signals_)
            if(prev.id==def.id)throw std::invalid_argument("Duplicate road signal");
        signals_.push_back(def);
    }
    [[nodiscard]] std::vector<RoadSignal> const& signals()const noexcept {
        return signals_;
    }
    [[nodiscard]] std::size_t node_count()const noexcept {return nodes_.size();}
    [[nodiscard]] std::size_t link_count()const noexcept {return link_count_;}
    [[nodiscard]] RoadNode const& node(std::uint32_t id)const {
        return nodes_.at(id);
    }
    [[nodiscard]] RoadLink const& edge(std::uint32_t from,
                                       std::uint32_t to)const {
        auto const found=outgoing_.find(from);
        if(found!=outgoing_.end())
            for(auto const& link:found->second)
                if(link.to==to && link.enabled)return link;
        throw std::invalid_argument("No traversable directed lane edge");
    }
    [[nodiscard]] float speed_limit(std::uint32_t from,std::uint32_t to)const {
        auto const found=outgoing_.find(from);
        if(found!=outgoing_.end())
            for(auto const& link:found->second)
                if(link.to==to && link.enabled)return link.speed_limit_mps;
        throw std::invalid_argument("Road edge is absent or blocked");
    }
    [[nodiscard]] std::uint32_t nearest(float x,float z)const {
        if(!std::isfinite(x)||!std::isfinite(z)||nodes_.empty())
            throw std::invalid_argument("Cannot locate nearest road node");
        std::uint32_t result=0;float best=std::numeric_limits<float>::infinity();
        for(auto const& [id,n]:nodes_) {
            auto const distance=std::hypot(x-n.x,z-n.z);
            if(distance<best || (distance==best&&id<result)) {
                result=id;best=distance;
            }
        }
        return result;
    }
    // Bounded Dijkstra minimizes expected driving time on one-way links.
    // The caller manages dynamic signals, occupancy and streamed sectors.
    [[nodiscard]] RoadRoute route(std::uint32_t from,std::uint32_t to)const {
        if(!nodes_.count(from)||!nodes_.count(to))
            throw std::invalid_argument("Road route endpoint does not exist");
        RoadRoute result{};
        if(from==to){result.nodes={from};result.reachable=true;return result;}
        using QueueItem=std::pair<float,std::uint32_t>;
        std::priority_queue<QueueItem,std::vector<QueueItem>,
            std::greater<QueueItem>> open;
        std::unordered_map<std::uint32_t,float> best;
        std::unordered_map<std::uint32_t,std::uint32_t> parent;
        best[from]=0.f;open.emplace(0.f,from);
        while(!open.empty()) {
            auto const [cost,id]=open.top();open.pop();
            if(cost>best.at(id))continue;
            if(id==to)break;
            auto outgoing=outgoing_.find(id);
            if(outgoing==outgoing_.end())continue;
            for(auto const& edge:outgoing->second) {
                if(edge.from!=id||!edge.enabled)continue;
                auto const& a=nodes_.at(id);auto const& b=nodes_.at(edge.to);
                float const next=cost+
                    std::hypot(a.x-b.x,a.z-b.z)/edge.speed_limit_mps+
                    (edge.lane_change?2.5f:0.f);
                auto const old=best.find(edge.to);
                if(old==best.end()||next<old->second) {
                    best[edge.to]=next;
                    parent[edge.to]=id;
                    open.emplace(next,edge.to);
                }
            }
        }
        if(!best.count(to))return result; // unreachable: no illegal shortcut
        result.estimated_seconds=best.at(to);result.reachable=true;
        for(auto id=to;;id=parent.at(id)) {
            result.nodes.push_back(id);
            if(id==from)break;
        }
        std::reverse(result.nodes.begin(),result.nodes.end());
        return result;
    }
private:
    std::unordered_map<std::uint32_t,RoadNode> nodes_;
    std::unordered_map<std::uint32_t,std::vector<RoadLink>> outgoing_;
    std::size_t link_count_=0;
    std::vector<RoadSignal> signals_;
};
} // namespace northstarcpp::vehicle_traffic
