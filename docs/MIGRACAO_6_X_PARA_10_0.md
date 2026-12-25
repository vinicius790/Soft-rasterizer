# Guia de migração — Soft Rasterizer 6.x → 10.0.0

Este guia resume as mudanças mais relevantes para aplicações que utilizavam a linha 6.x. A versão 10.0.0 é uma versão major: recompile a aplicação e não presuma compatibilidade binária com bibliotecas compiladas contra 6.x.

## 1. Build e consumo CMake

A dependência exportada continua disponível como `raster::core`, agora com pacote versionado `soft_raster`:

```cmake
find_package(soft_raster 10.0.0 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE raster::core)
```

A instalação gera `include/raster/export.hpp`; os consumidores não devem criar sua própria definição de `RASTER_API`. A biblioteca pode ser construída estática ou compartilhada por `BUILD_SHARED_LIBS`. `Threads` é propagada pelo pacote. meshoptimizer e SDL3 são opcionais e só entram quando suas opções correspondentes são habilitadas.

## 2. Headers públicos

É possível incluir componentes individuais como antes ou usar o novo agregador:

```cpp
#include <raster/raster.hpp>
```

A versão pode ser consultada em `raster/version.hpp` por `RASTER_VERSION_MAJOR`, `RASTER_VERSION_MINOR`, `RASTER_VERSION_PATCH` ou pelas constantes `raster::version_major`, `raster::version_minor` e `raster::version_patch`.

## 3. Pipeline, workers e contexto

`PipelineConfig::worker_threads` controla o máximo de participantes do draw: `1` força execução serial; valores maiores limitam o trabalho concorrente; `0` usa o orçamento do contexto (hardware concurrency limitado a 32 por contexto). Para controlar ciclo de vida e isolamento, crie `RenderContext` e associe-o a `Pipeline::context` ou a `SceneRenderOptions::context`:

```cpp
raster::RenderContext context{4};
raster::Pipeline pipeline;
pipeline.context = &context;
pipeline.config.worker_threads = 4;
```

O ponteiro de contexto é não proprietário: o contexto deve permanecer vivo durante todos os draws que o utilizam. O contexto serial pode ser criado com `RenderContext{1}`. O contexto padrão process-wide continua disponível quando o ponteiro é nulo, para compatibilidade de uso simples.

`cache_vertex_outputs` é opcional e deve ser habilitado apenas quando o vertex shader for determinístico, sem efeitos colaterais e seguro para avaliação em paralelo.

## 4. Shader e saída de fragmento

O tipo `FragmentShader` agora produz `FragmentOutput`, com RGB linear, alpha e `discard`. Lambdas que retornam `Vec3` continuam sendo conversíveis para saída opaca:

```cpp
pipeline.fs = [](const raster::FSIn& in) -> raster::Vec3 {
    return in.color.xyz();
};
```

Para alpha:

```cpp
pipeline.fs = [](const raster::FSIn&) -> raster::FragmentOutput {
    return {{1.0f, 0.2f, 0.1f}, 0.5f, false};
};
pipeline.config.blend_mode = raster::BlendMode::Alpha;
pipeline.config.depth_write = false;
```

O teste de profundidade (`depth_test`) e a escrita (`depth_write`) são estados independentes. Alpha blending é dependente de ordenação; o renderizador ordena objetos transparentes pelo centro dos bounds, não realiza OIT nem ordenação por triângulo.

## 5. Materiais e texturas

`PbrMaterial` usa `AlphaMode::Opaque`, `AlphaMode::Mask` ou `AlphaMode::Blend`, com `alpha_cutoff` para máscara e `double_sided` para faces de duas orientações. Fatores PBR e iluminação trabalham em RGB linear.

Texturas decodificadas por `Texture::from_rgb8`/`load_png_texture` são convertidas de sRGB para linear; dados como normal, roughness, metallic e occlusion devem usar `TextureColorSpace::Linear` ou `from_rgb8_linear`. A textura possui modos de endereço `Repeat`, `Clamp`, `Mirror`, filtros `Nearest`/`Linear` para mag/min e escolha de mipmap `None`/`Nearest`/`Linear`. O contrato do canal alpha permanece separado da cor RGB.

## 6. Importadores e ownership

Use `load_obj_asset()` para OBJ/MTL e `load_gltf()` para glTF/GLB. Os objetos `ObjAsset` e `GltfAsset` são donos das malhas/texturas que os materiais referenciam. Mantenha o asset vivo enquanto renderizar a `Scene` contida nele.

Os importadores aceitam caminhos de recursos locais dentro do diretório permitido; não fazem download de URLs remotas. A implementação glTF da 10.0.0 cobre um subconjunto estático documentado, não skinning, animação, morph targets ou todas as extensões Khronos.

## 7. Formato `.rmesh`

A gravação atual produz RSMH v3, que inclui vertex color e metadados de submesh/material-library. O carregador mantém leitura de RSMH v1 e v2 e preenche cores ausentes com branco opaco. A ferramenta `raster_assetc` converte geometria e metadados OBJ; valores PBR e bytes de texturas não são incorporados ao arquivo v3.

## 8. Mudanças de comportamento e limites

- Transformações com determinante negativo corrigem winding/culling e handedness de tangentes.
- `make_cube()` gera uma base tangente validada.
- OBJ/MTL preserva submeshes e associa mapas suportados; operações clássicas não equivalentes a PBR podem ser aproximadas e reportadas em warnings.
- glTF/GLB preserva materiais metálico/roughness, imagens, samplers core e transformações estáticas de nós suportadas.
- A leitura e gravação `.rmesh` são versionadas; gravações novas usam v3.
- Não há promessa de compatibilidade ABI com aplicações 6.x. Recompile os consumidores e revalide golden images.

## 9. Verificações após a migração

1. Configure e compile em Debug e Release.
2. Execute CTest com `--output-on-failure`.
3. Rode ASan/UBSan e TSan em builds separados.
4. Compile e execute o consumidor de `tests/package_consumer` contra a instalação limpa.
5. Valide assets com `raster_assetc` e `tools/python/asset_manifest.py --check`.
6. Compare imagens de referência e benchmark no hardware de destino.

## Cena, visibilidade e LOD

`SceneRenderOptions::frustum_culling` fica habilitado por padrão e descarta objetos apenas quando os oito cantos da AABB transformada estão fora de um mesmo plano de clip. Use `false` para reproduzir o comportamento sem culling. `SceneObject::lods` aceita malhas alternativas compartilhadas com limiares `min_distance` estritamente crescentes; a seleção é feita pela distância entre a câmera e o centro da malha base. `SceneRenderStats` informa objetos cullados e objetos que selecionaram um LOD.
