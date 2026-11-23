# NorthStarCpp — immutable NSP publication and Editor VFS hot-swap

## Root cause

On Windows, replacing a live `northstar_shared.nsp` using `os.replace()`
can fail with WinError 5, including when a reader uses a Win32 handle with
`FILE_SHARE_DELETE`. The isolated native test reproduced this. A share mode
alone does not guarantee replaceability on every filesystem/host.

## New publish protocol

The build pipeline now uses `tools/pack_nsp.py --publish-active`.
The NSP writer validates the complete temporary package before exposing it.
It computes SHA-256 of the package and publishes it under an immutable file:

```text
archive/
  northstar_shared.active
  northstar_shared.<20-hex-digest>.nsp
```

`northstar_shared.active` is a one-line ASCII filename, not an NSP. Publication
is an atomic replacement of that tiny pointer, **never** a replacement of the
in-use NSP payload. The marker is validated for the strict
`northstar_shared.[0-9a-f]{20}.nsp` filename format. If publication fails, the
previous pointer remains unchanged. Repacking identical bytes reuses the same
content-addressed file. Best-effort garbage collection retains recent versions
and does not fail a publish if an older, in-use version cannot be removed.

Compatibility: if the active pointer is absent, runtime discovery continues
to mount the legacy `northstar_shared.nsp` at priority -100. If the pointer
exists, legacy baseline and retired versioned baselines are ignored. Normal
add-on .nsp files retain priority -50; project overlays remain 0/+100.

## Session visibility and lifecycle

`AssetStore::mount_runtime_archives()` resolves the pointer for **new**
contexts. Previously mounted contexts retain their immutable version and do
not see data silently change underneath a running read.

`EditorVfsSessionManager` polls the archive directory metadata no more than
four times per second when a consumer acquires a session. It watches the
active pointer and add-on packs, not unpublished/versioned retired files.
On a change, it clears registry-owned cached entries (logging
`action=archive_changed`) while external `shared_ptr` leases keep earlier
contexts alive. A new acquisition uses the newly active package. Thus the
hot-swap transition is lazy and may take up to ~250ms *after a new acquisition*;
there is no forced interruption of in-flight loads or viewport objects.

Neither this manager nor the publication protocol implicitly replaces
already loaded GPU textures/materials or other resources owned by the runtime.
A complete live GPU asset reload remains a separate feature.

## Validation

- `northstarcpp_nsp_publish`: two immutable versions, pointer change, old
  bytes preserved, CRC verification, idempotent publish, unsafe reference
  rejection.
- `northstarcpp_nsp_hot_swap`: real `AssetStore` mounts active v1, then active
  v2, while the old context continues reading v1 (full and range reads).
- `northstarcpp_nsp_vfs`, `northstarcpp_nsp_discovery`,
  `northstarcpp_nsp_verify`: ABI, override priority, discovery and current
  package integrity.
- `northstarcpp_editor_vfs_sessions`: shared context, concurrency, lifetime.
- A separate Qt Editor QA executable was linked to avoid overwriting an
  existing running production .exe. Screenshots:
  `out/build/qa/editor_vfs_hot_swap/qt_editor_preview.png` and
  `out/build/qa/editor_vfs_hot_swap/qt_editor_platform.png`.
  The latter loaded 42 First Person Platform actors and indexed project content.
  The central native GPU viewport is black in QWidget::grab(), so the screenshot
  alone does not prove scene render parity. The separate `--gpu-smoke` run
  on this QA executable exited with code 0.

## Caveats

Do not manually overwrite a content-addressed NSP file. Always publish a
different version and update the active pointer. Other processes holding
`northstar_shared.nsp` from before the migration can continue using their
old content; a process restart is needed to load the new DLL and protocol.

Qt Editor visual acceptance requires actual inspection of the screenshot and
scene materials. GPU/CPU frame-time before/after comparisons in KaylaNightCity
have not yet been collected. The installed distribution should eventually
prune unused immutable packages after staging to avoid oversized bundles.
