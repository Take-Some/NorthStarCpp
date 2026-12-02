#!/usr/bin/env python3
"""Generate a sample-timed loudness/ripple track from the actual logo.mp3 PCM.

The output is NOT a synthetic soundtrack: it is deterministic animation metadata
derived from decoded logo.wav (same PCM16 used by boot/logo.nac).
20-ms RMS envelopes with low-pass attack/release yield smooth, responsive
GPU glow; three rising thresholds yield the authored audio-locked ripple starts.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import wave

ROOT=Path(__file__).resolve().parents[2]
BOOT=ROOT/"engine/northstarcpp/resources/sharedAssets/boot"
SOURCE=BOOT/"logo.mp3"
PCM=ROOT/"out/build/boot_logo_audio/logo.wav"
OUTPUT=BOOT/"logo.envelope.json"
INTERVAL_MS=20

def sha256(path:Path)->str:
    h=hashlib.sha256()
    with path.open("rb") as stream:
        for buf in iter(lambda:stream.read(1<<20),b""):
            h.update(buf)
    return h.hexdigest()

def spectral_bands(path:Path) -> dict:
    """Causal stereo Hann-window FFT; no synthetic signals or future samples."""
    n=2048
    with wave.open(str(path),"rb") as wav:
        rate=wav.getframerate()
        frames=wav.getnframes()
        pcm=struct.unpack("<"+"h"*(frames*2),wav.readframes(frames))
    hop=rate*INTERVAL_MS//1000
    window=[.5-.5*math.cos(2*math.pi*i/(n-1)) for i in range(n)]
    reverse=[int(f"{i:011b}"[::-1],2) for i in range(n)]
    twiddles={m:[complex(math.cos(-2*math.pi*k/m),math.sin(-2*math.pi*k/m))
                 for k in range(m//2)] for m in (2,4,8,16,32,64,128,256,512,1024,2048)}
    names=("low","mid","high")
    ranges=((20,250),(250,2000),(2000,20000))
    values=[[] for _ in names]
    for offset in range(0,frames,hop):
        power=[0.,0.,0.]
        for channel in range(2):
            a=[complex(pcm[2*(offset-n+i)+channel]*window[i]/32768
                       if 0<=offset-n+i<frames else 0.) for i in reverse]
            for m,w in twiddles.items():
                half=m//2
                for k in range(0,n,m):
                    for j,t in enumerate(w):
                        x=a[k+j]; y=t*a[k+j+half]
                        a[k+j]=x+y; a[k+j+half]=x-y
            for b,(lo,hi) in enumerate(ranges):
                power[b]+=sum(abs(a[k])**2 for k in range(
                    max(1,math.ceil(lo*n/rate)),min(n//2,math.ceil(hi*n/rate))))
        for b in range(3):
            values[b].append(math.sqrt(power[b])/n)
    result={}
    for name,band in zip(names,values):
        ordered=sorted(band)
        ref=max(ordered[int(.95*(len(band)-1))],1e-7)
        state=0.
        quantized=[]
        for value in band:
            state+=(value-state)*(.62 if value>state else .22)
            quantized.append(round(255*min(1.,math.sqrt(max(0.,state/ref)))))
        result[name]=quantized
    return result

def analyze(path:Path) -> dict:
    values=[]
    with wave.open(str(path),"rb") as stream:
        rate=stream.getframerate()
        channels=stream.getnchannels()
        frames=stream.getnframes()
        if (rate,channels,stream.getsampwidth())!=(48000,2,2):
            raise ValueError("logo.wav must be 48 kHz stereo signed PCM16")
        chunk=rate*INTERVAL_MS//1000
        for offset in range(0,frames,chunk):
            raw=stream.readframes(min(chunk,frames-offset))
            samples=struct.unpack("<"+str(len(raw)//2)+"h",raw)
            rms=math.sqrt(sum(s*s for s in samples)/len(samples))/32768
            values.append(rms)
    if not values:
        raise ValueError("Empty boot audio")
    sorted_values=sorted(values)
    reference=max(sorted_values[int(.90*(len(values)-1))],.001)
    # Short lookahead is deliberately excluded: audio and image stay aligned.
    # 40-ms attack, ~140-ms release to avoid musical jitter in glow.
    envelope=[]
    filtered=0.
    for level in values:
        smoothing=.45 if level>filtered else .135
        filtered+=(level-filtered)*smoothing
        envelope.append(int(max(0,min(255,round(255*math.sqrt(filtered/reference))))))
    # Three crossings describe the actual intro: quiet, clearer, full impact.
    # Relative thresholds adapt to changes in master gain of logo.mp3.
    thresholds=(.012,.027,.30)
    starts=[]
    previous=-10**9
    for threshold in thresholds:
        minimum=reference*threshold
        candidates=[i*INTERVAL_MS for i,rms in enumerate(values)
                    if rms>=minimum and i*INTERVAL_MS>=previous+300]
        if not candidates:
            raise ValueError("Audio has no three distinct rising sections")
        starts.append(candidates[0])
        previous=starts[-1]
    if not 0<=starts[0]<starts[1]<starts[2]<4300:
        raise ValueError("Three distinct attacks do not fit initial logo clip")
    result={
        "version":1,
        "source":"boot/logo.mp3",
        "source_sha256":sha256(SOURCE),
        "source_nac":"boot/logo.nac",
        "interval_ms":INTERVAL_MS,
        "duration_ms":round(frames*1000/rate),
        "reference_rms":round(reference,7),
        "ripple_onsets_ms":starts,
        "levels":envelope,
        "spectral_fft_size":2048,
        "spectral_bands":spectral_bands(path),
    }
    return result

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-only",action="store_true")
    args=parser.parse_args()
    if not SOURCE.is_file() or not PCM.is_file():
        parser.error("Missing original logo.mp3 or decoded PCM WAV")
    result=analyze(PCM)
    if args.verify_only:
        if not OUTPUT.is_file() or json.loads(OUTPUT.read_text(encoding="utf-8"))!=result:
            raise RuntimeError("Boot logo audio envelope is outdated")
    else:
        OUTPUT.write_text(json.dumps(result,ensure_ascii=False,
                                   separators=(",",":"))+"\n",encoding="utf-8")
    print(json.dumps({"metadata":str(OUTPUT),"duration_ms":result["duration_ms"],
                      "interval_ms":result["interval_ms"],
                      "samples":len(result["levels"]),
                      "ripple_onsets_ms":result["ripple_onsets_ms"],
                      "reference_rms":result["reference_rms"],
                      "source_sha256":result["source_sha256"]},indent=2))

if __name__=="__main__":
    main()
