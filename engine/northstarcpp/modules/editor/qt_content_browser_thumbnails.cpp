// NEF8 thumbnail backend: decode/cache on thumbnail workers only.
// Separated from Qt navigation and file-mutation paths.
#include "qt_content_browser_thumbnails.hpp"
#include "editor_asset_thumbnails.hpp"
#include "qt_prefab_preview.hpp"
#include "editor_prefab_composition.hpp"
#include "editor_asset_material_source.hpp"
#include "editor_vfs_session_manager.hpp"
#include "../host/vehicle_rig_xml.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <vector>

namespace northstarcpp::editor::browser_internal {
namespace fs=std::filesystem;
namespace {
// All QtConcurrent thumbnail workers share a keyed VFS lease. The manager
// guards context creation and the AssetStore serializes provider calls.
std::shared_ptr<AssetStore> thumbnailAssets(fs::path const& root)
{
    return EditorVfsSessionManager::instance().acquire_content(root);
}
QImage directListFileThumbnail(fs::path const& root,std::string const& key,
                               AssetKind kind)
{
    if(key.find('@')==std::string::npos ||
       (kind!=AssetKind::texture && kind!=AssetKind::mesh &&
        kind!=AssetKind::material))return {};
    if(kind==AssetKind::material) {
        // Material graph previews remain a distinct rendering technique,
        // but texture/material resolution uses the SAME provider VFS.
        static std::mutex materialPreviewMutex;
        std::lock_guard<std::mutex> guard(materialPreviewMutex);
        auto assets=thumbnailAssets(root);
        auto source=loadMaterialPreviewSource(*assets,key);
        if(!source.material)return {};
        auto rendered=editor_tools::preview_material(
            *source.material,source.textures,256);
        if(!rendered.valid())return {};
        QImage image(reinterpret_cast<uchar const*>(rendered.argb.data()),
             rendered.width,rendered.height,rendered.width*4,
             QImage::Format_ARGB32);
        return image.copy();
    }
    auto assets=thumbnailAssets(root);
    auto to_image=[](auto const& preview)->QImage {
        if(!preview.valid())return {};
        QImage image(reinterpret_cast<uchar const*>(preview.argb.data()),
            preview.width,preview.height,preview.width*4,
            QImage::Format_ARGB32);
        return image.copy();
    };
    if(kind==AssetKind::texture)
        return to_image(editor_tools::preview_texture(
            assets->load_texture(key),256));
    return to_image(editor_tools::preview_drawable(
        assets->load_drawable(key),256,256,.62f,.27f,1.f,false));
}
} // namespace
QImage engineThumbnail(fs::path const& root,std::string const& key, AssetKind kind) {
    try {
        if(kind==AssetKind::vehicle) {
            auto assets=thumbnailAssets(root);
            auto const bytes=assets->read(key);
            auto const rig=parse_vehicle_rig_xml(std::string_view(
                reinterpret_cast<char const*>(bytes.data()),bytes.size()));
            if(rig.visual_mesh.empty())return {};
            auto drawables=shared_assets::load_drawables(*assets,rig.visual_mesh);
            if(drawables.empty())return {};
            auto model=std::move(drawables.front());
            if(!rig.wheel_mesh.empty()) {
                auto const wheels=shared_assets::load_drawables(*assets,rig.wheel_mesh);
                if(wheels.empty())return {};
                auto const& wheel=wheels.front();
                for(auto const& config:rig.wheels)
                    for(auto mesh:wheel.meshes) {
                        for(auto& vertex:mesh.vertices) {
                            vertex.position[0]+=config.mount[0];
                            vertex.position[1]+=config.mount[1];
                            vertex.position[2]+=config.mount[2];
                        }
                        model.meshes.push_back(std::move(mesh));
                    }
            }
            auto image=editor_tools::preview_drawable(
                model,320,320,.62f,.27f,1.f,false);
            if(!image.valid())return {};
            return QImage(reinterpret_cast<uchar const*>(image.argb.data()),
                image.width,image.height,image.width*4,
                QImage::Format_ARGB32).copy();
        }
        if(kind==AssetKind::prefab) {
            auto prefab=prefab_preview::load(root,key);
            try {
                // Render the entire native composition on this existing
                // async thumbnail worker; one camera and shared Z buffer.
                auto composition=prefab_preview::load_composition(
                    prefab,*thumbnailAssets(root));
                if(!composition.drawable.meshes.empty()) {
                    auto rendered=editor_tools::preview_drawable(
                        composition.drawable,320,320,.62f,.27f,1.f,
                        false,&composition.materials);
                    if(rendered.valid()) {
                        QImage image(reinterpret_cast<uchar const*>(
                            rendered.argb.data()),rendered.width,
                            rendered.height,rendered.width*4,
                            QImage::Format_ARGB32);
                        return image.copy();
                    }
                }
            }catch(std::exception const&) {
                // Preserve an accurate scene schematic if native assets
                // cannot be resolved by an external engine.assets provider.
            }
            return prefab_preview::thumbnail(prefab);
        }
        if(key.find('@')!=std::string::npos &&
           (kind==AssetKind::texture || kind==AssetKind::mesh ||
            kind==AssetKind::material)) {
            // Embedded items have their own identity; never substitute
            // the first entry or a generic icon on successful decode.
            return directListFileThumbnail(root,key,kind);
        }
        auto assets=thumbnailAssets(root);
        northstarcpp::editor_tools::Thumbnail t;
        if(kind==AssetKind::texture) {
            if(key.find('@')!=std::string::npos)
                t=northstarcpp::editor_tools::thumbnail_texture(
                    assets->load_texture(key));
            else {
                auto list=northstarcpp::shared_assets::load_textures(*assets,key);
                if(!list.empty())t=northstarcpp::editor_tools::thumbnail_texture(list.front());
            }
        } else if(kind==AssetKind::mesh) {
            if(key.find('@')!=std::string::npos)
                t=northstarcpp::editor_tools::thumbnail_drawable(
                    assets->load_drawable(key));
            else {
                auto list=northstarcpp::shared_assets::load_drawables(*assets,key);
                if(!list.empty())t=northstarcpp::editor_tools::thumbnail_drawable(list.front());
            }
        } else if(kind==AssetKind::material) {
            auto list=northstarcpp::shared_assets::load_materials(*assets,key);
            if(!list.empty())t=northstarcpp::editor_tools::thumbnail_material(list.front());
        }
        if(t.valid()) {
            QImage image(reinterpret_cast<uchar const*>(t.bgra.data()),
                t.size,t.size,QImage::Format_ARGB32);
            return image.copy();
        }
    } catch(std::exception const&) {
        // Unavailable/invalid providers keep a category icon.
    }
    return {};
}
} // namespace northstarcpp::editor::browser_internal
