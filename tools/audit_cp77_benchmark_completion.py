"""Fail-closed content coverage audit for the original Cyberpunk benchmark.

This tool reports evidence already present in the NorthStar project.
It never marks source models, rigs or animations verified based only on file counts.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT.parent / "Projects" / "CyberpunkRendererBenchmark"


def load(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def audit(project: Path) -> dict:
    roster = load(project / "assets/characters/cp77/benchmark_npc_roster.json")
    material = load(project / "qa/material_coverage_audit.json")
    npcs = roster.get("npcs", [])
    flags = (
        "world_transform_verified",
        "rig_binding_verified",
        "runtime_skinned_animation_verified",
    )
    npc_summary = {
        "total": len(npcs),
        "verified": {flag: sum(n.get(flag) is True for n in npcs) for flag in flags},
        "linked_source_rigs": sum(bool(n.get("source_rig")) for n in npcs),
        "linked_skinned_models": sum(bool(n.get("source_skinned_model")) for n in npcs),
        "linked_animation_sets": sum(bool(n.get("original_animation_set")) for n in npcs),
        "unresolved": [
            {
                "name": n.get("name"),
                "entry_index": n.get("source_entry_index"),
                "missing": [
                    k for k in (
                        "world_transform_verified", "source_rig",
                        "rig_binding_verified", "source_skinned_model",
                        "original_animation_set", "runtime_skinned_animation_verified"
                    ) if not n.get(k)
                ],
            }
            for n in npcs
            if not (
                n.get("world_transform_verified") is True
                and n.get("rig_binding_verified") is True
                and n.get("runtime_skinned_animation_verified") is True
                and n.get("source_rig") and n.get("source_skinned_model")
                and n.get("original_animation_set")
            )
        ],
    }
    total = int(material.get("sections", 0))
    verified = int(material.get("sections_with_verified_base_color", 0))
    missing = int(material.get("sections_without_source_base_color", total - verified))
    if total != verified + missing:
        raise ValueError("Material audit section totals are inconsistent")
    report = {
        "schema": "northstar.cp77.benchmark_completion_gate.v1",
        "source_roster_schema": roster.get("schema"),
        "npc": npc_summary,
        "materials": {
            "sections": total,
            "verified_base_color_sections": verified,
            "unresolved_base_color_sections": missing,
            "verified_ratio": round(verified / total, 5) if total else 0,
            "unresolved_by_cause": material.get("unresolved_by_cause", {}),
        },
        "assets_present": {
            "rig_files": sorted(p.name for p in (project / "assets/characters/cp77/rigs").glob("*.ymt")),
            "animation_files": sorted(p.relative_to(project).as_posix() for p in
                (project / "assets/animations/cp77").rglob("*.ycd")),
        },
        "accepted": bool(npcs) and len(npc_summary["unresolved"]) == 0
            and total > 0 and missing == 0,
        "limitations": [
            "Verification fields are source manifest evidence, not rendered frame comparison.",
            "Completion also requires identical-timestamp original/NorthStar GPU-frame parity."
        ],
    }
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, default=PROJECT)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = audit(args.project)
    payload = json.dumps(report, ensure_ascii=False, indent=2)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(payload + "\n", encoding="utf-8")
    print(payload)
    return 0 if report["accepted"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
