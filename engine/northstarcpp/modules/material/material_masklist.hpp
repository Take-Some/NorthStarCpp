// RED4/WolvenKit exported MultilayerMask (.masklist) adapter.
// A masklist is an ordered set of separately exported mask images. This
// adapter does not claim to decode native binary .mlmask containers.
// References use "relative/file.masklist@N" with zero-based layer indices.
// All image paths are confined to the parent VFS directory of the masklist.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp::red4_masklist {
inline bool is_selector(std::string const& ref) {
    const auto pos=ref.rfind(".masklist@");
    return pos!=std::string::npos && pos+10<ref.size();
}
inline bool is_binary_mlmask(std::string const& ref) {
    return ref.size()>=7 && (ref.compare(ref.size()-7,7,".mlmask")==0 ||
        ref.find(".mlmask@")!=std::string::npos);
}
struct Selection {
    std::string manifest;
    std::size_t index=0;
};
inline Selection select(std::string const& ref) {
    const auto pos=ref.rfind(".masklist@");
    if(pos==std::string::npos || pos+10>=ref.size())
        throw std::invalid_argument(
            "MLMask export needs an indexed .masklist@N reference");
    Selection result{ref.substr(0,pos+9),0};
    for(auto i=pos+10;i<ref.size();++i) {
        if(ref[i]<'0'||ref[i]>'9')
            throw std::invalid_argument("Non-numeric MLMask layer index");
        const auto digit=std::size_t(ref[i]-'0');
        if(result.index>19u/10u ||
           result.index*10u+digit>19u)
            throw std::out_of_range("RED4 masklist layer index exceeds 19");
        result.index=result.index*10u+digit;
    }
    return result;
}
inline void validate_relative(std::string const& path) {
    if(path.empty() || path.size()>1024u || path.front()=='/' ||
       path.find(':')!=std::string::npos ||
       path.find('\\')!=std::string::npos ||
       path.find('\0')!=std::string::npos)
        throw std::invalid_argument("Unsafe MLMask VFS reference");
    std::size_t start=0;
    while(start<path.size()) {
        const auto sep=path.find('/',start);
        const auto token=path.substr(start,sep==std::string::npos?
            sep:sep-start);
        if(token.empty() || token=="." || token==".." ||
           std::any_of(token.begin(),token.end(),[](unsigned char c) {
               return c<32 || c==127;
           }))
            throw std::invalid_argument("Unsafe MLMask path component");
        if(sep==std::string::npos)break;
        start=sep+1;
    }
}
inline std::vector<std::string> parse(std::string const& manifest,
                                       std::string const& contents) {
    validate_relative(manifest);
    if(manifest.size()<9 ||
       manifest.compare(manifest.size()-9,9,".masklist")!=0 ||
       contents.size()>65536u)
        throw std::invalid_argument("Invalid or oversized MLMask masklist");
    const auto slash=manifest.rfind('/');
    const auto parent=slash==std::string::npos?std::string():
        manifest.substr(0,slash+1);
    std::vector<std::string> images;
    std::size_t offset=0;
    while(offset<contents.size()) {
        const auto end=contents.find('\n',offset);
        auto line=contents.substr(offset,end==std::string::npos?
            end:end-offset);
        if(offset==0 && line.size()>=3 &&
           static_cast<unsigned char>(line[0])==0xEF &&
           static_cast<unsigned char>(line[1])==0xBB &&
           static_cast<unsigned char>(line[2])==0xBF)
            line.erase(0,3);
        auto begin=line.find_first_not_of(" \t\r");
        if(begin!=std::string::npos) {
            auto last=line.find_last_not_of(" \t\r");
            line=line.substr(begin,last-begin+1);
            if(!line.empty() && line[0]!='#') {
                if(line.size()>=2 && line.front()=='"' &&
                   line.back()=='"')
                    line=line.substr(1,line.size()-2);
                std::replace(line.begin(),line.end(),'\\','/');
                validate_relative(line);
                auto path=parent+line;
                validate_relative(path);
                images.push_back(std::move(path));
                if(images.size()>20)
                    throw std::invalid_argument(
                        "RED4 masklist contains more than 20 layers");
            }
        }
        if(end==std::string::npos)break;
        offset=end+1;
    }
    if(images.empty())
        throw std::invalid_argument("RED4 masklist has no layer images");
    return images;
}
} // namespace northstarcpp::red4_masklist
