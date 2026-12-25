# Python maintenance scripts

These scripts use the Python standard library unless otherwise noted. They resolve the project root independently of the process working directory.

| Script | Purpose | Dependencies |
|---|---|---|
| `asset_manifest.py` | Generate/check SHA-256 and byte-size inventory | Python standard library |
| `generate_sbom.py` | Generate/check CycloneDX inventory and vendored hashes | Python standard library |
| `generate_material_library.py` | Generate deterministic tileable PBR material maps | NumPy 2.3.5, Pillow 12.3.0 |
| `generate_material_textures.py` | Generate deterministic texture maps | NumPy 2.3.5, Pillow 12.3.0 |

The pinned asset-generation environment targets Python 3.11 or newer. Install optional texture-generation dependencies with `python -m pip install -r requirements-assets.txt`. The core C++ build and asset-manifest/SBOM checks do not require NumPy or Pillow.
