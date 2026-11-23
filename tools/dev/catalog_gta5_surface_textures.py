#!/usr/bin/env python3
"""Local-only GTA V texture library catalog. Does not copy game assets into sharedAssets."""
from __future__ import annotations
import csv
import hashlib
import json
import re
import struct
from collections import Counter
from pathlib import Path
from datetime import datetime, timezone

ROOT=Path(__file__).resolve().parents[2]/"out/reference/gta5_surfaces"
CATEGORIES=("grass","earth","sand","rock","road","concrete")
SOURCE=r"C:\Games\Grand Theft Auto V\x64g.rpf"
NESTED="levels/gta5/generic/gtxd.rpf"
SURFACE=re.compile(
    r"grass|turf|lawn|forest|moss|soil|dirt|mud|sand|beach|desert|ground|"
    r"grnd|pave|asph|road|track|cliff|rock|stone|gravel|concrete|cement|"
    r"mountain|field|terrain|hill|farm|sidewalk|kerb|curb|stain",re.I)

def kind(stem):
    s=stem.lower()
    if re.search(r"(?:^|[_-])(?:n|nm|normal|nrm)(?:$|[_-])|normal",s):
        return "normal_candidate"
    if re.search(r"(?:^|[_-])(?:h|height|bump|disp)(?:$|[_-])|heightmap",s):
        return "height_candidate"
    if re.search(r"(?:^|[_-])(?:s|spec|specular)(?:$|[_-])",s):
        return "specular_candidate"
    if re.search(r"(?:^|[_-])(?:a|alpha|opacity)(?:$|[_-])",s):
        return "alpha_candidate"
    if re.search(r"mask|blend|splat",s):
        return "mask_candidate"
    if re.search(r"(?:^|[_-])(?:d|diff|diffuse|albedo|col)(?:$|[_-])",s):
        return "albedo_candidate"
    return "unknown"

def describe_png(file):
    with file.open("rb") as f:
        data=f.read(24)
    if len(data)!=24 or data[:8]!=b"\x89PNG\r\n\x1a\n" or data[12:16]!=b"IHDR":
        raise ValueError("Invalid PNG "+str(file))
    return struct.unpack(">II",data[16:24])

def sha256(file):
    h=hashlib.sha256()
    with file.open("rb") as f:
        for b in iter(lambda:f.read(1<<20),b""):
            h.update(b)
    return h.hexdigest()

def build():
    records=[]
    seen={}
    for category in CATEGORIES:
        for image in sorted((ROOT/category).glob("*/*.png")):
            width,height=describe_png(image)
            folder=image.parent.name
            hi=folder.endswith("_hi")
            dictionary=folder[:-3]+"+hi.ytd" if hi else folder+".ytd"
            digest=sha256(image)
            dds=ROOT/"dds"/category/folder/(image.stem+".dds")
            rel=image.relative_to(ROOT).as_posix()
            records.append(dict(
                category=category,texture=image.stem,dictionary=dictionary,
                map_hint=kind(image.stem),surface_name_match=bool(SURFACE.search(image.stem)),
                high_variant=hi,width=width,height=height,bytes=image.stat().st_size,
                sha256=digest,duplicate_of=seen.get(digest),path=rel,
                dds=dds.relative_to(ROOT).as_posix() if dds.is_file() else None,
                origin=SOURCE+":"+NESTED+"/"+dictionary
            ))
            seen.setdefault(digest,rel)
    records.sort(key=lambda v:(v["category"],v["dictionary"],v["texture"]))
    stats=Counter(r["category"] for r in records)
    dds_count=sum(1 for _ in (ROOT/"dds").rglob("*.dds"))
    dictionary_count=len({(r["category"],r["dictionary"]) for r in records})
    manifest=dict(
        title="GTA V Terrain & Surface Texture Reference",
        generated=datetime.now(timezone.utc).isoformat(),
        source_game=r"C:\Games\Grand Theft Auto V",source_rpf=SOURCE,
        source_nested_rpf=NESTED,
        copyright="Rockstar Games / Take-Two Interactive",
        usage="Local personal reference only; not licensed for redistribution",
        category_note="Category is the YTD source grouping, not a guarantee each image is terrain",
        map_hint_note="Candidate map role inferred from filename; inspect before use",
        png_count=len(records),dds_count=dds_count,
        dictionary_count=dictionary_count,category_counts=dict(stats),
        total_png_bytes=sum(r["bytes"] for r in records),textures=records)
    (ROOT/"manifest.json").write_text(
        json.dumps(manifest,ensure_ascii=False,indent=2),encoding="utf-8")
    fields=list(records[0]) if records else []
    with (ROOT/"textures.csv").open("w",encoding="utf-8-sig",newline="") as f:
        writer=csv.DictWriter(f,fieldnames=fields)
        writer.writeheader()
        writer.writerows(records)
    for cat in CATEGORIES:
        candidates=[r["path"] for r in records if r["category"]==cat and r["surface_name_match"]]
        (ROOT/(cat+"_surface_candidates.txt")).write_text(
            "\n".join(candidates)+"\n",encoding="utf-8")
    doc=f"""# GTA V — локальная библиотека поверхностей

Корень извлечения: `{ROOT}`

- PNG: **{len(records)}** (длинная сторона до 2048 пикселей)
- DDS с оригинальными BCn/мипами: **{dds_count}**
- Обработано словарей YTD: **{dictionary_count}**
- Категории: {", ".join(f"{k} — {v}" for k,v in sorted(stats.items()))}

Начальная точка: **index.html** — локальная галерея со строкой поиска,
фильтрами по категориям, именам карт, вариантам `+hi` и DDS.
**textures.csv** — табличный каталог; **manifest.json** — машиночитаемый.
**`*_surface_candidates.txt`** — текстуры с признаками поверхности в имени.

Оригинальный архив: `{SOURCE}` → `{NESTED}`.
Промежуточный локальный RPF-контейнер сохранён в `_staging/x64g/`.

Категории описывают **исходный словарь YTD**, поэтому некоторые изображения
могут быть декоративными или не относиться к наземным поверхностям.
Тип карты `map_hint` определяется эвристически по имени и требует проверки.

**Правовой статус:** © Rockstar Games / Take-Two Interactive. Локальная
справочная библиотека для исследования и тестов. Установка GTA V не даёт
разрешения распространять эти текстуры с собственными играми, движком,
приложением или SDK. В NorthStar `sharedAssets` они не добавлялись.
"""
    (ROOT/"README.md").write_text(doc,encoding="utf-8")

    html=r"""<!doctype html><html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>GTA V — Surface Texture Library</title><style>
:root{color-scheme:dark;font:14px system-ui,"Segoe UI",sans-serif;background:#10151b;color:#e5edf5}
*{box-sizing:border-box}body{margin:0 auto;padding:25px;max-width:1650px}
h1{font-size:25px;margin:0 0 8px}p{color:#a8b7c5;line-height:1.5}
.notice{padding:12px;background:#202a34;border-left:3px solid #789fc0;border-radius:5px;color:#cbd8e3}
.toolbar{display:flex;align-items:center;flex-wrap:wrap;gap:10px;position:sticky;top:0;z-index:2;
background:#10151bee;backdrop-filter:blur(14px);padding:15px 0;border-bottom:1px solid #36404c}
input,select,button{font:inherit;background:#1b2530;color:#edf2f8;border:1px solid #3a4857;padding:9px;
border-radius:7px}input[type=search]{flex:1;min-width:220px}label{display:flex;gap:5px;align-items:center}
input[type=checkbox]{accent-color:#86badd}button{cursor:pointer}button:disabled{opacity:.38}
#count{color:#92acc0}.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(190px,1fr));
gap:13px;margin-top:16px}.card{background:#1c252f;border:1px solid #303e4b;border-radius:9px;overflow:hidden}
.card>a{display:block;background:#29323a;aspect-ratio:1.22}
.card img{width:100%;height:100%;object-fit:cover;display:block}
.meta{padding:10px;min-height:77px}.name{font-weight:600;overflow-wrap:anywhere}
.small{font-size:11px;color:#9aafc0;margin-top:6px}a{color:#98cfff;text-decoration:none}
nav{padding:30px 0;display:flex;align-items:center;justify-content:center;gap:12px}
</style></head><body>
<h1>GTA V / Surface Texture Library</h1>
<p>Трава, почва, песок, скалы, дороги и бетон · локальные PNG и исходные DDS ·
источник: x64g.rpf / levels/gta5/generic/gtxd.rpf</p>
<div class="notice">© Rockstar Games / Take-Two Interactive. Только локальное изучение и тестирование;
не включать в распространяемые сборки NorthStar без соответствующих прав.</div>
<div class="toolbar">
<input type="search" id="q" placeholder="Название текстуры или словаря YTD…">
<select id="category"><option value="">Все поверхности</option></select>
<select id="kind"><option value="">Все виды карт</option></select>
<label><input id="hi" type="checkbox">+hi</label>
<label><input id="dds" type="checkbox">DDS</label>
<label><input id="surface" type="checkbox">Имя поверхности</label>
<span id="count"></span></div>
<div id="grid" class="grid"></div>
<nav><button id="prev">Назад</button><span id="page"></span><button id="next">Вперёд</button></nav>
<script>
const data=/*DATA*/;
const el=id=>document.getElementById(id);
const cats=[...new Set(data.map(x=>x.category))].sort();
const kinds=[...new Set(data.map(x=>x.map_hint))].sort();
for(const c of cats)el('category').add(new Option(c,c));
for(const k of kinds)el('kind').add(new Option(k,k));
let filtered=[],page=0;const size=72;
function filter(){
 const q=el('q').value.toLowerCase(),c=el('category').value,k=el('kind').value;
 filtered=data.filter(x=>(!q||x.texture.toLowerCase().includes(q)||
 x.dictionary.toLowerCase().includes(q)||x.category.includes(q))&&
 (!c||x.category===c)&&(!k||x.map_hint===k)&&
 (!el('hi').checked||x.high_variant)&&(!el('dds').checked||x.dds)&&
 (!el('surface').checked||x.surface_name_match));
 page=0;render();
}
function render(){
 const g=el('grid');g.replaceChildren();
 const total=Math.max(1,Math.ceil(filtered.length/size));
 page=Math.min(Math.max(page,0),total-1);
 for(const x of filtered.slice(page*size,(page+1)*size)){
  const card=document.createElement('article');card.className='card';
  const link=document.createElement('a');link.href=encodeURI('./'+x.path);link.target='_blank';
  const im=document.createElement('img');im.src=encodeURI('./'+x.path);
  im.loading='lazy';im.decoding='async';im.alt=x.texture;link.append(im);
  const meta=document.createElement('div');meta.className='meta';
  const name=document.createElement('div');name.className='name';name.textContent=x.texture;
  const small=document.createElement('div');small.className='small';
  small.textContent=x.category+' · '+x.width+'×'+x.height+' · '+x.dictionary;
  meta.append(name,small);
  if(x.dds){const d=document.createElement('a');d.href=encodeURI('./'+x.dds);
    d.style.fontSize='11px';d.textContent='DDS / original mipmaps';meta.append(d);}
  card.append(link,meta);g.append(card);
 }
 el('count').textContent=filtered.length+' / '+data.length;
 el('page').textContent=(page+1)+' / '+total;
 el('prev').disabled=page===0;el('next').disabled=page+1>=total;
}
for(const id of ['q','category','kind','hi','dds','surface'])
 el(id).addEventListener('input',filter);
el('prev').onclick=()=>{page--;render();window.scrollTo(0,0)};
el('next').onclick=()=>{page++;render();window.scrollTo(0,0)};
filter();
</script></body></html>"""
    entries=json.dumps(records,ensure_ascii=False,separators=(",",":")).replace("</","<\\/")
    (ROOT/"index.html").write_text(html.replace("/*DATA*/",entries),encoding="utf-8")
    print(json.dumps(dict(png=len(records),dds=dds_count,dictionaries=dictionary_count,
        categories=dict(stats),png_mb=round(manifest["total_png_bytes"]/1e6,1),
        duplicate_files=sum(bool(x["duplicate_of"]) for x in records),
        gallery=str(ROOT/"index.html")),ensure_ascii=False,indent=2))

if __name__=="__main__":build()
