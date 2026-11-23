"""Validate actual RAWCHANNELS half-float motion encoding against native PAK."""
from pathlib import Path
import math,sys,struct
sys.path.insert(0,"tools")
from native_pak import NaughtyDogPak
banks=(
 (Path("out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak"),["ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw","ellie-mm-explore-run-loop-fw"]),
 (Path("out/tlou2_native/extracted/world-forward-base/anim-fob-finding-isaac.pak"),["fob-finding-isaac-isaac-torture-idle--male"])
)
def test(pak,clip):
 o=next(x["offset"] for x in pak.typed("ANIM") if x["name"]==clip)
 raw=pak.pointer(o+64)
 count=pak.u32(raw)
 hashes=pak.pointer(raw+8)
 ptrs=pak.pointer(raw+16)
 print("\nCLIP",clip,"RAW_GROUPS",count)
 for idx in range(count):
  header=pak.pointer(ptrs+8*idx)
  frames,flags=pak.unpack("<HH",header)
  datastart=pak.pointer(header+8)
  next_group=pak.pointer(ptrs+8*(idx+1)) if idx<count-1 else None
  available=next_group-datastart if next_group else None
  hashid=struct.unpack_from("<Q",pak.data,hashes+8*idx)[0]
  first=pak.data[datastart:datastart+40]
  print(f" group {idx} hash={hashid:016x} frames={frames} flags=0x{flags:x} data={datastart:#x} span={available} head={first.hex(' ',2)}")
  if flags&0xff==0xe2 and available and available>=frames*14:
   guesses={}
   for start_extra in (0,6,20):
    for stride in (14,20):
     norms=[]
     for f in range(frames):
      p=datastart+f*stride+(start_extra if f>0 else 0)
      if p+8>next_group:break
      try:qu=pak.unpack("<4e",p)
      except (struct.error,OverflowError):break
      norm=math.sqrt(sum(x*x for x in qu))
      if math.isfinite(norm):norms.append(norm)
     if norms:
      matches=sum(abs(x-1)<0.07 for x in norms)
      guesses[(start_extra,stride)]=(len(norms),matches,
        round(min(norms),4),round(max(norms),4),
        tuple(round(x,3) for x in pak.unpack("<4e",datastart)))
   print("   HYPOTHESES",guesses)
for p,names in banks:
 pak=NaughtyDogPak(p)
 for name in names:test(pak,name)
