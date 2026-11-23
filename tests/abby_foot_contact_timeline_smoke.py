#!/usr/bin/env python3
"""Validate YCD-keyed foot-contact sidecars against actual imported frames.

Foot-contact values are initial authoring estimates; this is a structural
and timing check, NOT a visual/physical proof of zero foot sliding.
"""
from __future__ import annotations
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zlib

ROOT = Path(__file__).resolve().parents[1]
DIRECTORY = ROOT / "engine/northstarcpp/resources/sharedAssets/characters/abby/animations"
LIBRARY = ET.parse(DIRECTORY / "animations.xml").getroot()
SIDE = ET.parse(DIRECTORY / "mm-explore.ycd.contacts.xml").getroot()
assert SIDE.tag == "FootContacts" and SIDE.attrib["version"] == "1"
source = (DIRECTORY / "mm-explore.ycd").read_bytes()
assert source[:4] == b"NEF8"
size = struct.unpack_from("<Q", source, 16)[0]
data = memoryview(zlib.decompress(source[-size:], -15))
version, count, table, strings = struct.unpack_from("<IIQQ", data)
assert version in (2, 3)
ycd = {}
for i in range(count):
    offset = table + i * 64
    index = struct.unpack_from("<I", data, offset + 8)[0]
    name = data[strings+index:strings+index+160].tobytes().split(b"\0")[0].decode()
    frames = struct.unpack_from("<I", data, offset + 20)[0]
    seconds, fps = struct.unpack_from("<ff", data, offset + 24)
    ycd[name] = (frames, seconds, fps)

expected = {e.attrib["clip"]:e.attrib for e in LIBRARY.findall("Animation")
            if e.attrib.get("source") == "mm-explore.ycd"}
turns = {name for name,entry in expected.items()
         if entry.get("turnDegrees") is not None}
clip_list = SIDE.findall("Clip")
names = {c.get("name") for c in clip_list}
assert len(names) == len(clip_list)
assert len(turns) == 14 and turns.issubset(names)
# At least the calibrated forward+diagonal clip families must be tracked.
for gait in ("walk","run"):
    for direction in ("fw","fw-45l","fw-45r"):
        assert f"abby-mm-explore-{gait}-loop-{direction}" in names
assert len(clip_list) >= 20
total = 0
for clip in clip_list:
    name = clip.attrib["name"]
    assert name in expected and name in ycd, name
    frames, seconds, rate = ycd[name]
    assert frames > 10 and 20 <= rate <= 120
    markers = clip.findall("Event")
    assert len(markers) >= 4
    events = [(int(e.attrib["frame"]), e.attrib["chain"],e.attrib["phase"])
              for e in markers]
    assert events == sorted(events, key=lambda e:e[0])
    assert all(0 <= f < frames for f,_,_ in events)
    assert all(chain in {"left","right"} and phase in {"lift","plant"}
               for _,chain,phase in events)
    starts = [e for e in events if e[0] == 0]
    assert set((side,phase) for _,side,phase in starts) == {
        ("left","plant"),("right","plant")}
    turn = expected[name]
    if turn.get("turnDegrees") is not None:
        start_frame = round(float(turn["turnBegin"]) * rate)
        end_frame = round(float(turn["turnEnd"]) * rate)
        assert any(f in range(max(0,start_frame-2),start_frame+3)
                   and phase == "lift" for f,_,phase in events), name
        assert any(f in range(max(0,end_frame-2),end_frame+3)
                   and phase == "plant" for f,_,phase in events), name
    else:
        # Gait loops have measured heel/toe contact windows, not authored
        # turnBegin/turnEnd metadata. Never infer a turn from foot cadence.
        assert any(f>0 and phase=="plant" for f,_,phase in events), name
    total += len(events)

print(f"PASS foot sidecar: {len(clip_list)} genuine YCD clips, "
      f"{total} monotonic, frame-bounded plant/lift markers")
