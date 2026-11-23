from pathlib import Path
import os,shutil,subprocess
r=Path(r'C:\Users\Kayla\Documents\NorthStar\NorthStarCpp')
home=r/'out/weather_audio_import/key_home'
keydir=home/'.ragekit/keys'
keydir.mkdir(parents=True,exist_ok=True)
for p in (r/'out/weather_audio_import/local_keys').glob('*.dat'):shutil.copy2(p,keydir/p.name)
env=os.environ.copy();env['USERPROFILE']=str(home)
rk=Path(r'C:\Users\Kayla\Documents\NorthStar\Tools\third_party\ragekit\build\rk.exe')
p=r/'out/weather_audio_import/awc/oneshot/thunder_roll_01.awc'
out=r/'out/weather_audio_import/wav/thunder_roll_01'
out.mkdir(parents=True,exist_ok=True)
q=subprocess.run([str(rk),'awc','wav',str(p),str(out)],capture_output=True,text=True,env=env,timeout=35)
print('exit',q.returncode,'out',q.stdout[:5000],'err',q.stderr[:1500],'files',[(f.name,f.stat().st_size) for f in out.glob('*')])
