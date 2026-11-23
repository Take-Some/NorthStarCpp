"""Update the Ninja input stamp when the runtime asset inventory changes."""
import argparse
import json
import os
from pathlib import Path
from tempfile import NamedTemporaryFile

from asset_pipeline import scan_paths


def update(root: Path, output: Path) -> None:
    records = []
    for name, path in scan_paths(root).items():
        stat = path.stat()
        records.append((name, stat.st_size, stat.st_mtime_ns))
    data = json.dumps(records, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if output.is_file() and output.read_bytes() == data:
        return
    output.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=output.parent, delete=False) as temp:
        temp.write(data)
    try:
        os.replace(temp.name, output)
    finally:
        Path(temp.name).unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    update(args.root, args.output)
