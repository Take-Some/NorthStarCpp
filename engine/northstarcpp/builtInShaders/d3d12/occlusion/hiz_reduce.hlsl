// NorthStarCpp D3D12 Hi-Z depth reduction kernel.
// Native D3D12 integration must bind a depth-readable SRV and R32_FLOAT UAV.
// Normal [0,1] depth reduces MAX (farthest occluder), reversed-Z reduces MIN.
Texture2D<float> SourceDepth : register(t0);
RWTexture2D<float> OutputHiZ : register(u0);
cbuffer HiZParams : register(b0) {
    uint2 SourceSize;
    uint2 OutputSize;
    uint ReversedZ;
    uint Reserved;
};
[numthreads(8,8,1)]
void main(uint3 index:SV_DispatchThreadID) {
    uint2 pixel=index.xy;
    if(any(pixel>=OutputSize))return;
    uint2 base=pixel*2;
    float result=ReversedZ!=0?1.0:0.0;
    [unroll] for(uint y=0;y<2;++y) {
        [unroll] for(uint x=0;x<2;++x) {
            uint2 coord=min(base+uint2(x,y),SourceSize-1);
            float value=SourceDepth.Load(int3(coord,0));
            if(isnan(value)||isinf(value))value=ReversedZ!=0?0.0:1.0;
            result=ReversedZ!=0?min(result,value):max(result,value);
        }
    }
    OutputHiZ[pixel]=result;
}
