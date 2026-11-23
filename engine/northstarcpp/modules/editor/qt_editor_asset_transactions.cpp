// Revisioned native XML document transactions. Owns per-resource Undo/Redo.
// Does not replace the scene history: the caller may integrate these receipts
// in a higher-level Editor authoring timeline.
#include "qt_editor_asset_transactions.hpp"
#include "../host/vehicle_rig_authoring.hpp"
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/material_ymat_authoring.hpp>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QString>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <iterator>

namespace northstarcpp::editor {
namespace {
namespace fs=std::filesystem;
std::string hash(std::vector<std::uint8_t> const& bytes) {
    QByteArray data(reinterpret_cast<char const*>(bytes.data()),
                    qsizetype(bytes.size()));
    return QCryptographicHash::hash(data,QCryptographicHash::Sha256)
        .toHex().toStdString();
}
QString qpath(fs::path const& path) {
    auto native=path.generic_u8string();
    return QString::fromUtf8(native.data(),qsizetype(native.size()));
}
std::vector<std::uint8_t> load(fs::path const& path) {
    QFile file(qpath(path));
    if(!file.open(QIODevice::ReadOnly) || file.size()<16 ||
       file.size()>64LL*1024LL*1024LL)
        throw std::runtime_error("Asset document unavailable or oversized");
    auto const expected=file.size();
    auto bytes=file.readAll();
    if(bytes.size()!=expected || file.error()!=QFile::NoError)
        throw std::runtime_error("Incomplete asset document read");
    return {bytes.begin(),bytes.end()};
}
void atomic_write(fs::path const& path,std::vector<std::uint8_t> const& raw) {
    QSaveFile file(qpath(path));
    if(!file.open(QIODevice::WriteOnly))
        throw std::runtime_error("Unable to create atomic asset transaction");
    QByteArray bytes(reinterpret_cast<char const*>(raw.data()),qsizetype(raw.size()));
    if(file.write(bytes)!=bytes.size() || !file.commit())
        throw std::runtime_error("Unable to commit asset transaction");
}
std::string kind(fs::path const& file) {
    return file.extension()==".ymat"?"ymat":
           file.extension()==".nvehicle"?"nvehicle":"";
}
std::vector<std::uint8_t> make_bytes(std::string const& value) {
    return {value.begin(),value.end()};
}
void validate_xml_materials(std::vector<std::uint8_t> const& prior,
                            std::vector<std::uint8_t> const& replacement,
                            std::string const& reference) {
    auto const oldList=shared_assets::load_materials_from_bytes(prior,reference);
    auto const newList=shared_assets::load_materials_from_bytes(replacement,reference);
    if(oldList.size()!=newList.size())
        throw std::invalid_argument("XML YMAT altered material count");
    for(std::size_t i=0;i<oldList.size();++i)
        if(oldList[i].name!=newList[i].name)
            throw std::invalid_argument("XML YMAT altered material names/order");
    auto const document=shared_assets::read_ymat_library(replacement);
    if(document.kind!=4)
        throw std::invalid_argument("YMAT must remain canonical XML kind 4");
}
}
fs::path EditorAssetTransactions::resolve(std::string const& reference) const {
    if(reference.empty()||reference.size()>256 ||
       reference.find("..")!=std::string::npos ||
       reference.find('\\')!=std::string::npos ||
       reference.find(':')!=std::string::npos ||
       reference.find('@')!=std::string::npos ||
       reference.front()=='/')
        throw std::invalid_argument("Unsafe project asset path");
    for(unsigned char ch:reference)
        if(ch<32 || ch==127)throw std::invalid_argument("Control in asset path");
    fs::path relative=fs::u8path(reference);
    if(relative.is_absolute() || relative.has_root_path() ||
       kind(relative).empty())
        throw std::invalid_argument("Only project-local .ymat/.nvehicle assets allowed");
    auto const canonicalRoot=fs::weakly_canonical(root_);
    auto candidate=canonicalRoot/relative;
    if(!fs::is_regular_file(candidate))
        candidate=canonicalRoot/"assets"/relative;
    candidate=fs::weakly_canonical(candidate);
    auto rootIt=canonicalRoot.begin(),fileIt=candidate.begin();
    for(;rootIt!=canonicalRoot.end();++rootIt,++fileIt)
        if(fileIt==candidate.end() || *rootIt!=*fileIt)
            throw std::invalid_argument("Asset path escapes project root");
    if(!fs::is_regular_file(candidate) || kind(candidate)!=kind(relative))
        throw std::out_of_range("Project asset missing");
    return candidate;
}
EditorAssetDocument EditorAssetTransactions::read(
    std::string const& reference) const {
    auto path=resolve(reference);
    auto bytes=load(path);
    EditorAssetDocument result{reference,hash(bytes),{}};
    if(kind(path)=="ymat") {
        auto lib=shared_assets::read_ymat_library(bytes);
        if(lib.kind!=4)throw std::invalid_argument("Non-XML YMAT rejected");
        result.xml=lib.body;
    }else {
        result.xml=std::string(bytes.begin(),bytes.end());
        (void)parse_vehicle_rig_xml(result.xml);
    }
    return result;
}
EditorAssetTransactionReceipt EditorAssetTransactions::transact(
    std::string const& reference,std::string const& expected_revision,
    std::function<std::vector<std::uint8_t>(
        std::vector<std::uint8_t> const&)> transform) {
    if(expected_revision.size()!=64)
        throw std::invalid_argument("Exact asset SHA-256 revision required");
    auto path=resolve(reference);
    QLockFile guard(qpath(path)+".lock");
    guard.setStaleLockTime(30000);
    if(!guard.tryLock(5000))
        throw std::runtime_error("Another asset editor owns this document");
    auto before=load(path);
    auto previousHash=hash(before);
    if(previousHash!=expected_revision)
        throw std::runtime_error("Asset revision conflict");
    auto after=transform(before);
    if(after.size()<16 || after.size()>64u*1024u*1024u)
        throw std::invalid_argument("Invalid replacement document size");
    auto nextHash=hash(after);
    if(nextHash==previousHash)
        return {reference,previousHash,nextHash,false};
    atomic_write(path,after);
    auto& timeline=timelines_[path.generic_string()];
    timeline.steps.resize(timeline.cursor);
    timeline.steps.push_back({std::move(before),std::move(after)});
    if(timeline.steps.size()>16)timeline.steps.erase(timeline.steps.begin());
    timeline.cursor=timeline.steps.size();
    return {reference,previousHash,nextHash,true};
}
EditorAssetTransactionReceipt EditorAssetTransactions::replaceYmatXml(
    std::string const& reference,std::string const& xml,
    std::string const& expected_revision) {
    if(xml.empty() || xml.size()>64u*1024u*1024u)
        throw std::invalid_argument("Invalid XML YMAT document size");
    if(kind(fs::u8path(reference))!="ymat")
        throw std::invalid_argument("Material transaction requires .ymat");
    return transact(reference,expected_revision,[&](auto const& current) {
        auto lib=shared_assets::read_ymat_library(current);
        if(lib.kind!=4)throw std::invalid_argument("Only XML kind4 YMAT supported");
        auto packed=shared_assets::encode_xml_ymat(xml,lib.count);
        validate_xml_materials(current,packed,reference);
        return packed;
    });
}
EditorAssetTransactionReceipt EditorAssetTransactions::setVehicleScalar(
    std::string const& reference,std::string const& section,
    std::uint32_t wheel_index,std::string const& field,float value,
    std::string const& expected_revision) {
    if(kind(fs::u8path(reference))!="nvehicle")
        throw std::invalid_argument("Vehicle transaction requires .nvehicle");
    vehicle_authoring::ScalarEdit edit;
    if(section=="rig")edit.section=vehicle_authoring::Section::rig;
    else if(section=="wheel")edit.section=vehicle_authoring::Section::wheel;
    else if(section=="handling")edit.section=vehicle_authoring::Section::handling;
    else if(section=="traffic")edit.section=vehicle_authoring::Section::traffic;
    else throw std::invalid_argument("Unsupported vehicle authoring section");
    edit.wheel_index=wheel_index;
    edit.field=field;
    edit.value=value;
    return transact(reference,expected_revision,[&](auto const& before) {
        auto raw=std::string(before.begin(),before.end());
        return make_bytes(vehicle_authoring::patch_xml(raw,edit));
    });
}
EditorAssetTransactionReceipt EditorAssetTransactions::undo(
    std::string const& reference,std::string const& expected_revision) {
    if(expected_revision.size()!=64)
        throw std::invalid_argument("Undo needs resource revision");
    auto path=resolve(reference);
    QLockFile guard(qpath(path)+".lock");
    guard.setStaleLockTime(30000);
    if(!guard.tryLock(5000))throw std::runtime_error("Resource locked");
    auto it=timelines_.find(path.generic_string());
    if(it==timelines_.end() || it->second.cursor==0)
        throw std::out_of_range("No asset undo checkpoint");
    auto before=load(path);
    auto currentHash=hash(before);
    if(currentHash!=expected_revision ||
       currentHash!=hash(it->second.steps[it->second.cursor-1].after))
        throw std::runtime_error("Undo revision conflict");
    auto const& previous=it->second.steps[it->second.cursor-1].before;
    atomic_write(path,previous);
    --it->second.cursor;
    return {reference,currentHash,hash(previous),true};
}
EditorAssetTransactionReceipt EditorAssetTransactions::redo(
    std::string const& reference,std::string const& expected_revision) {
    if(expected_revision.size()!=64)
        throw std::invalid_argument("Redo needs resource revision");
    auto path=resolve(reference);
    QLockFile guard(qpath(path)+".lock");
    guard.setStaleLockTime(30000);
    if(!guard.tryLock(5000))throw std::runtime_error("Resource locked");
    auto it=timelines_.find(path.generic_string());
    if(it==timelines_.end() || it->second.cursor>=it->second.steps.size())
        throw std::out_of_range("No asset redo checkpoint");
    auto before=load(path);
    auto currentHash=hash(before);
    if(currentHash!=expected_revision ||
       currentHash!=hash(it->second.steps[it->second.cursor].before))
        throw std::runtime_error("Redo revision conflict");
    auto const& next=it->second.steps[it->second.cursor].after;
    atomic_write(path,next);
    ++it->second.cursor;
    return {reference,currentHash,hash(next),true};
}
} // namespace northstarcpp::editor
