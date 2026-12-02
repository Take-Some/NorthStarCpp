// Read a data-driven rig profile adjacent to the model through VFS.
// No character name or bone name is interpreted by the simulation runtime.
static std::optional<endorphin::RigProfile> endorphin_load_profile(
    AssetStore const& assets,std::string const& model,Skeleton const& skeleton) {
    try {
        const auto ref=model.substr(0,model.find('@'))+".endorphin";
        if(assets.size(ref)>65536)throw std::runtime_error("Profile too large");
        const auto bytes=assets.read(ref);
        return endorphin::parse_profile(std::string(bytes.begin(),bytes.end()),skeleton);
    }catch(std::exception const& e) {
        if(std::string(e.what()).find("Asset not found:")!=std::string::npos) {
            if(auto inferred=endorphin::infer_rig_profile(skeleton)) {
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.endorphin.profile] inferred=%s segments=%zu (skeleton proxy)\n",
                    model.c_str(),inferred->bodies.size());
                return inferred;
            }
        }
        northstarcpp::diagnostics::console::logf(
            "[WARN] [engine.endorphin.profile] %s: %s\n",model.c_str(),e.what());
        return std::nullopt;
    }
}
