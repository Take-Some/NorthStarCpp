// Dynamic palette reference compute pass. Source vertices are immutable.
// Provider integration (dispatch, barriers, draw-buffer consumption) is separate.
struct SkinInput {
    float4 position;
    float4 normal;
    uint4 joints0;
    uint4 joints1;
    float4 weights0;
    float4 weights1;
};
struct SkinOutput { float4 position; float4 normal; };
struct JointMatrix { float4 r0; float4 r1; float4 r2; float4 r3; };
StructuredBuffer<SkinInput> vertices : register(t0);
StructuredBuffer<JointMatrix> joints : register(t1);
RWStructuredBuffer<SkinOutput> deformed : register(u0);
cbuffer SkinDispatch : register(b0) { uint vertex_count; uint joint_count; uint2 padding; };
[numthreads(64,1,1)]
void cs_skin(uint3 id : SV_DispatchThreadID) {
    if(id.x >= vertex_count) return;
    SkinInput v=vertices[id.x];
    float3 p=0,n=0;
    float total=0;
    [unroll] for(uint group=0;group<2;group++) {
      [unroll] for(uint k=0;k<4;k++) {
        uint j=group==0?v.joints0[k]:v.joints1[k];
        float w=group==0?v.weights0[k]:v.weights1[k];
        if(w<=0 || j>=joint_count) continue;
        JointMatrix m=joints[j];
        p+=w*(v.position.x*m.r0.xyz+v.position.y*m.r1.xyz+v.position.z*m.r2.xyz+m.r3.xyz);
        n+=w*(v.normal.x*m.r0.xyz+v.normal.y*m.r1.xyz+v.normal.z*m.r2.xyz);
        total+=w;
      }
    }
    SkinOutput o;
    o.position=float4(total>1.e-6?p/max(total,1.e-6):v.position.xyz,1);
    o.normal=float4(dot(n,n)>1.e-12?n*rsqrt(max(dot(n,n),1.e-12)):v.normal.xyz,0);
    deformed[id.x]=o;
}
