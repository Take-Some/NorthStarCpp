# NorthStar Material Editor — async GPU readback and 256-node QA

## Implemented
- Nonblocking begin/poll capture in QtEditorViewport and MaterialGpuPreview; scheduler polls via 16ms Qt timer.
- D3D12 READBACK heap now survives until GPU fence completion; Map/Copy postponed to read API. Vulkan uses its existing async fence.
- Qt-side atlas of 256 GPU-rendered thumbnails, 160x110 cells, 18,022,400 bytes. The 24MiB LRU cache is retained.
- This atlas packs previously rendered images; it is NOT a batched GPU-side render target. An off-desktop native HWND is still needed.

## Hardware 256-node SSA benchmark (one connected material, single run)
| Metric | D3D12 | Vulkan |
|---|---:|---:|
| SSA nodes | 256 | 256 |
| SSA bytes | 10,586 | 10,586 |
| CPU compile ms | 1.2074 | 2.3179 |
| First draw ms | 502 | 720 |
| CPU submit p50 ms | 16.6426 | 16.6367 |
| CPU submit p95 ms | 17.6509 | 17.9963 |
| Sample GPU frame ms | 3.38832 | 0.236608 |

These are single-run preview-frame metrics, not isolated shader costs or a 256-thumbnail job benchmark.

Additional VSync=0 runs: D3D12 CPU submission p50/p95 0.896/1.1435 ms, GPU sampled frame 0.690432 ms, first draw 397 ms; Vulkan CPU submission p50/p95 15.9358/17.3242 ms, GPU 0.23632 ms, first draw 650 ms. Vulkan remains paced near the display interval despite the environment override; do not treat this as an unlocked-renderer A/B comparison.

## QA
Editor build PASS (after explicitly regenerating CMake/Ninja: the cached build graph omitted the already-listed qt_editor_window_workspace_layout.cpp, causing transient undefined symbols); GPU D3D12/Vulkan Scheduler/atlas/Material Function tests PASS; 256 atlas slot capacity PASS; typed SSA and Qt workflow PASS. Cancellation/restart now explicitly drains a superseded GPU capture fence before resuming the next batch; both provider regression tests PASS.

## Visual parity
The new northstarcpp_material_editor_visual_compare.exe accepts UE53.png NorthStar.png difference.png report.json. No implicit resize; emits pixel MAE, changed fraction, max channel delta and DPI metadata equality.
UE 5.3.2 executable/known screenshot not present in the checked environment; visual parity is not verified.

## Still required
Real headless render-target provider extension for D3D12/Vulkan without HWND; batched GPU-side multi-expression atlas with one readback; multi-run 256 thumbnail captures and p95/p99; side-by-side UE 5.3.2 screenshot QA at matching resolution/DPI.

No commit/push. Unrelated edits preserved.
