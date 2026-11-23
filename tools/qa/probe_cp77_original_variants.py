from pathlib import Path
import subprocess,os,sys,traceback
ROOT=Path(__file__).resolve().parents[2]
work=ROOT/'out/qa/cp77_real_variants'
work.mkdir(parents=True,exist_ok=True)
out=work/'extracted_material';out.mkdir(parents=True,exist_ok=True)
log=work/'uncook_suit_material.log'
exe=ROOT.parent/'Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe'
archive=Path(r'C:\Games\Cyberpunk 2077\archive\pc\content\basegame_4_appearance.archive')
env=os.environ.copy()
dot=r'C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64'
env['DOTNET_ROOT']=dot;env['DOTNET_ROOT_X64']=dot
cmd=[str(exe),'uncook',str(archive),'--outpath',str(out),'--raw',str(work/'raw_material'),'--gamepath',r'C:\Games\Cyberpunk 2077','--pattern','*t1_035_wa_shirt__suit.mesh','--uext','png','--mesh-export-lod-filter']
rc=-999
try:
 with log.open('wb') as stream:
  p=subprocess.run(cmd,cwd=exe.parent,env=env,stdout=stream,stderr=subprocess.STDOUT,timeout=80)
  rc=p.returncode
except Exception:
 with log.open('ab') as stream:stream.write(traceback.format_exc().encode())
(work/'uncook_suit_material.exit').write_text(str(rc),'ascii')
print('RETURN',rc,'LOG',str(log))
print('TAIL',log.read_text('utf8',errors='replace')[-2000:])
for f in work.rglob('*.glb'):print('GLB',f,f.stat().st_size)
