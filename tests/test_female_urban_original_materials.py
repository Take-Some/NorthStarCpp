"""Regression checks for the imported RED4 female base-body material appearance."""
import json
from pathlib import Path
import struct
import unittest
from xml.etree import ElementTree as ET
import zlib
ROOT=Path(__file__).resolve().parents[1]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
VAR=SHARED/"characters/humanoid/variants/female_urban_01"
MATERIAL_REF="characters/humanoid/variants/female_urban_01/materials/urban.ymat@"
TEXTURE_REF="characters/humanoid/variants/female_urban_01/textures/body_source.ytd@"

class FemaleUrbanOriginalMaterialsTest(unittest.TestCase):
    def test_authentic_skin_provenance(self):
        report=json.loads((VAR/"source/original_01_ca_pale/appearance_audit.json").read_text(encoding="utf-8"))
        self.assertEqual(report["original_mesh"],
                         "base/characters/common/base_bodies/woman_average/t0_000_wa_base__full_lc.mesh")
        self.assertEqual(report["original_appearance"],"01_ca_pale")
        self.assertEqual(report["original_chunk_materials"],["01_ca_pale"]*11)
        self.assertTrue(report["provenance_verified"])
        self.assertEqual(len(report["material_instance_chain"]),3)
        self.assertEqual(set(report["original_texture_depot_refs"]),
                         {"albedo","normal","roughness"})
        originals=VAR/"source/original_01_ca_pale"
        for filename in ("original_base.mesh","female_01_ca_pale.mi",
                         "default_female_body_01_ca_pale.mi",
                         "default_body_01_ca_pale.mi",
                         "albedo.png","normal_xy.png",
                         "roughness_metallic_packed.png",
                         "normal_xyz.png","roughness_r.png",
                         "source_appearance.json"):
            with self.subTest(filename=filename):
                self.assertTrue((originals/filename).is_file(),filename)

    def test_materials_bind_three_correct_native_maps(self):
        lib=ET.parse(VAR/"materials/body_source.ymat.xml").getroot()
        self.assertEqual(lib.tag,"YmatMaterialLibrary")
        bindings={}
        for material in lib.findall("Material"):
            materials={x.get("slot"):x.get("ref") for x in material.findall("Textures/Texture")}
            bindings[material.get("name")]=materials
            self.assertEqual(materials,{
                "base_color":TEXTURE_REF+"body_albedo",
                "normal":TEXTURE_REF+"body_normal",
                "roughness":TEXTURE_REF+"body_roughness"})
        self.assertEqual(set(bindings),
                         {"01_ca_pale","skin","jacket","pants","boots"})
        ym=(VAR/"materials/body_source.ymat").read_bytes()
        yt=(VAR/"textures/body_source.ytd").read_bytes()
        self.assertEqual((ym[:4],struct.unpack_from("<H",ym,8)[0]),(b"NEF8",4))
        self.assertEqual((yt[:4],yt[6]),(b"NEF8",1))
        self.assertEqual(struct.unpack_from("<Q",ym,40)[0],5)
        self.assertEqual(struct.unpack_from("<I",yt,12)[0],3)
        for f in ("albedo.png","normal_xy.png","roughness_metallic_packed.png",
                  "normal_xyz.png","roughness_r.png"):
            source=(VAR/"source/original_01_ca_pale"/f).read_bytes()
            self.assertEqual(source[:8],bytes.fromhex("89504e470d0a1a0a"))
            self.assertEqual(struct.unpack_from(">II",source,16),(1024,1024))
            self.assertEqual(source[25],6)

    def test_native_ydd_sections_preserve_appearance(self):
        packed=(VAR/"models/female_body_base.ydd").read_bytes()
        compressed,length=struct.unpack_from("<QQ",packed,16)
        body=zlib.decompress(packed[-compressed:],-15)
        self.assertEqual(len(body),length)
        strings=struct.unpack_from("<Q",body,16)[0]
        payload=struct.unpack_from("<Q",body,32)[0]
        count=struct.unpack_from("<I",body,payload)[0]
        self.assertEqual(count,12)
        cursor=payload+72
        refs=[]
        vertices=triangles=0
        for section in range(count):
            _,material,nv,ni=struct.unpack_from("<4I",body,cursor)
            self.assertEqual(struct.unpack_from("<II",body,cursor+40),(1,48))
            name=body[strings+material:body.index(bytes([0]),strings+material)].decode("utf-8")
            refs.append(name)
            self.assertTrue(name.startswith(MATERIAL_REF), (section,name))
            vertices+=nv
            triangles+=ni//3
            cursor+=48+nv*80+ni*4
        self.assertEqual(cursor,len(body))
        self.assertEqual((vertices,triangles),(7684,12784))
        legacy={x[len(MATERIAL_REF):] for x in refs}
        self.assertEqual(legacy,{"skin","jacket","pants","boots"})
        self.assertEqual(len(refs),12)

if __name__=="__main__":
    unittest.main()
