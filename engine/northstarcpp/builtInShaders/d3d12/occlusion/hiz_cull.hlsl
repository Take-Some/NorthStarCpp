// GPU conservative Hi-Z occlusion -> DrawInstanced indirect commands.
// Same candidate ABI, nearest-depth rule and 3x3 conservative sampling as
// Vulkan builtInShaders/vulkan/occlusion/hiz_cull.comp.
// D3D12 indirect argument is uint4(CountPerInstance, InstanceCount,
// StartVertexLocation, StartInstanceLocation). Use zero InstanceCount to hide.
struct Candidate {
    float4 bounds_uv;
    float4 depth_info;
    uint4 draw;
};
Texture2D<float> HiZDepth : register(t0);
StructuredBuffer<Candidate> Candidates : register(t1);
RWStructuredBuffer<uint4> Draws : register(u0);
cbuffer Params : register(b0) {
    uint DrawCount;
    uint ViewportWidth;
    uint ViewportHeight;
    uint MipCount;
};
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint index=tid.x;
    if(index>=DrawCount)return;
    Candidate c=Candidates[index];
    uint4 cmd=c.draw;
    float4 bounds=c.bounds_uv;
    if(cmd.x==0 || cmd.y==0 || c.depth_info.y<.5 ||
       any(isnan(bounds)) || isnan(c.depth_info.x) ||
       any(bounds.xy<0.) || any(bounds.zw>1.) ||
       any(bounds.zw<=bounds.xy)) {
        Draws[index]=cmd;
        return;
    }
    float2 screen=float2(ViewportWidth,ViewportHeight);
    float2 rect=(bounds.zw-bounds.xy)*screen;
    uint mip=(uint)clamp(ceil(log2(max(max(rect.x,rect.y),2.)))-1.,
                         0.,float(MipCount-1));
    uint2 size=uint2(ViewportWidth,ViewportHeight);
    [loop] for(uint level=0;level<=mip;++level)size=(size+1)/2;
    size=max(size,uint2(1,1));
    float scale=exp2(float(mip+1));
    int2 first=clamp(int2(floor(floor(bounds.xy*screen)/scale)),
                     int2(0,0),int2(size)-1);
    int2 last=clamp(int2(floor((ceil(bounds.zw*screen)-1.)/scale)),
                    first,int2(size)-1);
    int2 covered=last-first+1;
    if(covered.x>3 || covered.y>3) {
        Draws[index]=cmd;
        return;
    }
    float furthest=0.;
    [loop] for(int y=0;y<3;++y) {
        if(y>=covered.y)break;
        [loop] for(int x=0;x<3;++x) {
            if(x>=covered.x)break;
            float depth=HiZDepth.Load(int3(first+int2(x,y),int(mip)));
            if(isnan(depth) || isinf(depth) || depth<0. || depth>1.) {
                Draws[index]=cmd;
                return;
            }
            furthest=max(furthest,depth);
        }
    }
    if(c.depth_info.x>furthest+.004)cmd.y=0;
    Draws[index]=cmd;
}
