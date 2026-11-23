# Editor VFS Session Manager — 2026-11-18

## Problem and scope

Repeated `[engine.assets] mounted NSP ...` reports during Qt Editor preview generation previously came from fresh `AssetStore` instances created by independent thumbnail/material/prefab operations. The Directory VFS provider rejects duplicate mount keys inside **one** store, but independent contexts each read the NSP index. Suppressing logging would not remove this work.

`modules/editor/editor_vfs_session_manager.hpp` provides one thread-safe registry for editor previews, indexed by (scope, canonical root, canonical shared root). `Scope::content` uses the content override tier; `Scope::project` uses the project and project/assets overlays. Paths are weakly canonicalized, Windows keys are case-folded. A failed provider mount is not cached.

## Lifetime and synchronization

- `acquire_content` and `acquire_project` return `std::shared_ptr<AssetStore>` leases. Equal keys share the same mounted VFS context even across QtConcurrent workers.
- The manager serializes first acquisition to prevent duplicate concurrent context creation. Readers do **not** hold the registry lock. `AssetStore` uses its existing mutexes for provider calls.
- Up to eight registry entries are retained as warm sessions. Least-recently-used, unleased entries are evicted first. Active leases may temporarily exceed the cap. `clear_idle()` releases currently unused contexts.
- `invalidate(scope,root)` removes matching registry entries for future requests without invalidating objects held by in-flight consumers. This is important after a project refresh or NSP repack. Explicit invalidation is required when the physical contents of a previously opened archive change.
- This registry **does not** silently share mutable VFS overlays with gameplay/scene-streaming instances. Their contexts remain isolated by design.

## Diagnostics

`AssetStore::mount_stats()` reports successful mount/unmount calls for a specific provider context.
`AssetStore::process_mount_stats()` reports successful calls made by all AssetStores in the host. Both provide `nsp_mounts` as an exact subset of `archive_mounts`; FAT/DB archives are counted under `archive_mounts` only.

`EditorVfsSessionManager::stats()` reports registry `created`, `reused`, `invalidated`, `evicted`, `failed`, `active`, `cached`, cumulative registry-owned mounts, and host-wide process mounts. The manager logs `create`, `invalidate`, `clear_idle`, and reuse counters at power-of-two milestones to avoid per-thumbnail log spam. Host NSP messages include `store_id`.

These counters report **operations**, not opening-duration savings or archive file-handle counts. Performance gains must be measured on real scenes.

## Migrated consumers

- Material source and Qt thumbnail workers
- Qt Asset Preview prefab composition
- Win32 Content Browser thumbnail worker
- Qt collision baking and prefab collision editor

Other one-off editor/host stores still exist (for example, icon bootstrap and some scene/viewport paths) and are not automatically included in registry-owned counters. They are included in host-wide counters.

## QA

`northstarcpp_editor_vfs_sessions` tests normalized roots, cache hits, multithreaded reuse, project/content scope isolation, project/assets precedence, safe invalidation of active leases, explicit idle cleanup, and real mount counters.

`northstarcpp_editor_asset_thumbnails` and `northstarcpp_editor_asset_pipeline` cover material/texture integration.

## Operational caveats

Windows can reject in-place NSP replacement with `WinError 5` even with share-delete enabled. The build now uses immutable, content-addressed NSP versions with an atomically updated `northstar_shared.active` pointer. `EditorVfsSessionManager` checks active-pack metadata on acquisitions (up to four times per second), invalidating old cached contexts without interrupting active leases. The separate design and validation report is `docs/assets/NSP_VERSIONED_HOT_SWAP_2026-11-19.md`. Old processes and GPU-bound resources still need explicit lifecycle handling. Full live-scene frame-time benchmarking remains outstanding.
