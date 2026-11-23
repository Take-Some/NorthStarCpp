# NorthStarCpp — Shared Environment Texture Import
Date: 2026-11-19

Source (untouched): C:\Users\Kayla\Documents\NorthStar\Shared\Content\textures\environment
Destination: engine/northstarcpp/resources/sharedAssets/textures/environment

## Imported
- 28 NEF8 cloudhats YTD dictionaries
- 3 NEF8 weather YTD dictionaries
- 1 water/effects.ytd and 8 DDS water maps
- 40 files, 50,037,065 bytes, SHA256 source and destination verified
- 32 native NETD dictionaries, 280 individually named texture entries
  (cloudhats: 83; weather: 92; water: 105)

One canonical environment_catalog.xml stores source SHA256, size,
format, and every NETD entry name/codec/dimensions/mip count/colorspace.

Example addressable engine VFS texture references:
  textures/environment/cloudhats/cloudhat_stormy01.ytd@stormclouds_ap
  textures/environment/cloudhats/cloudhat_cirrus.ytd@cloudhat_cirrus_ap
  textures/environment/weather/fxweather.ytd@rain
  textures/environment/weather/fxweather.ytd@snow
  textures/environment/weather/weather_surface.ytd@puddle_layout
  textures/environment/weather/weather_ptfx.ytd@ptfx_water_splashes_sheet

## Repeatable import
From the NorthStarCpp root:
  python tools/import_shared_environment.py --dry-run
  python tools/import_shared_environment.py --apply
  python tools/import_shared_environment.py --verify

Any changed destination or catalog is rejected; originals are never
modified. YTD payloads are preserved without lossy transcoding or
duplicating the compressed source images.

## Asset pipeline
Shared asset registry refreshed: 302 assets, 41 dependency edges.
QA NSP, successfully packed and verified:
  out/q7/archive/environment_import_2026-11-19.nsp
  302 assets, 358,891,180 bytes.

The VFS can address individual YTD members as shown above.
This import alone does NOT automatically rebind procedural cloud
shaders or particle emitters to the imported textures; such changes
require material binding and D3D12/Vulkan image QA.

No production dist replacement, commit, push, or source deletion.
