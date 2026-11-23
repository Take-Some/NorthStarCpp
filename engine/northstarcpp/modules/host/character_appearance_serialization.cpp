#include <northstarcpp/character_appearance.hpp>
#include <sstream>
#include <stdexcept>

namespace northstarcpp {
namespace {
// The scene component is deliberately text, not a cached virtual YDD key.
// Explicit empty models mean hidden slots. Six ordered rows are mandatory.
constexpr std::string_view magic="NorthStarAppearance 1";
constexpr std::size_t max_payload=4096;
bool valid_model(std::string_view model) {
    if(model.empty())return true;
    if(model.size()<5 ||model.size()>256 ||model.find("..")!=model.npos ||
       model.find("//")!=model.npos ||model.find('\\')!=model.npos ||
       model.find(':')!=model.npos ||model.find('@')!=model.npos ||
       model.find('\n')!=model.npos ||model.find('\r')!=model.npos ||
       model.find('\t')!=model.npos ||model.find('\0')!=model.npos ||
       model.substr(model.size()-4)!=".ydd")return false;
    return model.substr(0,11)=="characters/" ||
           model.substr(0,7)=="assets/" ||model.substr(0,7)=="models/";
}
bool valid_section(std::string_view section) {
    if(section.size()>96)return false;
    for(unsigned char c:section)
        if(!((c>='a'&&c<='z') || (c>='A'&&c<='Z') ||
             (c>='0'&&c<='9') || c=='_' || c=='-'))return false;
    return true;
}
} // namespace
std::string serialize_appearance_snapshot(AppearanceSnapshot const& snapshot) {
    std::string output(magic);
    output+='\n';
    for(std::size_t i=0;i<appearance_slot_count;++i) {
        auto const& part=snapshot.parts[i];
        if(!valid_model(part.model) || !valid_section(part.section) ||
           (part.model.empty()&&!part.section.empty()))
            throw std::invalid_argument("Invalid appearance component source");
        output+=std::string(appearance_slot_name(static_cast<AppearanceSlot>(i)));
        output+='\t';output+=part.model;
        output+='\t';output+=part.section;output+='\n';
    }
    if(output.size()>max_payload)
        throw std::length_error("Oversized modular appearance scene component");
    return output;
}
AppearanceSnapshot parse_appearance_snapshot(std::string_view bytes) {
    if(bytes.size()>max_payload ||bytes.size()<magic.size()+1 ||
       bytes.find('\0')!=bytes.npos)
        throw std::invalid_argument("Invalid appearance component length");
    std::istringstream stream{std::string(bytes)};
    std::string line;
    if(!std::getline(stream,line) || line!=magic)
        throw std::invalid_argument("Unsupported appearance component schema");
    AppearanceSnapshot result;
    std::size_t present=0;
    for(std::size_t i=0;i<appearance_slot_count;++i) {
        if(!std::getline(stream,line))
            throw std::invalid_argument("Appearance component has missing slots");
        auto const p=line.find('\t');
        auto const q=p==std::string::npos?p:line.find('\t',p+1);
        if(p==std::string::npos ||q==std::string::npos ||
           line.find('\t',q+1)!=std::string::npos ||
           line.substr(0,p)!=appearance_slot_name(static_cast<AppearanceSlot>(i)))
            throw std::invalid_argument("Appearance component slot order mismatch");
        auto& part=result.parts[i];
        part.model=line.substr(p+1,q-p-1);
        part.section=line.substr(q+1);
        if(!valid_model(part.model) || !valid_section(part.section) ||
           (part.model.empty()&&!part.section.empty()))
            throw std::invalid_argument("Unsafe appearance component resource");
        if(!part.model.empty())++present;
    }
    if(std::getline(stream,line) || !present)
        throw std::invalid_argument("Appearance component has trailing/empty data");
    return result;
}
} // namespace northstarcpp
