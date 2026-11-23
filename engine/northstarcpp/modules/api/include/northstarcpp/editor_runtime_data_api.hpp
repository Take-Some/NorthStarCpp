// Provider resolution snapshots for Editor/SDK diagnostic clients.
#pragma once
#include <northstarcpp/provider_inspector.hpp>
#include <vector>
namespace northstarcpp::editor {
class IEditorRuntimeDataApi {
public:
    virtual ~IEditorRuntimeDataApi()=default;
    // Describes a fresh provider resolution, not active device instance.
    virtual std::vector<ProviderResolution> listProviders() const=0;
};
} // namespace northstarcpp::editor
