// Geometry/material proof before a foliage audio emitter can exist.
// A tree filename is not acoustic evidence: visible leaf-bearing triangles
// AND a resolved vegetation material are required.
#pragma once
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/material.hpp>
#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <vector>
namespace northstarcpp::acoustics {
inline bool leaf_token(std::string const& word) {
    std::string s;
    s.reserve(word.size());
    for(unsigned char c:word)s.push_back(char(std::tolower(c)));
    return s.find("leaf")!=std::string::npos ||
           s.find("leaves")!=std::string::npos ||
           s.find("foliage")!=std::string::npos ||
           s.find("canopy")!=std::string::npos ||
           s.find("frond")!=std::string::npos ||
           s.find("needle")!=std::string::npos;
}
template<class MaterialResolver>
bool contains_canopy_geometry(
    std::vector<shared_assets::Drawable> const& drawables,
    MaterialResolver&& material_resolver) {
    for(auto const& drawable:drawables)
        for(auto const& part:drawable.meshes) {
            if(part.vertices.size()<3||part.indices.size()<3||
               part.material.empty())continue;
            // Never infer leaves from the parent model filename or a
            // bark-only mesh. At least one leaf-like submesh is required.
            auto const leaf_geometry=leaf_token(part.name)||
                                     leaf_token(part.material);
            if(!leaf_geometry)continue;
            bool valid_triangles=false;
            for(std::size_t i=0;i+2<part.indices.size();i+=3) {
                auto const a=part.indices[i],b=part.indices[i+1],
                           c=part.indices[i+2];
                if(a<part.vertices.size()&&b<part.vertices.size()&&
                   c<part.vertices.size()&&a!=b&&b!=c&&a!=c) {
                    valid_triangles=true;break;
                }
            }
            if(!valid_triangles)continue;
            // The resolver must actually resolve a material; strings alone
            // cannot turn nonexistent leaves into sound.
            auto material=material_resolver(part.material);
            if(!material)continue;
            // Named foliage or a foliage-wind material is the explicit
            // evidence of a leaf surface, never bark-only opaque geometry.
            if(leaf_token(part.material)||material->foliage_wind.active()||
               material->blend_mode==1u)
                return true;
        }
    return false;
}
} // namespace northstarcpp::acoustics
