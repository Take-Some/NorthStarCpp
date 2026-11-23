#include <northstarcpp/terrain_authoring.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace northstarcpp::world {
namespace {
using boost::property_tree::ptree;
// Independent parametric brush profiles. Radius is the total brush radius,
// falloff_fraction controls ONLY the softened outside ring.
double falloff(double distance,double radius,double fraction,
               TerrainBrushFalloff profile) {
    if(distance>=radius)return 0.;
    const double inner=radius*(1.-fraction);
    if(distance<=inner || fraction<=1.e-10)return 1.;
    const double u=std::clamp((radius-distance)/(radius-inner),0.,1.);
    switch(profile) {
        case TerrainBrushFalloff::Linear:return u;
        case TerrainBrushFalloff::Smooth:return u*u*(3.-2.*u);
        case TerrainBrushFalloff::Spherical:
            return std::sqrt(std::max(0.,1.-(1.-u)*(1.-u)));
        case TerrainBrushFalloff::Tip:
            return 1.-std::sqrt(std::max(0.,1.-u*u));
    }
    throw std::invalid_argument("Unknown terrain falloff profile");
}
double sample_alpha(TerrainBrushMask const& mask,double u,double v,bool repeat) {
    if(mask.width<1||mask.height<1 ||
       mask.grayscale.size()!=std::size_t(mask.width)*mask.height)return 0.;
    if(repeat) {
        u-=std::floor(u);v-=std::floor(v);
    } else if(u<0.||u>1.||v<0.||v>1.)return 0.;
    const double px=u*double(repeat?mask.width:mask.width-1);
    const double py=v*double(repeat?mask.height:mask.height-1);
    const auto x0=std::min(std::uint32_t(px),mask.width-1);
    const auto y0=std::min(std::uint32_t(py),mask.height-1);
    const auto x1=repeat?(x0+1)%mask.width:std::min(x0+1,mask.width-1);
    const auto y1=repeat?(y0+1)%mask.height:std::min(y0+1,mask.height-1);
    const double tx=px-x0,ty=py-y0;
    auto sample=[&](std::uint32_t x,std::uint32_t y) {
        return double(mask.grayscale[std::size_t(y)*mask.width+x])/255.;
    };
    return ((sample(x0,y0)*(1.-tx)+sample(x1,y0)*tx)*(1.-ty) +
            (sample(x0,y1)*(1.-tx)+sample(x1,y1)*tx)*ty);
}
double brush_weight(TerrainBrush const& brush,double x,double z) {
    double dx=x-brush.x,dz=z-brush.z;
    double distance=std::hypot(dx,dz);
    if(brush.mode==TerrainBrushMode::Ramp) {
        double const vx=brush.end_x-brush.x,vz=brush.end_z-brush.z;
        double const len2=vx*vx+vz*vz;
        if(len2<1.e-6)return 0.;
        double const t=std::clamp((dx*vx+dz*vz)/len2,0.,1.);
        distance=std::hypot(dx-t*vx,dz-t*vz);
    }
    double influence=falloff(distance,brush.radius_m,
                             brush.falloff_fraction,brush.falloff);
    if(influence<=0. || brush.shape==TerrainBrushShape::Circle)return influence;
    auto const& mask=*brush.alpha_mask;
    const double angle=brush.alpha_angle_degrees*3.141592653589793/180.;
    const double c=std::cos(angle),s=std::sin(angle);
    double u=0.,v=0.;
    if(brush.shape==TerrainBrushShape::Pattern) {
        const double rx=c*x+s*z,rz=-s*x+c*z;
        u=rx/brush.pattern_tile_m;v=rz/brush.pattern_tile_m;
    } else {
        const double rx=c*dx+s*dz,rz=-s*dx+c*dz;
        u=.5+rx/(2.*brush.radius_m);
        v=.5+rz/(2.*brush.radius_m);
    }
    return influence*sample_alpha(mask,u,v,brush.shape==TerrainBrushShape::Pattern);
}
std::uint64_t scramble(std::uint64_t x) {
    x^=x>>30; x*=0xbf58476d1ce4e5b9ULL;
    x^=x>>27; x*=0x94d049bb133111ebULL; return x^(x>>31);
}
double brush_noise(TerrainBrush const& brush,double x,double z) {
    const double u=x/brush.noise_scale_m,v=z/brush.noise_scale_m;
    const auto ix=std::int64_t(std::floor(u)),iz=std::int64_t(std::floor(v));
    const auto ease=[](double t){return t*t*(3.-2.*t);};
    const double tx=ease(u-ix),tz=ease(v-iz);
    const auto sample=[&](std::int64_t sx,std::int64_t sz) {
        const auto hash=scramble(std::uint64_t(brush.seed)^
            scramble(std::uint64_t(sx))^scramble(std::uint64_t(sz)+0x9e3779b97f4a7c15ULL));
        return double(hash>>11)*(2.0/9007199254740992.0)-1.;
    };
    const auto blend=[](double a,double b,double t){return a+(b-a)*t;};
    double value=blend(blend(sample(ix,iz),sample(ix+1,iz),tx),
                       blend(sample(ix,iz+1),sample(ix+1,iz+1),tx),tz);
    if(brush.noise_mode==TerrainNoiseMode::Add)value=std::max(0.,value);
    if(brush.noise_mode==TerrainNoiseMode::Subtract)value=std::min(0.,value);
    return brush.subtract?-value:value;
}
bool safe_reference(std::string const& v) {
    return v.size()<=512 && v.find("..")==std::string::npos &&
        v.find('\\')==std::string::npos && v.find(':')==std::string::npos &&
        (v.empty() || v.front()!='/');
}
template<class T> T attr(ptree const& item,char const* name) {
    return item.get<T>(std::string("<xmlattr>.")+name);
}
} // namespace

TerrainEditDocument::TerrainEditDocument(TerrainConfig cfg):config_(cfg) {
    config_.validate();
}
void TerrainEditDocument::reconcile_layout(TerrainConfig const& cfg) {
    cfg.validate();
    if(cfg.seed!=config_.seed || cfg.quads_per_axis!=config_.quads_per_axis ||
       cfg.width_m!=config_.width_m)
        throw std::invalid_argument("Terrain resolution differs from the Landscape");
    if(config_.finite && cfg.finite &&
       (config_.components_x!=cfg.components_x ||
        config_.components_z!=cfg.components_z) &&
       !disabled_components_.empty())
        throw std::invalid_argument("Cannot silently resize masked Landscape");
    if(config_.finite!=cfg.finite || config_.components_x!=cfg.components_x ||
       config_.components_z!=cfg.components_z ||
       config_.sections_per_axis!=cfg.sections_per_axis) {
        config_.finite=cfg.finite;
        config_.components_x=cfg.components_x;
        config_.components_z=cfg.components_z;
        config_.sections_per_axis=cfg.sections_per_axis;
        config_.max_lod=cfg.max_lod;
        ++revision_;
    }
}
bool TerrainEditDocument::component_enabled(ChunkKey key) const noexcept {
    if(!config_.finite)return true;
    if(key.x<0 || key.z<0 || std::uint32_t(key.x)>=config_.components_x ||
       std::uint32_t(key.z)>=config_.components_z)return false;
    return disabled_components_.find(key)==disabled_components_.end();
}
void TerrainEditDocument::set_component_enabled(ChunkKey key,bool enabled) {
    if(!config_.finite || key.x<0 || key.z<0 ||
       std::uint32_t(key.x)>=config_.components_x ||
       std::uint32_t(key.z)>=config_.components_z)
        throw std::out_of_range("Landscape component outside finite grid");
    if(enabled) {
        if(disabled_components_.erase(key))++revision_;
    } else {
        if(disabled_components_.insert(key).second)++revision_;
    }
}
double TerrainEditDocument::step() const noexcept {
    return config_.width_m/static_cast<double>(config_.quads_per_axis);
}
void TerrainEditDocument::validate_coordinate(double x,double z) {
    if(!std::isfinite(x)||!std::isfinite(z) ||
       std::abs(x)>1.e7 || std::abs(z)>1.e7)
        throw std::invalid_argument("Invalid terrain world coordinate");
}
TerrainEditDocument::Key TerrainEditDocument::cell(
    double x,double z,double spacing) {
    validate_coordinate(x,z);
    return {static_cast<std::int32_t>(std::floor(x/spacing)),
            static_cast<std::int32_t>(std::floor(z/spacing))};
}
std::array<float,4> TerrainEditDocument::normalize(std::array<float,4> w) {
    double sum=0;
    for(auto& v:w) {
        if(!std::isfinite(v))throw std::invalid_argument("Non-finite splat weight");
        v=std::clamp(v,0.f,1.f);
        sum+=v;
    }
    if(sum<1.e-9)return {1.f,0.f,0.f,0.f};
    for(auto& v:w)v=static_cast<float>(v/sum);
    return w;
}
void TerrainEditDocument::set_material(std::uint32_t layer,std::string ref) {
    if(layer>=4 || !safe_reference(ref))
        throw std::invalid_argument("Invalid terrain material reference");
    if(materials_[layer]!=ref){materials_[layer]=std::move(ref);++revision_;}
}
void TerrainEditDocument::set_foliage_species(std::uint32_t species,std::string ref) {
    if(species>=4 || !safe_reference(ref))
        throw std::invalid_argument("Invalid foliage prefab reference");
    if(foliage_species_[species]!=ref){foliage_species_[species]=std::move(ref);++revision_;}
}
double TerrainEditDocument::height_delta(double x,double z) const {
    const auto [gx,gz]=cell(x,z,step());
    const double fx=x/step()-gx,fz=z/step()-gz;
    auto get=[&](std::int32_t ix,std::int32_t iz) {
        const auto at=height_deltas_.find({ix,iz});
        return at==height_deltas_.end()?0.0:at->second;
    };
    return (get(gx,gz)*(1-fx)+get(gx+1,gz)*fx)*(1-fz)+
           (get(gx,gz+1)*(1-fx)+get(gx+1,gz+1)*fx)*fz;
}
std::array<float,4> TerrainEditDocument::weights(double x,double z) const {
    const auto [gx,gz]=cell(x,z,step());
    const double fx=x/step()-gx,fz=z/step()-gz;
    auto get=[&](std::int32_t ix,std::int32_t iz) {
        auto at=splat_weights_.find({ix,iz});
        return at==splat_weights_.end()?
            std::array<float,4>{1.f,0.f,0.f,0.f}:at->second;
    };
    const auto a=get(gx,gz),b=get(gx+1,gz),
               c=get(gx,gz+1),d=get(gx+1,gz+1);
    std::array<float,4> result{};
    for(int i=0;i<4;++i) {
        const double first=a[i]*(1-fx)+b[i]*fx;
        const double last=c[i]*(1-fx)+d[i]*fx;
        result[i]=static_cast<float>(first*(1-fz)+last*fz);
    }
    return normalize(result);
}
TerrainEditLayer const& TerrainEditDocument::edit_layer(std::size_t index) const {
    return layers_.at(index).options;
}
void TerrainEditDocument::select_edit_layer(std::size_t index) {
    if(index>=layers_.size())throw std::out_of_range("Landscape edit layer");
    active_layer_=index;
}
void TerrainEditDocument::verify_active_layer() const {
    if(layers_.empty())return;
    auto const& active=layers_.at(active_layer_);
    if(active.spline)throw std::invalid_argument("Use the Splines tool to update this layer");
    auto const& layer=active.options;
    if(layer.locked || !layer.visible || layer.opacity<=0.)
        throw std::invalid_argument("Choose a visible, unlocked edit layer with nonzero opacity");
}
void TerrainEditDocument::refresh_composite(std::vector<LayerData> candidate) {
    Heights heights;
    Weights weights;
    Visibility visibility;
    VertexOffsets offsets;
    std::size_t stored=0;
    constexpr std::array<float,4> unpainted{1.f,0.f,0.f,0.f};
    for(auto const& layer:candidate) {
        auto const& options=layer.options;
        if(options.name.empty() || options.name.size()>80 ||
           options.name.find_first_of("\r\n\t")!=std::string::npos ||
           !std::isfinite(options.opacity) || options.opacity<0. || options.opacity>1.)
            throw std::invalid_argument("Invalid Landscape edit layer properties");
        stored+=layer.heights.size()+layer.weights.size()+layer.visibility.size()+layer.offsets.size();
        if(stored>4000000)throw std::length_error("Landscape edit stack exceeds its sample budget");
        if(!options.visible || options.opacity==0.)continue;
        for(auto const& [key,amount]:layer.heights)
            heights[key]+=amount*options.opacity;
        for(auto const& [key,target]:layer.weights) {
            auto& weight=weights.try_emplace(key,unpainted).first->second;
            for(std::size_t i=0;i<weight.size();++i)
                weight[i]+=float((target[i]-weight[i])*options.opacity);
        }
        for(auto const& [key,displacement]:layer.offsets) {
            auto& result=offsets[key];
            for(std::size_t axis=0;axis<result.size();++axis)
                result[axis]+=displacement[axis]*options.opacity;
        }
        if(options.opacity>=.5)
            for(auto const& [key,hole]:layer.visibility) {
                if(hole)visibility[key]=true;
                else visibility.erase(key);
            }
    }
    for(auto it=heights.begin();it!=heights.end();) {
        if(!std::isfinite(it->second) || std::abs(it->second)>10000.)
            throw std::out_of_range("Composited Landscape height exceeds the supported range");
        if(std::abs(it->second)<1.e-10)it=heights.erase(it);
        else ++it;
    }
    const double limit=step()*.2;
    for(auto it=offsets.begin();it!=offsets.end();) {
        auto& offset=it->second;
        for(auto& axis:offset)axis=std::clamp(axis,-limit,limit);
        if(std::hypot(offset[0],offset[1])<1.e-10)it=offsets.erase(it);
        else ++it;
    }
    if(heights.size()>1000000 || weights.size()>1000000 || visibility.size()>1000000 ||
       offsets.size()>1000000)
        throw std::length_error("Composited Landscape exceeds its sample budget");
    layers_=std::move(candidate);
    height_deltas_=std::move(heights);
    splat_weights_=std::move(weights);
    visibility_=std::move(visibility);
    offsets_=std::move(offsets);
    ++revision_;
}

void TerrainEditDocument::add_edit_layer(std::string name) {
    if(layers_.size()>=32)throw std::length_error("Landscape supports up to 32 edit layers");
    auto candidate=layers_;
    if(candidate.empty())
        candidate.push_back({{"Base",1.,true,false},height_deltas_,splat_weights_,visibility_,{},offsets_});
    candidate.push_back({{std::move(name),1.,true,false},{},{},{},{},{}});
    refresh_composite(std::move(candidate));
    active_layer_=layers_.size()-1;
}
void TerrainEditDocument::update_edit_layer(std::size_t index,TerrainEditLayer options) {
    const auto& before=layers_.at(index).options;
    if(before.name==options.name && before.opacity==options.opacity &&
       before.visible==options.visible && before.locked==options.locked)return;
    auto candidate=layers_;
    candidate[index].options=std::move(options);
    refresh_composite(std::move(candidate));
}
void TerrainEditDocument::move_edit_layer(std::size_t from,std::size_t to) {
    if(from>=layers_.size() || to>=layers_.size())throw std::out_of_range("Edit layer order");
    if(from==to)return;
    auto candidate=layers_;
    auto entry=std::move(candidate[from]);
    candidate.erase(candidate.begin()+from);
    candidate.insert(candidate.begin()+to,std::move(entry));
    refresh_composite(std::move(candidate));
    if(active_layer_==from)active_layer_=to;
    else if(from<active_layer_ && active_layer_<=to)--active_layer_;
    else if(to<=active_layer_ && active_layer_<from)++active_layer_;
}
void TerrainEditDocument::remove_edit_layer(std::size_t index) {
    if(layers_.size()<2 || index>=layers_.size() || layers_[index].options.locked)
        throw std::invalid_argument("Select an unlocked layer to remove. Keep at least one edit layer.");
    auto candidate=layers_;
    candidate.erase(candidate.begin()+index);
    refresh_composite(std::move(candidate));
    if(index<active_layer_)--active_layer_;
    active_layer_=std::min(active_layer_,layers_.size()-1);
}

void TerrainEditDocument::commit_samples(Heights heights,Weights weights) {
    if(heights==height_deltas_ && weights==splat_weights_)return;
    if(layers_.empty()) {
        height_deltas_.swap(heights);
        splat_weights_.swap(weights);
        ++revision_;
        return;
    }
    verify_active_layer();
    auto candidate=layers_;
    auto& active=candidate.at(active_layer_);
    for(auto const& [key,value]:height_deltas_)
        heights.try_emplace(key,0.);
    for(auto const& [key,desired]:heights) {
        const auto before=height_deltas_.find(key);
        const double current=before==height_deltas_.end()?0.:before->second;
        if(desired==current)continue;
        const double value=active.heights[key]+(desired-current)/active.options.opacity;
        if(!std::isfinite(value) || std::abs(value)>10000.)
            throw std::out_of_range("Edit layer height exceeds the supported range");
        if(std::abs(value)<1.e-10)active.heights.erase(key);
        else active.heights[key]=value;
    }
    constexpr std::array<float,4> unpainted{1.f,0.f,0.f,0.f};
    for(auto const& [key,value]:splat_weights_)
        weights.try_emplace(key,unpainted);
    for(auto const& [key,desired]:weights) {
        const auto before=splat_weights_.find(key);
        if(desired==(before==splat_weights_.end()?unpainted:before->second))continue;
        active.weights[key]=desired;
    }
    if(active.heights.size()>1000000 || active.weights.size()>1000000)
        throw std::length_error("Edit layer exceeds its sample budget");
    refresh_composite(std::move(candidate));
}

namespace {
void validate_landscape_spline(TerrainSpline const& spline) {
    if(spline.points.size()>128 || !std::isfinite(spline.half_width_m) ||
       !std::isfinite(spline.falloff_m) || spline.half_width_m<.05 ||
       spline.half_width_m>128. || spline.falloff_m<0. || spline.falloff_m>128.)
        throw std::invalid_argument("Invalid Landscape Spline dimensions");
    for(auto const& point:spline.points)
        if(!std::isfinite(point.x) || !std::isfinite(point.z) ||
           !std::isfinite(point.height) || std::abs(point.x)>1.e7 ||
           std::abs(point.z)>1.e7 || std::abs(point.height)>10000.)
            throw std::invalid_argument("Invalid Landscape Spline control point");
}

double catmull_rom(double a,double b,double c,double d,double t) {
    return b+.5*t*((c-a)+t*((2.*a-5.*b+4.*c-d)+t*(3.*(b-c)+d-a)));
}
}

TerrainSpline const* TerrainEditDocument::edit_layer_spline(std::size_t index) const {
    auto const& spline=layers_.at(index).spline;
    return spline?&*spline:nullptr;
}
void TerrainEditDocument::edit_spline(std::string name,std::optional<std::size_t> index,
    TerrainSpline spline,std::function<double(double,double)> const& base) {
    if(!base)throw std::invalid_argument("Missing unedited terrain sampler");
    validate_landscape_spline(spline);
    auto candidate=layers_;
    auto const editIndex=index.value_or(candidate.empty()?1:candidate.size());
    if(index) {
        const auto& active=candidate.at(*index);
        if(!active.spline || active.options.locked)
            throw std::invalid_argument("Choose an unlocked Landscape Spline layer");
    } else {
        if(candidate.size()>=32)throw std::length_error("Landscape supports up to 32 edit layers");
        if(candidate.empty())
            candidate.push_back({{"Base",1.,true,false},height_deltas_,splat_weights_,visibility_,{},offsets_});
        candidate.push_back({{std::move(name),1.,true,false},{},{},{},{},{}});
    }
    auto& layer=candidate.at(editIndex);
    struct Influence {double distance,target;};
    std::map<Key,Influence> sampled;
    const auto spacing=step();
    const auto radius=spline.half_width_m+spline.falloff_m;
    std::uint64_t work=0;
    const auto rasterize=[&](TerrainSplinePoint const& a,TerrainSplinePoint const& b) {
        const double vx=b.x-a.x,vz=b.z-a.z,length2=vx*vx+vz*vz;
        if(length2<1.e-8)return;
        const auto low=cell(std::min(a.x,b.x)-radius,std::min(a.z,b.z)-radius,spacing);
        const auto high=cell(std::max(a.x,b.x)+radius,std::max(a.z,b.z)+radius,spacing);
        work+=std::uint64_t(high.first-low.first+1)*std::uint64_t(high.second-low.second+1);
        if(work>8000000)throw std::length_error("Landscape Spline covers too many cells");
        for(auto z=low.second;z<=high.second;++z)
        for(auto x=low.first;x<=high.first;++x) {
            const double px=x*spacing,pz=z*spacing;
            if(!contains_local(px,pz))continue;
            const double along=std::clamp(((px-a.x)*vx+(pz-a.z)*vz)/length2,0.,1.);
            const double dist=std::hypot(px-a.x-vx*along,pz-a.z-vz*along);
            if(dist>=radius)continue;
            auto [entry,inserted]=sampled.try_emplace(Key{x,z},Influence{dist,a.height});
            if(inserted || dist<entry->second.distance)
                entry->second={dist,a.height+(b.height-a.height)*along};
        }
    };
    for(std::size_t i=0;i+1<spline.points.size();++i) {
        const auto& b=spline.points[i];
        const auto& c=spline.points[i+1];
        const auto& a=spline.points[i?i-1:i];
        const auto& d=spline.points[std::min(i+2,spline.points.size()-1)];
        const auto desired=std::ceil(std::hypot(c.x-b.x,c.z-b.z)/std::max(.25,spacing*.5));
        if(desired>8192.)throw std::length_error("Landscape Spline segment is too long");
        const auto slices=std::max(1,int(desired));
        auto previous=b;
        for(int n=1;n<=slices;++n) {
            const auto t=double(n)/slices;
            TerrainSplinePoint current{catmull_rom(a.x,b.x,c.x,d.x,t),
                catmull_rom(a.z,b.z,c.z,d.z,t),catmull_rom(a.height,b.height,c.height,d.height,t)};
            rasterize(previous,current);
            previous=current;
        }
    }
    Heights heights;
    for(auto const& [key,hit]:sampled) {
        const double x=key.first*spacing,z=key.second*spacing;
        const auto old=layer.heights.find(key);
        const double prior=old==layer.heights.end() || !layer.options.visible?
            0.:old->second*layer.options.opacity;
        const auto current=height_deltas_.find(key);
        const double ground=base(x,z)+(current==height_deltas_.end()?0.:current->second)-prior;
        const double influence=falloff(hit.distance,radius,spline.falloff_m/radius,TerrainBrushFalloff::Smooth);
        const double delta=(hit.target-ground)*influence;
        if(!std::isfinite(delta) || std::abs(delta)>10000.)
            throw std::out_of_range("Landscape Spline height exceeds the supported range");
        if(std::abs(delta)>1.e-10)heights.emplace(key,delta);
    }
    layer.heights=std::move(heights);
    layer.spline=std::move(spline);
    refresh_composite(std::move(candidate));
    active_layer_=editIndex;
}

bool TerrainEditDocument::visibility_hole(double x,double z) const {
    return !visibility_.empty() && visibility_.find(cell(x,z,step()))!=visibility_.end();
}
bool TerrainEditDocument::has_visibility_holes(double x,double z,double width) const {
    if(visibility_.empty())return false;
    const auto first=cell(x+step()*.5,z+step()*.5,step());
    const auto last=cell(x+width-step()*.5,z+width-step()*.5,step());
    for(auto it=visibility_.lower_bound(first);it!=visibility_.end() && it->first.first<=last.first;++it)
        if(it->first.second>=first.second && it->first.second<=last.second)return true;
    return false;
}
void TerrainEditDocument::commit_visibility(Visibility visibility) {
    if(visibility==visibility_)return;
    if(visibility.size()>1000000)throw std::length_error("Landscape visibility exceeds its sample budget");
    if(layers_.empty()) {
        visibility_.swap(visibility);
        ++revision_;
        return;
    }
    auto candidate=layers_;
    auto& active=candidate.at(active_layer_);
    for(auto const& [key,hole]:visibility_)
        if(visibility.find(key)==visibility.end())active.visibility[key]=false;
    for(auto const& [key,hole]:visibility)
        if(visibility_.find(key)==visibility_.end())active.visibility[key]=true;
    if(active.visibility.size()>1000000)
        throw std::length_error("Edit layer visibility exceeds its sample budget");
    refresh_composite(std::move(candidate));
}
void TerrainEditDocument::apply_visibility(TerrainBrush const& brush) {
    verify_active_layer();
    if(brush.strength==0. || brush.pressure==0.)return;
    const auto spacing=step();
    const auto first=cell(brush.x-brush.radius_m,brush.z-brush.radius_m,spacing);
    const auto last=cell(brush.x+brush.radius_m,brush.z+brush.radius_m,spacing);
    const auto width=std::int64_t(last.first)-first.first+1;
    const auto depth=std::int64_t(last.second)-first.second+1;
    if(width*depth>250000)throw std::length_error("Visibility brush covers too many cells");
    auto pending=visibility_;
    for(auto z=first.second;z<=last.second;++z)
    for(auto x=first.first;x<=last.first;++x) {
        const double cx=(x+.5)*spacing,cz=(z+.5)*spacing;
        if(!contains_local(cx,cz) || brush_weight(brush,cx,cz)==0.)continue;
        if(brush.subtract)pending.erase({x,z});
        else pending[{x,z}]=true;
    }
    commit_visibility(std::move(pending));
}

bool TerrainEditDocument::contains_local(double x,double z) const noexcept {
    if(!config_.finite)return true;
    // Convert unsigned component counts BEFORE negating. Unary minus
    // on uint32_t wraps and made every finite Landscape brush a no-op.
    const double x0=-double(config_.components_x)*config_.width_m*.5;
    const double z0=-double(config_.components_z)*config_.width_m*.5;
    if(x<x0||z<z0||x>x0+config_.components_x*config_.width_m||
       z>z0+config_.components_z*config_.width_m)return false;
    const double eps=std::min(config_.width_m*.000001,step()*.0001);
    for(double shiftZ:{-eps,eps})for(double shiftX:{-eps,eps}) {
        ChunkKey key{std::int32_t(std::floor((x-x0+shiftX)/config_.width_m)),
                     std::int32_t(std::floor((z-z0+shiftZ)/config_.width_m))};
        if(component_enabled(key))return true;
    }
    return false;
}

std::array<double,2> TerrainEditDocument::vertex_offset(double x,double z) const {
    if(offsets_.empty())return {};
    auto offset=offsets_.find(cell(x+step()*.5,z+step()*.5,step()));
    return offset==offsets_.end()?std::array<double,2>{}:offset->second;
}
bool TerrainEditDocument::has_vertex_offsets(double x,double z,double width) const {
    if(offsets_.empty())return false;
    const auto first=cell(x+step()*.5,z+step()*.5,step());
    const auto last=cell(x+width+step()*.5,z+width+step()*.5,step());
    for(auto it=offsets_.lower_bound(first);it!=offsets_.end() && it->first.first<=last.first;++it)
        if(it->first.second>=first.second && it->first.second<=last.second)return true;
    return false;
}
void TerrainEditDocument::apply_retopology(TerrainBrush const& brush,
    std::function<double(double,double)> const& base) {
    const double spacing=step(),limit=spacing*.2;
    const auto first=cell(brush.x-brush.radius_m,brush.z-brush.radius_m,spacing);
    const auto last=cell(brush.x+brush.radius_m,brush.z+brush.radius_m,spacing);
    if(std::int64_t(last.first-first.first+1)*(last.second-first.second+1)>250000)
        throw std::length_error("Retopologize brush covers too many vertices");
    auto candidate=layers_;
    auto& target=candidate.empty()?offsets_:candidate.at(active_layer_).offsets;
    auto pending=target;
    const double opacity=candidate.empty()?1.:candidate.at(active_layer_).options.opacity;
    const auto position=[&](double x,double z) {
        const auto offset=vertex_offset(x,z);
        const double u=x+offset[0],v=z+offset[1];
        const auto height=base(u,v)+height_delta(u,v);
        if(!std::isfinite(height))throw std::invalid_argument("Invalid terrain sample during Retopologize");
        return std::array<double,3>{u,height,v};
    };
    const auto length=[](auto const& a,auto const& b) {
        return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
    };
    for(auto iz=first.second;iz<=last.second;++iz)
    for(auto ix=first.first;ix<=last.first;++ix) {
        const double x=ix*spacing,z=iz*spacing;
        // Pin boundary vertices to keep shared edges and component borders stable.
        const auto modulo=config_.quads_per_axis;
        const int ox=config_.finite?int(config_.components_x*modulo/2):0;
        const int oz=config_.finite?int(config_.components_z*modulo/2):0;
        if((ix+ox)%int(modulo)==0 || (iz+oz)%int(modulo)==0 || !contains_local(x,z))
            continue;
        const double influence=std::clamp(brush.strength*brush.pressure*
            brush_weight(brush,x,z),0.,1.);
        if(influence<=0.)continue;
        const Key key{ix,iz};
        const auto found=target.find(key);
        const auto previous=found==target.end()?std::array<double,2>{}:found->second;
        auto result=previous;
        if(brush.subtract) {
            for(auto& axis:result)axis*=1.-influence;
        } else {
            const auto p=position(x,z);
            const auto left=length(p,position(x-spacing,z));
            const auto right=length(p,position(x+spacing,z));
            const auto down=length(p,position(x,z-spacing));
            const auto up=length(p,position(x,z+spacing));
            const auto current=vertex_offset(x,z);
            const std::array<double,2> differences{right-left,up-down};
            for(std::size_t axis=0;axis<current.size();++axis) {
                const double change=std::clamp(differences[axis]*.15*influence,-limit,limit);
                const double desired=std::clamp(current[axis]+change,-limit,limit);
                result[axis]=std::clamp(previous[axis]+(desired-current[axis])/opacity,-limit,limit);
            }
        }
        if(std::hypot(result[0],result[1])<1.e-10)pending.erase(key);
        else pending[key]=result;
    }
    if(pending==target)return;
    if(pending.size()>1000000)throw std::length_error("Retopologize exceeds its sample budget");
    if(candidate.empty()) {
        offsets_.swap(pending);
        ++revision_;
    } else {
        target.swap(pending);
        refresh_composite(std::move(candidate));
    }
}

void TerrainEditDocument::apply_erosion(TerrainBrush const& brush,
    std::function<double(double,double)> const& base) {
    const auto spacing=step();
    const auto first=cell(brush.x-brush.radius_m,brush.z-brush.radius_m,spacing);
    const auto last=cell(brush.x+brush.radius_m,brush.z+brush.radius_m,spacing);
    const auto width=std::int64_t(last.first)-first.first+1;
    const auto depth=std::int64_t(last.second)-first.second+1;
    const auto samples=width*depth;
    if(samples>250000 || samples*brush.erosion_iterations>4000000)
        throw std::length_error("Erosion brush exceeds the sample budget");
    struct Sample {
        double base=0.,height=0.,strength=0.,water=0.,sediment=0.;
    };
    std::vector<Sample> cells(static_cast<std::size_t>(samples));
    const bool hydraulic=brush.mode==TerrainBrushMode::HydraulicErosion;
    const auto index=[&](std::int64_t x,std::int64_t z){return std::size_t(z*width+x);};
    for(std::int64_t z=0;z<depth;++z)
    for(std::int64_t x=0;x<width;++x) {
        const double px=(first.first+x)*spacing,pz=(first.second+z)*spacing;
        auto& p=cells[index(x,z)];
        if(!contains_local(px,pz))continue;
        p.strength=std::clamp(brush.strength*brush.pressure*brush_weight(brush,px,pz),0.,1.);
        if(p.strength<=0.)continue;
        p.base=base(px,pz);
        const auto edit=height_deltas_.find({std::int32_t(first.first+x),std::int32_t(first.second+z)});
        p.height=p.base+(edit==height_deltas_.end()?0.:edit->second);
        if(!std::isfinite(p.height))throw std::invalid_argument("Invalid erosion base height");
    }
    struct Flux {double height=0.,water=0.,sediment=0.;};
    std::vector<Flux> changes(cells.size());
    constexpr std::array<std::pair<int,int>,4> neighbors{{{-1,0},{1,0},{0,-1},{0,1}}};
    for(std::uint32_t stepIndex=0;stepIndex<brush.erosion_iterations;++stepIndex) {
        std::fill(changes.begin(),changes.end(),Flux{});
        if(hydraulic)
            for(auto& p:cells)p.water+=brush.hydraulic_rain_m*p.strength;
        for(std::int64_t z=0;z<depth;++z)
        for(std::int64_t x=0;x<width;++x) {
            const auto here=index(x,z);
            auto const& p=cells[here];
            if(p.strength<=0.)continue;
            std::array<double,4> drops{};
            double total=0.,maxDrop=0.;
            const double threshold=hydraulic?0.:brush.erosion_talus*spacing;
            for(std::size_t d=0;d<neighbors.size();++d) {
                const auto [dx,dz]=neighbors[d];
                const auto nx=x+dx,nz=z+dz;
                if(nx<0 || nx>=width || nz<0 || nz>=depth)continue;
                const auto& q=cells[index(nx,nz)];
                const double slope=p.height+p.water-q.height-q.water-threshold;
                drops[d]=std::max(0.,slope)*std::min(p.strength,q.strength);
                total+=drops[d];
                maxDrop=std::max(maxDrop,drops[d]);
            }
            if(!hydraulic && total>0.) {
                // Transfer material downhill above the slope threshold.
                const auto amount=maxDrop*.25;
                changes[here].height-=amount;
                for(std::size_t d=0;d<neighbors.size();++d)if(drops[d]>0.) {
                    const auto [dx,dz]=neighbors[d];
                    changes[index(x+dx,z+dz)].height+=amount*drops[d]/total;
                }
                continue;
            }
            if(!hydraulic || p.water<=1.e-10)continue;
            const double outflow=std::min(p.water,maxDrop*.5);
            const double capacity=brush.hydraulic_capacity*outflow*maxDrop/spacing;
            const double entrained=std::clamp((capacity-p.sediment)*.35*p.strength,
                -p.sediment,p.water*.5);
            const double sediment=p.sediment+entrained;
            const double exported=sediment*(outflow/p.water);
            changes[here].height-=entrained;
            changes[here].water-=outflow;
            changes[here].sediment+=entrained-exported;
            if(total>0.)
                for(std::size_t d=0;d<neighbors.size();++d)if(drops[d]>0.) {
                    const auto [dx,dz]=neighbors[d];
                    auto& flux=changes[index(x+dx,z+dz)];
                    flux.water+=outflow*drops[d]/total;
                    flux.sediment+=exported*drops[d]/total;
                }
        }
        for(std::size_t i=0;i<cells.size();++i) {
            auto& p=cells[i];
            p.height+=changes[i].height;
            p.water=std::max(0.,p.water+changes[i].water)*(1.-brush.hydraulic_evaporation);
            p.sediment=std::max(0.,p.sediment+changes[i].sediment);
        }
    }
    auto pending=height_deltas_;
    for(std::int64_t z=0;z<depth;++z)
    for(std::int64_t x=0;x<width;++x) {
        const auto& p=cells[index(x,z)];
        if(p.strength<=0.)continue;
        double height=p.height+p.sediment;
        if(brush.clamp_height)height=std::clamp(height,brush.min_height_m,brush.max_height_m);
        const auto delta=height-p.base;
        if(!std::isfinite(delta) || std::abs(delta)>10000.)
            throw std::out_of_range("Erosion height exceeds the supported range");
        Key key{std::int32_t(first.first+x),std::int32_t(first.second+z)};
        if(std::abs(delta)<1.e-10)pending.erase(key);
        else pending[key]=delta;
    }
    if(pending.size()>1000000)throw std::length_error("Terrain edit asset too large");
    commit_samples(std::move(pending),splat_weights_);
}

void TerrainEditDocument::apply(
    TerrainBrush brush,std::function<double(double,double)> const& base) {
    validate_coordinate(brush.x,brush.z);
    if(!std::isfinite(brush.radius_m)||brush.radius_m<=0 ||
       brush.radius_m>512 || !std::isfinite(brush.strength) ||
       brush.strength<0 || brush.strength>1.e3 ||
       !std::isfinite(brush.target_height_m) ||
       std::abs(brush.target_height_m)>1.e4 || brush.layer>=4 ||
       brush.count>10000 || !std::isfinite(brush.falloff_fraction) ||
       brush.falloff_fraction<0. || brush.falloff_fraction>1. ||
       !std::isfinite(brush.pressure) || brush.pressure<0. ||
       brush.pressure>1. || !std::isfinite(brush.min_height_m) ||
       !std::isfinite(brush.max_height_m) ||
       brush.min_height_m>=brush.max_height_m ||
       !std::isfinite(brush.alpha_angle_degrees) ||
       std::abs(brush.alpha_angle_degrees)>36000. ||
       !std::isfinite(brush.pattern_tile_m) ||
       brush.pattern_tile_m<=0. || brush.pattern_tile_m>10000. ||
       brush.smooth_kernel<1 || brush.smooth_kernel>16 ||
       brush.flatten_raise_only && brush.flatten_lower_only ||
       int(brush.falloff)>int(TerrainBrushFalloff::Tip) ||
       int(brush.shape)>int(TerrainBrushShape::Pattern) ||
       int(brush.mode)>int(TerrainBrushMode::Retopologize) ||
       int(brush.noise_mode)>int(TerrainNoiseMode::Subtract) ||
       !std::isfinite(brush.noise_scale_m) || brush.noise_scale_m<.05 ||
       brush.noise_scale_m>10000. ||
       brush.erosion_iterations<1 || brush.erosion_iterations>64 ||
       !std::isfinite(brush.erosion_talus) || brush.erosion_talus<0. || brush.erosion_talus>5. ||
       !std::isfinite(brush.hydraulic_rain_m) || brush.hydraulic_rain_m<0. || brush.hydraulic_rain_m>10. ||
       !std::isfinite(brush.hydraulic_capacity) || brush.hydraulic_capacity<0. || brush.hydraulic_capacity>10. ||
       !std::isfinite(brush.hydraulic_evaporation) ||
       brush.hydraulic_evaporation<0. || brush.hydraulic_evaporation>1.)
        throw std::invalid_argument("Invalid bounded terrain brush");
    if(brush.shape!=TerrainBrushShape::Circle &&
       (!brush.alpha_mask || brush.alpha_mask->width<1 ||
        brush.alpha_mask->height<1 || brush.alpha_mask->width>2048 ||
        brush.alpha_mask->height>2048 ||
        std::uint64_t(brush.alpha_mask->width)*brush.alpha_mask->height>1024*1024 ||
        brush.alpha_mask->grayscale.size()!=
            std::size_t(brush.alpha_mask->width)*brush.alpha_mask->height))
        throw std::invalid_argument("Alpha/Pattern brush requires a valid grayscale mask");
    if(brush.mode==TerrainBrushMode::Ramp) {
        validate_coordinate(brush.end_x,brush.end_z);
        if(std::hypot(brush.end_x-brush.x,brush.end_z-brush.z)<1.e-3)
            throw std::invalid_argument("Ramp requires two distinct endpoints");
    }
    if(!base)throw std::invalid_argument("Missing unedited terrain sampler");
    if(brush.mode==TerrainBrushMode::Visibility) {
        apply_visibility(brush);
        return;
    }
    if(brush.mode==TerrainBrushMode::FoliageErase) {
        auto copy=foliage_;
        copy.erase(std::remove_if(copy.begin(),copy.end(),[&](auto const& p) {
            return brush_weight(brush,p.x,p.z)>0. &&
                   (brush.layer==p.species);
        }),copy.end());
        if(copy.size()!=foliage_.size()){foliage_=std::move(copy);++revision_;}
        return;
    }
    if(brush.mode==TerrainBrushMode::FoliageScatter) {
        if(foliage_.size()+brush.count>200000)
            throw std::length_error("Terrain foliage capacity exceeded");
        auto copy=foliage_;
        for(std::uint32_t i=0;i<brush.count;++i){
            const auto hash=scramble((std::uint64_t(brush.seed)<<32)^
                                     (revision_+1)*0x9e3779b97f4a7c15ULL^i);
            auto rng=std::mt19937_64(hash);
            const auto unit=[&](){
                return static_cast<double>(rng()>>11)*(1.0/9007199254740992.0);
            };
            const double angle=unit()*6.283185307179586;
            const double distance=std::sqrt(unit())*brush.radius_m;
            TerrainFoliageInstance instance;
            instance.species=brush.layer;
            instance.x=brush.x+std::cos(angle)*distance;
            instance.z=brush.z+std::sin(angle)*distance;
            instance.yaw=static_cast<float>(unit()*6.283185307179586);
            instance.scale=static_cast<float>(0.8+unit()*0.4);
            if(!contains_local(instance.x,instance.z) ||
               (brush.shape!=TerrainBrushShape::Circle &&
                unit()>brush_weight(brush,instance.x,instance.z)*brush.pressure))
                continue;
            instance.id=hash ? hash:1;
            auto reused=[&](auto const& p){return p.id==instance.id;};
            while(std::any_of(copy.begin(),copy.end(),reused))++instance.id;
            copy.push_back(instance);
        }
        if(copy.size()!=foliage_.size()){
            foliage_=std::move(copy);++revision_;
        }
        return;
    }
    verify_active_layer();
    if(brush.strength==0 || brush.pressure==0)return;
    if(brush.mode==TerrainBrushMode::Retopologize) {
        apply_retopology(brush,base);
        return;
    }
    if(brush.mode==TerrainBrushMode::Erosion || brush.mode==TerrainBrushMode::HydraulicErosion) {
        apply_erosion(brush,base);
        return;
    }
    const double spacing=step();
    const double min_x=brush.mode==TerrainBrushMode::Ramp?
        std::min(brush.x,brush.end_x):brush.x;
    const double min_z=brush.mode==TerrainBrushMode::Ramp?
        std::min(brush.z,brush.end_z):brush.z;
    const double max_x=brush.mode==TerrainBrushMode::Ramp?
        std::max(brush.x,brush.end_x):brush.x;
    const double max_z=brush.mode==TerrainBrushMode::Ramp?
        std::max(brush.z,brush.end_z):brush.z;
    const auto begin=cell(min_x-brush.radius_m,min_z-brush.radius_m,spacing);
    const auto end=cell(max_x+brush.radius_m,max_z+brush.radius_m,spacing);
    const auto count=std::uint64_t(std::int64_t(end.first)-begin.first+2)*
                     std::uint64_t(std::int64_t(end.second)-begin.second+2);
    if(count>250000)throw std::length_error("Terrain brush covers too many samples");
    // Copy-on-commit gives full atomicity for smoothing and invalid callbacks.
    auto heights=height_deltas_;
    auto masks=splat_weights_;
    auto original_height=[this,&base](double x,double z) {
        const double result=base(x,z)+height_delta(x,z);
        if(!std::isfinite(result))
            throw std::invalid_argument("Terrain brush sampled non-finite elevation");
        return result;
    };
    const double ramp_height_a=brush.mode==TerrainBrushMode::Ramp?
        original_height(brush.x,brush.z):0.;
    const double ramp_height_b=brush.mode==TerrainBrushMode::Ramp?
        original_height(brush.end_x,brush.end_z):0.;
    const bool sculpt=brush.mode==TerrainBrushMode::Raise ||
                      brush.mode==TerrainBrushMode::Lower;
    const double sculpt_sign=(brush.mode==TerrainBrushMode::Lower)!=brush.subtract?-1.:1.;
    const bool use_clay=sculpt && brush.clay;
    double plane_height=0.,slope_x=0.,slope_z=0.;
    if(use_clay) {
        const double offset=std::max(spacing,brush.radius_m*.5);
        plane_height=original_height(brush.x,brush.z)+
            sculpt_sign*brush.strength*brush.pressure;
        const auto nearby=[&](double x,double z) {
            return contains_local(x,z)?original_height(x,z):
                original_height(brush.x,brush.z);
        };
        slope_x=(nearby(brush.x+offset,brush.z)-nearby(brush.x-offset,brush.z))/(2.*offset);
        slope_z=(nearby(brush.x,brush.z+offset)-nearby(brush.x,brush.z-offset))/(2.*offset);
    }
    const bool painting=brush.mode==TerrainBrushMode::Paint ||
        brush.mode==TerrainBrushMode::PaintSmooth ||
        brush.mode==TerrainBrushMode::PaintFlatten ||
        brush.mode==TerrainBrushMode::PaintNoise;
    constexpr std::array<float,4> default_weights{1.f,0.f,0.f,0.f};
    bool changed=false;
    for(std::int64_t iz=begin.second;iz<=end.second+1;++iz)
    for(std::int64_t ix=begin.first;ix<=end.first+1;++ix) {
        const double x=ix*spacing,z=iz*spacing;
        if(!contains_local(x,z))continue;
        const double f=brush_weight(brush,x,z);
        if(f<=0)continue;
        const Key key{static_cast<std::int32_t>(ix),static_cast<std::int32_t>(iz)};
        const double amount=brush.strength*brush.pressure*f;
        if(painting) {
            const auto stored=splat_weights_.find(key);
            auto w=stored==splat_weights_.end()?default_weights:stored->second;
            const float old_weight=w[brush.layer];
            double target=brush.subtract?0.:1.;
            if(brush.mode==TerrainBrushMode::PaintFlatten)
                target=std::clamp(brush.target_height_m,0.,1.);
            if(brush.mode==TerrainBrushMode::PaintSmooth) {
                double total=0.;
                int n=0;
                const int kernel=int(brush.smooth_kernel);
                for(int dz=-kernel;dz<=kernel;++dz)
                for(int dx=-kernel;dx<=kernel;++dx) {
                    const double nx=(ix+dx)*spacing,nz=(iz+dz)*spacing;
                    if(!contains_local(nx,nz))continue;
                    const auto neighbor=splat_weights_.find(
                        {std::int32_t(ix+dx),std::int32_t(iz+dz)});
                    total+=(neighbor==splat_weights_.end()?default_weights:neighbor->second)[brush.layer];
                    ++n;
                }
                target=n?total/n:old_weight;
            }
            const float weight=float(brush.mode==TerrainBrushMode::PaintNoise?
                std::clamp(old_weight+brush_noise(brush,x,z)*amount,0.,1.):
                old_weight+(target-old_weight)*std::clamp(amount,0.,1.));
            if(weight==old_weight)continue;
            const float remaining=1.f-old_weight;
            if(remaining>0.f) {
                const float ratio=(1.f-weight)/remaining;
                for(std::uint32_t channel=0;channel<4;++channel)
                    if(channel!=brush.layer)w[channel]*=ratio;
            } else {
                w[brush.layer==0?1:0]=1.f-weight;
            }
            w[brush.layer]=weight;
            auto result=normalize(w);
            if(result==default_weights)masks.erase(key);
            else masks[key]=result;
            changed=true;
            continue;
        }
        const auto prior=height_deltas_.find(key);
        const double previous=prior==height_deltas_.end()?0:prior->second;
        const double world_base=base(x,z);
        if(!std::isfinite(world_base))
            throw std::invalid_argument("Invalid base terrain height");
        double next=previous;
        switch(brush.mode){
        case TerrainBrushMode::Raise:
        case TerrainBrushMode::Lower:
            if(use_clay) {
                const double plane=plane_height+
                    slope_x*(x-brush.x)+slope_z*(z-brush.z);
                const double toward_plane=plane-world_base-previous;
                if(toward_plane*sculpt_sign>0.)next+=toward_plane*f;
            } else next+=sculpt_sign*amount;
            break;
        case TerrainBrushMode::Flatten: {
            const double target=brush.target_height_m;
            const double current=world_base+previous;
            if((brush.flatten_raise_only && target<current) ||
               (brush.flatten_lower_only && target>current))break;
            next+=(target-current)*std::clamp(amount,0.,1.);
            break;
        }
        case TerrainBrushMode::Smooth: {
            double sum=0.;
            std::uint32_t n=0;
            const int kernel=int(brush.smooth_kernel);
            for(int dz=-kernel;dz<=kernel;++dz)
            for(int dx=-kernel;dx<=kernel;++dx) {
                const double nx=(ix+dx)*spacing,nz=(iz+dz)*spacing;
                if(!contains_local(nx,nz))continue;
                sum+=original_height(nx,nz);
                ++n;
            }
            if(n)next+=(sum/n-world_base-previous)*std::clamp(amount,0.,1.);
            break;
        }
        case TerrainBrushMode::Noise:
            next+=brush_noise(brush,x,z)*amount;
            break;
        case TerrainBrushMode::Erase: {
            double contribution=previous;
            if(!layers_.empty()) {
                const auto& active=layers_.at(active_layer_);
                const auto entry=active.heights.find(key);
                contribution=entry==active.heights.end()?0.:entry->second*active.options.opacity;
            }
            next-=contribution*std::clamp(amount,0.,1.);
            break;
        }
        case TerrainBrushMode::Ramp: {
            const double vx=brush.end_x-brush.x,vz=brush.end_z-brush.z;
            const double t=std::clamp(((x-brush.x)*vx+(z-brush.z)*vz)/
                                       (vx*vx+vz*vz),0.,1.);
            const double target=ramp_height_a*(1.-t)+ramp_height_b*t;
            next+=(target-world_base-previous)*std::clamp(amount,0.,1.);
            break;
        }
        default: throw std::invalid_argument("Unknown terrain brush mode");
        }
        if(brush.clamp_height) {
            const double composed=world_base+next;
            next=std::clamp(composed,brush.min_height_m,brush.max_height_m)-
                 world_base;
        }
        if(!std::isfinite(next)||std::abs(next)>10000.)
            throw std::out_of_range("Terrain edit delta outside supported range");
        if(next!=previous) {
            if(std::abs(next)<1.e-10)heights.erase(key);
            else heights[key]=next;
            changed=true;
        }
    }
    if(heights.size()>1000000||masks.size()>1000000)
        throw std::length_error("Terrain edit asset too large");
    if(changed)commit_samples(std::move(heights),std::move(masks));
}
void TerrainEditDocument::import_heightmap_r16(
    std::vector<std::uint16_t> const& samples,double min_m,double max_m,
    std::function<double(double,double)> const& base) {
    if(!config_.finite || !base || !std::isfinite(min_m) ||
       !std::isfinite(max_m) || min_m>=max_m ||
       std::max(std::abs(min_m),std::abs(max_m))>10000)
        throw std::invalid_argument("Invalid Landscape R16 import settings");
    const auto width=std::uint64_t(config_.components_x)*config_.quads_per_axis+1;
    const auto height=std::uint64_t(config_.components_z)*config_.quads_per_axis+1;
    if(width*height>1000000 || samples.size()!=width*height)
        throw std::invalid_argument("R16 dimensions do not match finite Landscape samples");
    auto pending=std::map<Key,double>{};
    auto const step_m=step();
    auto const x0=-double(config_.components_x)*config_.width_m*.5;
    auto const z0=-double(config_.components_z)*config_.width_m*.5;
    for(std::uint64_t row=0;row<height;++row)
    for(std::uint64_t col=0;col<width;++col) {
        const double x=x0+col*step_m,z=z0+row*step_m;
        const double height_m=min_m+double(samples[row*width+col])*
                              ((max_m-min_m)/65535.);
        const double original=base(x,z);
        const double delta=height_m-original;
        if(!std::isfinite(original)||!std::isfinite(delta) ||
           std::abs(delta)>10000)
            throw std::invalid_argument("R16 generated non-finite or oversized terrain delta");
        if(std::abs(delta)>0.00001) {
            // Sparse edit grid uses integer terrain-local sample indices.
            Key key{static_cast<std::int32_t>(std::llround(x/step_m)),
                    static_cast<std::int32_t>(std::llround(z/step_m))};
            pending.emplace(key,delta);
        }
    }
    commit_samples(std::move(pending),splat_weights_);
}
std::vector<std::uint16_t> TerrainEditDocument::export_heightmap_r16(
    double min_m,double max_m,
    std::function<double(double,double)> const& base) const {
    if(!config_.finite || !base || !std::isfinite(min_m)||
       !std::isfinite(max_m)||min_m>=max_m)
        throw std::invalid_argument("Invalid Landscape R16 export settings");
    const auto width=std::uint64_t(config_.components_x)*config_.quads_per_axis+1;
    const auto height=std::uint64_t(config_.components_z)*config_.quads_per_axis+1;
    if(width*height>1000000)
        throw std::length_error("Landscape R16 exceeds bounded export resolution");
    std::vector<std::uint16_t> samples;
    samples.reserve(std::size_t(width*height));
    auto const step_m=step();
    auto const x0=-double(config_.components_x)*config_.width_m*.5;
    auto const z0=-double(config_.components_z)*config_.width_m*.5;
    for(std::uint64_t row=0;row<height;++row)
    for(std::uint64_t col=0;col<width;++col) {
        const double x=x0+col*step_m,z=z0+row*step_m;
        const double elevation=base(x,z)+height_delta(x,z);
        if(!std::isfinite(elevation))
            throw std::invalid_argument("Non-finite terrain sample during R16 export");
        const auto scaled=std::clamp((elevation-min_m)/(max_m-min_m),0.,1.);
        samples.push_back(std::uint16_t(std::lround(scaled*65535.)));
    }
    return samples;
}
TerrainHeightRegion TerrainEditDocument::copy_height_region(
    double x1,double z1,double x2,double z2,
    std::function<double(double,double)> const& base) const {
    if(!base)throw std::invalid_argument("Missing unedited terrain sampler");
    validate_coordinate(x1,z1);
    validate_coordinate(x2,z2);
    const double spacing=step();
    const auto first=cell(std::min(x1,x2)+spacing*.5,
                          std::min(z1,z2)+spacing*.5,spacing);
    const auto last=cell(std::max(x1,x2)+spacing*.5,
                         std::max(z1,z2)+spacing*.5,spacing);
    const auto width=std::int64_t(last.first)-first.first+1;
    const auto height=std::int64_t(last.second)-first.second+1;
    if(width>250000 || height>250000 || width*height>250000)
        throw std::length_error("Landscape region covers too many samples");
    TerrainHeightRegion result{first.first*spacing,first.second*spacing,spacing,
        std::uint32_t(width),std::uint32_t(height),{}};
    result.heights.reserve(std::size_t(width*height));
    for(std::int64_t row=0;row<height;++row)
    for(std::int64_t col=0;col<width;++col) {
        const double x=(first.first+col)*spacing,z=(first.second+row)*spacing;
        if(!contains_local(x,z)) {
            result.heights.push_back(std::nullopt);
            continue;
        }
        const double elevation=base(x,z)+height_delta(x,z);
        if(!std::isfinite(elevation))
            throw std::invalid_argument("Non-finite Landscape region sample");
        result.heights.push_back(elevation);
    }
    return result;
}

void TerrainEditDocument::paste_height_region(
    TerrainHeightRegion const& region,double min_x,double min_z,
    std::function<double(double,double)> const& base) {
    const double spacing=step();
    const auto count=std::uint64_t(region.width)*region.height;
    if(!base || !count || count>250000 || count!=region.heights.size() ||
       std::abs(region.spacing_m-spacing)>1.e-8 || !std::isfinite(region.spacing_m))
        throw std::invalid_argument("Invalid Landscape regions or incompatible sample spacing");
    const auto first=cell(min_x+spacing*.5,min_z+spacing*.5,spacing);
    const auto last=cell((first.first+double(region.width-1))*spacing+spacing*.5,
                         (first.second+double(region.height-1))*spacing+spacing*.5,spacing);
    auto pending=height_deltas_;
    for(std::int64_t iz=first.second;iz<=last.second;++iz)
    for(std::int64_t ix=first.first;ix<=last.first;++ix) {
        const auto row=std::size_t(iz-first.second),col=std::size_t(ix-first.first);
        const auto& height=region.heights[row*region.width+col];
        const double x=ix*spacing,z=iz*spacing;
        if(!height || !contains_local(x,z))continue;
        const double delta=*height-base(x,z);
        if(!std::isfinite(delta) || std::abs(delta)>10000.)
            throw std::out_of_range("Landscape region elevation outside supported range");
        const Key key{std::int32_t(ix),std::int32_t(iz)};
        if(std::abs(delta)<1.e-10)pending.erase(key);
        else {
            const auto prior=pending.find(key);
            if(prior==pending.end() || std::abs(prior->second-delta)>1.e-10)
                pending[key]=delta;
        }
    }
    if(pending.size()>1000000)
        throw std::length_error("Landscape region would exceed edit asset capacity");
    commit_samples(std::move(pending),splat_weights_);
}

TerrainDirtyRegion TerrainEditDocument::changed_from(
    TerrainEditDocument const& previous) const {
    if(config_.seed!=previous.config_.seed ||
       config_.width_m!=previous.config_.width_m ||
       config_.quads_per_axis!=previous.config_.quads_per_axis)
        throw std::invalid_argument("Cannot diff incompatible Landscape grids");
    TerrainDirtyRegion dirty;
    bool has_bounds=false;
    auto touch=[&](Key const& key) {
        double const x=double(key.first)*step(),z=double(key.second)*step();
        double const expand=step()*2.5;
        if(!has_bounds) {
            dirty.min_x=x-expand;dirty.max_x=x+expand;
            dirty.min_z=z-expand;dirty.max_z=z+expand;
            has_bounds=true;
        } else {
            dirty.min_x=std::min(dirty.min_x,x-expand);
            dirty.max_x=std::max(dirty.max_x,x+expand);
            dirty.min_z=std::min(dirty.min_z,z-expand);
            dirty.max_z=std::max(dirty.max_z,z+expand);
        }
    };
    auto compare=[&](auto const& current,auto const& old,bool height) {
        for(auto const& [key,value]:current) {
            auto prior=old.find(key);
            if(prior==old.end() || prior->second!=value) {
                touch(key);
                if(height)dirty.heights=true;else dirty.weights=true;
            }
        }
        for(auto const& [key,value]:old)
            if(current.find(key)==current.end()) {
                touch(key);
                if(height)dirty.heights=true;else dirty.weights=true;
            }
    };
    compare(height_deltas_,previous.height_deltas_,true);
    compare(visibility_,previous.visibility_,true);
    compare(offsets_,previous.offsets_,true);
    compare(splat_weights_,previous.splat_weights_,false);
    if(materials_!=previous.materials_) {
        dirty.weights=true;dirty.all=true;
    }
    auto const sameFoliage=[&] {
        if(foliage_species_!=previous.foliage_species_ ||
           foliage_.size()!=previous.foliage_.size())return false;
        for(std::size_t i=0;i<foliage_.size();++i) {
            auto const& a=foliage_[i];
            auto const& b=previous.foliage_[i];
            if(a.id!=b.id||a.species!=b.species||a.x!=b.x||
               a.z!=b.z||a.yaw!=b.yaw||a.scale!=b.scale)return false;
        }
        return true;
    };
    dirty.foliage=!sameFoliage();
    dirty.topology=disabled_components_!=previous.disabled_components_;
    return dirty;
}
void TerrainEditDocument::save(std::filesystem::path const& file) const {
    ptree document,root,settings;
    settings.put("<xmlattr>.seed",config_.seed);
    settings.put("<xmlattr>.quads",config_.quads_per_axis);
    settings.put("<xmlattr>.sectionsPerAxis",config_.sections_per_axis);
    settings.put("<xmlattr>.width",config_.width_m);
    settings.put("<xmlattr>.finite",config_.finite);
    settings.put("<xmlattr>.componentsX",config_.components_x);
    settings.put("<xmlattr>.componentsZ",config_.components_z);
    settings.put("<xmlattr>.revision",revision_);
    root.add_child("Settings",settings);
    ptree materials;
    for(std::uint32_t i=0;i<4;++i) {
        ptree entry;
        entry.put("<xmlattr>.index",i);
        entry.put("<xmlattr>.reference",materials_[i]);
        materials.add_child("Material",entry);
    }
    root.add_child("Materials",materials);
    ptree components;
    for(auto const& key:disabled_components_) {
        ptree cell;
        cell.put("<xmlattr>.x",key.x);
        cell.put("<xmlattr>.z",key.z);
        components.add_child("Disabled",cell);
    }
    root.add_child("Components",components);
    ptree species;
    for(std::uint32_t i=0;i<4;++i) {
        ptree entry;
        entry.put("<xmlattr>.index",i);
        entry.put("<xmlattr>.prefab",foliage_species_[i]);
        species.add_child("Species",entry);
    }
    root.add_child("FoliageSpecies",species);
    const auto write_samples=[](ptree& target,Heights const& heights,
                                Weights const& weights,Visibility const& visibility,
                                VertexOffsets const& offsets) {
        ptree heightEntries,splatEntries,holeEntries;
        for(auto const& [key,delta]:heights) {
            ptree item;
            item.put("<xmlattr>.x",key.first);
            item.put("<xmlattr>.z",key.second);
            item.put("<xmlattr>.delta",delta);
            heightEntries.add_child("Sample",item);
        }
        for(auto const& [key,w]:weights) {
            ptree item;
            item.put("<xmlattr>.x",key.first);
            item.put("<xmlattr>.z",key.second);
            for(int i=0;i<4;++i)item.put("<xmlattr>.w"+std::to_string(i),w[i]);
            splatEntries.add_child("Sample",item);
        }
        for(auto const& [key,hole]:visibility) {
            ptree item;
            item.put("<xmlattr>.x",key.first);
            item.put("<xmlattr>.z",key.second);
            item.put("<xmlattr>.hole",hole);
            holeEntries.add_child("Cell",item);
        }
        ptree offsetEntries;
        for(auto const& [key,xy]:offsets) {
            ptree item;
            item.put("<xmlattr>.x",key.first);
            item.put("<xmlattr>.z",key.second);
            item.put("<xmlattr>.dx",xy[0]);
            item.put("<xmlattr>.dz",xy[1]);
            offsetEntries.add_child("Vertex",item);
        }
        target.add_child("Heights",heightEntries);
        if(!offsets.empty())target.add_child("VertexOffsets",offsetEntries);
        target.add_child("Splat",splatEntries);
        if(!visibility.empty())target.add_child("Visibility",holeEntries);
    };
    if(layers_.empty())write_samples(root,height_deltas_,splat_weights_,visibility_,offsets_);
    else {
        ptree entries;
        entries.put("<xmlattr>.active",active_layer_);
        for(auto const& layer:layers_) {
            ptree entry;
            entry.put("<xmlattr>.name",layer.options.name);
            entry.put("<xmlattr>.opacity",layer.options.opacity);
            entry.put("<xmlattr>.visible",layer.options.visible);
            entry.put("<xmlattr>.locked",layer.options.locked);
            write_samples(entry,layer.heights,layer.weights,layer.visibility,layer.offsets);
            if(layer.spline) {
                ptree spline;
                spline.put("<xmlattr>.halfWidth",layer.spline->half_width_m);
                spline.put("<xmlattr>.falloff",layer.spline->falloff_m);
                for(auto const& vertex:layer.spline->points) {
                    ptree point;
                    point.put("<xmlattr>.x",vertex.x);
                    point.put("<xmlattr>.z",vertex.z);
                    point.put("<xmlattr>.height",vertex.height);
                    spline.add_child("Point",point);
                }
                entry.add_child("Spline",spline);
            }
            entries.add_child("Layer",entry);
        }
        root.add_child("EditLayers",entries);
    }
    ptree foliage;
    for(auto const& p:foliage_) {
        ptree item;
        item.put("<xmlattr>.id",p.id);
        item.put("<xmlattr>.species",p.species);
        item.put("<xmlattr>.x",p.x);
        item.put("<xmlattr>.z",p.z);
        item.put("<xmlattr>.yaw",p.yaw);
        item.put("<xmlattr>.scale",p.scale);
        foliage.add_child("Instance",item);
    }
    root.add_child("Foliage",foliage);
    root.put("<xmlattr>.version",layers_.empty() && visibility_.empty() && offsets_.empty()?1:2);
    document.add_child("NorthStarTerrain",root);
    // Deterministic C++17 XML source. No hidden JSON/editor-only database.
    auto options=boost::property_tree::xml_writer_make_settings<std::string>(' ',2);
    std::ofstream stream(file,std::ios::binary|std::ios::trunc);
    if(!stream)throw std::runtime_error("Cannot open terrain asset for writing");
    stream<<std::setprecision(17);
    boost::property_tree::write_xml(stream,document,options);
    if(!stream)throw std::runtime_error("Failed to save terrain asset");
}
TerrainEditDocument TerrainEditDocument::load(std::filesystem::path const& file) {
    ptree tree;
    boost::property_tree::read_xml(file.string(),tree,
        boost::property_tree::xml_parser::trim_whitespace);
    auto const& root=tree.get_child("NorthStarTerrain");
    const auto version=attr<unsigned>(root,"version");
    if(version!=1 && version!=2)
        throw std::invalid_argument("Unsupported NTER XML version");
    auto const& settings=root.get_child("Settings");
    TerrainConfig cfg;
    cfg.seed=attr<std::uint32_t>(settings,"seed");
    cfg.quads_per_axis=attr<std::uint32_t>(settings,"quads");
    // XML stores the edit grid. Scene V3 owns runtime LOD settings.
    cfg.sections_per_axis=settings.get<std::uint32_t>("<xmlattr>.sectionsPerAxis",1);
    if(cfg.sections_per_axis==1 || cfg.sections_per_axis==2)
        while(cfg.max_lod>0 && (cfg.quads_per_axis/cfg.sections_per_axis>>cfg.max_lod)<2)
            --cfg.max_lod;
    cfg.width_m=attr<double>(settings,"width");
    cfg.finite=settings.get<bool>("<xmlattr>.finite",false);
    cfg.components_x=settings.get<std::uint32_t>("<xmlattr>.componentsX",0);
    cfg.components_z=settings.get<std::uint32_t>("<xmlattr>.componentsZ",0);
    TerrainEditDocument doc(cfg);
    doc.revision_=attr<std::uint64_t>(settings,"revision");
    if(auto section=root.get_child_optional("Components")) {
        for(auto const& [name,item]:*section)if(name=="Disabled") {
            ChunkKey key{attr<std::int32_t>(item,"x"),
                         attr<std::int32_t>(item,"z")};
            if(!doc.config_.finite)
                throw std::invalid_argument("Disabled terrain components require finite grid");
            if(!doc.component_enabled(key) ||
               key.x<0 || key.z<0 ||
               std::uint32_t(key.x)>=doc.config_.components_x ||
               std::uint32_t(key.z)>=doc.config_.components_z ||
               !doc.disabled_components_.insert(key).second)
                throw std::invalid_argument("Invalid duplicate or out-of-bounds disabled cell");
        }
    }
    if(auto section=root.get_child_optional("Materials")) {
        std::array<bool,4> seen{};
        for(auto const& [name,item]:*section)if(name=="Material") {
            auto i=attr<std::uint32_t>(item,"index");
            auto ref=attr<std::string>(item,"reference");
            if(i>=4||seen[i]||!safe_reference(ref))
                throw std::invalid_argument("Invalid terrain material");
            doc.materials_[i]=std::move(ref);seen[i]=true;
        }
    }
    if(auto section=root.get_child_optional("FoliageSpecies")) {
        std::array<bool,4> seen{};
        for(auto const& [name,item]:*section)if(name=="Species") {
            auto i=attr<std::uint32_t>(item,"index");
            auto ref=attr<std::string>(item,"prefab");
            if(i>=4||seen[i]||!safe_reference(ref))
                throw std::invalid_argument("Invalid foliage prefab asset");
            doc.foliage_species_[i]=std::move(ref);seen[i]=true;
        }
    }
    const auto read_samples=[&](ptree const& source,Heights& heights,
                               Weights& weights,Visibility& visibility,VertexOffsets& offsets) {
        if(auto section=source.get_child_optional("Heights")) {
            for(auto const& [name,item]:*section)if(name=="Sample") {
                Key key{attr<std::int32_t>(item,"x"),attr<std::int32_t>(item,"z")};
                auto delta=attr<double>(item,"delta");
                if(heights.size()>=1000000 || !std::isfinite(delta) ||
                   std::abs(delta)>10000 ||
                   !heights.emplace(key,delta).second)
                    throw std::invalid_argument("Invalid terrain height samples");
            }
        }
        if(auto section=source.get_child_optional("Splat")) {
            for(auto const& [name,item]:*section)if(name=="Sample") {
                Key key{attr<std::int32_t>(item,"x"),attr<std::int32_t>(item,"z")};
                std::array<float,4> w{};
                for(int i=0;i<4;++i)
                    w[i]=item.get<float>("<xmlattr>.w"+std::to_string(i));
                auto normal=normalize(w);
                if(weights.size()>=1000000 ||
                   !weights.emplace(key,normal).second)
                    throw std::invalid_argument("Invalid terrain splat samples");
            }
        }
        if(auto section=source.get_child_optional("VertexOffsets")) {
            const auto limit=doc.step()*.2;
            for(auto const& [tag,item]:*section)if(tag=="Vertex") {
                const Key key{attr<std::int32_t>(item,"x"),attr<std::int32_t>(item,"z")};
                const std::array<double,2> value{attr<double>(item,"dx"),attr<double>(item,"dz")};
                if(offsets.size()>=1000000 ||
                   !std::isfinite(value[0]) || !std::isfinite(value[1]) ||
                   std::max(std::abs(value[0]),std::abs(value[1]))>limit+1.e-10 ||
                   !offsets.emplace(key,value).second)
                    throw std::invalid_argument("Invalid Landscape vertex offset");
            }
        }
        if(auto section=source.get_child_optional("Visibility")) {
            for(auto const& [name,item]:*section)if(name=="Cell") {
                Key key{attr<std::int32_t>(item,"x"),attr<std::int32_t>(item,"z")};
                if(visibility.size()>=1000000 ||
                   !visibility.emplace(key,attr<bool>(item,"hole")).second)
                    throw std::invalid_argument("Invalid Landscape visibility cell");
            }
        }
    };
    if(auto stack=root.get_child_optional("EditLayers")) {
        std::vector<LayerData> layers;
        for(auto const& [kind,item]:*stack)if(kind=="Layer") {
            if(layers.size()>=32)throw std::length_error("Too many Landscape edit layers");
            LayerData layer;
            layer.options={attr<std::string>(item,"name"),attr<double>(item,"opacity"),
                           attr<bool>(item,"visible"),attr<bool>(item,"locked")};
            read_samples(item,layer.heights,layer.weights,layer.visibility,layer.offsets);
            if(auto node=item.get_child_optional("Spline")) {
                TerrainSpline spline{attr<double>(*node,"halfWidth"),attr<double>(*node,"falloff"),{}};
                for(auto const& [tag,point]:*node)if(tag=="Point") {
                    if(spline.points.size()>=128)throw std::length_error("Too many Landscape Spline points");
                    spline.points.push_back({attr<double>(point,"x"),attr<double>(point,"z"),
                                             attr<double>(point,"height")});
                }
                validate_landscape_spline(spline);
                layer.spline=std::move(spline);
            }
            layers.push_back(std::move(layer));
        }
        if(layers.empty())throw std::invalid_argument("Empty Landscape edit stack");
        doc.refresh_composite(std::move(layers));
        doc.select_edit_layer(stack->get<std::size_t>("<xmlattr>.active",0));
        doc.revision_=attr<std::uint64_t>(settings,"revision");
    } else {
        read_samples(root,doc.height_deltas_,doc.splat_weights_,doc.visibility_,doc.offsets_);
        for(auto it=doc.visibility_.begin();it!=doc.visibility_.end();)
            if(!it->second)it=doc.visibility_.erase(it);
            else ++it;
    }
    if(auto section=root.get_child_optional("Foliage")) {
        std::unordered_set<std::uint64_t> ids;
        for(auto const& [name,item]:*section)if(name=="Instance") {
            TerrainFoliageInstance v;
            v.id=attr<std::uint64_t>(item,"id");
            v.species=attr<std::uint32_t>(item,"species");
            v.x=attr<double>(item,"x");v.z=attr<double>(item,"z");
            v.yaw=attr<float>(item,"yaw");v.scale=attr<float>(item,"scale");
            if(doc.foliage_.size()>=200000 || !v.id ||
               v.species>=4 || !ids.insert(v.id).second ||
               !std::isfinite(v.yaw)||!std::isfinite(v.scale) ||
               v.scale<=0 || v.scale>100)
                throw std::invalid_argument("Invalid terrain foliage");
            validate_coordinate(v.x,v.z);
            doc.foliage_.push_back(v);
        }
    }
    return doc;
}
} // namespace northstarcpp::world
