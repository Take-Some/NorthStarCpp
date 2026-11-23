# NorthStarCpp — Qt Icon and UI Resources in NSP

Updated: 2026-11-20. This page describes the **current shared-asset source** for Qt Asset Browser / playback icons; historical counts from 2026-11-17 are not fixed format requirements.

## Authoritative sources

The engine-owned source tree is `engine/northstarcpp/resources/sharedAssets/`. Qt Asset Browser artwork is under `icons/assetBrowser/`, and Play/Pause/Stop/Eject artwork under `icons/playIcons/`. Editable SVG sources such as `fileNui.svg` may coexist with runtime PNGs. The currently inspected checkout contains **22 Asset Browser PNGs and 9 playback PNGs**; the packer discovers source PNG files dynamically, so the count may change.

The older `engine/northstarcpp/resources/icons/assetBrowser/` directory is **not the preferred runtime source** for Qt icon content. It can coexist with build-time/compatibility artwork. Embedded Windows application `.ico` files are handled separately; see [Branding](../release/BRANDING.md).

## Packaging and runtime

`tools/pack_nsp.py` creates a Qt binary resource using `rcc --binary` from the PNGs it finds under the two shared icon directories and places `ui/northstar_ui_icons.rcc` into the shared NSP package. The Qt Editor loads the resource through the asset/VFS stack instead of compiling each image into the Qt binary. The runtime package and its deployment path are configuration/build artifacts, **not** a hard-coded `bin/archive` guarantee.

Examples of Qt resource paths:

- `:/northstar/icons/assetBrowser/folder.png`
- `:/northstar/icons/assetBrowser/animFile.png`
- `:/northstar/icons/assetBrowser/skelFile.png`
- `:/northstar/icons/assetBrowser/fileJs.png`
- `:/northstar/play/play.png`

Project-owned `assets/ui/` may override runtime UI document assets through the supported layered VFS, subject to each UI provider's loader rules. Icons for individual dictionary entries remain distinct from the parent YMT/YCD asset icons.

## Editing and verification

Change images in `sharedAssets/icons/`, rebuild the shared NSP target and run the registered NSP icon tests on the same build. Avoid updating only an obsolete root `icons/` copy.

```powershell
cmake --build out/build --target northstarcpp_shared_nsp
ctest --test-dir out/build -R "northstarcpp_qt_nsp_icons" --output-on-failure
```

A successful icon smoke test verifies the enumerated test resources; it does not certify all Editor/Player UI behavior or a production-installed package. Consult [Qt Content Browser](../editor/QT_CONTENT_BROWSER.md) and [Current Status](../CURRENT_STATUS.md).
