import json,collections,pathlib,struct
for group in ['ice_animations','ice_isaac']:
 root=pathlib.Path('out/tlou2_native')/group
 doc=json.loads((root/'manifest.json').read_text('utf8'))
 kinds=collections.Counter()
 samples=[]
 for clip in doc['clips']:
  blob=(root/clip['filename']).read_bytes()
  kind,count=struct.unpack_from('<HH',blob,12)
  kinds[kind]+=1
  samples.append(count)
 print(group,dict(sorted(kinds.items())),min(samples),max(samples))
