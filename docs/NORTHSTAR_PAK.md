# NorthStar Pack (.nsp)

The NorthStar runtime mounts engine assets from the `archive/` directory next
to the executable (or its parent when running a Qt tool from `qt_tools/`).

## Categorized packages

| Archive filename | Asset namespace (original VFS paths retained) |
| --- | --- |
| `northstar_audio.nsp` | `audio/` and supported sound extensions |
| `northstar_textures.nsp` | `textures/`, `materials/` |
| `northstar_models.nsp` | `models/`, `characters/`, `vehicles/`, `prefabs/`, `collisions/`, `animations/`, `cinematics/` |
| `northstar_system.nsp` | `shaders/`, `ui/`, `icons/`, weather and other engine resources |
| `northstar_api.nsp` | `api/` |

**No `.active` pointer files are generated or required.** The loader scans
every regular `*.nsp` inside `./archive` and mounts them automatically.
All canonical `northstar_*.nsp` groups have priority -100, independently
named add-on archives have priority -50, project root 0 and project `assets/`
+100. Project overrides remain authoritative. Old version-hashed package
snapshots are ignored when the corresponding canonical package exists.
A legacy monolithic `northstar_shared.nsp` can fill missing categories
at priority -110; it is ignored when all five groups exist.

Each group is packed to a temporary file, validated, and atomically renamed
to its stable `.nsp` filename. To add an optional package, just copy a valid
`.nsp` archive into `./archive`; no registration or manifest is necessary.

## Binary format (little endian)

The file starts with the eight-byte magic `NSPK\r\n\x1a\n`.
The 40-byte header is `<8sIIQQII`:
magic, version, flags (zero), index byte length, payload start offset,
entry count, reserved (zero).

The index is sorted by UTF-8 virtual path. Every entry has an inline path:

- **v1 (28 bytes)**: `<HHQQII` = name length, flags (0), absolute
  payload offset, uncompressed length, CRC32, reserved (0). No compression.
- **v2 (36 bytes)**: `<HHQQQII` = name length, compression method,
  absolute payload offset, uncompressed length, stored length, CRC32
  of the *uncompressed* bytes, reserved (0).

In v2, method 0 is stored/raw and method 1 is **raw RFC 1951 DEFLATE**
(`zlib.compressobj(wbits=-15)`). Already compressed or empty files are
stored rather than expanded. Each member is independently compressed, allowing
individual asset loading without unpacking the complete NSP.

All payload offsets are absolute and 16-byte aligned when generated.
The C++ reader checks entry order, overlap, safe virtual paths, sizes,
stream completion and CRC32. Compressed range reads use logical (uncompressed)
offsets, streaming the necessary member through bounded scratch buffers.
For maximum range-read performance on very large assets, prefer stored
members or a future per-member block index.

Both v1 and v2 are readable by AssetManager. New packages are always v2;
old v1 packages need not be converted to remain loadable.

## Commands

From the repository root:

```powershell
python tools/pack_nsp.py --root engine/northstarcpp/resources/sharedAssets --out out/build/archive --publish-groups
python tools/pack_nsp.py --verify out/build/archive/northstar_models.nsp
python tests/nsp_deflate_smoke.py
```

The CMake `northstarcpp_shared_nsp` target also generates the Qt RCC
resource and validates the stable asset registry before publishing all groups.
