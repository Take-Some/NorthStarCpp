// Public native Editor XML document transactions.
// Internal document representation remains XML; .ymat is a NEF8 XML asset.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace northstarcpp::editor {
struct EditorAssetDocument {
    std::string reference;
    std::string revision; // SHA-256 hash of exact bytes on disk
    std::string xml;
};
struct EditorAssetTransactionReceipt {
    std::string reference;
    std::string before_revision,after_revision;
    bool changed=false;
};
class IEditorAssetTransactionsApi {
public:
    virtual ~IEditorAssetTransactionsApi()=default;
    virtual EditorAssetDocument read(std::string const& reference) const=0;
    // Replaces the *XML body* of an existing kind-4 NEF8 .ymat.
    // Entries/count/order must remain intact. One reversible asset transaction.
    virtual EditorAssetTransactionReceipt replaceYmatXml(
        std::string const& reference,std::string const& xml,
        std::string const& expected_revision) const=0;
    // Whitelisted typed XML authoring for existing .nvehicle fields.
    virtual EditorAssetTransactionReceipt setVehicleScalar(
        std::string const& reference,std::string const& section,
        std::uint32_t wheel_index,std::string const& field,float value,
        std::string const& expected_revision) const=0;
    virtual EditorAssetTransactionReceipt undo(
        std::string const& reference,std::string const& expected_revision) const=0;
    virtual EditorAssetTransactionReceipt redo(
        std::string const& reference,std::string const& expected_revision) const=0;
};
} // namespace northstarcpp::editor
