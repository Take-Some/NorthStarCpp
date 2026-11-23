# NorthStarCpp — Application Branding and Resource Ownership

Updated: 2026-11-20. This guide separates **Windows executable icon resources** from the **Qt UI icon asset pipeline**; these are different consumers.

## Windows native application icons

Windows application `.ico` sources and `.rc.in` templates are maintained in `engine/northstarcpp/resources/icons/` and `engine/northstarcpp/resources/` respectively. CMake compiles the appropriate Windows resources into supported native executables. The engine's main logo source is `engine/northstarcpp/resources/icons/logoStar.ico`.

The active authoring application is **`northstarcpp_editor_qt.exe`**. A reference to the old `northstarcpp_editor.exe` is not the default editor launch instruction. Other supported Windows applications include the native Project Manager and Player; exact targets are owned by the current `CMakeLists.txt` and CMake module files. Test tools and optional applications may use their own icons (for example `Bug.ico` for BugTrap and `shader_generator.ico`).

Application icons are visible during Windows process startup, before the engine VFS is mounted. Updating the Qt NSP does **not** change their embedded PE resources; rebuilding the applicable executable does.

## Qt Content Browser and gameplay control icons

The authoritative editable source for runtime Asset Browser/playback artwork is **`engine/northstarcpp/resources/sharedAssets/icons/`**, not the sibling application-icon directory:

- `icons/assetBrowser/` contains asset/dictionary/member icons, including `skelFile.png` for skeleton entries and `animFile.png` for animation entries.
- `icons/playIcons/` contains Play, Pause, Resume, Stop and Eject state artwork.
- `tools/pack_nsp.py` discovers source PNGs and builds an RCC binary within the shared NSP.

The root `resources/icons/assetBrowser/` may contain old or compatibility artwork; do not edit it assuming the Qt Editor will use those images. For packaging and runtime icon URLs see [NSP UI Resources](../ui/NSP_UI_RESOURCES.md). The Qt Content Browser is embedded in the Qt Editor; see [Editor Workspace](../editor/EDITOR_WORKSPACE.md).

## Acceptance and verification

After changing Windows icons, rebuild the affected executable and run `northstarcpp_logo_resources` or other icon-specific registered CTest cases, checking their actual configured target names. After changing NSP artwork, rebuild `northstarcpp_shared_nsp` and test `northstarcpp_qt_nsp_icons`. Use the same build tree for the test and the product under test.

```powershell
cmake --build out/build --target northstarcpp_shared_nsp
ctest --test-dir out/build -R "northstarcpp_(logo_resources|qt_nsp_icons)" --output-on-failure
```

A test definition is not evidence of a current successful run; release packaging and clean-machine acceptance are tracked separately in [Current Status](../CURRENT_STATUS.md).
