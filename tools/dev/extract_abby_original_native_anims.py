#!/usr/bin/env python3
"""Extract original Abby-related compressed ICE ANIM from installed TLOU2R.

Input: an existing user's local sp-common.psarc. Output: PRIVATE out/ files.
This reads original source bytes and hashes them; it does NOT decode ICE
skeletal keyframes and does NOT install unplayable data as runtime YCD.
No game archive is modified and no protection is bypassed.
"""
from __future__ import annotations
import argparse,hashlib,json,re,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.tlou2_psarc_local import DSAR,PSAR
from tools.native_pak import NaughtyDogPak
from tools.native_ice_header import parse_header

def name_for_clip(value:str,index:int):
    stem=re.sub(r'[^a-z0-9_-]+','_',value.lower()).strip('_')[:70]
    return f'{index:04d}_{stem}_{hashlib.sha256(value.encode()).hexdigest()[:12]}.iceanim'

def extract(game:Path,out:Path,max_banks:int=0):
    source=game/'build/pc/main/sp-common.psarc'
    dsar=DSAR(source,Path(r'C:\msys64\mingw64\bin\liblz4.dll'))
    records=[];failures=[]
    try:
        index=PSAR(dsar)
        names=sorted(x for x in index.names if x.lower().startswith(
            'actor97/anim-abby-') and x.lower().endswith('.pak'))
        if max_banks:names=names[:max_banks]
        print('SOURCE',source,'BANKS',len(names),'PSARC_CODEC',index.codec,flush=True)
        out.mkdir(parents=True,exist_ok=True)
        for name in names:
            try:
                blob=index.read_entry(index.names_map[name],max_size=256*2**20)
                hashpak=hashlib.sha256(blob).hexdigest()
                pakout=out/'paks'/Path(name).name
                pakout.parent.mkdir(parents=True,exist_ok=True)
                if pakout.exists():
                    if hashlib.sha256(pakout.read_bytes()).hexdigest()!=hashpak:
                        raise ValueError('Existing source PAK changed: '+str(pakout))
                else:
                    pakout.write_bytes(blob)
                pak=NaughtyDogPak(pakout)
                anims=pak.typed('ANIM')
                successful=0
                for index_num,anim in enumerate(anims):
                    try:
                        at=pak.pointer(anim['offset']+56)
                        length=pak.u32(at+8)
                        if not 64<=length<=32*2**20:
                            raise ValueError('Invalid compressed ICE extent')
                        pak.require(at,length)
                        ice=pak.data[at:at+length]
                        meta=parse_header(ice)
                        if meta['kind']!='compressed_ice_clip':
                            raise ValueError('External stream reference only')
                        nameout=name_for_clip(anim['name'],index_num)
                        path=out/'ice'/Path(name).stem/nameout
                        path.parent.mkdir(parents=True,exist_ok=True)
                        checksum=hashlib.sha256(ice).hexdigest()
                        if path.exists():
                            if hashlib.sha256(path.read_bytes()).hexdigest()!=checksum:
                                raise ValueError('Existing ICE payload differs')
                        else:path.write_bytes(ice)
                        records.append({
                            'source_bank':name,'source_pak_sha256':hashpak,
                            'source_clip':anim['name'],'clip_file':path.relative_to(out).as_posix(),
                            'source_ice_sha256':checksum,'bytes':length,
                            'frames':meta['frame_count'],
                            'fps':meta['sample_rate_hz'],
                            'codec_version':meta['codec_version'],
                            'decoded_joint_tracks':False,
                            'ready_for_runtime':False})
                        successful+=1
                    except (ValueError,KeyError,IndexError) as exc:
                        failures.append({'bank':name,'clip':anim['name'],'reason':str(exc)})
                print('BANK',Path(name).name,'ANIM',len(anims),'ICE',successful,'PAK_BYTES',len(blob),flush=True)
            except (ValueError,OSError,IndexError) as exc:
                failures.append({'bank':name,'reason':str(exc)})
                print('FAILED',name,str(exc)[:180],flush=True)
        manifest={
          'schema':'northstar.endorphin.abby_original_ice_sources.v1',
          'source_psarc':str(source),
          'source_psarc_bytes':source.stat().st_size,
          'read_only_source':True,
          'full_ice_decoded':False,
          'runtime_ycd_installed':0,
          'source_banks_selected':len(names),
          'source_ice_clips_extracted':len(records),
          'failures':failures,'clips':records}
        (out/'manifest.json').write_text(json.dumps(
          manifest,indent=2,ensure_ascii=False)+'\n',encoding='utf8')
        print('DONE',json.dumps({
          'banks':len(names),'original_compressed_clips':len(records),
          'issues':len(failures),'gameplay_ready':0},ensure_ascii=False),flush=True)
        return manifest
    finally:dsar.close()

if __name__=='__main__':
    cli=argparse.ArgumentParser()
    cli.add_argument('--game',type=Path,default=Path(
      r'C:\Games\The Last of Us Part II Remastered'))
    cli.add_argument('--out',type=Path,default=ROOT/'out/tlou2_native/abby_original')
    cli.add_argument('--max-banks',type=int,default=0)
    args=cli.parse_args()
    extract(args.game,args.out,args.max_banks)
