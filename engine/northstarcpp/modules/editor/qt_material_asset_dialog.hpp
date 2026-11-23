// Reusable standalone Material Editor entry for Content Browser double click.
#pragma once
#include <filesystem>
#include <string>
#include <memory>
#include <northstarcpp/editor_asset_transactions_api.hpp>
class QWidget;
namespace northstarcpp::editor {
int openMaterialAssetDialog(QWidget* parent,
    std::filesystem::path const& root,
    std::string const& virtualReference,
    std::shared_ptr<IEditorAssetTransactionsApi const> transactions={});
} // namespace northstarcpp::editor
