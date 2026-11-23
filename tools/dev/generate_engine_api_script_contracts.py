#!/usr/bin/env python3
"""Generate C++ binding inventory and TypeScript from one public API schema."""
from __future__ import annotations
import argparse
import json
import re
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "schemas/engine_api_script_contracts.json"
CPP = ROOT / "engine/northstarcpp/modules/api/include/northstarcpp/engine_api_script_contracts_generated.hpp"
TYPES = ROOT / "sdk/types/northstar-engine-api.generated.d.ts"

IDENTIFIER = re.compile(r"[a-zA-Z_$][a-zA-Z0-9_$]*\Z")
TYPE = re.compile(r"[A-Za-z_$][A-Za-z0-9_$]*(?:\[\])?\Z")

def contracts():
    doc=json.loads(SOURCE.read_text(encoding="utf-8"))
    if doc.get("schema") != "northstar.engine-api-script-contracts.v1":
        raise ValueError("Unsupported engine API contract schema")
    methods=doc["methods"]
    seen=set()
    for entry in methods:
        required=("namespace","method","returns","context","description")
        if not all(isinstance(entry.get(k),str) and entry[k] for k in required):
            raise ValueError("Incomplete API method")
        parts=entry["namespace"].split(".")
        if (len(parts)<2 or parts[0]!="engine" or
            any(IDENTIFIER.fullmatch(x) is None for x in parts) or
            IDENTIFIER.fullmatch(entry["method"]) is None or
            TYPE.fullmatch(entry["returns"]) is None or
            entry["context"] not in ("editor","runtime")):
            raise ValueError("Malformed API contract entry")
        name=(entry["namespace"],entry["method"])
        if name in seen:raise ValueError("Duplicate Engine API method")
        seen.add(name)
        if not isinstance(entry.get("nullable",False),bool):
            raise ValueError("nullable must be boolean")
        permission=entry.get("permission",
            "editor.read" if entry["context"]=="editor" else "runtime")
        if permission not in ("runtime","editor.read",
                             "editor.entity.write","editor.component.write"):
            raise ValueError("Unknown Engine API permission")
        if entry["context"]=="runtime" and permission!="runtime":
            raise ValueError("Runtime method cannot request editor permission")
        params=entry.get("params",[])
        if not isinstance(params,list):
            raise ValueError("Invalid Script API parameter list")
        used=set()
        for param in params:
            if (not isinstance(param,dict) or
                IDENTIFIER.fullmatch(str(param.get("name",""))) is None or
                param.get("type") not in (
                    "string","number","boolean","EditorCommandOperation[]") or
                param["name"] in used):
                raise ValueError("Invalid typed Script API argument")
            used.add(param["name"])
    return methods

def render_types_tree(branch: dict, depth: int) -> list[str]:
    pad="  "*depth
    out=[]
    for name,child in branch.items():
        if isinstance(child,str):
            out.append(f"{pad}{name}{child};")
        else:
            out.append(f"{pad}{name}: {{")
            out.extend(render_types_tree(child,depth+1))
            out.append(f"{pad}}};")
    return out

def generate() -> tuple[str,str]:
    methods=contracts()
    cpp=[
        "// GENERATED: tools/dev/generate_engine_api_script_contracts.py",
        "// Do not edit; update schemas/engine_api_script_contracts.json.",
        "#pragma once",
        "#include <array>",
        "namespace northstarcpp::api {",
        "struct ScriptMethodContract {",
        "    char const* capability;",
        "    char const* method;",
        "    bool editor_only;",
        "    char const* permission;",
        "    char const* returns;",
        "    char const* params_json;",
        "};",
        f"inline constexpr std::array<ScriptMethodContract,{len(methods)}> script_method_contracts{{{{",
    ]
    tree={}
    for item in methods:
        ns=item["namespace"]
        method=item["method"]
        permission=item.get("permission",
            "editor.read" if item["context"]=="editor" else "runtime")
        params_json=json.dumps(item.get("params",[]),separators=(",",":"))
        cpp.append(
            f'    {{{json.dumps(ns)},{json.dumps(method)},'
            f'{str(item["context"]=="editor").lower()},'
            f'{json.dumps(permission)},{json.dumps(item["returns"])},'
            f'{json.dumps(params_json)}}},')
        parts=ns.split(".")[1:]
        node=tree
        for part in parts:
            existing=node.setdefault(part,{})
            if isinstance(existing,str):
                raise ValueError("API namespace collides with method")
            node=existing
        if method in node:
            raise ValueError("Method collides with namespace")
        params=", ".join(
            f'{arg["name"]}: {arg["type"]}' for arg in item.get("params",[])
        )
        return_type=item["returns"]+(" | null" if item.get("nullable",False) else "")
        node[method]=f"({params}): {return_type}"
    cpp.extend(["}};","} // namespace northstarcpp::api",""])

    ts=[
        "// GENERATED: tools/dev/generate_engine_api_script_contracts.py",
        "// Use only in trusted Editor typings. Runtime execution requires host grants.",
        "// The V8 global engine object uses the native capability proxy.",
        "declare namespace NorthStarPublicEngineApi {",
        "  interface EngineScriptMethodDescriptor {",
        "    capability: string; method: string;",
        '    context: "runtime" | "editor";',
        '    permission: "runtime" | "editor.read" | "editor.entity.write" | "editor.component.write";',
        "    returns: string; params: {name: string; type: string}[];",
        "    granted: boolean;",
        "  }",
        "  interface EngineServiceDescriptor {",
        "    name: string; provider: string; major: number; minor: number;",
        '    context: "runtime" | "editor";',
        "  }",
        "  interface SceneComponentField {",
        '    label: string; kind: "UInt32" | "Float32"; offset: number;',
        "  }",
        "  interface SceneComponentSchema {",
        "    type: string; minVersion: number; maxVersion: number;",
        "    editorFields: SceneComponentField[];",
        "  }",
        "  interface EditorSceneObject {",
        "    id: string; name: string; visible: boolean;",
        "  }",
        "  interface EditorAssetMetadata {",
        "    path: string; name: string; reference: string;",
        "    kind: string; directory: boolean;",
        "    sizeBytes: string; modifiedEpochMs: string;",
        "    virtualChildCount: number;",
        "  }",
        "  interface EditorSceneSummary {",
        "    name: string; version: number; objectCount: number;",
        "    componentCount: number; layerCount: number; cellCount: number;",
        "    volumeCount: number; portalCount: number;",
        "    selectedId: string | null; dirty: boolean;",
        "  }",
        "  interface EditorSceneObjectPage {",
        "    revision: string; total: number; pageIndex: number;",
        "    objects: EditorSceneObject[];",
        "  }",
        "  interface EditorReflectedScalar {",
        "    name: string; kind: 'uint32' | 'float32'; value: number;",
        "  }",
        "  interface EditorComponentFields {",
        "    entityId: string; type: string; version: number;",
        "    fields: EditorReflectedScalar[];",
        "  }",
        "  interface EditorSceneObjectDetails {",
        "    id: string; parentId: string; name: string;",
        "    layer: string; cell: string; room: string;",
        "    asset: string; script: string;",
        "    position: [number, number, number];",
        "    rotation: [number, number, number];",
        "    scale: [number, number, number];",
        "    size: number; mass: number; color: number;",
        "    visible: boolean; collision: boolean;",
        "  }",
        "  interface EditorSceneComponentDetails {",
        "    entityId: string; type: string; version: number;",
        "    payloadBytes: number;",
        "  }",
        "  interface EditorVehicleAuthoringState {",
        "    id: string; name: string; asset: string;",
        "    massKg: number; collision: boolean;",
        "    componentTypes: string[];",
        "  }",
        "  interface EngineRuntimeProvider {",
        "    capability: string; requestedProvider: string;",
        "    provider: string; version: string;",
        "    abi: number; available: boolean; external: boolean;",
        "  }",
        "  interface EditorCommandOperation {",
        '    type: "rename" | "position" | "rotation" | "scale" | "visibility" | "parent" | "layer" | "componentField";',
        "    id: string; name?: string; visible?: boolean;",
        "    parentId?: string; layer?: string;",
        "    value?: [number, number, number] | number;",
        "    componentType?: string; componentVersion?: number;",
        "    field?: string; valueKind?: 'uint32' | 'float32';",
        "  }",
        "  interface EditorCommandBatchReceipt {",
        "    changed: boolean; revision: string;",
        "    operationsApplied: number; operation: string;",
        "  }",
        "  interface EditorCommandReceipt {",
        "    changed: boolean; entityId: string; transactionId: number;",
        "    operation: string;",
        "  }",
        "  interface EngineApi {",
    ]
    ts.extend(render_types_tree(tree,2))
    ts.extend(["  }","}","","declare const engine: NorthStarPublicEngineApi.EngineApi;",""])
    return "\n".join(cpp),"\n".join(ts)

def main() -> int:
    parser=argparse.ArgumentParser()
    parser.add_argument("--check",action="store_true")
    args=parser.parse_args()
    cpp,ts=generate()
    for path,expected in ((CPP,cpp),(TYPES,ts)):
        if args.check:
            if not path.is_file() or path.read_text(encoding="utf-8")!=expected:
                print(f"OUT-OF-DATE: {path.relative_to(ROOT)}",file=sys.stderr)
                return 1
        else:
            path.parent.mkdir(parents=True,exist_ok=True)
            path.write_text(expected,encoding="utf-8",newline="\n")
            print(f"WROTE: {path.relative_to(ROOT)}")
    return 0

if __name__=="__main__":
    sys.exit(main())
