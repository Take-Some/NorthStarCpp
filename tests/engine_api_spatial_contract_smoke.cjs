// NorthStarCpp public spatial type/API ownership gate (Node.js).
// Static contract check; native matrix parity is tested by math_smoke.cpp.
"use strict";
const fs=require("node:fs");
const path=require("node:path");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"..");
const get=(p)=>fs.readFileSync(path.join(root,p),"utf8");
const typings=get("engine/northstarcpp/resources/sharedAssets/api/types/northstar-engine.d.ts");
const math=get("engine/northstarcpp/modules/api/include/northstarcpp/core/math.hpp");
const legacy=get("engine/northstarcpp/modules/api/include/northstarcpp/math.hpp");
const ecs=get("engine/northstarcpp/modules/api/include/northstarcpp/ecs.hpp");
const physics=get("engine/northstarcpp/modules/api/include/northstarcpp/physics.hpp");
const scene=get("engine/northstarcpp/modules/api/include/northstarcpp/scene_world.hpp");
const jolt=get("engine/northstarcpp/modules/physics/jolt/jolt_math_bridge.hpp");
const csm=get("engine/northstarcpp/modules/render/vulkan/systems/shadows/renderer_csm.cpp");
const posture=get("engine/northstarcpp/modules/animation/posture_ik.cpp");

assert.equal((typings.match(/export\s+interface\s+Vector3\s*\{/g)||[]).length,1,
  "Exactly one public script Vector3 declaration");
const match=typings.match(/export\s+interface\s+Vector3\s*\{([^}]*)\}/);
assert(match&&["x","y","z"].every(k=>new RegExp("\\b"+k+"\\s*:\\s*number\\s*;").test(match[1])),
  "Script Vector3 must be a simple x/y/z number tuple");
assert.match(typings,/export\s+type\s+WorldPosition\s*=\s*Readonly<Vector3>\s*;/);
assert.match(typings,/export\s+interface\s+WorldOriginSnapshot\s*\{/);
assert.match(typings,/readonly\s+revision:\s*string\s*;/);
assert.match(math,/class\s+float3\s*:\s*public\s+float3_pod/);
assert.doesNotMatch(legacy,/class\s+float3\s*:/);
assert.match(legacy,/#include\s*<northstarcpp\/core\/math\.hpp>/);
assert.match(jolt,/core\/world_space\.hpp/);
assert.match(csm,/core\/spatial_math\.hpp/);
assert.doesNotMatch(csm,/struct\s+Vec3\s*\{/);
assert.doesNotMatch(posture,/float3\s+unit\s*\(/);
assert.match(scene,/origin_snapshot\(\)/);
assert.match(ecs,/world_position\(/);
assert.match(physics,/world_body_position\(/);
console.log("PASS northstarcpp spatial contract single-authority static gate");
