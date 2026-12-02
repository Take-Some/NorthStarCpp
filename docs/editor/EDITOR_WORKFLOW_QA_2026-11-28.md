# NorthStarCpp — Editor Workflow QA (2026-11-28)

## Scope and environment

**Tested:** focused Qt editor workflows on Windows, using the canonical `out/build` tree in **Release** configuration. The final regression verification run finished at **2026-11-28 09:37:59 MSK (06:37:59 UTC)**. This is dated evidence for the work below, not a full-engine, clean-build, release-packaging or Unreal Editor parity acceptance.

The final regression build used the existing build-tree lock and successfully built `northstarcpp_editor_qt`, `northstarcpp_viewport_frame_stages_smoke` and `northstarcpp_inspector_scroll_smoke`. Its recorded command was:

```text
cmake --build out/build --config Release --target northstarcpp_viewport_frame_stages_smoke northstarcpp_inspector_scroll_smoke northstarcpp_editor_qt --parallel 4
```

Maintained workflow references: [Qt Editor Workspace](EDITOR_WORKSPACE.md) and [Qt Content Browser](QT_CONTENT_BROWSER.md). Test registration and platform watchdogs are in [the engine CMake configuration](../../engine/northstarcpp/CMakeLists.txt).

## Implemented and exercised changes

- **Viewport preview:** Game View (`G`) hides editing aids, including unbound character markers, without replacing the selected draw mode or losing individual Show preferences. Realtime (`Ctrl+R`) updates the native preview without entering gameplay. Both shortcuts are scoped to the viewport. The Realtime preference persists; Game View is transient. Hidden handles cannot continue a transform.
- **Content Drawer:** Dock in Layout transfers the selected asset source, folder, query, type, collection, sort order and current selection. Restoration survives asynchronous catalog indexing; later user navigation or selection takes precedence. Empty-root refresh completes as an empty ready catalog. Find Actor Asset has the default `Ctrl+B` binding and the existing play-mode guard.
- **World Outliner:** multi-actor reparenting validates the whole move, preserves selected parent/child relationships, and applies one undoable transaction. Self/descendant targets and requests queued against an outdated scene are rejected.
- **Saved layouts:** corrupt Qt layout data is rejected during preflight, before changing the active docks, immersive state or Previous Layout entry.
- **Details navigation:** Go to Group now restores the horizontal origin and brings the requested heading into view. The [inspector regression](../../tests/qt_inspector_scroll_smoke.cpp) uses a 320-pixel dock with real horizontal overflow, checks that the heading and property labels remain visible, and confirms that wide fields can still be reached by scrolling.
- **Visibility preparation:** the resolved camera near plane reaches the culling stage. The yaw/pitch broad phase is skipped for rolled cameras or nonfinite roll values, so it cannot incorrectly reject geometry using an incompatible frustum; editor/runtime classification remains intact. The [frame-stage regression](../../tests/viewport_frame_stages_smoke.cpp) covers both roll directions, infinity/NaN, and a smaller near plane. The authoring stress fixture now supplies a valid positive near clip, with invalid-camera fail-open behavior checked separately.
- **QA diagnostics and isolation:** authoring failures retain their actual assertion text instead of being overwritten by asynchronous Content Browser status updates. GPU and mouse-look smoke modes use isolated settings.

## Focused test results

**Ten distinct CTest gates recorded PASS across separate invocations.** The table identifies the successful run for each gate; it does not claim that all ten were rerun together on the final regression executable. Durations are the individual test times printed by CTest.

| CTest gate | Successful run | Result | Seconds |
| --- | --- | --- | ---: |
| `northstarcpp_editor_outliner_reparent` | Round 4 | PASS | 0.00 |
| `northstarcpp_qt_command_search` | Round 4 | PASS | 0.16 |
| `northstarcpp_qt_editor_gizmo` | Round 4 | PASS | 0.21 |
| `northstarcpp_editor_content_browser_tabs_qt` | Round 4 | PASS | 7.27 |
| `northstarcpp_qt_editor_mouse_look` | Round 4 | PASS | 9.63 |
| `northstarcpp_qt_editor_authoring` | Authoring retry | PASS | 43.75 |
| `northstarcpp_inspector_scroll_components` | Final visual retry | PASS | 0.15 |
| `northstarcpp_qt_editor_gpu_surface` | Final visual retry | PASS | 47.50 |
| `northstarcpp_viewport_frame_stages` | Final visual retry | PASS | 0.01 |
| `northstarcpp_inspector_layout_qt` | Final visual retry | PASS | 6.52 |

The final four-test invocation passed **4/4**, taking **54.19 seconds** in total. On Windows, `QtEditorWindow::runGpuSmoke` first calls the complete `runSmoke` authoring suite, then runs the proxy-image Game View marker pixel regression, followed by the native submission, camera and realtime checks. Thus the final GPU gate also reran the shared authoring checks on the rebuilt editor.

### Authoring watchdog evidence

Round 4 passed eight of nine selected tests; the standalone authoring process exceeded its previous 40-second watchdog. A direct `northstarcpp_editor_qt.exe --smoke` run subsequently exited successfully in **43.576 seconds**. After changing the Windows watchdog to **60 seconds**, the CTest command exited successfully in **43.772 seconds** (CTest reports 43.75 seconds for the test itself). The **non-Windows watchdog remains 40 seconds**. This records a measured process-budget correction, not a removal of the authoring checks.

## Native capture and visual limitation

**Native desktop visual acceptance remains unverified.** Earlier captures confirmed the corrected Details label placement but did not establish native viewport image fidelity. A later desktop-composition capture process exited 0 at **09:45:10.585 MSK (06:45:10.585 UTC)**, but review showed that the editor was not the captured foreground window. That image was rejected; the PNG and local transfer copies were deleted, and no image from that attempt was uploaded. Qt's `isActiveWindow()` check was insufficient.

**Tested safe refusal:** the guarded capture-only editor rebuild passed at **09:50:35.593 MSK (06:50:35.593 UTC)**. The subsequent capture attempt returned **exit 19** at **09:50:45.824 MSK (06:50:45.824 UTC)** with an explicit foreground-refusal diagnostic and **no PNG saved** (`output_exists=false`). The recorded state is `verified_foreground_refusal`. This verifies refusal when the editor is not the foreground window; **native desktop visual acceptance remains unverified**.

The local evidence directory is `.northstarcpp/qa/editor-workflow-20261128/`. Primary records are `status-round4.json`, `editor_regressions_round4.log`, `status-final.json`, `authoring_timing.log`, `status-authoring-gate.json`, `authoring_ctest.log`, `status-visual-retry.json`, `build_editor_visual_retry.log`, `editor_regressions_visual_retry.log`, `capture_workspace_visual.log`, `status-capture-composite-retry.json`, `status-capture-foreground-guard.json`, `build_editor_foreground_guard.log` and `verify_capture_foreground_guard.log`. These are local run artifacts rather than a portable release package.

## Build-cache limitation

**Known issue:** the shared build tree experienced dependency-log corruption and concurrent builds outside the recorded editor command. Before the final regression build, locked `ninja -t recompact` returned 0 and the dependency-log scan found **zero invalid path-ID checksums**. After that build it found **one mismatch**, with no truncated record. An earlier round had **33 mismatches**.

A separate read-only comparison established additional navigation, gameplay-framework and player-blueprint smoke compilations/links during the locked Round 4 editor build. Their new `.ninja_log` entries and output timestamps fell inside that build interval, while the targets were absent from its output and outside the dependency closure of its two requested targets. This establishes contention in the shared tree; it does not identify the launcher or prove which individual write caused corruption.

A subsequent capture-only editor rebuild failed to link `physics_jolt.dll` with Permission denied. Read-only process and module snapshots found no current holder after the failure; no process was killed. The retry build succeeded at **09:44:59.513 MSK (06:44:59.513 UTC)**. The earlier transient cause was not attributed.

The successful focused results remain recorded above, but incremental-cache reliability and isolated clean-build acceptance are unresolved. Metadata backups were retained. No global toolchain upgrade was performed.

## Documentation validation

The documentation audit now handles sibling `Projects` paths while retaining their catalog coverage and the existing template/migration exceptions. The capability registry and generated capability page validate, and the generated documentation index is refreshed for this report.

**Known baseline failures:** the full `python -B tools/docs_audit.py --check` audit still reports seven uncategorized root documents, five obsolete project-link occurrences across four older documents, and one repeated paragraph between the ActionRPG migration and original-project READMEs. These unrelated contents were preserved. The maintained editor guides and generated capability page passed their focused heading/link checks; no capability implementation or verification status was promoted by this QA report.
