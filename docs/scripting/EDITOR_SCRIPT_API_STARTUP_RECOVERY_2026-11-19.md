# NorthStarCpp — Editor / V8 API startup recovery

Date: 2026-11-19. Scope: local development build, not packaged distribution.

## Observed failure and evidence

The local crash reporter recorded repeated `0xC0000005` native access
violations for **northstarcpp_editor_qt_api_qa.exe** (experimental temporary
QA executable), including a dump at 2026-11-18 21:15:33 UTC.
The corresponding QtEditor .log file was 0 bytes because this QA process
failed before normal structured startup logging was ready.

By contrast, `northstarcpp_editor_qt.exe` produced startup
`phase=summary status=READY` and the existing Player scene ran through
`phase=frame.first status=PASS` and eventually exited with code 0.

Before the recovery, the QA linker warned that copies of the inline
`EditorVfsSessionManager::instance()` static-local object in separately
compiled translation units had different section sizes. This strongly
suggested that concurrent edits to a shared VFS header produced **mixed
binary layouts / an inconsistent build graph**. The minidump's exception
address was in a native module, but a fully symbolized stack was not
available: the precise faulting instruction therefore remains unproven.
Do not treat the old QA artifact as a validated Editor build.

During repair, an intermediate NSP reader change left
`nsp_archive.cpp` using a path/ifstream constructor on a Windows
`unique_ptr<void, NativeHandleCloser>`; this initially prevented a clean
rebuild. The Windows `CreateFileW`/FILE_SHARE_DELETE implementation
subsequently became consistent and compiled successfully.

## Changes made

1. Rebuilt all relevant VFS, Content Browser, Qt Editor, Script Console and
   Player sources through the configured Ninja target. The final full
   `northstarcpp_editor_qt.exe` link **succeeded**.
2. Changed `QtEditorScriptConsole` to create its worker `QThread`
   **only on first Run**, instead of during `QtEditorWindow` startup.
   `Reset Context` before first Run now returns without creating V8.
   Startup and routine asset/editor interactions do not require a background
   scripting thread. Added a GUI smoke assertion for lazy startup.
3. Removed a duplicate `entity` declaration in
   `window_vehicle_runtime.inc` inside
   `engine.vehicle.seats.release` that was blocking both Player and
   Qt Editor compilation. Behavior and checks otherwise unchanged.
4. Deleted only the stale, privately generated
   `out/build/northstarcpp_editor_qt_api_qa.exe` temporary test artifact.
   The normal editor executable was rebuilt and retained.
5. Built missing geometry override DLL test fixtures to restore the
   independent `northstarcpp_player_provider_inspection` regression.
   The earlier test failure was caused by the fixtures not being built,
   not by a failed provider negotiation.

## Verification (local)

- `ninja -C out/build -j 2 northstarcpp_editor_qt`: **PASS** on the
  completed repair, including linked Player and normal Editor EXEs.
- `northstarcpp_editor_script_console`: **PASS**, actual Qt V8 script
  execution, editor read grant, scoped rename and Undo/Redo.
- `northstarcpp_qt_editor_authoring`: **PASS**, including the default
  permission policy and lazy scripting worker check.
- `northstarcpp_editor_vfs_sessions`: **PASS**.
- `northstarcpp_nsp_verify`: **PASS**.
- `northstarcpp_scripting_abi`: **PASS**.
- `northstarcpp_player_provider_inspection`: **PASS** after fixtures built.
- The standalone Engine API/QtCore CTest suite previously passed 5/5;
  its status is independent of the Editor executable.

Actual new Qt logs show both
`engine.editor.reflection.components` and `engine.editor.scene`
published and Script Console operations succeeding with provider `V8`
and granular permission changes recorded. No fresh crash report was
produced during the passing smoke tests.

## Risk containment and next actions

- Workspaces in this repository were being changed concurrently while
  builds were running, including source and generated asset archives.
  Rebuild from a stable source snapshot and serialize build/publish jobs
  for production QA. Do not load a temporary QA executable linked from
  old/new object layouts.
- Keep `dist` unchanged until installation and cold-start acceptance.
- Hot-unload of external DLL/SO, external native callbacks with unbounded
  execution and full Editor Commands ACL coverage remain incomplete.
- A Windows minidump debugger with symbol files would be necessary to
  attribute the exact old `0xC0000005` instruction with certainty.

No commit, push or production `dist` replacement was performed.
