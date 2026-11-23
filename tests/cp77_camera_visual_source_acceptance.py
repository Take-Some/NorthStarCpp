#!/usr/bin/env python3
"""No-GPU regression checks for CP77 source marker and image acceptance rules."""
from __future__ import annotations
import json
import math
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.qa.cp77_camera_registration import (ORIGIN_RED,probe,registered_pose,
                                               rotate,multiply)
from tools.qa.compare_cp77_benchmark_frames import decode_png,metrics
from tools.decode_cp77_benchmark_simd_camera import pose,parse,run

def png(path, width, height, rgb):
    assert len(rgb)==width*height*3
    raw=b"".join(b"\0"+rgb[y*width*3:(y+1)*width*3] for y in range(height))
    def chunk(label,data):
        return (struct.pack(">I",len(data))+label+data+
                struct.pack(">I",zlib.crc32(label+data)&0xffffffff))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+
                     chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,2,0,0,0))+
                     chunk(b"IDAT",zlib.compress(raw))+chunk(b"IEND",b""))

class CameraRegistrationTests(unittest.TestCase):
    def test_identity_registration_matches_world_origin(self):
        marker={"red4_position_xyz":list(ORIGIN_RED),
                "red4_quaternion_xyzw":[0.,0.,0.,1.]}
        ns,q=registered_pose(marker,(0.,0.,0.,1.),(2.,3.,4.))
        self.assertTrue(all(abs(a-b)<1e-6 for a,b in zip(ns,(2.,4.,-3.))))
        self.assertEqual(tuple(q),(0.,0.,0.,1.))
    def test_marker_rotation_is_applied_before_axis_remap(self):
        half=math.sqrt(.5)
        marker={"red4_position_xyz":list(ORIGIN_RED),
                "red4_quaternion_xyzw":[0.,0.,half,half]}
        ns,q=registered_pose(marker,(0.,0.,0.,1.),(1.,0.,0.))
        self.assertAlmostEqual(ns[0],0.,places=6)
        self.assertAlmostEqual(ns[1],0.,places=6)
        self.assertAlmostEqual(ns[2],-1.,places=6)
        self.assertAlmostEqual(q[2],half,places=6)
    def test_unrelated_marker_reference_not_transform(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            source=root/"example.json"
            obj={"Header":{"GameVersion":2500},"Data":{"RootChunk":{
                "animOriginMarker":{"nodeRef":{"$type":"NodeRef","$value":"#benchmark_sm_scene"}},
                "transform":{"position":{"X":10,"Y":20,"Z":30},
                             "orientation":{"i":0,"j":0,"k":0,"r":1}}
            }}}
            source.write_text(json.dumps(obj),encoding="utf8")
            self.assertEqual(probe([source])["status"],"UNRESOLVED")
    def test_exact_source_record_only(self):
        with tempfile.TemporaryDirectory() as directory:
            source=Path(directory)/"original.streamingsector.json"
            transform={"position":{"X":-10,"Y":20,"Z":30},
                       "orientation":{"i":0,"j":0,"k":0,"r":1}}
            source.write_text(json.dumps({"Header":{"GameVersion":2500},
                "Data":{"RootChunk":{"$type":"worldStreamingSector",
                "nodeRefs":[{"$type":"NodeRef","$value":
                             "$/03_night_city/benchmark_prefab/#benchmark_sm_scene"}],
                "nodes":[{"Data":{"$type":"worldStaticMarkerNode",
                                  "debugName":{"$value":"benchmark_sm_scene"},
                                  "sourcePrefabHash":"123",
                                  "data":{"Data":{"$type":"scnSceneMarker"}}}}],
                "nodeData":{"Data":[{"nodeIdx":"0","globalNodeId":{"hash":"42"},
                                    "transform":transform}]}}}}),encoding="utf8")
            report=probe([source])
            self.assertEqual(report["status"],"SOURCE_RESOLVED")
            self.assertEqual(report["candidates"][0]["red4_position_xyz"],[-10,20,30])
            self.assertEqual(report["candidates"][0]["world_global_node_id"],"42")
    def test_all_real_simd_samples(self):
        shots,qa=parse()
        self.assertEqual(sum(len(s["track"]["keyframes"]) for s in shots),2100)
        self.assertEqual(len(qa),2)
        self.assertTrue(run(verify_only=True)["verified"])

class PixelFidelityTests(unittest.TestCase):
    def test_png_roundtrip_metrics(self):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/"src.png"
            rgb=(b"\x00\x00\x00"*16+b"\xff\xff\xff"*16)*2
            png(p,8,8,rgb)
            source=decode_png(p)
            self.assertEqual((source[0],source[1]),(8,8))
            result=metrics(source,source,stride=1)
            self.assertEqual(result["mae"],0.)
            self.assertEqual(result["edge_iou"],1.)
            self.assertEqual(result["extra_white_fraction"],0.)
    def test_untextured_white_is_not_parity(self):
        with tempfile.TemporaryDirectory() as directory:
            p=Path(directory)/"src.png";q=Path(directory)/"fallback.png"
            png(p,8,8,b"\x00\x00\x00"*64)
            png(q,8,8,b"\xff\xff\xff"*64)
            m=metrics(decode_png(p),decode_png(q),stride=1)
            self.assertEqual(m["extra_white_fraction"],1.)
            self.assertEqual(m["mae"],1.)

if __name__=="__main__":
    unittest.main(verbosity=2)
