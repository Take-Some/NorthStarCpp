from pathlib import Path
import sys,subprocess
sys.path.insert(0,r'C:\Users\Kayla\Documents\NorthStar\NorthStarCpp')
from tools.qa.build_native_female_character import read_glb,accessor
var=Path(r'C:\Users\Kayla\Documents\NorthStar\NorthStarCpp\engine\northstarcpp\resources\sharedAssets\characters\humanoid\variants\female_urban_01')
src=var/'source/hair/hair_albedo.png'
raw=Path(r'C:\Users\Kayla\Documents\NorthStar\TMP\FemaleUrbanHD\hair_rgba.bin')
mag=Path(r'C:\Users\Kayla\Documents\NorthStar\Tools\toolbelt\third_party\imagemagick\bin\magick.exe')
subprocess.run([str(mag),str(src),'-depth','8','RGBA:'+str(raw)],check=True,timeout=35)
data=raw.read_bytes();assert len(data)==1024*1024*4,len(data)
glb,_=read_glb(var/'source/hair/modern_bob.glb')
p=glb['meshes'][0]['primitives'][0]
_,blob=read_glb(var/'source/hair/modern_bob.glb')
idx=[i[0] for i in accessor(glb,blob,p['indices'])]
for key in ('TEXCOORD_0','TEXCOORD_1'):
 uvs=accessor(glb,blob,p['attributes'][key])
 print(key,'UV sample range',tuple((round(min(uv[j] for uv in uvs),2),round(max(uv[j] for uv in uvs),2)) for j in range(2)))
 for invert in (False,True):
  good=covered=0
  for i in range(0,len(idx),3):
   a,b,c=[uvs[j] for j in idx[i:i+3]]
   for weights in ((.6,.2,.2),(.2,.6,.2),(.2,.2,.6),(.333,.333,.334)):
    u=sum(uv[0]*w for uv,w in zip((a,b,c),weights))%1
    v=sum(uv[1]*w for uv,w in zip((a,b,c),weights))%1
    if invert:v=1-v
    ix=min(1023,int(u*1024));iy=min(1023,int(v*1024))
    alpha=data[(iy*1024+ix)*4+3]
    good+=alpha>=51
    covered+=1
  print('  flipV',invert,'samples',covered,'visible',good,'ratio',round(good/covered,3))
