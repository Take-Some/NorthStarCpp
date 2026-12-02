// Pure CPU tests of provider-private upload preparation; no Vulkan or Windows.
// Build from the engine root with C++17 and -I.; no engine linking is needed.
#include "engine/northstarcpp/modules/render/vulkan/systems/materials/alpha_coverage_mips.hpp"

#include <functional>
#include <iostream>
#include <string>

namespace {
namespace ac = northstarcpp::render::alpha_coverage;
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const char* message) {
    if(!condition)throw std::runtime_error(message);
}
void near(double actual,double expected,double tolerance,const char* message) {
    require(std::isfinite(actual)&&std::abs(actual-expected)<=tolerance,message);
}
Bytes rgba(std::uint32_t width,std::uint32_t height,std::uint8_t alpha) {
    Bytes data(std::size_t(width)*height*4u);
    for(std::size_t p=0;p<data.size();p+=4) {
        data[p]=48;data[p+1]=92;data[p+2]=27;data[p+3]=alpha;
    }
    return data;
}
std::size_t passes(const std::uint8_t* pixels,std::size_t count,float cutoff) {
    std::size_t covered=0;
    for(std::size_t p=0;p<count;++p)
        covered+=float(pixels[4*p+3])/255.f>=cutoff;
    return covered;
}

// Independent integer reference for the fixture's uncorrected 2x2 alpha mips.
// Keeping this data separate catches accidental recursive use of corrected alpha.
std::vector<Bytes> raw_alpha_pyramid(Bytes const& source,std::uint32_t size) {
    std::vector<Bytes> levels(1);
    for(std::size_t p=3;p<source.size();p+=4)levels[0].push_back(source[p]);
    while(size>1) {
        auto const next=size/2;
        Bytes values(std::size_t(next)*next);
        auto const& previous=levels.back();
        for(std::uint32_t y=0;y<next;++y)for(std::uint32_t x=0;x<next;++x) {
            unsigned sum=0;
            for(unsigned dy=0;dy<2;++dy)for(unsigned dx=0;dx<2;++dx)
                sum+=previous[(std::size_t(y)*2u+dy)*size+x*2u+dx];
            values[std::size_t(y)*next+x]=std::uint8_t((sum+2u)/4u);
        }
        levels.push_back(std::move(values));size=next;
    }
    return levels;
}

// A single positive alpha multiplier can select only a suffix of the ordered
// nonzero alpha bins. These are all feasible coverage counts, regardless of
// how a multiplier is found. Large tied bins and zero alpha impose real limits.
double optimal_error(Bytes values,double target) {
    auto const count=values.size();
    std::sort(values.begin(),values.end(),std::greater<std::uint8_t>());
    double best=target;
    std::size_t selected=0;
    for(std::size_t begin=0;begin<count && values[begin]!=0;) {
        auto end=begin+1;
        while(end<count && values[end]==values[begin])++end;
        selected+=end-begin;
        best=std::min(best,std::abs(double(selected)/double(count)-target));
        begin=end;
    }
    return best;
}

void verify_pyramid(Bytes const& source,std::uint32_t size,float cutoff,
                    bool expect_improvement) {
    auto const chain=ac::build(source.data(),source.size(),size,size,cutoff,true);
    require(chain.status==ac::Status::ready,"Valid RGBA8 fixture must build");
    require(std::equal(source.begin(),source.end(),chain.pixels.begin()),
            "Mip zero must remain byte-identical");
    auto const raw=raw_alpha_pyramid(source,size);
    require(raw.size()==chain.levels.size(),"Raw/reference mip counts must agree");
    auto const base=double(passes(source.data(),source.size()/4,cutoff))/(source.size()/4);
    near(chain.base_coverage,base,1.e-14,"Base coverage must match the shader alpha test");
    unsigned improved=0;
    double maximum=0.;
    for(std::size_t level=0;level<chain.levels.size();++level) {
        auto const& mip=chain.levels[level];
        auto const* data=chain.pixels.data()+mip.offset;
        auto const count=std::size_t(mip.width)*mip.height;
        std::size_t raw_count=0;
        for(auto alpha:raw[level])raw_count+=float(alpha)/255.f>=cutoff;
        auto const actual=passes(data,count,cutoff);
        require(mip.raw_covered==raw_count,"Lower mips must come from uncorrected alpha");
        require(mip.covered==actual,"Reported coverage must match actual output bytes");
        for(std::size_t p=0;p<count;++p) {
            if(raw[level][p]==0)require(data[4*p+3]==0,"Zero alpha cannot become geometry");
            require(data[4*p]==48&&data[4*p+1]==92&&data[4*p+2]==27,
                    "Alpha correction must preserve the constant RGB field");
        }
        if(level==0)continue;
        double const actual_error=std::abs(double(actual)/count-base);
        double const raw_error=std::abs(double(raw_count)/count-base);
        near(actual_error,optimal_error(raw[level],base),1.e-14,
             "Coverage error must reach the optimum achievable with a uniform alpha scale");
        require(actual_error<=raw_error+1.e-14,"Coverage correction cannot worsen raw coverage");
        if(actual_error+1.e-14<raw_error)++improved;
        maximum=std::max(maximum,actual_error);
    }
    near(chain.max_coverage_error,maximum,1.e-14,"Diagnostic must report measured worst mip error");
    if(expect_improvement)require(improved>=2,"Thin-leaf fixture must improve at several mips");
}

void thin_leaves_and_raw_chain() {
    constexpr std::uint32_t size=64;
    auto data=rgba(size,size,0);
    for(std::uint32_t y=0;y<size;++y)for(std::uint32_t x=0;x<size;++x) {
        auto& alpha=data[(std::size_t(y)*size+x)*4u+3u];
        if((x%9u==(y/7u)%3u && y%13u<10u) ||
           ((x+2u*y)%19u==0 && (x+y)%11u<7u))alpha=255;
        else if((x+3u*y)%23u==0)alpha=172;
        else if((x+5u*y)%29u==0)alpha=70;
    }
    verify_pyramid(data,size,104.f/255.f,true);

    // Broad alpha histograms exercise threshold ties and quantization at many
    // levels; this deterministic generator is unrelated to the mip algorithm.
    std::uint32_t random=0x70c135a9u;
    for(unsigned iteration=0;iteration<40;++iteration) {
        auto samples=rgba(16,16,0);
        for(std::size_t p=3;p<samples.size();p+=4) {
            random^=random<<13u;random^=random>>17u;random^=random<<5u;
            samples[p]=(random%5u==0)?0:std::uint8_t(random>>24u);
        }
        float const cutoff=(1.f+float(iteration*37u%254u))/255.f;
        verify_pyramid(samples,16,cutoff,false);
    }
}

void discrete_coverage_and_zero_alpha() {
    auto data=rgba(2,2,0);data[3]=255;
    auto const chain=ac::build(data.data(),data.size(),2,2,.5f,false);
    require(chain.status==ac::Status::ready,"Sparse discrete fixture must build");
    near(chain.base_coverage,.25,0.,"Fixture must cover one of four source texels");
    require(chain.levels[1].covered==0,"One final pixel must choose zero, which is closer to 25% than 100%");
    near(chain.max_coverage_error,.25,0.,"Discrete terminal mip error must remain explicit");
    for(std::uint8_t alpha:{std::uint8_t(0),std::uint8_t(255)}) {
        auto solid=rgba(8,8,alpha);
        auto const result=ac::build(solid.data(),solid.size(),8,8,.40685838f,true);
        require(result.status==ac::Status::ready,"Solid fixtures must build");
        for(std::size_t p=3;p<result.pixels.size();p+=4)
            require(result.pixels[p]==alpha,"Completely transparent/opaque alpha must remain exact at every mip");
        near(result.max_coverage_error,0.,0.,"Solid fixtures must have zero coverage error");
    }
}

void linear_light_rgb_and_npot() {
    Bytes const data{0,0,0,255,255,255,255,255};
    auto const srgb=ac::build(data.data(),data.size(),2,1,.5f,true);
    auto const unorm=ac::build(data.data(),data.size(),2,1,.5f,false);
    require(srgb.status==ac::Status::ready&&unorm.status==ac::Status::ready,
            "Color fixtures must build");
    for(unsigned c=0;c<3;++c) {
        require(srgb.pixels[8+c]==188,"sRGB black/white average must encode linear 0.5 as 188");
        require(unorm.pixels[8+c]==128,"UNORM black/white average must remain 128");
    }
    require(srgb.pixels[11]==255&&unorm.pixels[11]==255,"Alpha is linear in both formats");

    Bytes const odd{0,0,0,255,0,0,0,255,255,255,255,255};
    auto const horizontal=ac::build(odd.data(),odd.size(),3,1,.5f,true);
    auto const vertical=ac::build(odd.data(),odd.size(),1,3,.5f,true);
    require(horizontal.status==ac::Status::ready&&vertical.status==ac::Status::ready,
            "Odd one-dimensional textures must build");
    require(horizontal.pixels==vertical.pixels,"Horizontal/vertical NPOT area averages must agree");
    require(horizontal.pixels[12]==156,"NPOT filtering must include the final edge texel at full weight");
    require(horizontal.levels[1].width==1&&horizontal.levels[1].height==1,
            "NPOT mip dimensions must match Vulkan's floor-half rule");

    auto nonuniform=rgba(5,3,255);
    for(std::size_t p=0;p<nonuniform.size();p+=4) {
        nonuniform[p]=std::uint8_t(p*3u);nonuniform[p+1]=std::uint8_t(255u-p*2u);
        nonuniform[p+3]=(p%12u==0)?255:35;
    }
    auto const low=ac::build(nonuniform.data(),nonuniform.size(),5,3,.2f,true);
    auto const high=ac::build(nonuniform.data(),nonuniform.size(),5,3,.8f,true);
    require(low.status==ac::Status::ready&&high.status==ac::Status::ready,
            "NPOT multi-level fixtures must build");
    require(low.pixels.size()==high.pixels.size(),"Changing cutoff cannot change mip layout");
    for(std::size_t p=0;p<low.pixels.size();++p)if(p%4u!=3u)
        require(low.pixels[p]==high.pixels[p],"Cutoff may alter alpha only, never RGB");
}

void invalid_inputs_and_budget() {
    auto const source=rgba(2,2,255);
    auto invalid=[&](const std::uint8_t* ptr,std::size_t size,std::uint32_t w,
                     std::uint32_t h,float cutoff) {
        auto const result=ac::build(ptr,size,w,h,cutoff,true);
        require(result.status==ac::Status::invalid_data,"Invalid input must return a status without throwing");
        require(result.pixels.empty(),"Invalid input cannot return partially initialized pixels");
    };
    invalid(nullptr,source.size(),2,2,.5f);
    invalid(source.data(),source.size(),0,2,.5f);
    invalid(source.data(),source.size(),2,0,.5f);
    invalid(source.data(),source.size()-1,2,2,.5f);
    invalid(source.data(),source.size()+1,2,2,.5f);
    for(float cutoff:{0.f,1.f,-1.f,std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<float>::infinity()})
        invalid(source.data(),source.size(),2,2,cutoff);
    auto const overflow=ac::build(source.data(),source.size(),
        std::numeric_limits<std::uint32_t>::max(),std::numeric_limits<std::uint32_t>::max(),.5f,true);
    require(overflow.status==ac::Status::overflow,"Dimensions must be rejected before byte-size multiplication overflow");
    for(std::size_t budget:{std::size_t(0),source.size(),source.size()+3u}) {
        auto const limited=ac::build(source.data(),source.size(),2,2,.5f,true,budget);
        require(limited.status==ac::Status::size_limit&&limited.pixels.empty(),
                "CPU budget failure must leave no partial upload and permit GPU fallback");
    }
    auto const exact=ac::build(source.data(),source.size(),2,2,.5f,true,source.size()+4u);
    require(exact.status==ac::Status::ready,"Exact full-chain budget must succeed");
    auto const single=ac::build(source.data(),4,1,1,.5f,true,4);
    require(single.status==ac::Status::ready&&single.levels.size()==1&&single.pixels.size()==4,
            "One-pixel texture must remain a one-level identity");
}
} // namespace

int main() {
    try {
        thin_leaves_and_raw_chain();
        discrete_coverage_and_zero_alpha();
        linear_light_rgb_and_npot();
        invalid_inputs_and_budget();
        std::cout << "PASS alpha coverage: thin leaves + 40 raw-chain fixtures, discrete optimality, "
                     "mip0/zero alpha, sRGB/UNORM, NPOT, invalid inputs and budget\n";
        return 0;
    } catch(std::exception const& error) {
        std::cerr << "FAIL alpha coverage: " << error.what() << '\n';return 1;
    }
}
