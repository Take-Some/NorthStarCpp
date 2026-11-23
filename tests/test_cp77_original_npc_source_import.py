#!/usr/bin/env python3
"""Source-correlated tests for NorthStar CP77 humanoid rigs and motion clips."""
from pathlib import Path
import hashlib,json,math,struct,sys,unittest,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import SRC,DEST,decode,trs
from tools.qa.build_cp77_benchmark_npc_roster import OUT,COMMUNITY
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
BASE=ROOT/"out/qa/cp77_npc_source_inventory"
class SourceRigTests(unittest.TestCase):
 def test_three_original_rigs_preserve_all_source_indices_parents_and_bind_poses(self):
  for slug in ("man_base","man_big","woman_base"):
   src=SRC/slug/(slug+".rig.json")
   original=json.loads(src.read_text(encoding="utf8"))["Data"]["RootChunk"]
   joints=decode((DEST/(slug+".ymt")).read_bytes()).findall("./Skeleton/Joint")
   self.assertEqual(len(joints),71)
   for i,node in enumerate(joints):
    name=original["boneNames"][i]["$value"]
    self.assertEqual(node.get("name"),name)
    self.assertEqual(int(node.get("parent_index")),original["boneParentIndexes"][i])
    self.assertEqual(int(node.get("tag")),i)
    expected=trs(original["aPoseLS"][i])
    actual=[float(node.get(k)) for k in ("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")]
    self.assertLess(max(abs(x-y) for x,y in zip(expected,actual)),2e-6)
    self.assertAlmostEqual(sum(x*x for x in actual[3:7]),1.,places=4)
class OriginalMotionTests(unittest.TestCase):
 def test_all_imported_original_motion_clips_keep_frame_counts_and_valid_trs(self):
  original_count=0
  for report in BASE.glob("*.anims.conversion.json"):
   data=json.loads(report.read_text(encoding="utf8"))
   for entry in data:
    self.assertTrue(entry["installed"])
    f=Path(entry["asset"])
    self.assertTrue(f.is_file())
    blob=f.read_bytes()
    self.assertEqual(hashlib.sha256(blob).hexdigest(),entry["native_ycd_sha256"])
    self.assertEqual(blob[:4],b"NEF8")
    c,size=struct.unpack_from("<QQ",blob,16)
    raw=zlib.decompress(blob[-c:],-15)
    self.assertEqual(len(raw),size)
    version,clips,tab,strings,_,payload=struct.unpack_from("<IIQQQQ",raw)
    self.assertEqual((version,clips,tab,strings),(3,1,48,112))
    namepos=112+struct.unpack_from("<I",raw,56)[0]
    name=raw[namepos:raw.index(b"\0",namepos)].decode()
    self.assertEqual(name,entry["name"])
    joints,frames=struct.unpack_from("<II",raw,64)
    self.assertEqual((joints,frames),(71,entry["frames"]))
    start,length=struct.unpack_from("<QQ",raw,88)
    self.assertEqual(length,71*(4+40*frames))
    self.assertEqual(start+length,len(raw))
    self.assertEqual(struct.unpack_from("<71I",raw,start),tuple(range(71)))
    step=max(1,frames//5)
    for frame in range(0,frames,step):
     for joint in (0,2,5,11,17,22,27,30,70):
      sample=struct.unpack_from("<10f",raw,start+284+40*(frame*71+joint))
      self.assertTrue(all(math.isfinite(v) for v in sample))
      self.assertAlmostEqual(sum(x*x for x in sample[3:7]),1.,delta=.02)
    original_count+=1
  self.assertEqual(original_count,9)
 def test_community_roster_is_not_mislabeled_as_live_npcs(self):
  doc=json.loads(OUT.read_text(encoding="utf8"))
  self.assertEqual(doc["npc_count"],35)
  self.assertEqual(len(doc["npcs"]),35)
  self.assertEqual(len({e["name"] for e in doc["npcs"]}),35)
  self.assertEqual(doc["source_workspot_references_total"],36)
  self.assertEqual(doc["source_workspot_references_verified"],35)
  self.assertFalse(doc["original_skeletal_npc_runtime_verified"])
  self.assertEqual(doc["source_sha256"],hashlib.sha256(COMMUNITY.read_bytes()).hexdigest())
if __name__=="__main__":unittest.main(verbosity=2)
