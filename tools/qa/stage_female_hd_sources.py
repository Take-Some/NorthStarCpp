from pathlib import Path
import shutil
root=Path(r'C:\Users\Kayla\Documents\NorthStar\NorthStarCpp')
src=Path(r'C:\Users\Kayla\Documents\NorthStar\TMP\HighResFemale')
dst=root/'engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01/source/high_definition'
for kind in ('models','textures','material_source'):(dst/kind).mkdir(parents=True,exist_ok=True)
models=list((src/'raw').glob('*.glb'))
maps=[p for p in (src/'raw'/'exported').glob('*.png') if p.name!='face_nxyz_test.png']
extra=list(src.glob('*.mlsetup.json'))+list(src.glob('*.mltemplate.json'))
for files,folder in ((models,'models'),(maps,'textures'),(extra,'material_source')):
 for f in files:shutil.copy2(f,dst/folder/f.name)
print('STAGED',len(models),len(maps),len(extra))
