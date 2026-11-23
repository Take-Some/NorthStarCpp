#!/usr/bin/env python3
"""Acceptance: clean NorthStar Abby assets and bit-identical channel payloads."""
from __future__ import annotations
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.cook_abby_northstar_channel_cache import (
    BANNED,BANK_ROLES,verify_body
)
from tools.dev.normalize_abby_resource_metadata import scan_assets
from tools.dev.normalize_abby_animation_assets import run as verify_runtime_ycd
from tools.native_rawchannels_to_ycd import unpack

CACHE=ROOT/"out/northstar_import/characters/abby/animations/channel_cache"
SOURCE=ROOT/"out/tlou2_native/abby_original/source_channels_ycd_v4"
PROOF=ROOT/"out/tlou2_native/abby_original/northstar_channel_cook_provenance.json"


def check():
    catalog=json.loads((CACHE/"catalog.json").read_text("utf8"))
    provenance=json.loads(PROOF.read_text("utf8"))
    assert catalog["playable"] is False
    assert catalog["requires_complete_joint_mapping"] is True
    refs=catalog["assets"]
    assert len(refs)==len(provenance["mapping"])
    mapping={
        x["cooked_path"].split("channel_cache/",1)[-1]:x
        for x in provenance["mapping"]
    }
    assert len(mapping)==len(refs)
    total_bytes=0
    for asset in refs:
        relative=asset["path"]
        assert relative in mapping and not BANNED.search(relative)
        target=(CACHE/relative).resolve()
        assert target.is_relative_to(CACHE.resolve())
        raw=target.read_bytes()
        assert hashlib.sha256(raw).hexdigest()==asset["sha256"]
        compressed,tracks,frames,plain=verify_body(raw)
        assert frames==asset["frames"] and tracks==asset["tracks"]
        metadata_len=len(raw)-len(compressed)-64
        meta=json.loads(raw[64:64+metadata_len])
        assert meta["playable"] is False
        assert meta["joint_binding"]=="unresolved"
        assert meta["logical_path"].endswith(relative)
        assert not BANNED.search(json.dumps(meta,ensure_ascii=False))
        assert "original_clip" not in meta and "source" not in meta
        prov=mapping[relative]
        old=SOURCE/Path(prov["original_bank"]).stem/Path(relative).name
        input_data=old.read_bytes()
        assert hashlib.sha256(input_data).hexdigest()==prov["input_v4_sha256"]
        # Original anonymous channel hashes and Q/T/S samples are untouched.
        assert input_data[-struct.unpack_from("<Q",input_data,16)[0]:]==compressed
        assert hashlib.sha256(raw).hexdigest()==prov["output_v4_sha256"]
        total_bytes+=len(raw)
    scanned,issues=scan_assets()
    assert scanned>=9 and not issues,issues
    # Negative control: a future source-name leak MUST be rejected by the
    # same validator used before shipping NorthStar distributions.
    import tempfile
    from tools.dev import normalize_abby_resource_metadata as namespace_gate
    with tempfile.TemporaryDirectory(prefix="northstar-import-gate-") as tmp:
        old=namespace_gate.ASSETS
        try:
            namespace_gate.ASSETS=Path(tmp)
            invalid=Path(tmp)/"source_record.json"
            invalid.write_text(
                '{"source":"actor97/example.pak"}',encoding="utf8")
            _,detected=namespace_gate.scan_assets()
            assert detected and detected[0][1].startswith("loose"),detected
            invalid.write_text(
                '{"content_kind":"northstar.animation"}',encoding="utf8")
            _,detected=namespace_gate.scan_assets()
            assert not detected,detected
        finally:
            namespace_gate.ASSETS=old
    # Idempotent: fully normalized YCD has no further changes.
    runtime=verify_runtime_ycd()
    assert len(runtime["entries"])==259
    print(json.dumps({
        "result":"PASS",
        "validated_cooked_source_channel_files":len(refs),
        "bytes":total_bytes,
        "source_body_identical":True,
        "runtime_abby_metadata_files_audited":scanned,
        "runtime_source_reference_leaks":0,
        "runtime_playable_ycd_entries":len(runtime["entries"]),
        "nonplayable_archive_never_promoted":True
    }))
    return 0


if __name__=="__main__":
    raise SystemExit(check())
