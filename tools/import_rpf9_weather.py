#!/usr/bin/env python3
"""Local-only import of user-provided RPF9 WeatherTypeDatas into JSON.
No game binaries are modified. Do not commit or redistribute output.
"""
import argparse,hashlib,json,math
from pathlib import Path
import xml.etree.ElementTree as ET

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--source",type=Path,required=True)
    p.add_argument("--output",type=Path,required=True)
    a=p.parse_args()
    data=a.source.read_bytes()
    doc=ET.fromstring(data)
    if doc.tag!="CContentsOfWeatherXmlFile":
        raise ValueError("Not a RAGE weather catalog")
    types=doc.find("WeatherTypeDatas")
    if types is None:raise ValueError("Missing WeatherTypeDatas")
    profiles=[]
    for item in types.findall("Item"):
        name=(item.findtext("Name") or "").strip()
        if not name:continue
        fields={}
        for child in item:
            if "value" not in child.attrib:continue
            value=child.attrib["value"]
            if value in ("true","false"):fields[child.tag]=(value=="true")
            else:
                try:
                    number=float(value)
                    if math.isfinite(number):fields[child.tag]=number
                except ValueError:pass
        profiles.append({"name":name,"fields":fields,
            "cloudMapA":item.findtext("CloudMapA") or "",
            "cloudMapB":item.findtext("CloudMapB") or ""})
    if len(profiles)<10:raise ValueError("Incomplete weather catalog")
    result={"schema":"northstar.rpf9.weather-reference.v1",
       "source":{"archive":"common.rpf","entry":"common.rpf@207000",
                 "sha256":hashlib.sha256(data).hexdigest(),
                 "units":"game-authored, physical unit equivalence not verified"},
       "profiles":profiles}
    a.output.parent.mkdir(parents=True,exist_ok=True)
    a.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    print(f"Extracted {len(profiles)} original weather profiles to {a.output}")
if __name__=="__main__":main()
