# Changelog

## 10.0.0 — 2026-12-24

### API, architecture and packaging
- Consolidated the C++17 public API with `raster/raster.hpp`, public version constants and generated `RASTER_API` export annotations.
- Added independently owned `RenderContext` instances with reusable worker pools, explicit worker caps and optional deterministic vertex-output caching.
- Validated installed static and shared CMake packages with an external `find_package(soft_raster 10.0.0)` consumer on Linux/GCC.
- Added an optional SDL3 viewer target without adding a GUI or GPU dependency to the core.

### Geometry and asset pipeline
- Added high-level OBJ/MTL import with object/group/material submeshes, metallic-roughness approximation, local image maps, aggregate budgets, path sandboxing and warning/strict modes.
- Added glTF 2.0 JSON and GLB 2.0 static import with buffer URIs, GLB BIN data, accessors/sparse accessors, triangle/strip/fan primitives, node transforms, vertex colors and base metallic-roughness material support.
- Extended RSMH `.rmesh` to v3 with linear RGBA vertex colors and submesh/material-library metadata; kept v1/v2 loading and opaque-white defaults for legacy vertex colors.
- Made RSMH writes transactional using a same-directory temporary file and atomic replacement.
- Updated `raster_assetc` to use OBJ/MTL import, combine submeshes without losing their metadata, and report that material/texture payloads remain external.
- Added explicit absolute limits and security checks for externally referenced OBJ/MTL and glTF resources.

### Rendering, materials and performance
- Added independent depth test/write and blend modes (opaque, alpha and additive), PBR alpha modes OPAQUE/MASK/BLEND, and back-to-front transparent object ordering.
- Added opacity, roughness and metallic map channels, with vertex alpha/color propagation.
- Added seamless cubemap sampling/mip generation and CPU utilities for diffuse irradiance cubemaps, GGX specular prefiltering and split-sum BRDF integration LUT generation.
- Added per-directional-light shadow map association and consistent scene layer filtering for shadow passes.
- Added a two-pass contiguous tile-binning path, conservative scene frustum culling with per-frame mesh-bounds cache, visible/culled object statistics and optional cache of vertex shader outputs; benchmark now reports warm-up, min/median/p95/max and hashes for 1/2/4/automatic workers.
- Added texture nearest/linear filters and the six glTF 2.0 minification/mipmap filter combinations; invalid glTF sampler filter/wrap enums are rejected.
- Added conservative scene frustum culling with cached local bounds and distance-based LOD mesh selection; malformed LOD thresholds and geometry are rejected.
- Added optional meshoptimizer geometric simplification per submesh for offline LOD preparation, while preserving submesh/material ranges; fixed zero-length submesh anchor handling in the reorder pass.
- Corrected procedural cube tangents and protected meshoptimizer integration from reordering triangles across submesh/material ranges.

### Quality, CI and documentation
- Added regression coverage for GLTF/GLB samplers, OBJ/MTL, RSMH v2/v3, procedural cube tangents, import limits, frustum culling, distance LOD selection, package installation and asset-converter round trips.
- Added Clang libFuzzer targets for OBJ, the glTF JSON parser and image decoding.
- Added ThreadSanitizer configuration and CI job, clang-tidy job, real upstream meshoptimizer job, static/shared package-consumer matrix and Linux/Windows/macOS build matrix.
- Rewrote architecture, specification, asset pipeline, PBR, usage, technology, roadmap and QA documentation to distinguish supported behavior from explicit limitations.
- Preserved the original 33 checked-in assets and their SHA-256 manifest; the subsequent repository-organization pass catalogued an additional PBR preview (34 assets total).

### Repository organization and maintainability
- Grouped CMake target declarations into `examples/CMakeLists.txt`, `tools/CMakeLists.txt` and `tests/CMakeLists.txt`; the root CMake file now focuses on the core library, global options, dependency wiring and installation.
- Moved the basic demo out of `src/`, placed internal JSON parsing under `src/internal/`, and grouped vendored implementation code under `third_party/`.
- Organized C++ utilities, Python maintenance/generation scripts and the optional SDL3 viewer into dedicated `tools/` subdirectories.
- Grouped unit, integration, fuzz, fixture, support and Python tests into dedicated `tests/` subdirectories; added a CTest-backed golden fixture check, bringing the default CTest set to nine tests when Python is available.
- Added `.editorconfig`, a documentation index, folder-specific READMEs and pinned optional asset-generation Python requirements.
- Replaced the generic multi-project developer script with a Soft Rasterizer-specific CMake workflow helper.
- Renamed and catalogued the previously misplaced PBR preview image; the current asset manifest now covers 34 files.

### Validation in the local Linux environment (24/12/2026)
- GCC 14.2 / CMake 3.31 Release build with strict warnings: successful; CTest 8/8 after sampler, golden-pixel and frustum-culling regressions.
- ASan + UBSan: all eight suites passed after frustum culling and LOD; seven suites ran in 1.00 s and the professional suite separately in 17.57 s.
- ThreadSanitizer: all eight suites passed after frustum culling and LOD; seven suites ran in 1.20 s and the professional suite separately in 26.57 s. No sanitizer diagnostics were reported.
- Clang 17 libFuzzer smoke runs: OBJ 1,500; JSON 3,000; image decoder 1,500; no crash reported.
- Static and shared installed package consumers: compile and runtime test passed on Linux/GCC.
- Asset manifest: 33/33 files verified. Basic and PBR demos generated valid 640x480 PNGs; PBR demo rendered 26 objects and 76,802 triangles.
- Benchmark measurements and hashes are recorded in `docs/TESTES_E_QUALIDADE.md`; timings are environment-specific.

### Explicitly outstanding
- Vendored `stb_image v2.30` and `stb_image_write v1.16` were preserved; updating them to complete, verified upstream headers remains pending.
- Windows/macOS workflows, SDL3 viewer, clang-tidy and real meshoptimizer FetchContent job require remote/dependency-enabled execution; local success is not claimed.
- glTF support is a documented static subset; Khronos validator/sample-asset conformance has not been completed.
- Skeletal animation, morph targets, TAA, anisotropic filtering, OIT, cascaded/PCSS shadows, SIMD backend and a self-contained material/texture asset container remain out of scope.

## 6.0.1 — 2026-12-24

### Correções funcionais
- Corrigido o culling de triângulos e a handedness do TBN em transformações com determinante linear negativo; tangentes de mundo são ortogonalizadas contra as normais transformadas.
- Unificados os limites do formato RSMH `.rmesh` na validação, gravação e leitura: 4.000.000 vértices, 24.000.000 índices e 512 MiB de payload.
- Normais OBJ finitas porém zeradas agora são tratadas como ausentes e geradas a partir da geometria; a importação falha de modo transacional se não houver normal geométrica válida.
- O passe de shadow map de cenas agora respeita `layer_mask`, com compatibilidade mantida pelo valor padrão que inclui todas as camadas.

### Robustez e desempenho
- Introduzidos `ObjLoadLimits` configuráveis para bytes de entrada, linhas, posições, UVs, normais, faces, vértices por polígono, vértices únicos e índices. O limite de 128 vértices por face protege o ear clipping contra polígonos de custo excessivo.
- Substituída a criação de threads por draw por um pool persistente de workers; draws pequenos usam caminho serial para evitar custo de agendamento. Exceções de shaders continuam sendo propagadas ao chamador.
- Atualizada a integração de meshoptimizer para o commit imutável da release v1.3 e adicionada uma job de CI que compila/testa a dependência upstream real.
- A CI fixa actions/checkout e setup-python por SHA completo e valida a instalação com um consumidor CMake externo.

### Documentação e manutenção
- Corrigida a descrição da arquitetura da câmera/cena e documentados os filtros de camada no passe de sombras, limites do importador e orçamento RSMH.
- Corrigido o inventário documental de assets para 33 arquivos verificados.
- A atualização dos headers stb não foi aplicada nesta revisão: o ambiente de edição não conseguiu acessar o conteúdo bruto do upstream para substituir e validar os arquivos completos. As versões vendorizadas permanecem explicitamente registradas como pendência de manutenção, sem adulterar headers de terceiros.

### Validação desta revisão (24/12/2026)
- GCC 14.2 / CMake 3.31: Debug e Release compilados com avisos rigorosos; CTest 4/4 em ambas as configurações.
- AddressSanitizer + UndefinedBehaviorSanitizer: compilação concluída e CTest 4/4, sem diagnósticos dos sanitizadores.
- Clang 17 / libFuzzer: 2.500 execuções a partir do corpus OBJ, sem crash ou violação de invariantes.
- Instalação CMake em prefixo separado e consumidor externo com `find_package(soft_raster)`: compilação e execução aprovadas.
- Manifesto SHA-256: 33 assets verificados.
- Benchmark Release de referência (37.249 vértices, 73.728 triângulos, framebuffer 768×768): serial 116,065 ms; pool automático 84,030 ms; ambos produziram o mesmo hash (`0x58cdc7af82fb95cc`). O resultado é específico deste ambiente e não constitui promessa de aceleração em toda cena/hardware.
- Os dois executáveis de demonstração geraram PNGs válidos em 640×480; a demo PBR renderizou 26/26 objetos e 76.802 triângulos.
- A matriz remota Windows/Linux/macOS e o job opcional com meshoptimizer upstream real foram adicionados à CI, mas ainda dependem de execução no GitHub Actions; não são alegados como validados localmente.
- Atualização dos headers stb para v2.34/v1.19 continua pendente por indisponibilidade de transferência dos arquivos upstream completos nesta sessão; os arquivos vendorizados foram preservados sem alterações parciais.

## 6.0.0 — 2026-12-16

### New rendering systems
- Added perspective/orthographic cameras and a scene layer with object visibility, transform matrices, lighting and render statistics.
- Added metallic-roughness PBR shading (Cook–Torrance/GGX), normal/occlusion/emissive maps, and point/directional lights.
- Added linear HDR framebuffer storage, exposure and LinearClamp/Reinhard/ACES tone mapping.
- Added procedural planes, UV spheres and tori, bounds, mesh validation, generated vertex normals/tangents and versioned `.rmesh` serialization with CRC-32.

### Asset library and professional workflow
- Added four high-density binary meshes, including a 294,912-triangle procedural terrain.
- Expanded the PBR library to five tileable 1024×1024 material sets: rusted metal, blue enamel, oak wood, glazed ceramic and fine concrete.
- Added deterministic material generators, SHA-256 asset inventory/verifier, OBJ-to-binary asset converter and a 25-sphere PBR example.
- Added user/integration, PBR, asset pipeline, testing/quality and roadmap documentation; aligned CMake, README and specification at version 6.0.0.
- Extended tests to load all checked-in mesh assets and all 25 PBR texture maps; install now includes assets, docs and enabled tools/examples.

### Validation
- Debug build with strict warnings: successful.
- CTest: 4/4 suites passed, including binary asset loading and all PBR texture maps.
- PBR example: 26 scene objects and 76,802 triangles rendered to PNG.
- SHA-256 inventory: 33 assets verified.

## 5.3.0 — 2026-12-16

### Rendering and correctness
- Hardened OBJ parsing, including in-memory input, invalid-index handling, smoothing groups and concave polygon triangulation.
- Corrected normal transformation under non-uniform scale, odd-sized mipmap generation, top-left triangle coverage and perspective-correct texture gradients.
- Added depth-only shadow rendering with PCF, cube-map sampling, tiled parallel rendering and linear-light resolve for multisample/supersample output.

### Optional tooling and integrations
- Added optional mesh preprocessing through meshoptimizer 1.3 (vertex-cache, overdraw and vertex-fetch ordering).
- Added a deterministic serial/parallel CPU benchmark and a Clang libFuzzer target for OBJ input.
- Added CMake presets, clang-tidy configuration, sanitizer options and a cross-platform CI workflow.

### Packaging and documentation
- Added CMake install/export package support, contribution guidance, architecture notes and a technology research/decision record.
- Kept the default build offline and free of new mandatory third-party dependencies.

### Validation
- Debug, Release and ASan/UBSan builds: all 3/3 default tests passed in each configuration.
- Optional meshoptimizer adapter: 4/4 tests passed against a local API-compatible test stub; the real upstream dependency is fetched at the pinned v1.3 tag when explicitly enabled and network access is available.
- OBJ fuzz smoke run: 2,500 mutations completed without a crash.
- Benchmark smoke run: serial and parallel render paths produced the same framebuffer hash.
