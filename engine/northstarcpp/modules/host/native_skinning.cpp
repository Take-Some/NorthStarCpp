// CPU deformation and mesh-space palette preparation for native YDD skinning.
#include <northstarcpp/native_model.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#if defined(__SSE2__) || (defined(_MSC_VER) && \
    (defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
#include <emmintrin.h>
#define NORTHSTARCPP_SKINNING_SSE2 1
#endif

namespace northstarcpp {
namespace {

struct Components { float x=0.f,y=0.f,z=0.f; };
struct DeformedVertex {
    Components position;
    Components normal;
};

[[noreturn]] void reject_influence() {
    throw std::invalid_argument("Invalid native skin influence");
}

#ifdef NORTHSTARCPP_SKINNING_SSE2
unsigned active_influences(SkinWeights const& skin) {
    const auto low=_mm_loadu_ps(skin.weights.data());
    const auto high=_mm_loadu_ps(skin.weights.data()+4);
    const auto zero=_mm_setzero_ps();
    const auto limit=_mm_set1_ps(std::numeric_limits<float>::max());
    // Ordered comparisons reject NaN, infinity and negative weights.
    const auto valid_low=_mm_and_ps(_mm_cmpge_ps(low,zero),_mm_cmple_ps(low,limit));
    const auto valid_high=_mm_and_ps(_mm_cmpge_ps(high,zero),_mm_cmple_ps(high,limit));
    if(_mm_movemask_ps(_mm_and_ps(valid_low,valid_high))!=15)reject_influence();
    return unsigned(_mm_movemask_ps(_mm_cmpgt_ps(low,zero))) |
        (unsigned(_mm_movemask_ps(_mm_cmpgt_ps(high,zero)))<<4);
}

__m128 transform_linear(Vector3 const& value,__m128 x,__m128 y,__m128 z) noexcept {
    return _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(value.x),x),
                                 _mm_mul_ps(_mm_set1_ps(value.y),y)),
                      _mm_mul_ps(_mm_set1_ps(value.z),z));
}
#else
float transform_linear(Vector3 const& value,math::float4x4 const& matrix,
                       unsigned column) noexcept {
    const auto& row=matrix.elements;
    return value.x*row[0][column]+value.y*row[1][column]+value.z*row[2][column];
}
#endif

class SkinAccumulator {
public:
    void add(MeshVertex const& vertex,math::float4x4 const& matrix,float weight) noexcept {
#ifdef NORTHSTARCPP_SKINNING_SSE2
        // One row load serves both transforms. XYZ occupy the first three
        // lanes and accumulation follows the original influence order.
        const auto x=_mm_loadu_ps(matrix.elements[0]);
        const auto y=_mm_loadu_ps(matrix.elements[1]);
        const auto z=_mm_loadu_ps(matrix.elements[2]);
        const auto w=_mm_set1_ps(weight);
        const auto moved=_mm_add_ps(transform_linear(vertex.position,x,y,z),
                                    _mm_loadu_ps(matrix.elements[3]));
        const auto normal=transform_linear(vertex.normal,x,y,z);
        position_=_mm_add_ps(position_,_mm_mul_ps(moved,w));
        normal_=_mm_add_ps(normal_,_mm_mul_ps(normal,w));
#else
        const auto& translation=matrix.elements[3];
        const auto& p=vertex.position;
        const auto& n=vertex.normal;
        value_.position.x+=(transform_linear(p,matrix,0)+translation[0])*weight;
        value_.position.y+=(transform_linear(p,matrix,1)+translation[1])*weight;
        value_.position.z+=(transform_linear(p,matrix,2)+translation[2])*weight;
        value_.normal.x+=transform_linear(n,matrix,0)*weight;
        value_.normal.y+=transform_linear(n,matrix,1)*weight;
        value_.normal.z+=transform_linear(n,matrix,2)*weight;
#endif
    }

    DeformedVertex result() const noexcept {
#ifdef NORTHSTARCPP_SKINNING_SSE2
        float position[4],normal[4];
        _mm_storeu_ps(position,position_);
        _mm_storeu_ps(normal,normal_);
        return {{position[0],position[1],position[2]},
                {normal[0],normal[1],normal[2]}};
#else
        return value_;
#endif
    }

private:
#ifdef NORTHSTARCPP_SKINNING_SSE2
    __m128 position_=_mm_setzero_ps();
    __m128 normal_=_mm_setzero_ps();
#else
    DeformedVertex value_;
#endif
};

bool finite(Components p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

DeformedVertex deform_vertex(MeshVertex const& vertex,SkinWeights const& skin,
                             std::vector<math::float4x4> const& palette) {
    SkinAccumulator accumulator;
#ifdef NORTHSTARCPP_SKINNING_SSE2
    auto active=active_influences(skin);
#else
    unsigned active=0xffu;
#endif
    float sum=0.f;
    for(unsigned j=0;active!=0;active>>=1,++j) {
        const auto weight=skin.weights[j];
#ifdef NORTHSTARCPP_SKINNING_SSE2
        if((active&1u)==0)continue;
#else
        if(!std::isfinite(weight) || weight<0.f)reject_influence();
        if(weight==0.f)continue;
#endif
        const auto joint=skin.joints[j];
        if(joint>=palette.size())reject_influence();
        accumulator.add(vertex,palette[joint],weight);
        sum+=weight;
    }
    if(std::abs(sum-1.f)>0.01f)
        throw std::invalid_argument("Native skin weights must sum to 1");
    const auto value=accumulator.result();
    if(!finite(value.position) || !finite(value.normal))
        throw std::invalid_argument("Native skin produced nonfinite geometry");
    return value;
}

template<bool Masked>
void deform_vertices(MeshAsset& output,MeshAsset const& mesh,
                     std::vector<SkinWeights> const& weights,
                     std::vector<math::float4x4> const& palette,
                     std::vector<std::uint8_t> const* mask) {
    constexpr auto infinity=std::numeric_limits<float>::infinity();
    Vector3 minimum{infinity,infinity,infinity};
    Vector3 maximum{-infinity,-infinity,-infinity};
    for(std::size_t i=0;i<mesh.vertices.size();++i) {
        if constexpr(Masked) {
            if(!(*mask)[i])continue;
        }
        const auto deformed=deform_vertex(mesh.vertices[i],weights[i],palette);
        const auto& p=deformed.position;
        const auto& n=deformed.normal;
        auto& vertex=output.vertices[i];
        vertex.position.x=p.x;
        vertex.position.y=p.y;
        vertex.position.z=p.z;
        const auto length=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
        if(length>1e-6f) {
            vertex.normal.x=n.x/length;
            vertex.normal.y=n.y/length;
            vertex.normal.z=n.z/length;
        }
        minimum.x=std::min(minimum.x,p.x);
        minimum.y=std::min(minimum.y,p.y);
        minimum.z=std::min(minimum.z,p.z);
        maximum.x=std::max(maximum.x,p.x);
        maximum.y=std::max(maximum.y,p.y);
        maximum.z=std::max(maximum.z,p.z);
    }
    if constexpr(Masked) {
        if(minimum.x==infinity)
            throw std::invalid_argument("Native skin vertex subset is empty");
    }
    output.minimum=minimum;
    output.maximum=maximum;
}

} // namespace

void remap_skin_palette_to_mesh(
    std::vector<math::float4x4>& output,
    std::vector<math::float4x4> const& skeleton_palette,
    math::float4x4 const& mesh_to_skeleton)
{
    if(skeleton_palette.empty() || skeleton_palette.size()>4096)
        throw std::invalid_argument("Invalid source skin palette");
    math::float4x4 skeleton_to_mesh;
    if(!skeleton_to_mesh.try_invert(mesh_to_skeleton))
        throw std::invalid_argument("Non-invertible YDD mesh-to-skeleton basis");
    output.resize(skeleton_palette.size());
    for(std::size_t i=0;i<skeleton_palette.size();++i)
        output[i]=mesh_to_skeleton*skeleton_palette[i]*skeleton_to_mesh;
}

void skin_native_mesh_cpu_into(
    MeshAsset& output, MeshAsset const& mesh, Skeleton const& skeleton,
    std::vector<SkinWeights> const& weights,
    std::vector<math::float4x4> const& palette,
    std::vector<std::uint8_t> const* active_vertices)
{
    if(mesh.vertices.empty() || weights.size()!=mesh.vertices.size() ||
       palette.size()!=skeleton.joints.size() ||
       palette.empty() || palette.size()>4096)
        throw std::invalid_argument("Native skinning palette or model mismatch");
    if(active_vertices && active_vertices->size()!=mesh.vertices.size())
        throw std::invalid_argument("Native skin vertex subset size mismatch");
    // The actor retains topology and UVs across frames. Only the deformed
    // vertex channels and bounds change on the regular runtime path.
    if(output.vertices.size()!=mesh.vertices.size() ||
       output.indices.size()!=mesh.indices.size() ||
       output.sections.size()!=mesh.sections.size())output=mesh;
    if(active_vertices)deform_vertices<true>(output,mesh,weights,palette,active_vertices);
    else deform_vertices<false>(output,mesh,weights,palette,nullptr);
}
MeshAsset skin_native_mesh_cpu(
    MeshAsset const& mesh, Skeleton const& skeleton,
    std::vector<SkinWeights> const& weights,
    std::vector<math::float4x4> const& palette,
    std::vector<std::uint8_t> const* active_vertices)
{
    MeshAsset result;
    skin_native_mesh_cpu_into(result,mesh,skeleton,weights,palette,active_vertices);
    return result;
}
MeshAsset skin_native_model_cpu(
    NativeModelResource const& model,
    std::vector<math::float4x4> const& palette)
{
    if(!model.has_skin())
        throw std::invalid_argument("Native model has no decoded skin");
    std::vector<math::float4x4> mesh_palette;
    remap_skin_palette_to_mesh(mesh_palette,palette,model.mesh_to_skeleton);
    return skin_native_mesh_cpu(model.mesh,*model.skeleton,
                                model.vertex_skin,mesh_palette);
}
} // namespace northstarcpp
