#!/usr/bin/env python3
"""Cook isolated fitting candidates; never admit on reduced collision count."""
import json,hashlib,sys
from tools.qa.wardrobe_geometry import unpack,cross,sub,dot
from pathlib import Path
from tools.qa import cook_character_wardrobe as w
from tools.qa.wardrobe_fitting import fit
from tools.qa.wardrobe_geometry import collision,body_mask
def main():
 constrained="--constrained" in sys.argv
 j=json.loads((w.SH/'characters/wardrobe/repository.json').read_text('utf8'))
 items={i['id']:i for i in j['items']};rows=[]
 for x in j['upperBundles']:
  if not x['candidate']:continue
  b,r,ip=w.read(items[x['inner']]['model']);ob,orr,op=w.read(items[x['outer']]['model'])
  assert b==ob and w.rig_signature(r)==w.rig_signature(orr)
  base=w.read(x['model'])[2];hands=[p for p in base if p[0].startswith('hands')]
  before=collision(ip,op);assert before==x['collision']
  previous=w.SH/'characters/wardrobe/FittingQA'/('fit_'+x['inner']+'__'+x['outer']+'.ydd')
  warm=[p for p in w.read(previous.relative_to(w.SH).as_posix())[2] if p[0].startswith('jacket')] if constrained and previous.is_file() else None
  fitted,report=fit(ip,op,before,iterations=4,constrained=constrained,warm_start=warm)
  improved=report['after']['intersectionPairs']<before['intersectionPairs']
  row=dict(original=x['model'],inner=x['inner'],outer=x['outer'],fitting=report,candidate=True,automaticAdmission=False)
  if improved and constrained:
   minimum=1.;faces=0
   for a,fitted_part in zip(op,fitted):
    av,ai=unpack(a);bv,bi=unpack(fitted_part);assert ai==bi
    assert a[-1][a[2]*32:]==fitted_part[-1][fitted_part[2]*32:]
    for i in range(a[2]):assert a[-1][i*32+24:i*32+32]==fitted_part[-1][i*32+24:i*32+32]
    for ids in ai:
     u,v,z=(av[i][:3] for i in ids);p,q,r2=(bv[i][:3] for i in ids)
     n=cross(sub(v,u),sub(z,u));n2=cross(sub(q,p),sub(r2,p))
     if dot(n,n)>1.e-18:
      ratio=dot(n,n2)/dot(n,n);assert ratio>=.20-1.e-8
      minimum=min(minimum,ratio);faces+=1
   row['integrity']=dict(faces=faces,orientationReversals=0,minProjectedAreaRatio=minimum,uvSkinIndicesPreserved=True)
  if improved:
   id=('safe_fit_' if constrained else 'fit_')+x['inner']+'__'+x['outer']
   asset=w.emit(id,'ConstrainedQA' if constrained else 'FittingQA',hands+ip+fitted,b,r,[x['model']],candidate=True)
   row['fitted']=asset
   row['bodyMasks']=body_mask(hands,ip+fitted)
  rows.append(row)
  print('FIT_RESULT',x['inner'],x['outer'],before['intersectionPairs'],report['after']['intersectionPairs'],report['maxOffsetM'],flush=True)
 report=dict(schema='northstar.wardrobe.fitting.qa.v2' if constrained else 'northstar.wardrobe.fitting.qa.v1',sourceCatalogSHA256=hashlib.sha256((w.SH/'characters/wardrobe/repository.json').read_bytes()).hexdigest(),rows=rows,automaticAdmission=False)
 w.save('characters/wardrobe/constrained_fitting_qa.json' if constrained else 'characters/wardrobe/fitting_qa.json',(json.dumps(report,indent=2)+'\n').encode())
 print('FITTING_QA_PASS',len(rows),sum('fitted' in row for row in rows),sum(row['fitting']['before']['intersectionPairs'] for row in rows),sum(row['fitting']['after']['intersectionPairs'] for row in rows))
if __name__=='__main__':main()
