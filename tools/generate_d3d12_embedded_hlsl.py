#!/usr/bin/env python3
"""Generate provider-shared C++ shader-string headers from builtInShaders/d3d12/.

Authored HLSL must never be edited in modules/render/shared/*_hlsl.hpp.
Only the raw shader body is regenerated: comments, exported C++ symbol names,
namespace declarations and existing D3D11/D3D12 ABI stay byte-for-byte
compatible. Use --check in CI to detect unsynchronized generated headers.
"""
from __future__ import annotations

import argparse
import re
import sys
from builtin_shaders import ENGINE, SOURCE_ROOT, manifest, validate_layout


def run(check_only: bool = False) -> int:
    validate_layout()
    entries = [
        item for item in manifest()["sources"]
        if "embedded_symbol" in item
    ]
    if not entries:
        raise RuntimeError("No embedded-HLSL sources listed in shader manifest")
    modified = 0
    for item in entries:
        path = SOURCE_ROOT / item["path"]
        target = ENGINE / item["generated_header"]
        source = path.read_text(encoding="utf-8")
        original = target.read_text(encoding="utf-8")
        symbol = item["embedded_symbol"]
        delimiter = re.escape(item["raw_delimiter"])
        pattern = (
            r"(inline constexpr char\s+" + re.escape(symbol) +
            r"\[\]\s*=\s*R\"" + delimiter + r"\()"
            + r"(.*?)"
            + r"(\)" + delimiter + r"\";)"
        )
        match = re.search(pattern, original, re.DOTALL)
        if match is None:
            raise RuntimeError(f"HLSL header symbol not found: {target}:{symbol}")
        if match.group(2) == source:
            continue
        if check_only:
            print(f"STALE built-in shader: {target} != {path}", file=sys.stderr)
            modified += 1
            continue
        output = original[:match.start()] + match.group(1) + source + match.group(3) + original[match.end():]
        target.write_text(output,encoding="utf-8")
        modified += 1
        print(f"REGENERATED {item['generated_header']} from {item['path']}")
    if check_only and modified:
        raise RuntimeError(f"{modified} embedded shader header(s) out of sync")
    print(f"PASS: {len(entries)} HLSL shader strings identical to builtInShaders "
          + ("(no writes)" if check_only else f"({modified} updated)"))
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true",
                        help="verify generated headers without writing files")
    arguments = parser.parse_args()
    return run(arguments.check)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
