# Development tools

- `cpp/`: command-line tools built by CMake (`raster_assetc`, `raster_bench`, `raster_generate_assets`).
- `python/`: asset manifest/SHA-256 validation, deterministic material generation and CycloneDX SBOM generation.
- `viewer/`: optional SDL3 presentation frontend; it is not part of the CPU-only core library.
- `dev.py`: project-specific helper for configure, build, test, package and clean workflows.

All Python maintenance scripts resolve the repository root from their own location and can be run from any current working directory. Texture generation additionally requires the packages listed in `requirements-assets.txt`.
