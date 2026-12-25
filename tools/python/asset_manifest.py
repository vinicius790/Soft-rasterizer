#!/usr/bin/env python3
"""Create or verify a SHA-256 manifest for all distributable assets."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ASSET_ROOT = ROOT / "assets"
MANIFEST = ASSET_ROOT / "manifest.json"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def build_manifest() -> dict:
    entries = []
    for path in sorted(p for p in ASSET_ROOT.rglob("*") if p.is_file() and p != MANIFEST):
        entries.append({
            "path": path.relative_to(ROOT).as_posix(),
            "size_bytes": path.stat().st_size,
            "sha256": sha256(path),
        })
    return {
        "schema_version": 1,
        "purpose": "Integrity inventory for deterministic, redistributable project sample assets.",
        "entries": entries,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true", help="write/update assets/manifest.json")
    group.add_argument("--check", action="store_true", help="verify all assets against the manifest")
    args = parser.parse_args()
    actual = build_manifest()
    if args.write:
        MANIFEST.write_text(json.dumps(actual, indent=2) + "\n", encoding="utf-8")
        print(f"Wrote {MANIFEST.relative_to(ROOT)} ({len(actual['entries'])} files)")
        return 0
    try:
        expected = json.loads(MANIFEST.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        print(f"Cannot read {MANIFEST}: {exc}")
        return 1
    if expected != actual:
        expected_map = {item.get("path"): item for item in expected.get("entries", [])}
        actual_map = {item["path"]: item for item in actual["entries"]}
        missing = sorted(set(expected_map) - set(actual_map))
        added = sorted(set(actual_map) - set(expected_map))
        changed = sorted(path for path in set(expected_map) & set(actual_map)
                         if expected_map[path] != actual_map[path])
        print(f"Asset integrity check failed. Missing={missing}, added={added}, changed={changed}")
        return 1
    print(f"Asset integrity verified: {len(actual['entries'])} files, SHA-256 matches.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
