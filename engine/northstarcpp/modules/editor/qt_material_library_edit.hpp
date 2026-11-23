#pragma once
#include <QJsonObject>
#include <QString>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdint>
namespace northstarcpp::editor::material_library_edit {
QJsonObject load(std::filesystem::path const& root,QString const& reference);
// Pure XML patch: convert the Editor's typed descriptor to a canonical
// XML Graph/Material node without altering any sibling records.
std::string patch_descriptor_xml(std::string const& xml,
    QString const& selected_entry,QJsonObject const& edited);
// SHA-256 of the exact NEF8 .ymat resource bytes, not of a single entry.
std::string revision(std::filesystem::path const& root,QString const& reference);
void save(std::filesystem::path const& root,QString const& reference,
          QJsonObject const& edited,std::string const& expected_revision={});
// Restore a previously captured canonical NEF8 XML library atomically.
// Caller must hold the expected current resource revision for Undo/Redo.
void restore(std::filesystem::path const& root,QString const& reference,
             std::vector<std::uint8_t> const& xml_library,
             std::string const& expected_revision);
}
