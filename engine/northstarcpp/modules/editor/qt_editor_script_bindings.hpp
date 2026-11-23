// Editor Script API binding functions, shared by REPL and Extension Host.
#pragma once
#include <northstarcpp/engine_api_registry.hpp>
#include <northstarcpp/script_extension_host.hpp>
#include <northstarcpp/assets.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace northstarcpp::editor {
void bind_scene_methods(ScriptRuntime& runtime,
    std::shared_ptr<api::EngineApiRegistry> registry,
    bool read,bool write,std::uint64_t allowedId);
void bind_command_methods(ScriptRuntime& runtime,
    std::shared_ptr<api::EngineApiRegistry> registry,
    bool canRead,bool canWrite,std::uint64_t allowedId,
    bool componentWrite,std::string allowedType,std::string allowedField);
std::vector<script_extensions::Manifest> read_extension_index(
    AssetStore const& assets,bool allowRead,bool allowEntityWrite,
    bool allowComponentWrite,std::uint64_t allowedId,
    std::string const& allowedType,std::string const& allowedField,
    std::string const& approvedExtensionId);
} // namespace northstarcpp::editor
