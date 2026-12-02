import sys
from pathlib import Path
import json,subprocess
r=Path.cwd(); b=r/'out/build'; e=next(e for e in json.loads((b/'compile_commands.json').read_text(encoding='utf8')) if e['file'].endswith('animation_graph_smoke.cpp'))
old=e['command']; start=old.index(' -o '); cmd=old[:start]+ ' -o male_character_fidelity_smoke.obj -c "'+str(r/'tests/male_character_fidelity_smoke.cpp')+'"'
p=subprocess.run(cmd,cwd=b,capture_output=True,text=True,timeout=40);print('compile',p.returncode,p.stdout,p.stderr[-4000:],flush=True)
if p.returncode==0:
 e=next(e for e in json.loads((b/'compile_commands.json').read_text(encoding='utf8')) if e['file'].replace(chr(92),'/').endswith('/modules/animation/skeleton.cpp'))
 old=e['command']; cmd=old[:old.index(' -o ')]+' -o male_fidelity_skeleton.obj -c "'+str(r/'engine/northstarcpp/modules/animation/skeleton.cpp')+'"'
 p=subprocess.run(cmd,cwd=b,capture_output=True,text=True,timeout=50);print('skeleton compile',p.returncode,p.stderr[-4000:],flush=True)
 if p.returncode:sys.exit(p.returncode)
 a=['C:/msys64/mingw64/bin/c++.exe','-O3','-static','male_character_fidelity_smoke.obj','male_fidelity_skeleton.obj','-o','male_character_fidelity_smoke.exe','lib/libruntime.a','C:/msys64/mingw64/lib/libfreetype.dll.a','C:/msys64/mingw64/lib/libharfbuzz.dll.a','lib/libnorthstarcpp_world_foundation.a','lib/libcore.a','lib/libmath.a','lib/libmodels.a','lib/libanimation.a','lib/libblake3.a','C:/msys64/mingw64/lib/libz.a','-lwindowscodecs','-lole32','-lkernel32','-luser32','-lgdi32','-lwinspool','-lshell32','-loleaut32','-luuid','-lcomdlg32','-ladvapi32']
 p=subprocess.run(a,cwd=b,capture_output=True,text=True,timeout=40);print('link',p.returncode,p.stderr[-4000:],flush=True)
 if p.returncode==0:
  p=subprocess.run([str(b/'male_character_fidelity_smoke.exe'),str(r/'engine/northstarcpp/resources/sharedAssets'),*sys.argv[1:]],cwd=b,capture_output=True,text=True,timeout=180 if any(x in sys.argv[1:] for x in ("dense","interpolated")) else 35)
  print('native',p.returncode,p.stdout,p.stderr)
  (b/('male_character_fidelity_smoke_'+'_'.join(sys.argv[1:])+'.log' if sys.argv[1:] else 'male_character_fidelity_smoke.log')).write_text(p.stdout+p.stderr,encoding='utf8')

sys.exit(p.returncode)
