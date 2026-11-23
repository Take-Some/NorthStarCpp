#!/usr/bin/env python3
"""Read-only Cyberpunk 2077 TweakDB v8 record index; never guess flat values."""
import hashlib,json,struct,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
SOURCE=Path(r"C:\Games\Cyberpunk 2077\r6\cache\tweakdb.bin")
OUTPUT=ROOT/"out/qa/red4_tweakdb_vehicle_records.json"
NAMES=("Vehicle.v_standard25_mahir_supron",
       "Vehicle.v_standard25_mahir_supron_player",
       "Vehicle.v_standard25_mahir_supron_sport_inline9",
       "Vehicle.v_mahir_mt28_coach")
def parse():
    blob=SOURCE.read_bytes()
    if len(blob)<36:raise ValueError("Truncated TweakDB")
    magic,version,parser,checksum,flats,records,queries,groups=struct.unpack_from("<8I",blob)
    if magic!=0x0BB1DB47 or version!=8 or parser!=4:
        raise ValueError("Unsupported TweakDB v8 header")
    if not(32==flats<records<queries<groups<len(blob)):
        raise ValueError("TweakDB sections out of bounds")
    count=struct.unpack_from("<I",blob,records)[0]
    if count<1 or 4+count*12!=queries-records:
        raise ValueError("TweakDB record count does not match section size")
    lookup={}
    for i in range(count):
        h,length,offset,type_hash=struct.unpack_from("<IB3sI",blob,records+4+i*12)
        key=(h,length)
        if key in lookup:raise ValueError("Duplicate TweakDB record identifier")
        lookup[key]={"index":i,"typeHash":type_hash}
    matches={}
    for name in NAMES:
        namebytes=name.encode("utf8")
        k=(zlib.crc32(namebytes),len(namebytes))
        matches[name]={"present":k in lookup,"crc32":k[0],"byteLength":k[1],
            **lookup.get(k,{})}
    return {"schema":"northstar.vehicle.tweakdb-v8-record-index.v1",
      "sourceSHA256":hashlib.sha256(blob).hexdigest(),
      "sourceModified":False,"version":version,"parserVersion":parser,
      "recordCount":count,"headerChecksum":checksum,
      "sectionOffsets":{"flats":flats,"records":records,"queries":queries,"groups":groups},
      "records":matches,"allFound":all(v["present"] for v in matches.values()),
      "flatValuesDecoded":False,"originalVehiclePhysicsVerified":False}
if __name__=="__main__":
    data=parse()
    OUTPUT.parent.mkdir(parents=True,exist_ok=True)
    OUTPUT.write_text(json.dumps(data,indent=2)+"\n","utf8")
    print(json.dumps({"recordCount":data["recordCount"],"records":data["records"],
          "flatValuesDecoded":data["flatValuesDecoded"]},indent=2))
