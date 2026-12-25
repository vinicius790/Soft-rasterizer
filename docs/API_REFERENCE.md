# API reference index — Soft Rasterizer 10.0.0

This file is an index of the supported public C++17 headers. The headers are the normative declarations; examples in `GUIA_DE_USO.md` and `tests/package_consumer` show the package-level usage.

## Entry point

- `#include <raster/raster.hpp>`: aggregate header for the public API.
- `raster::version_major`, `version_minor`, `version_patch`, and `raster::version_string`: compile-time library version.
- CMake package: `find_package(soft_raster 10.0.0 CONFIG REQUIRED)` and link `raster::core`.

## Public header map

| Header | Primary API | Responsibility |
|---|---|---|
| `raster/math.hpp` | `Vec2`, `Vec3`, `Vec4`, `Mat4`, transforms | Scalar math, column-major matrices and coordinate transforms. |
| `raster/framebuffer.hpp` | `Framebuffer`, pixel/depth access, resolve | Linear/HDR framebuffer storage and multisample resolve. |
| `raster/texture.hpp` | `Texture`, `CubeMap`, sampler/filter enums | Image storage, mip levels, alpha-aware sampling and environment maps. |
| `raster/mesh.hpp` | `Vertex`, `Mesh`, `MeshSubmesh`, `Bounds3`, `make_*`, `validate_mesh` | Geometry, validation, procedural meshes and `.rmesh` serialization. |
| `raster/camera.hpp` | `Camera`, `ProjectionType` | Perspective/orthographic view and projection. |
| `raster/material.hpp` | `PbrMaterial`, `PbrLighting`, `AlphaMode` | Metallic-roughness material and lighting contracts. |
| `raster/shaders.hpp` | shader input/output value types and built-in shader factories | Vertex/fragment shader interface and PBR shader helpers. |
| `raster/pipeline.hpp` | `Pipeline`, `PipelineConfig`, `RenderContext`, `BlendMode` | Clipping, tile binning, rasterization, depth/blend and worker scheduling. |
| `raster/scene.hpp` | `Scene`, `SceneObject`, `SceneRenderOptions`, `SceneRenderStats`, `render_scene` | Scene assembly, frustum culling, per-object materials/lights and statistics. |
| `raster/shadow.hpp` | `ShadowMap` and shadow helpers | Depth-only maps and PCF sampling contracts. |
| `raster/obj.hpp` | `ObjAsset`, `ObjAssetOptions`, `load_obj_asset` | OBJ/MTL high-level import and resource ownership. |
| `raster/gltf.hpp` | `GltfAsset`, `GltfLoadOptions`, `load_gltf` | Static glTF 2.0/GLB 2.0 subset import. |
| `raster/mesh_optimization.hpp` | `optimize_mesh`, `simplify_mesh` when enabled | Optional meshoptimizer vertex/index reordering and per-submesh geometric simplification for offline LOD generation. |
| `raster/line_clip.hpp` | line clipping helpers | Clip-space line clipping primitives. |
| `raster/version.hpp` | version constants | Public version identification. |

## Resource lifetime and threading

- `SceneObject::mesh` owns the base mesh; `SceneObject::lods` holds optional shared LOD meshes selected by ascending `min_distance` thresholds from the camera to the base mesh center. `Scene::add_object` validates LOD meshes and thresholds. Material texture pointers, `Scene::environment`, `Scene::diffuse_environment`, and an explicitly supplied `RenderContext*` are non-owning references.
- Keep `ObjAsset` and `GltfAsset` alive while rendering their contained scenes. They own decoded textures and meshes referenced by materials and objects.
- A `RenderContext` is non-copyable and owns its worker pool. It must outlive all draws that reference it. A null context uses the process default context.
- A mesh, framebuffer, scene, material resources or user shader state must not be mutated concurrently with a draw unless the application provides synchronization.
- Custom shaders executed by multiple workers must be thread-safe. Enable vertex-output caching only for deterministic vertex shaders without observable side effects.

## Import and rendering contracts

- OBJ/MTL and glTF/GLB imports apply explicit byte/count/pixel limits. External resources are resolved inside the asset root; paths that escape the root are rejected.
- The glTF loader is a documented static subset, not a complete implementation of every core feature or extension. Unsupported constructs are reported in `GltfLoadReport::warnings` or rejected under strict options.
- Texture sampling supports nearest/linear texel filters, mip filters and Repeat/Clamp/Mirror address modes. glTF sampler enums outside the supported specification values are rejected.
- Alpha blending is conventional and object-sorted back-to-front. It is not order-independent transparency, and triangles inside one transparent mesh are not sorted.
- Distance-based LOD selection happens before frustum culling and is reflected in `SceneRenderStats::lod_selected_objects`; triangle statistics count the selected mesh.
- Frustum culling is conservative: an object is discarded only when all corners of its transformed local AABB lie outside a common clip plane. Set `SceneRenderOptions::frustum_culling=false` to disable it.
- `.rmesh` v3 stores vertex attributes and submesh/material-library metadata; it does not embed full PBR materials or texture files.

## Source compatibility

Version 10.0.0 is a major API/ABI release. Consumers should rebuild against the installed 10.0.0 package. Changes from the 6.x line are summarized in `MIGRACAO_6_X_PARA_10_0.md`.
