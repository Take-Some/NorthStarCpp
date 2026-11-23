#!/usr/bin/env python3
"""Single source for NorthStarCpp documented capabilities and provider inventory.

Authoritative structured feature state: architecture/capability_registry.json
Authoritative module ownership: architecture/module_catalog.json
Derived human-readable output: docs/CAPABILITIES.md

Usage:
  python tools/capability_registry.py --write
  python tools/capability_registry.py --check
  python tools/capability_registry.py --json
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = ROOT / "architecture/capability_registry.json"
MODULE_CATALOG = ROOT / "architecture/module_catalog.json"
TARGET = ROOT / "docs/CAPABILITIES.md"
CMAKE = ROOT / "engine/northstarcpp/CMakeLists.txt"
TOP_CMAKE = ROOT / "CMakeLists.txt"


def version() -> str:
    text = TOP_CMAKE.read_text(encoding="utf8", errors="replace")
    match = re.search(
        r"project\s*\(\s*NorthStarCpp\s+VERSION\s+(\d+\.\d+\.\d+)",
        text, re.IGNORECASE)
    if not match:
        raise ValueError("NorthStarCpp CMake project version not found")
    return match.group(1)


def load():
    return (json.loads(REGISTRY.read_text(encoding="utf8")),
            json.loads(MODULE_CATALOG.read_text(encoding="utf8")))


def verify(registry, modules):
    errors = []
    if registry.get("schema") != 1:
        errors.append("Unsupported capability registry schema")
    if registry.get("module_registry") != "architecture/module_catalog.json":
        errors.append("Module catalog must remain the sole module ownership list")
    if registry.get("version_source") != "CMakeLists.txt":
        errors.append("Version must be derived from root CMakeLists.txt")
    all_modules = {entry["id"]: entry for entry in modules["modules"]}
    ids = set()
    valid_statuses = set(registry["status_definitions"])
    valid_verification = set(registry["verification_definitions"])
    cmake_text = CMAKE.read_text(encoding="utf8", errors="replace")
    for module in modules["modules"]:
        for target in module.get("targets", []):
            if target not in cmake_text and target not in TOP_CMAKE.read_text(encoding="utf8"):
                errors.append(f"Module {module['id']} references missing CMake target {target}")
    for item in registry.get("capabilities", []):
        identifier = item.get("id", "")
        if not re.fullmatch(r"[a-z][a-z0-9_.]+", identifier):
            errors.append(f"Invalid ID {identifier!r}")
        if identifier in ids:
            errors.append(f"Duplicate capability ID: {identifier}")
        ids.add(identifier)
        if item.get("status") not in valid_statuses:
            errors.append(f"{identifier}: undefined status")
        if item.get("verification") not in valid_verification:
            errors.append(f"{identifier}: undefined verification class")
        for field in ("name", "domain", "limit", "owner_doc"):
            if not item.get(field):
                errors.append(f"{identifier}: missing {field}")
        for mod in item.get("modules", []):
            if mod not in all_modules:
                errors.append(f"{identifier}: unknown module {mod}")
        if not item.get("sources") and item.get("status") != "planned":
            errors.append(f"{identifier}: no source evidence")
        for location in [*item.get("sources", []),
                         *item.get("tests", []), item.get("owner_doc", "")]:
            if not location:
                continue
            normalized = Path(location.replace("\\", "/"))
            if normalized.is_absolute() or ".." in normalized.parts or ".bak-" in location:
                errors.append(f"{identifier}: noncanonical source path {location}")
                continue
            if not (ROOT / normalized).exists():
                errors.append(f"{identifier}: missing evidence {location}")
        if item.get("status") == "implemented" and not item.get("tests"):
            errors.append(f"{identifier}: implemented status without a test source")
        if item.get("verification", "").startswith("targeted_pass") and not item.get("tests"):
            errors.append(f"{identifier}: targeted pass needs named test evidence")
    if len(ids) < 12:
        errors.append("Capability registry has insufficient subsystem coverage")
    return sorted(set(errors))


def document(registry, catalog) -> str:
    groups = defaultdict(list)
    counts = Counter()
    for item in registry["capabilities"]:
        groups[item["domain"]].append(item)
        counts[item["status"]] += 1

    def link(path: str, label: str | None = None) -> str:
        # Render from docs/, not from repository root.
        rel = path[5:] if path.startswith("docs/") else "../" + path
        text = label or Path(path).name
        return f"[{text}]({rel})"

    def cell(text) -> str:
        return str(text).replace("|", " / ").replace("\n", " ")

    lines = [
        "# NorthStarCpp — Capability Registry", "",
        "> GENERATED: `python tools/capability_registry.py --write`.",
        "> Do not manually maintain this page; edit",
        "> [capability_registry.json](../architecture/capability_registry.json)",
        "> to change a capability statement, and",
        "> [module_catalog.json](../architecture/module_catalog.json)",
        "> to change module ownership.", "",
        f"Source snapshot: **{registry['as_of']}**. Source version from CMake:",
        f"**{version()}**. The working tree can contain uncommitted changes;",
        "a source file or CTest definition is **not** a passing current-build test.",
        "This document is a *feature inventory*, not an engine 1.0 release certification.", "",
        "## Coverage overview", "",
        "| Status | Entries | Meaning |",
        "| --- | ---: | --- |",
    ]
    for status, explanation in registry["status_definitions"].items():
        lines.append(f"| `{status}` | {counts[status]} | {cell(explanation)} |")
    lines += [
        "", "### Evidence levels", "",
        "Feature statuses describe the scope of implementation, while validation",
        "describes **what is actually substantiated**. Every claim links to its",
        "source, test declaration and one detailed document; test declaration",
        "alone never implies a PASS.", "",
        "| Evidence | Interpretation |", "| --- | --- |"
    ]
    for key, expl in registry["verification_definitions"].items():
        lines.append(f"| `{key}` | {cell(expl)} |")
    lines += [
        "", "## Feature inventory", "",
        "In the implementation column, directories are valid source owners.",
        "QA scopes are explicitly qualified; known limitations are not silently",
        "upgraded into unsupported claims.", ""
    ]
    domain_order = [
        "Foundation", "Rendering", "Physics / Gameplay",
        "Audio / UI", "Editor / Tools", "Release"
    ]
    for domain in domain_order:
        items = groups.get(domain, [])
        if not items:
            continue
        lines += [f"### {domain} ({len(items)})", "",
                  "| ID / capability | State | Evidence | Owner and source | Tests | Limit |",
                  "| --- | --- | --- | --- | --- | --- |"]
        for item in sorted(items, key=lambda i:i["id"]):
            name = cell(item["name"])
            sources = ", ".join(link(p) for p in item["sources"])
            tests = ", ".join(link(p) for p in item["tests"]) or "—"
            owner = link(item["owner_doc"], "Specification / QA")
            lines.append(
                f"| `{item['id']}` — {name} | `{item['status']}` "
                f"| `{item['verification']}` "
                f"| {owner}; {sources} | {tests} | {cell(item['limit'])} |"
            )
        lines.append("")

    lines += [
        "## Provider/module ownership (derived)", "",
        "This table is derived only from the existing architecture module catalog.",
        "The presence of a CMake target **does not** mean a provider is",
        "currently selected or has passed runtime substitution tests.", "",
        "| Module ID | Capability ID | CMake target(s) | Classification |",
        "| --- | --- | --- | --- |"
    ]
    for item in sorted(catalog["modules"], key=lambda x: x["id"]):
        if item["kind"] not in ("provider", "optional_provider"):
            continue
        lines.append(
            f"| `{item['id']}` | `engine.{item.get('capability','—')}` "
            f"| {', '.join('`'+x+'`' for x in item.get('targets',[]))} "
            f"| {item['kind']} |"
        )
    lines += [
        "", "## Source-of-truth rules", "",
        "The module registry, capability registry and generated index have",
        "non-overlapping responsibilities. A dated engineering report is a",
        "historical record and may conflict with a later current state.",
        "This inventory is updated **only** when source paths, tests and",
        "limitations are verified against the relevant build.",
        "Current production blockers and certification remain in",
        "[Current Status](CURRENT_STATUS.md); the release exit criteria remain",
        "in [1.0 Execution Plan](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md).", "",
        "To refresh the generated documents:", "",
        "```powershell",
        "python tools/capability_registry.py --write",
        "python tools/capability_registry.py --feature render.vulkan",
        "python tools/capability_registry.py --feature editor.api --json",
        "python tools/docs_audit.py --write-index",
        "python tools/docs_audit.py --check",
        "```", ""
    ]
    return "\n".join(lines)


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--feature", metavar="ID_OR_TEXT",
                        help="look up a capability by ID or name substring")
    args = parser.parse_args()
    registry, modules = load()
    issues = verify(registry, modules)
    expected = document(registry, modules)
    current = TARGET.exists() and TARGET.read_text(encoding="utf8") == expected
    if args.write and not issues:
        TARGET.write_text(expected, encoding="utf8", newline="\n")
        current = True
    result = {
        "source_version": version(),
        "capabilities": len(registry.get("capabilities", [])),
        "module_catalog_count": len(modules["modules"]),
        "status_counts": dict(Counter(x["status"] for x in registry["capabilities"])),
        "issues": issues, "generated_document_current": current
    }
    if args.feature:
        needle = args.feature.casefold()
        matches = [item for item in registry["capabilities"]
                   if needle in item["id"].casefold() or
                   needle in item["name"].casefold()]
        if args.json:
            print(json.dumps(matches, ensure_ascii=False, indent=2))
        else:
            for item in matches:
                print(f"{item['id']} — {item['name']}")
                print(f"  status: {item['status']}; evidence: {item['verification']}")
                print(f"  sources: {', '.join(item['sources'])}")
                print(f"  tests: {', '.join(item['tests']) or '(none)'}")
                print(f"  documentation: {item['owner_doc']}")
                print(f"  limitation: {item['limit']}")
        return 1 if issues else (0 if matches else 2)
    if args.json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
    else:
        print(f"NorthStarCpp {result['source_version']} — "
              f"{result['capabilities']} capabilities, "
              f"{result['module_catalog_count']} modules")
        print("statuses:", result["status_counts"])
        for issue in issues:
            print("ERROR:", issue)
        print("generated_document_current:", current)
    return 1 if issues or (args.check and not current) else 0


if __name__ == "__main__":
    sys.exit(run())
