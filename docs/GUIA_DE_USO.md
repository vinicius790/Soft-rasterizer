# Guia de uso e integração — 10.0.0

## 1. O que a biblioteca oferece

`soft_raster` transforma malhas indexadas em framebuffer por rasterização CPU. O núcleo não cria janela e não depende de API de GPU. Pode ser usado em aplicações headless, testes, ferramentas de conversão e visualizadores próprios.

Principais sistemas: pipeline programável; clipping/culling; tiles e `RenderContext`; cache opcional de vertex shader; MSAA/SSAA; depth/blend configuráveis; texturas PNG/mipmaps; PBR metallic-roughness; alpha modes; sombras por luz; cubemap/IBL; OBJ/MTL; glTF/GLB estático; RSMH `.rmesh` e pacote CMake instalável.

## 2. Build rápido

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

No Visual Studio:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

## 3. Executáveis e utilitários

```bash
# Demonstração básica
./build/soft_raster output/basic.png 1280 720 2

# Grade PBR
./build/soft_raster_pbr_demo output/pbr.png 1280 960

# OBJ/MTL -> RSMH .rmesh (geometria e metadados)
./build/raster_assetc scene.obj output/scene.rmesh

# Modo estrito (falha para MTL ausente e diretivas OBJ não suportadas)
./build/raster_assetc scene.obj output/scene.rmesh --strict

# Benchmark: 15 medições por configuração, 2 warm-ups; parâmetros opcionais
./build/raster_bench 20 192

# Verificar os assets versionados
python tools/python/asset_manifest.py --check
```

`raster_assetc` preserva submesh ranges e nomes de objeto/grupo/material. RSMH não embute valores PBR/texturas; preserve MTL e imagens como sidecars.

## 4. API pública e versão

O header agregador é `raster/raster.hpp`; headers especializados também podem ser incluídos individualmente.

```cpp
#include <raster/raster.hpp>

int main() {
    raster::RenderContext context(4);
    raster::Pipeline pipeline;
    pipeline.context = &context;
    pipeline.config.worker_threads = 0; // respeita o limite do contexto
    pipeline.config.cache_vertex_outputs = true; // somente shader determinístico/puro

    const raster::Version v = raster::version;
    return v.major == 10 ? 0 : 1;
}
```

`RenderContext` não é copiável. Deve permanecer vivo enquanto `Pipeline::context` ou `SceneRenderOptions::context` apontar para ele. Um pipeline com contexto nulo usa o scheduler padrão de processo.

## 5. Carregar e renderizar OBJ/MTL

```cpp
#include <raster/raster.hpp>

raster::ObjAsset asset;
raster::ObjAssetOptions import_options;
import_options.strict_missing_resources = true;
std::string error;
if (!raster::load_obj_asset("assets/scene.obj", asset, import_options, &error)) {
    // Não utilizar a saída quando o carregamento falhar.
    return 1;
}
for (const std::string& warning : asset.warnings) {
    // Registrar ou apresentar warnings de diretivas e materiais não suportados.
}

raster::Camera camera;
camera.position = {0.0f, 1.0f, 4.0f};
camera.target = {0.0f, 0.0f, 0.0f};
raster::Framebuffer target(1280, 720, 1);
raster::RenderContext context(8);
raster::SceneRenderOptions options;
options.context = &context;
(void)raster::render_scene(asset.scene, camera, target, options);
return raster::write_png(target, "scene.png") ? 0 : 1;
```

Mantenha `asset` vivo até terminar todos os draws: ele é dono de meshes e texturas referenciados pela cena e materiais.

## 6. Carregar e renderizar glTF/GLB

```cpp
raster::GltfAsset asset;
raster::GltfLoadOptions limits;
limits.max_file_bytes = 128u * 1024u * 1024u;
limits.strict_optional_extensions = true;
std::string error;
if (!raster::load_gltf("assets/scene.glb", asset, limits, &error)) {
    // Trate a entrada como rejeitada.
    return 1;
}
for (const std::string& warning : asset.report.warnings) {
    // Animações, skinning, morph targets e extensões ignoradas são reportadas.
}
raster::Camera camera;
raster::Framebuffer target(1280, 720, 1);
raster::RenderContext context(8);
raster::SceneRenderOptions options;
options.context = &context;
(void)raster::render_scene(asset.scene, camera, target, options);
return raster::write_png(target, "gltf.png") ? 0 : 1;
```

O loader da 10.0.0 é estático e cobre um subconjunto definido de glTF 2.0. Verifique sempre `asset.report.warnings`; não presuma animações, skins, câmeras, luzes ou extensões completas.

## 7. Exemplo de cena com PBR e IBL

```cpp
#include <raster/raster.hpp>
#include <memory>

int main() {
    using namespace raster;
    auto mesh = std::make_shared<Mesh>(make_uv_sphere(1.0f, 48, 32));
    compute_tangents(*mesh);

    Scene scene;
    scene.ambient_irradiance = {0.02f, 0.02f, 0.02f};
    scene.directional_lights.push_back({normalize(Vec3{-0.4f, 0.8f, 1.0f}),
                                        {1.0f, 0.96f, 0.90f}, 3.0f});
    SceneObject object;
    object.mesh = mesh;
    object.material.base_color_factor = {0.8f, 0.12f, 0.06f, 1.0f};
    object.material.metallic = 0.15f;
    object.material.roughness = 0.42f;
    scene.add_object(object);

    Camera camera;
    camera.position = {0.0f, 0.5f, 4.0f};
    camera.target = {0.0f, 0.0f, 0.0f};
    Framebuffer target(1280, 720, 1);
    target.enable_hdr(ToneMapper::ACES, 0.0f);
    RenderContext context(8);
    SceneRenderOptions options;
    options.context = &context;
    (void)render_scene(scene, camera, target, options);
    return write_png(target, "render.png") ? 0 : 1;
}
```

Para IBL, atribua `Scene::environment` e `Scene::diffuse_environment` a cubemaps prefiltrados e associe `PbrLighting::brdf_lut` ao shader/material. Os utilitários `make_diffuse_irradiance_cubemap`, `make_ggx_prefiltered_cubemap` e `make_brdf_integration_lut` executam trabalho CPU; gere esses recursos offline e reutilize-os.

## 8. Transparência

`PbrMaterial::alpha_mode` admite `Opaque`, `Mask` e `Blend`. Para materiais `Blend`, o pipeline retorna alfa e pode usar `BlendMode::Alpha` ou `BlendMode::Additive`. Ajuste `depth_test`/`depth_write` segundo o caso de uso. `render_scene` ordena objetos transparentes back-to-front por objeto; ele não ordena triângulos de uma malha nem implementa OIT.

## 9. Lifetimes, contexto e concorrência

- `SceneObject::mesh` é `shared_ptr<const Mesh>` e a cena retém a geometria.
- Materiais mantêm ponteiros não proprietários para texturas. O dono da textura precisa sobreviver ao draw.
- `ObjAsset`/`GltfAsset` retêm os recursos importados usados pela cena.
- `Scene::environment`, `Scene::diffuse_environment`, os shadow maps e `brdf_lut` são não proprietários.
- Um mesmo `RenderContext` pode ser usado por draws sequenciais; contextos distintos podem processar renderizações independentes.
- Não redimensione/mude framebuffer, mesh, texture, material, scene ou recursos compartilhados durante renderização concorrente.
- Shaders customizados precisam ser thread-safe. Habilite cache de vertex outputs somente se o vertex shader é determinístico e livre de efeitos colaterais.

## 10. Espaço de cor e mapas

Use `TextureColorSpace::SRGB` para base color/emissive e `TextureColorSpace::Linear` para normal, roughness, metallic, AO, opacity e dados numéricos. Em glTF, metallic-roughness usa G=roughness e B=metallic. Material factors são lineares.

## 11. Orçamentos de importação

`ObjLoadLimits`, `ObjAssetOptions` e `GltfLoadOptions` permitem reduzir budgets de bytes/contagens/pixels conforme a aplicação. Os valores configurados não removem tetos absolutos internos. Os carregadores locais rejeitam path traversal e caminhos que escapem do diretório raiz. Para inputs não confiáveis, use limites menores e modo estrito.

## 12. Instalação e consumo CMake

```bash
cmake --install build --prefix install
```

```cmake
find_package(soft_raster 10.0.0 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE raster::core)
```

`tests/package_consumer` demonstra consumo após instalação; a CI possui matriz estática/compartilhada por sistema operacional.

## 13. Viewer opcional

Com o pacote CMake do SDL3 instalado:

```bash
cmake -S . -B build-viewer -DRASTER_BUILD_VIEWER=ON
cmake --build build-viewer --parallel
./build-viewer/soft_raster_viewer scene.glb
```

O viewer é um apresentador simples do framebuffer, não um editor completo. SDL3 não é dependência do núcleo.

## 14. Erros e diagnóstico

Loaders retornam `bool` e opcionalmente preenchem uma mensagem. Geometrias procedurais podem lançar `std::invalid_argument` ou `std::length_error`. Use Debug, CTest, ASan/UBSan, TSan (separadamente), fuzzers e warnings. O hash do framebuffer serve para comparar mesmo build/entrada/ambiente e não é uma garantia de identidade entre arquiteturas ou compiladores.
