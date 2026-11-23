#pragma once
#include <northstarcpp/editor_asset_transactions_api.hpp>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
namespace northstarcpp::editor {
class EditorAssetTransactions final {
public:
    explicit EditorAssetTransactions(std::filesystem::path root)
        : root_(std::move(root)) {}
    EditorAssetDocument read(std::string const& ref) const;
    EditorAssetTransactionReceipt replaceYmatXml(
        std::string const& ref,std::string const& xml,
        std::string const& expected_revision);
    EditorAssetTransactionReceipt setVehicleScalar(
        std::string const& ref,std::string const& section,
        std::uint32_t wheel_index,std::string const& field,float value,
        std::string const& expected_revision);
    EditorAssetTransactionReceipt undo(
        std::string const& ref,std::string const& expected_revision);
    EditorAssetTransactionReceipt redo(
        std::string const& ref,std::string const& expected_revision);
private:
    struct Change {std::vector<std::uint8_t> before,after;};
    struct Timeline {std::vector<Change> steps;std::size_t cursor=0;};
    std::filesystem::path root_;
    std::map<std::string,Timeline> timelines_;
    std::filesystem::path resolve(std::string const& ref) const;
    EditorAssetTransactionReceipt transact(
        std::string const& ref,std::string const& expected_revision,
        std::function<std::vector<std::uint8_t>(
            std::vector<std::uint8_t> const&)> transform);
};
} // namespace northstarcpp::editor
