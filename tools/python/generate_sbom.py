#!/usr/bin/env python3
"""Generate a CycloneDX inventory for Soft Rasterizer."""
from __future__ import annotations

import argparse
import hashlib
import json
import uuid
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "sbom.cdx.json"


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def file_component(name: str, version: str, filename: str, license_expression: str,
                   description: str) -> dict:
    path = ROOT / filename
    return {
        "type": "library",
        "bom-ref": f"pkg:generic/{name}@{version}",
        "name": name,
        "version": version,
        "scope": "required",
        "description": description,
        "purl": f"pkg:generic/{name}@{version}",
        "licenses": [{"expression": license_expression}],
        "hashes": [{"alg": "SHA-256", "content": digest(path)}],
        "externalReferences": [{"type": "website", "url": "https://github.com/nothings/stb"}],
        "properties": [{"name": "raster:vendored-path", "value": filename}],
    }


def build_components() -> list[dict]:
    return [
        file_component("stb_image", "2.30", "third_party/stb_image.h",
                       "MIT OR LicenseRef-Public-Domain",
                       "Vendored single-header image decoder; project currently uses PNG decode."),
        file_component("stb_image_write", "1.16", "third_party/stb_image_write.h",
                       "MIT OR LicenseRef-Public-Domain",
                       "Vendored single-header PNG writer."),
        {
            "type": "library",
            "bom-ref": "pkg:generic/meshoptimizer@1.3",
            "name": "meshoptimizer",
            "version": "1.3",
            "scope": "optional",
            "description": "Optional mesh preprocessing dependency; fetched at a pinned upstream commit or provided by the consumer.",
            "purl": "pkg:generic/meshoptimizer@1.3",
            "licenses": [{"license": {"id": "MIT"}}],
            "externalReferences": [{"type": "vcs", "url": "https://github.com/zeux/meshoptimizer"}],
            "properties": [{"name": "raster:git-commit", "value": "9e1f07b159d3cb777f1c67ed31fc11fd117986f4"}],
        },
        {
            "type": "library",
            "bom-ref": "pkg:generic/SDL3",
            "name": "SDL3",
            "scope": "optional",
            "description": "Optional viewer-only dependency; supplied by the build environment and not vendored in this source archive.",
            "licenses": [{"license": {"id": "Zlib"}}],
            "externalReferences": [{"type": "website", "url": "https://www.libsdl.org/"}],
        },
    ]


def build_bom(components: list[dict]) -> dict:
    serial_seed = "soft-rasterizer-10.0.0:" + ":".join(c.get("bom-ref", "") for c in components)
    serial = "urn:uuid:" + str(uuid.uuid5(uuid.NAMESPACE_URL, serial_seed))
    return {
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "serialNumber": serial,
        "version": 1,
        "metadata": {
            "timestamp": datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z"),
            "component": {
                "type": "library",
                "bom-ref": "pkg:generic/soft-rasterizer@10.0.0",
                "name": "Soft Rasterizer",
                "version": "10.0.0",
                "description": "CPU-only C++17 software rasterizer and its source distribution.",
                "licenses": [{"license": {"id": "MIT"}}],
            },
            "tools": [{"vendor": "Soft Rasterizer project", "name": "generate_sbom.py", "version": "1.0"}],
        },
        "components": components,
        "dependencies": [{"ref": "pkg:generic/soft-rasterizer@10.0.0", "dependsOn": [
            "pkg:generic/stb_image@2.30", "pkg:generic/stb_image_write@1.16"
        ]}],
        "properties": [
            {"name": "raster:optional-feature", "value": "meshoptimizer"},
            {"name": "raster:optional-feature", "value": "SDL3 viewer"},
            {"name": "raster:note", "value": "Optional components are listed for build configurations that enable them; they are not required by the default offline core build."},
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify recorded component hashes and version without rewriting the SBOM")
    args = parser.parse_args()
    components = build_components()
    if args.check:
        try:
            existing = json.loads(OUTPUT.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise SystemExit(f"SBOM missing or invalid: {exc}")
        recorded = {component.get("bom-ref"): component for component in existing.get("components", [])}
        errors = []
        if existing.get("bomFormat") != "CycloneDX" or existing.get("specVersion") != "1.5":
            errors.append("unexpected CycloneDX format/version")
        if existing.get("metadata", {}).get("component", {}).get("version") != "10.0.0":
            errors.append("SBOM metadata version is not 10.0.0")
        for component in components:
            old = recorded.get(component["bom-ref"])
            if old is None:
                errors.append(f"missing component {component['name']}")
                continue
            expected_hashes = component.get("hashes", [])
            if old.get("hashes", []) != expected_hashes:
                errors.append(f"hash mismatch for {component['name']}")
        if errors:
            raise SystemExit("SBOM check failed: " + "; ".join(errors))
        print(f"SBOM verified: {len(components)} components and vendored SHA-256 hashes match")
        return 0
    bom = build_bom(components)
    OUTPUT.write_text(json.dumps(bom, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Wrote {OUTPUT.relative_to(ROOT)} with {len(components)} components")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
