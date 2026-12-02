// NorthStarCpp 2026 — first-class engine.material authoring asset loader.
// Native XML YMAT/YTD resolve through the current VFS.
#include <northstarcpp/material.hpp>
#include "material_layer_compositor.hpp"
#include "material_masklist.hpp"
#include "material_layer_gpu.hpp"
#include "../models/character_asset_namespace.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <boost/property_tree/json_parser.hpp>
#define BCDEC_IMPLEMENTATION
#include <bcdec.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>
#include <unordered_set>
#include <unordered_map>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <objbase.h>
#endif

namespace northstarcpp {
namespace {
bool suffix(std::string const& text,std::string const& end) {
    return text.size()>=end.size() &&
        text.compare(text.size()-end.size(),end.size(),end)==0;
}
bool safe(std::string const& path) {
    if(path.empty() || path.size()>1024 || path.front()=='/' ||
       path.find('\\')!=std::string::npos || path.find(':')!=std::string::npos ||
       path.find("../")!=std::string::npos || path.find("/..")!=std::string::npos ||
       path.find("//")!=std::string::npos || path.find('\0')!=std::string::npos)
        return false;
    return true;
}
float unit(float value) {
    if(!std::isfinite(value) || value<0.f || value>1.f)
        throw std::invalid_argument("Material factor must be finite and within [0,1]");
    return value;
}
float srgb(float x) {
    return x<=0.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
}
std::array<float,4> parse_hex(std::string const& code) {
    if(code.size()!=7 || code[0]!='#')
        throw std::invalid_argument("Invalid Base Color hex");
    auto digit=[](char c)->unsigned {
        if(c>='0'&&c<='9')return unsigned(c-'0');
        if(c>='A'&&c<='F')return unsigned(c-'A'+10);
        if(c>='a'&&c<='f')return unsigned(c-'a'+10);
        throw std::invalid_argument("Invalid Base Color channel");
    };
    auto channel=[&](int i) {return srgb(float((digit(code[i])<<4)+digit(code[i+1]))/255.f);};
    return {channel(1),channel(3),channel(5),1.f};
}
MaterialImage image_from_native(shared_assets::Texture const& texture) {
    if(texture.mips.empty())throw std::runtime_error("Texture has no mip");
    auto const& mip=texture.mips.front();
    if(!mip.width || !mip.height || mip.width>4096 || mip.height>4096 ||
       mip.offset>texture.data.size() ||
       mip.size>texture.data.size()-mip.offset)
        throw std::invalid_argument("Invalid or oversized texture mip");
    MaterialImage out;
    out.width=mip.width;out.height=mip.height;
    out.rgba8.resize(std::size_t(mip.width)*mip.height*4);
    auto const* data=texture.data.data()+mip.offset;
    if(texture.format_id==1 || texture.format_id==2) {
        if(mip.size!=out.rgba8.size())
            throw std::invalid_argument("Invalid RGBA texture payload");
        std::memcpy(out.rgba8.data(),data,mip.size);
        return out;
    }
    if((texture.format_id<101 || texture.format_id>105) &&
       texture.format_id!=107 && texture.format_id!=110)
        throw std::invalid_argument("Unsupported native texture format");
    unsigned const blocks_x=(mip.width+3)/4,blocks_y=(mip.height+3)/4;
    unsigned const block_bytes=texture.format_id<=102?8:16;
    if(mip.size<std::size_t(blocks_x)*blocks_y*block_bytes)
        throw std::invalid_argument("Compressed mip truncated");
    for(unsigned by=0;by<blocks_y;++by)for(unsigned bx=0;bx<blocks_x;++bx) {
        auto const* block=data+(std::size_t(by)*blocks_x+bx)*block_bytes;
        std::array<std::uint8_t,64> decoded{};
        if(texture.format_id==101)bcdec_bc1(block,decoded.data(),16);
        else if(texture.format_id==103)bcdec_bc3(block,decoded.data(),16);
        else if(texture.format_id==104 || texture.format_id==107)
            bcdec_bc7(block,decoded.data(),16);
        else if(texture.format_id==110) {
            // BC6H_UF16 stores HDR linear radiance. Keep the original BC6H
            // blocks in NETD; this RGBA8 material preview requires display
            // tone mapping until the material image ABI supports float HDR.
            std::array<float,48> hdr{};
            bcdec_bc6h_float(block,hdr.data(),4*3*sizeof(float),0);
            for(unsigned i=0;i<16;++i)for(unsigned c=0;c<3;++c) {
                auto const radiance=std::max(0.f,std::isfinite(hdr[i*3+c]) ? hdr[i*3+c] : 0.f);
                auto const display=std::pow(radiance/(1.f+radiance),1.f/2.2f);
                decoded[i*4+c]=static_cast<std::uint8_t>(
                    std::lround(std::clamp(display,0.f,1.f)*255.f));
                decoded[i*4+3]=255;
            }
        }
        else if(texture.format_id==102) {
            std::array<std::uint8_t,16> grey{};
            bcdec_bc4(block,grey.data(),4);
            for(unsigned i=0;i<16;++i) {
                decoded[4*i+0]=grey[i];
                decoded[4*i+1]=grey[i];
                decoded[4*i+2]=grey[i];
                decoded[4*i+3]=255;
            }
        }else {
            std::array<std::uint8_t,32> channels{};
            bcdec_bc5(block,channels.data(),8);
            for(unsigned i=0;i<16;++i) {
                decoded[4*i+0]=channels[(i/4)*8+(i%4)*2];
                decoded[4*i+1]=channels[(i/4)*8+(i%4)*2+1];
                decoded[4*i+2]=255;
                decoded[4*i+3]=255;
            }
        }
        for(unsigned y=0;y<4 && by*4+y<mip.height;++y)
            for(unsigned x=0;x<4 && bx*4+x<mip.width;++x)
                std::memcpy(out.rgba8.data()+
                    (std::size_t(by*4+y)*mip.width+(bx*4+x))*4,
                    decoded.data()+(y*4+x)*4,4);
    }
    return out;
}
#ifdef _WIN32
template<typename T> struct Com {
    T* ptr=nullptr;
    ~Com(){if(ptr)ptr->Release();}
    T** out(){return &ptr;}
    T* operator->()const{return ptr;}
};
MaterialImage decode_image_file(std::vector<std::uint8_t>& bytes) {
    if(bytes.empty()||bytes.size()>32*1024*1024)
        throw std::invalid_argument("Image asset size out of bounds");
    HRESULT const init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)
        throw std::runtime_error("Cannot initialize image codec apartment");
    struct Clean {bool yes;~Clean(){if(yes)CoUninitialize();}} cleanup{SUCCEEDED(init)};
    Com<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
              IID_PPV_ARGS(factory.out()))))
        throw std::runtime_error("Windows Imaging Component unavailable");
    Com<IWICStream> stream;
    if(FAILED(factory->CreateStream(stream.out()))||
       FAILED(stream->InitializeFromMemory(bytes.data(),static_cast<DWORD>(bytes.size()))))
        throw std::runtime_error("Cannot open image input stream");
    Com<IWICBitmapDecoder> decoder;
    if(FAILED(factory->CreateDecoderFromStream(stream.ptr,nullptr,
              WICDecodeMetadataCacheOnDemand,decoder.out())))
        throw std::runtime_error("Image is not a supported PNG/JPEG/etc resource");
    Com<IWICBitmapFrameDecode> frame;
    if(FAILED(decoder->GetFrame(0,frame.out())))
        throw std::runtime_error("Cannot decode image frame");
    Com<IWICFormatConverter> convert;
    if(FAILED(factory->CreateFormatConverter(convert.out()))||
       FAILED(convert->Initialize(frame.ptr,GUID_WICPixelFormat32bppRGBA,
              WICBitmapDitherTypeNone,nullptr,0.f,WICBitmapPaletteTypeCustom)))
        throw std::runtime_error("Cannot convert image to RGBA8");
    UINT w=0,h=0;
    if(FAILED(convert->GetSize(&w,&h))||!w||!h||w>4096||h>4096)
        throw std::invalid_argument("Unsupported material texture size");
    MaterialImage result;
    result.width=w;result.height=h;result.rgba8.resize(std::size_t(w)*h*4);
    if(FAILED(convert->CopyPixels(nullptr,w*4,static_cast<UINT>(result.rgba8.size()),
                                  result.rgba8.data())))
        throw std::runtime_error("Cannot read RGBA8 image");
    return result;
}
#endif
struct MaterialLoadCache {
    std::unordered_map<std::string,std::vector<shared_assets::Texture>> ytd;
    std::unordered_map<std::string,std::vector<std::string>> masklists;
    std::size_t encoded_bytes=0;
    std::uint64_t stamp=0;
    std::unordered_map<std::string,std::uint64_t> last_used;
    std::unordered_map<std::string,MaterialImage> pixels;
    std::unordered_map<std::string,std::uint64_t> pixel_last_used;
    std::size_t decoded_bytes=0;
    // Shared YMAT metadata: parse each named material only once per worker.
    std::unordered_map<std::string,std::unordered_map<std::string,shared_assets::Material>> ymat_libraries;
    std::unordered_map<std::string,shared_assets::Material> native_materials;
};
// Optional transaction-local cache; no process-global asset state.
MaterialImage load_texture(AssetStore const& assets,std::string const& path,
                           MaterialLoadCache* cache=nullptr) {
    if(!safe(path))throw std::invalid_argument("Unsafe texture reference");
    if(cache) {
        auto found=cache->pixels.find(path);
        if(found!=cache->pixels.end()) {
            cache->pixel_last_used[path]=++cache->stamp;
            return found->second; // same immutable image, copy owned pixels
        }
    }
    const auto retain=[&](MaterialImage image) {
        if(!cache)return image;
        constexpr std::size_t limit=192ull*1024ull*1024ull;
        auto const bytes=image.rgba8.size();
        if(bytes>limit || bytes==0)return image;
        // Decoded BCn maps are reusable between hundreds of native meshes.
        // Cache admission/eviction never changes source size or mip quality.
        while(cache->decoded_bytes>limit-bytes && !cache->pixels.empty()) {
            auto oldest=cache->pixel_last_used.begin();
            for(auto it=cache->pixel_last_used.begin();
                it!=cache->pixel_last_used.end();++it)
                if(it->second<oldest->second)oldest=it;
            auto found=cache->pixels.find(oldest->first);
            if(found!=cache->pixels.end()) {
                cache->decoded_bytes-=found->second.rgba8.size();
                cache->pixels.erase(found);
            }
            cache->pixel_last_used.erase(oldest);
        }
        cache->decoded_bytes+=bytes;
        cache->pixels.emplace(path,image);
        cache->pixel_last_used[path]=++cache->stamp;
        return image;
    };
    if(path.find(".ytd")!=std::string::npos) {
        auto const at=path.find('@');
        auto const dict=at==std::string::npos?path:path.substr(0,at);
        std::vector<shared_assets::Texture> decoded;
        std::vector<shared_assets::Texture> const* list=nullptr;
        if(cache) {
            auto found=cache->ytd.find(dict);
            if(found!=cache->ytd.end()) {
                list=&found->second;
                cache->last_used[dict]=++cache->stamp;
            }
        }
        if(!list) {
            decoded=shared_assets::load_textures(assets,dict);
            if(cache) {
                std::size_t bytes=0;
                for(auto const& tex:decoded)bytes+=tex.data.size();
                // A large native YTD can expand to hundreds of MiB.
                // Cache within one material-loading transaction, never
                // globally; the bounded 384-MiB budget includes BCn payloads.
                constexpr std::size_t limit=384ull*1024ull*1024ull;
                if(bytes<=limit) {
                    // The former eight-dictionary limit caused repeated
                    // native YTD decompression across hundreds of models.
                    // Evict cold dictionaries by bytes, never by count.
                    while(cache->encoded_bytes>limit-bytes &&
                          !cache->ytd.empty()) {
                        auto oldest=cache->last_used.begin();
                        for(auto it=cache->last_used.begin();
                            it!=cache->last_used.end();++it) {
                            if(it->second<oldest->second)oldest=it;
                        }
                        auto victim=cache->ytd.find(oldest->first);
                        if(victim!=cache->ytd.end()) {
                            for(auto const& tex:victim->second)
                                cache->encoded_bytes-=tex.data.size();
                            cache->ytd.erase(victim);
                        }
                        cache->last_used.erase(oldest);
                    }
                    cache->encoded_bytes+=bytes;
                    list=&cache->ytd.emplace(dict,std::move(decoded)).first->second;
                    cache->last_used[dict]=++cache->stamp;
                }
            }
            if(!list)list=&decoded;
        }
        if(list->empty())throw std::runtime_error("Texture dictionary contains no entries");
        if(at!=std::string::npos) {
            auto const name=path.substr(at+1);
            auto it=std::find_if(list->begin(),list->end(),[&](auto const& entry){
                return entry.name==name;
            });
            if(it==list->end())throw std::runtime_error("Texture dictionary entry not found");
            return retain(image_from_native(*it));
        }
        return retain(image_from_native(list->front()));
    }
#ifdef _WIN32
    if(assets.size(path)>32*1024*1024)
        throw std::invalid_argument("Material image exceeds 32 MiB");
    auto bytes=assets.read(path);
    return retain(decode_image_file(bytes));
#else
    throw std::runtime_error("Raster texture decoding provider unavailable on this platform");
#endif
}
MaterialImage load_layer_mask(AssetStore const& assets,
    std::string const& reference,MaterialLoadCache* cache) {
    if(red4_masklist::is_binary_mlmask(reference))
        throw std::invalid_argument("Binary RED4 .mlmask requires WolvenKit export to .masklist + PNG");
    if(!red4_masklist::is_selector(reference)) {
        if(reference.find(".masklist")!=std::string::npos)
            throw std::invalid_argument("MLMask requires .masklist@N");
        return load_texture(assets,reference,cache);
    }
    auto const selector=red4_masklist::select(reference);
    if(!safe(selector.manifest))
        throw std::invalid_argument("Unsafe RED4 manifest path");
    std::vector<std::string> uncached;
    std::vector<std::string> const* paths=nullptr;
    if(cache) {
        auto it=cache->masklists.find(selector.manifest);
        if(it!=cache->masklists.end())paths=&it->second;
    }
    if(!paths) {
        if(assets.size(selector.manifest)>65536u)
            throw std::invalid_argument("RED4 masklist exceeds 64 KiB");
        auto bytes=assets.read(selector.manifest);
        uncached=red4_masklist::parse(selector.manifest,
            std::string(bytes.begin(),bytes.end()));
        if(cache) {
            auto it=cache->masklists.emplace(selector.manifest,
                std::move(uncached)).first;
            paths=&it->second;
        } else paths=&uncached;
    }
    if(selector.index>=paths->size())
        throw std::out_of_range("RED4 masklist layer index missing");
    return load_texture(assets,(*paths)[selector.index],cache);
}
unsigned binding(std::string const& name) {
    if(name=="base_color"||name=="albedo"||name=="diffuse"||name=="base_color_texture")return 0;
    if(name=="normal"||name=="normal_texture")return 1;
    if(name=="roughness"||name=="roughness_texture")return 2;
    if(name=="metallic"||name=="metallic_texture")return 3;
    if(name=="emissive"||name=="emissive_texture")return 4;
    return 5;
}
}
namespace {
FoliageWindResponse foliage_response(std::vector<float> const& values) {
    if(values.size()!=4 || !std::all_of(values.begin(),values.end(),
           [](float value){return std::isfinite(value) && value>=0.f;}) ||
       values[0]>1.f || values[1]>1.f || values[2]>2.f || values[3]>1.f)
        throw std::invalid_argument(
            "foliage_wind requires [strength, stiffness, maxBendMetres, anchorFraction]");
    return {values[0],values[1],values[2],values[3]};
}

MaterialDefinition load_material_recursive(AssetStore const& assets,
    std::string const& reference,std::unordered_set<std::string>& active,
    unsigned depth,MaterialLoadCache* cache,std::string* graph_source)
{
    if(depth>8 || !active.insert(reference).second)
        throw std::invalid_argument("Material instance inheritance cycle or depth exceeded");
    struct Pop {
        std::unordered_set<std::string>& entries;
        std::string key;
        ~Pop(){entries.erase(key);}
    } pop{active,reference};
    bool const instance=suffix(reference,".material-instance.json");
    auto const native_entry=reference.find(".ymat@");
    bool const compiled=suffix(reference,".ymat") ||
        (native_entry!=std::string::npos && native_entry+6<reference.size());
    if(!safe(reference) || !(instance||compiled))
        throw std::invalid_argument("Not a supported material or instance reference");
    MaterialDefinition result;
    std::array<std::string,5> refs{};
    std::string native_opacity_mask;
    bool layers_changed=false;
    std::array<const char*,5> keys{"base_color_texture","normal_texture",
        "roughness_texture","metallic_texture","emissive_texture"};
    if(instance) {
        if(assets.size(reference)>512*1024)
            throw std::invalid_argument("Material descriptor exceeds 512 KiB");
        auto const bytes=assets.read(reference);
        std::istringstream stream(std::string(bytes.begin(),bytes.end()));
        boost::property_tree::ptree doc;
        boost::property_tree::read_json(stream,doc);
        if(doc.get<unsigned>("schema")!=1)
            throw std::invalid_argument("Unsupported material schema");
        boost::property_tree::ptree const* attributes=&doc;
        if(instance) {
            std::string parent=doc.get<std::string>("parent");
            if(!safe(parent)||parent==reference)
                throw std::invalid_argument("Unsafe Material Instance parent");
            result=load_material_recursive(assets,parent,active,depth+1,cache,graph_source);
            auto over=doc.get_child_optional("overrides");
            if(over)attributes=&*over;
        }
        auto const& props=*attributes;
        if(auto shader=props.get_optional<std::string>("shader")) {
            if(*shader!="standard_lit"&&*shader!="unlit")
                throw std::invalid_argument("Unsupported material shader");
            result.unlit=*shader=="unlit";
        }
        if(auto value=props.get_optional<std::string>("base_color"))
            result.base_color=parse_hex(*value);

        if(auto rough=props.get_optional<float>("roughness"))
            result.roughness=unit(*rough);

        if(auto metal=props.get_optional<float>("metallic"))
            result.metallic=unit(*metal);

        if(auto opacity=props.get_optional<float>("opacity"))
            result.opacity=unit(*opacity);
        if(auto wind=props.get_child_optional("foliage_wind")) {
            std::vector<float> values;
            if(wind->empty() || !wind->data().empty() || wind->size()!=4)
                throw std::invalid_argument("foliage_wind must be a four-element array");
            for(auto const& [key,node]:*wind) {
                if(!key.empty() || !node.empty())
                    throw std::invalid_argument("foliage_wind must be a numeric array");
                values.push_back(node.get_value<float>());
            }
            result.foliage_wind=foliage_response(values);
        }
        if(auto cutoff=props.get_optional<float>("alpha_cutoff"))
            result.alpha_cutoff=unit(*cutoff);
        if(auto mode=props.get_optional<std::string>("blend_mode")) {
            if(*mode=="opaque")result.blend_mode=0;
            else if(*mode=="masked")result.blend_mode=1;
            else if(*mode=="translucent")result.blend_mode=2;
            else throw std::invalid_argument("Unsupported Material blend mode");
        }
        // Inherited parent GPU images remain unless an explicit override
        // replaces or clears one. No duplicate VFS loads for unchanged slots.
        for(unsigned i=0;i<keys.size();++i)
            if(auto ref=props.get_optional<std::string>(keys[i])) {
                refs[i]=*ref;
                result.textures[i]=MaterialImage{};
            }
        // Each instance may override, append or remove any layer by
        // stable authored ID. The inherited stack is kept intact until this
        // transaction resolves all maps. Never substitute textures by names.
        if(auto layers=props.get_child_optional("layers")) {
            layers_changed=true;
            for(auto const& pair:*layers) {
                if(!pair.first.empty())
                    throw std::invalid_argument("Instance layers must be an array");
                auto const& item=pair.second;
                const auto id=item.get<std::string>("id");
                if(id.empty()||id.size()>128)
                    throw std::invalid_argument("Invalid Material Instance layer ID");
                auto it=std::find_if(result.layers.begin(),result.layers.end(),
                    [&](auto const& l){return l.id==id;});
                if(item.get<bool>("remove",false)) {
                    if(it==result.layers.end())
                        throw std::invalid_argument("Cannot remove unknown layer");
                    result.layers.erase(it);
                    continue;
                }
                if(it==result.layers.end()) {
                    result.layers.emplace_back();
                    it=std::prev(result.layers.end());
                    it->id=id;
                }
                auto& layer=*it;
                if(auto value=item.get_optional<std::string>("blend")) {
                    if(*value!="mix"&&*value!="add"&&*value!="multiply")
                        throw std::invalid_argument("Unsupported layer blend");
                    layer.blend=*value;
                }
                if(auto value=item.get_optional<std::string>("mask_channel")) {
                    if(*value!="r"&&*value!="g"&&*value!="b"&&*value!="a")
                        throw std::invalid_argument("Invalid layer mask channel");
                    layer.mask_channel=*value;
                }
                if(auto value=item.get_optional<std::string>("mask_texture")) {
                    layer.mask_reference=*value;
                    layer.mask= value->empty()?MaterialImage{}:
                        load_layer_mask(assets,*value,cache);
                }
                if(auto value=item.get_optional<float>("opacity"))
                    layer.opacity=unit(*value);
                if(auto value=item.get_optional<float>("roughness"))
                    layer.roughness=unit(*value);
                if(auto value=item.get_optional<float>("metallic"))
                    layer.metallic=unit(*value);
                if(auto value=item.get_optional<std::string>("base_color"))
                    layer.base_color=parse_hex(*value);
                for(auto [field,target]:{
                        std::pair<char const*,float*>{"scale_u",&layer.uv_scale_u},
                        {"scale_v",&layer.uv_scale_v},
                        {"offset_u",&layer.uv_offset_u},
                        {"offset_v",&layer.uv_offset_v}}) {
                    if(auto value=item.get_optional<float>(field)) {
                        if(!std::isfinite(*value)||std::abs(*value)>4096.f ||
                           (field[0]=='s' && *value==0.f))
                            throw std::invalid_argument("Invalid layer UV override");
                        *target=*value;
                    }
                }
                if(auto maps=item.get_child_optional("textures")) {
                    for(auto const& tex:*maps) {
                        const auto slot=binding(tex.first);
                        if(slot>=5)throw std::invalid_argument(
                            "Invalid layer PBR map slot");
                        auto const ref=tex.second.get_value<std::string>();
                        layer.texture_references[slot]=ref;
                        layer.textures[slot]=ref.empty()?MaterialImage{}:
                            load_texture(assets,ref,cache);
                    }
                }
            }
        }
        // Authoring a graph explicitly replaces the inherited graph.
        if(auto graph=props.get_child_optional("graph")) {
            std::ostringstream json;
            boost::property_tree::write_json(json,*graph,false);
            if(graph_source)*graph_source=json.str();
            result.graph_shader_defines=compile_material_graph_with_functions(
                json.str(),[&assets](std::string const& function_path) {
                    if(assets.size(function_path)>material_graph_limits::max_source_bytes)
                        throw std::invalid_argument(
                            "Material Function asset exceeds configured CPU byte budget");
                    auto bytes=assets.read(function_path);
                    return std::string(bytes.begin(),bytes.end());
                });
        }
        if(auto switches=props.get_child_optional("static_switches")) {
            // Shader permutations specialize the inherited YMAT graph at
            // material load time, never inside the pixel shader.
            if(!graph_source || graph_source->empty())
                throw std::invalid_argument(
                    "Static Switch requires inherited Material Graph");
            boost::property_tree::ptree graph;
            std::istringstream stream(*graph_source);
            boost::property_tree::read_json(stream,graph);
            boost::property_tree::ptree values;
            if(auto source=graph.get_child_optional("static_switches"))
                values=*source;
            if(switches->size()>128u)
                throw std::invalid_argument("Too many Static Switch overrides");
            for(auto const& [key,item]:*switches) {
                if(key.empty()||key.size()>48u||!item.empty()||
                   !std::all_of(key.begin(),key.end(),[](unsigned char ch) {
                       return (ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||
                              (ch>='0'&&ch<='9')||ch=='_';
                   }))
                    throw std::invalid_argument("Invalid Static Switch parameter");
                values.put(key,item.get_value<bool>());
            }
            graph.put_child("static_switches",values);
            std::ostringstream encoded;
            boost::property_tree::write_json(encoded,graph,false);
            if(encoded.str().size()>material_graph_limits::max_source_bytes)
                throw std::invalid_argument("Static Switch graph exceeds CPU budget");
            *graph_source=encoded.str();
            result.graph_shader_defines=compile_material_graph_with_functions(
                *graph_source,[&assets](std::string const& sourcePath) {
                    if(assets.size(sourcePath)>material_graph_limits::max_source_bytes)
                        throw std::invalid_argument(
                            "Static Switch Material Function exceeds CPU budget");
                    auto bytes=assets.read(sourcePath);
                    return std::string(bytes.begin(),bytes.end());
                });
        }
    }else {
        shared_assets::Material native;
        if(native_entry!=std::string::npos) {
            const auto* disabled=std::getenv("NORTHSTARCPP_DISABLE_YMAT_DICTIONARY_CACHE");
            if(cache && (!disabled || disabled[0]!='1')) {
                auto const library=reference.substr(0,native_entry+5);
                auto const name=reference.substr(native_entry+6);
                auto it=cache->ymat_libraries.find(library);
                if(it==cache->ymat_libraries.end()) {
                    // Bound metadata residency independently from YTD texture data.
                    if(cache->ymat_libraries.size()>=4u)
                        cache->ymat_libraries.clear();
                    auto list=shared_assets::load_materials(assets,library);
                    std::unordered_map<std::string,shared_assets::Material> index;
                    index.reserve(list.size());
                    for(auto& material:list)
                        index.emplace(material.name,std::move(material));
                    it=cache->ymat_libraries.emplace(library,std::move(index)).first;
                    if(std::getenv("NORTHSTARCPP_QA_YMAT_CACHE"))
                        std::fprintf(stderr,
                            "[QA] [material.ymat_index] entries=%zu library=%s\n",
                            it->second.size(),library.c_str());
                }
                auto found=it->second.find(name);
                if(found==it->second.end())
                    throw std::runtime_error("Asset entry not found: "+reference);
                native=found->second;
            } else if(cache) {
                auto it=cache->native_materials.find(reference);
                if(it==cache->native_materials.end()) {
                    auto loaded=assets.load_material(reference);
                    it=cache->native_materials.emplace(reference,std::move(loaded)).first;
                }
                native=it->second;
            } else {
                native=assets.load_material(reference);
            }
        }
        else {
            auto list=shared_assets::load_materials(assets,reference);
            if(list.empty())throw std::runtime_error("Native YMAT contains no materials");
            native=std::move(list.front());
        }
        result.unlit=native.shader=="unlit";
        if(native.shader=="pbr.water") {
            result.shading_model=6u;
        } else if(std::getenv("NORTHSTARCPP_EXPERIMENTAL_CHARACTER_SHADING")){
            result.shading_model=native.shader=="pbr.skin"?1u:native.shader=="pbr.eye"?2u:native.shader=="pbr.hair"?3u:0u;
            if(native.shader=="pbr.eye_wetness"&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_EYE_WETNESS"))
                result.shading_model=5u;
            if(result.shading_model==1u&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_SCREEN_SPACE_SSS"))
                result.shading_model=4u;
        }
        result.fragment_shader_asset=native.fragment_shader_asset;
        result.vertex_shader_asset=native.vertex_shader_asset;
        result.gbuffer_shader_asset=native.gbuffer_shader_asset;
        result.vertex_hlsl_asset=native.vertex_hlsl_asset;
        result.fragment_hlsl_asset=native.fragment_hlsl_asset;
        result.gbuffer_hlsl_asset=native.gbuffer_hlsl_asset;
        if(!native.graph_source.empty()) {
            if(graph_source)*graph_source=native.graph_source;
            result.graph_shader_defines=compile_material_graph_with_functions(
                native.graph_source,[&assets](std::string const& function_path) {
                    if(assets.size(function_path)>material_graph_limits::max_source_bytes)
                        throw std::invalid_argument(
                            "Native YMAT Material Function exceeds CPU byte budget");
                    auto source=assets.read(function_path);
                    return std::string(source.begin(),source.end());
                });
        }
        for(auto const& param:native.parameters) {
            if(param.name=="foliage_wind")
                result.foliage_wind=foliage_response(param.values);
            else if(param.name=="base_color" && param.values.size()>=3)
                for(unsigned i=0;i<std::min<std::size_t>(4,param.values.size());++i)
                    result.base_color[i]=unit(param.values[i]);
            else if(param.name=="metallic" && !param.values.empty())
                result.metallic=unit(param.values[0]);
            else if(param.name=="roughness" && !param.values.empty())
                result.roughness=unit(param.values[0]);
        }
        // The experimental shell has no ordinary-PBR fallback: without
        // its specialized shader it must be invisible, never opaque white.
        if(native.shader=="pbr.eye_wetness"&&result.shading_model!=5u)
            result.base_color[3]=0.f;
        if(native.blend=="alpha"||native.blend=="translucent")
            result.blend_mode=2;
        else if(native.blend=="additive")
            result.blend_mode=3;
        else if(native.blend=="modulate")
            result.blend_mode=4;
        else if(native.alpha_cutoff>0.f) {
            result.blend_mode=1;
            result.alpha_cutoff=unit(native.alpha_cutoff);
        }
        for(auto const& source:native.layers) {
            MaterialLayerDefinition layer;
            layer.id=source.id;
            layer.blend=source.blend;
            layer.mask_channel=source.mask_channel;
            layer.opacity=source.opacity;
            layer.uv_scale_u=source.uv_scale_u;
            layer.uv_scale_v=source.uv_scale_v;
            layer.uv_offset_u=source.uv_offset_u;
            layer.uv_offset_v=source.uv_offset_v;
            layer.base_color=source.base_color;
            layer.roughness=source.roughness;
            layer.metallic=source.metallic;
            layer.mask_reference=source.mask_reference;
            if(!source.mask_reference.empty())
                layer.mask=load_layer_mask(assets,source.mask_reference,cache);
            for(auto const& tex:source.textures) {
                auto const slot=binding(tex.slot);
                if(slot>=5)throw std::invalid_argument(
                    "Unsupported native layer PBR texture binding");
                layer.texture_references[slot]=tex.reference;
                layer.textures[slot]=load_texture(assets,tex.reference,cache);
            }
            result.layers.push_back(std::move(layer));
        }
        for(auto const& tex:native.textures) {
            // Hair cards are dielectric. Reuse otherwise unused metallic slot
            // only for explicitly authored hair flow and the experimental path.
            // Legacy assets and ordinary metallic materials remain unchanged.
            if(tex.slot=="hair_flow"){
                if(result.shading_model==3u&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_HAIR_FLOW")){
                    if(result.metallic!=0.f||!native.layers.empty()||
                       std::any_of(native.textures.begin(),native.textures.end(),
                         [](auto const& t){return binding(t.slot)==3u;}))
                        throw std::invalid_argument("Hair flow requires dielectric unlayered material without metallic map");
                    refs[3]=detail::rebase_embedded_character_texture(reference,tex.reference);
                }
                continue;
            }
            if(tex.slot=="opacity" && native.blend=="masked")
                native_opacity_mask=detail::rebase_embedded_character_texture(
                    reference,tex.reference);
            auto const slot=binding(tex.slot);
            if(slot<5)
                refs[slot]=detail::rebase_embedded_character_texture(
                    reference,tex.reference);
        }
    }
    for(unsigned i=0;i<5;++i)
        if(!refs[i].empty())
            result.textures[i]=load_texture(assets,refs[i],cache);
    // Rebuild only at material load/instance changes; D3D12/Vulkan/D3D11
    // continue sampling GPU-resident PBR maps with no per-frame CPU blend.
    if(!result.layers.empty() && (!instance || layers_changed)) {
        for(auto& layer:result.layers) {
            if(!layer.mask_reference.empty() && layer.mask.rgba8.empty())
                layer.mask=load_layer_mask(assets,layer.mask_reference,cache);
            for(unsigned slot=0;slot<5;++slot)
                if(!layer.texture_references[slot].empty() &&
                   layer.textures[slot].rgba8.empty())
                    layer.textures[slot]=load_texture(assets,
                        layer.texture_references[slot],cache);
        }
        // Oversized GPU texture arrays must not turn valid layers into
        // a gray substitute: preserve full-resolution GPU-sampled PBR maps.
        try {
        // Preserve top-level YMAT PBR maps as the opaque undercoat when
        // its first layer has no authored map for that slot. Otherwise
        // layered GPU rendering ignores the base albedo and creates white
        // gaps wherever RED4 masks are zero.
        if(!instance && result.blend_mode==0 && !result.layers.empty()) {
            auto& undercoat=result.layers.front();
            for(unsigned slot=0;slot<5;++slot)
                if(undercoat.texture_references[slot].empty() &&
                   undercoat.textures[slot].rgba8.empty() &&
                   material_layers::valid(result.textures[slot]))
                    undercoat.textures[slot]=result.textures[slot];
        }
            material_layers::compile_gpu_arrays(result);
        } catch(std::length_error const&) {
            result.gpu_layers={};
            static std::atomic_uint32_t warnings{0};
            if(warnings.fetch_add(1,std::memory_order_relaxed)<24u)
                std::fprintf(stderr,"[WARN] [engine.material] GPU layer"
                    " array exceeds budget; preserving original layers"
                    " through full-resolution PBR composition fallback\n");
        }
        material_layers::compile(result); // full-resolution PBR fallback
    }else if(layers_changed) {
        result.textures={};
        result.base_color={1.f,1.f,1.f,1.f};
    }
    if(!native_opacity_mask.empty()) {
        // Native character YMAT uses a dedicated transparency channel. The
        // providers share a five-slot material ABI, so fold that source mask
        // into the base-color alpha without inventing a sixth GPU sampler.
        // The original source channels remain unmodified in the YTD.
        auto const mask=load_texture(assets,native_opacity_mask,cache);
        if(!mask.width || !mask.height ||
           mask.rgba8.size()!=std::size_t(mask.width)*mask.height*4)
            throw std::runtime_error("Character opacity mask is malformed");
        auto& base=result.textures[0];
        if(base.rgba8.empty()) {
            base.width=mask.width;
            base.height=mask.height;
            base.rgba8.assign(std::size_t(base.width)*base.height*4,255);
        }
        if(!base.width || !base.height ||
           base.rgba8.size()!=std::size_t(base.width)*base.height*4)
            throw std::runtime_error("Character albedo cannot accept opacity mask");
        for(std::uint32_t y=0;y<base.height;++y) {
            auto const my=std::min<std::uint64_t>(mask.height-1,
                (std::uint64_t(y)*mask.height)/base.height);
            for(std::uint32_t x=0;x<base.width;++x) {
                auto const mx=std::min<std::uint64_t>(mask.width-1,
                    (std::uint64_t(x)*mask.width)/base.width);
                auto const a=std::size_t(y*base.width+x)*4+3;
                auto const mask_index=std::size_t(my*mask.width+mx)*4;
                base.rgba8[a]=std::uint8_t(
                    (std::uint32_t(base.rgba8[a])*mask.rgba8[mask_index]+127)/255);
            }
        }
    }
    return result;
}
}
struct MaterialLoadSession::State {
    AssetStore const& assets;
    MaterialLoadCache cache;
    explicit State(AssetStore const& source):assets(source){}
};
MaterialLoadSession::MaterialLoadSession(AssetStore const& source)
    :state_(std::make_unique<State>(source)){}
MaterialLoadSession::~MaterialLoadSession()=default;
MaterialDefinition MaterialLoadSession::load(std::string const& reference) {
    std::unordered_set<std::string> active;
    std::string graph_source;
    return load_material_recursive(state_->assets,reference,active,0,
                                   &state_->cache,&graph_source);
}
MaterialImage load_native_texture_image(AssetStore const& assets,
                                        std::string const& reference) {
    return load_texture(assets,reference);
}
MaterialDefinition load_material_definition(AssetStore const& assets,
                                            std::string const& reference)
{
    std::unordered_set<std::string> active;
    std::string graph_source;
    return load_material_recursive(assets,reference,active,0,nullptr,
                                   &graph_source);
}
} // namespace northstarcpp
