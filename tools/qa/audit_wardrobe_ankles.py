"""Discrete, geometry-only compatibility audit of actual posed YDD pieces.
An authored pants/boot overlap is not automatically a clipping defect.
Never use these results to admit or reject outfits without visual clearance.
"""
from pathlib import Path
import json
from tools.qa.audit_wardrobe_animated import read_pose
from tools.qa.wardrobe_geometry import Grid,bounds,overlap,triangle_intersection
from tools.qa.cook_character_wardrobe import ROOT

def main():
    out=ROOT/"out/qa/character_wardrobe"
    source=out/"v9_ankle"
    pants=["female_punk_01_lowerbody","female_streetworn_01_lowerbody","female_corporate_01_lowerbody"]
    footwear=["female_streetworn_01_footwear","female_corporate_01_footwear","female_urban_01_footwear"]
    def tris(name,clip):
        return [tuple(v[:3] for v in tri) for values in read_pose(source/(name+"_"+clip+"_0.bin")).values() for tri in values]
    rows=[]
    for clip in ("idle","walk","run"):
        for shoe in footwear:
            outer=tris(shoe,clip)
            grid=Grid(outer);outer_box=bounds([v for t in outer for v in t])
            for pant in pants:
                inner=tris(pant,clip)
                tested=hits=affected=0
                for t in inner:
                    b=bounds(t)
                    if not overlap(b,outer_box):continue
                    count=0
                    for i in grid.query(b):
                        tested+=1
                        count+=triangle_intersection(t,grid.tris[i])
                    hits+=count;affected+=bool(count)
                row=dict(clip=clip,pants=pant,footwear=shoe,tested_pairs=tested,strict_intersections=hits,affected_pants_triangles=affected)
                rows.append(row);print(row,flush=True)
    report=dict(schema="northstar.wardrobe.ankle.audit.v1",sample_phases=[.17],
        combinations=9,poses_per_combination=3,rows=rows,visual_clearance=False,continuous_collision=False,
        note="Strict triangle crossing at a sampled pose. Intentional overlap is possible; no automatic admission or rejection.")
    (out/"v9_ankle_report.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf8")
    print("ANKLE_COMPATIBILITY_AUDIT_PASS",len(rows))
if __name__=="__main__":main()
