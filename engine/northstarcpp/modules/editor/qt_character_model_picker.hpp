#pragma once
#include "editor_vfs_session_manager.hpp"
#include "editor_visual_prefab.hpp"
#include <northstarcpp/mesh_asset.hpp>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace northstarcpp::editor::player_editor {
struct CharacterModel {
    std::string asset;
    std::string prefab;
};

inline CharacterModel resolve_model(std::filesystem::path const& project,
                                    std::string asset,std::string prefab={}) {
    if(prefab.empty())player_blueprint::require_model_reference(asset);
    auto store=EditorVfsSessionManager::instance().acquire_project(project);
    if(!prefab.empty()) {
        auto const scene=visual_prefab::load(project,prefab);
        asset=visual_prefab::model_root(scene).node.asset;
        player_blueprint::require_model_reference(asset);
    }
    auto const mesh=load_scene_mesh(*store,asset);
    if(mesh.vertices.empty() || mesh.indices.empty())
        throw std::invalid_argument("Character model has no renderable geometry: "+asset);
    return {std::move(asset),std::move(prefab)};
}

inline std::optional<QString> browse_model(QWidget* owner,
    std::filesystem::path const& project,QString const& filter) {
    auto const file=QFileDialog::getOpenFileName(owner,"Choose Character Asset",
        QString::fromStdWString(project.wstring()),filter);
    if(file.isEmpty())return std::nullopt;
    auto const absolute=std::filesystem::path(file.toStdWString());
    std::vector<std::filesystem::path> roots{project/"assets",project};
    if(auto shared=asset_paths::locate_shared_root(project);!shared.empty())
        roots.push_back(std::move(shared));
    for(auto const& root:roots) {
        std::error_code ec;
        auto const relative=std::filesystem::relative(absolute,root,ec);
        if(ec || relative.empty() || relative.is_absolute())continue;
        auto const ref=relative.generic_u8string();
        if(player_blueprint::safe_asset(ref))
            return QString::fromStdString(ref);
    }
    return QString{};
}

inline std::optional<CharacterModel> choose_model(QWidget* owner,
    std::filesystem::path const& project,std::string const& initial={}) {
    QDialog dialog(owner);
    dialog.setObjectName("characterModelDialog");
    dialog.setWindowTitle("Choose Character Model");
    auto* layout=new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("A model or visual prefab is required.",&dialog));
    auto* row=new QHBoxLayout;
    auto* asset=new QLineEdit(QString::fromStdString(initial),&dialog);
    asset->setObjectName("characterModelReference");
    asset->setPlaceholderText("models/hero.ydd or prefabs/characters/hero.nprefab");
    auto* browse=new QPushButton("Browse...",&dialog);
    row->addWidget(asset,1);
    row->addWidget(browse);
    layout->addLayout(row);
    auto* error=new QLabel(&dialog);
    error->setTextFormat(Qt::PlainText);
    error->setWordWrap(true);
    layout->addWidget(error);
    auto* buttons=new QDialogButtonBox(
        QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    auto* confirm=buttons->button(QDialogButtonBox::Ok);
    confirm->setText("Use Model");
    auto sync=[&] {
        confirm->setEnabled(!asset->text().trimmed().isEmpty());
        error->clear();
    };
    QObject::connect(asset,&QLineEdit::textChanged,&dialog,sync);
    QObject::connect(browse,&QPushButton::clicked,&dialog,[&] {
        auto const selected=browse_model(&dialog,project,
            "Character Assets (*.ydd *.ydr *.obj *.nprefab)");
        if(!selected)return;
        if(selected->isEmpty())
            error->setText("Choose an asset inside the project or sharedAssets.");
        else asset->setText(*selected);
    });
    std::optional<CharacterModel> model;
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        try {
            auto const ref=asset->text().trimmed();
            model=ref.endsWith(".nprefab")
                ? resolve_model(project,{},ref.toStdString())
                : resolve_model(project,ref.toStdString());
            dialog.accept();
        } catch(std::exception const& ex) {
            error->setText(QString::fromUtf8(ex.what()));
        }
    });
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    sync();
    dialog.resize(540,dialog.sizeHint().height());
    if(dialog.exec()!=QDialog::Accepted)return std::nullopt;
    return model;
}
}
