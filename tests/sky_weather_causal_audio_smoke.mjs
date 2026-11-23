// Guard against reintroducing a non-spatial wind/foliage loop.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {fileURLToPath} from "node:url";
import {resolve,dirname} from "node:path";
const root=resolve(dirname(fileURLToPath(import.meta.url)),"..");
const script=readFileSync(resolve(root,
    "engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js"),"utf8");
const start=script.indexOf("class SkyWeatherAudio {");
assert(start>=0,"Expected SkyWeatherAudio class");
const end=script.indexOf("class EngineModuleRegistry {",start);
assert(end>start,"Expected end of weather service");
const source=script.slice(start,end);
for(const relative of [
    "engine/northstarcpp/modules/editor/window_script_audio_bindings.cpp",
    "engine/northstarcpp/modules/editor/window_runtime_script_bindings.inc"
]) {
    const native=readFileSync(resolve(root,relative),"utf8");
    assert(native.includes('asset_path.rfind("audio/weather/",0)==0 && args.size()!=7'),
        "Unlocated weather audio passes native guard: "+relative);
    assert(native.includes("Weather NAC requires source-bound 3D event position"),
        "Native weather source guard absent: "+relative);
}
console.log("Native causal weather audio guard: PASS");