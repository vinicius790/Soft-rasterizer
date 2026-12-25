# Arquitetura do Soft Rasterizer 10.0.0

## Visão geral

Soft Rasterizer é uma biblioteca C++17 de rasterização 3D por software. O núcleo é headless e executa o pipeline na CPU; a apresentação em janela é uma aplicação SDL3 opcional, separada da biblioteca. Aplicações podem integrar a API pública por headers individuais ou pelo agregador `raster/raster.hpp`.

```text
OBJ/MTL | glTF/GLB | RSMH .rmesh | Mesh procedural
                     |
             Asset loaders + limits
                     |
           Scene / Camera / Materials
                     |
       Vertex shader + optional vertex cache
                     |
       Homogeneous clipping (6 frustum planes)
                     |
      viewport / winding-aware face culling
                     |
       triangle setup + contiguous tile bins
                     |
       top-left coverage / MSAA / depth test
                     |
   perspective-correct interpolation + UV gradients
                     |
      fragment shader / PBR / alpha / blending
                     |
       linear HDR framebuffer + depth buffer
                     |
       MSAA/SSAA resolve + tone map + PNG
```

## Módulos públicos e internos

- `version.hpp`: versão de build, `Version` e `version_string`.
- `raster.hpp`: header agregador da API pública.
- `math.hpp`: vetores, matrizes column-major, transformações e utilitários geométricos.
- `mesh.hpp` / `mesh.cpp`: `Vertex`, `Mesh`, `MeshSubmesh`, parser OBJ de baixo nível, malhas procedurais, normais/tangentes, bounds e validação.
- `obj.hpp` / `obj.cpp`: pipeline OBJ/MTL de alto nível. Separa grupos/submeshes, associa materiais, carrega mapas locais dentro do diretório raiz permitido e mantém malhas/texturas vivas no `ObjAsset`.
- `gltf.hpp` / `gltf.cpp`: loader glTF 2.0 JSON e GLB 2.0, parser JSON interno, buffers, accessors/sparse accessors, primitivas triangulares, hierarquia estática, materiais e recursos limitados.
- `mesh_tools.cpp`: geração de geometria e formato RSMH `.rmesh` v1/v2/v3; gravação transacional, checksum e leitura retrocompatível.
- `mesh_optimization.cpp` (opcional): adaptador para meshoptimizer upstream v1.3; não faz parte do build padrão.
- `camera.cpp` / `scene.cpp`: câmeras, lista de objetos, filtros de camada, renderização de cenas, composição por material/luz e estatísticas.
- `material.hpp` / `material.cpp`: Cook–Torrance metallic-roughness, GGX/Smith/Schlick, mapas PBR, alpha modes e integração de IBL/shadow maps.
- `texture.cpp`: decode PNG via stb, canais alpha, conversão de espaço de cor, mipmaps, sampling, cubemap seamless e geração offline de irradiância/ambiente GGX/LUT BRDF.
- `pipeline.hpp` / `pipeline.cpp`: render context, scheduler de tiles, clipping, setup, cache opcional de vertex output, depth/color/blend e rasterização.
- `framebuffer.cpp`: buffers RGBA/HDR, depth, resolve MSAA/SSAA, tone mapping, PNG e hash de regressão.
- `shadow.cpp`: depth shadow map e PCF.
- `clip.cpp`: clipping 2D de segmentos Cohen–Sutherland.
- `tools/assetc.cpp`: conversor OBJ/MTL para RSMH `.rmesh`; preserva ranges e nomes de submesh/material library.
- `tools/viewer_sdl.cpp`: viewer SDL3 opcional que consome OBJ, glTF/GLB e `.rmesh`.
- `tools/benchmark.cpp`: medição serial/paralela com warm-up, mediana, p95, mínimo/máximo e hash por configuração.

## Contexto de renderização e paralelismo

`RenderContext` é um objeto explícito, não copiável e independente. Cada contexto mantém seu scheduler/pool persistente; o caller deve mantê-lo vivo enquanto qualquer `Pipeline` ou `SceneRenderOptions` o referencia. Se `Pipeline::context` for nulo, a API usa um contexto padrão de processo para preservar compatibilidade.

`RenderContext(0)` seleciona `hardware_concurrency()` com fallback seguro e limite superior de 32 workers. `PipelineConfig::worker_threads` limita quantos workers participam de um draw; zero utiliza o limite do contexto. O código pode escolher o caminho serial em desenhos pequenos para evitar overhead de agendamento.

`render_scene()` mantém um cache local de bounds por malha, seleciona `SceneMeshLod` pela distância ao centro da malha base e executa culling conservador por AABB em clip space. Um objeto só é descartado se todos os oito cantos transformados estiverem fora do mesmo plano; o recurso pode ser desativado em `SceneRenderOptions::frustum_culling`.

Os tiles são particionados de modo que apenas um worker escreve em cada região de pixels por draw. O binning armazena offsets contíguos de listas de triângulos por tile. A ordem da malha dentro de cada tile é preservada para manter o comportamento de depth/blend previsível. O scheduler aceita contextos separados executando cenas distintas simultaneamente, desde que os recursos compartilhados sejam somente leitura e os shaders obedeçam ao contrato de concorrência.

### Cache de vertex shader

`cache_vertex_outputs` permite executar o vertex shader uma vez por vértice indexado e reutilizar os resultados nas referências repetidas. Só deve ser ativado se o shader for determinístico, puro e sem efeitos colaterais. Desativado, a API mantém a semântica tradicional de invocar o shader durante o processamento de cada referência necessária.

### Exceções e shaders

Exceções emitidas por shaders em tarefas worker são recolhidas e propagadas ao thread chamador depois que a sincronização do draw termina. Shaders customizados que compartilham estado mutável devem sincronizá-lo; a API não serializa automaticamente recursos definidos pelo usuário.

## Pipeline de triângulos e interpolação

1. Vertex shader recebe os atributos `Vertex` e produz `VSOut`.
2. Vértices e dados não finitos são rejeitados.
3. Triângulos são recortados no espaço homogêneo contra os seis planos canônicos.
4. A transformação de viewport e o sinal do determinante linear da transformação do modelo determinam a orientação de culling e a handedness da base tangente.
5. Triângulos válidos são preparados, delimitados e distribuídos em tiles por um binning de duas passagens.
6. O rasterizador avalia cobertura top-left e posições de amostra, depth test e interpolação baricêntrica perspectiva-correta.
7. Derivadas de UV são reconstruídas a partir dos planos de `uv/w` e `1/w`; o sampler seleciona LOD.
8. Fragment shader pode descartar, escrever alfa ou produzir cor.
9. O estado de blend aplica `Opaque`, `Alpha` ou `Additive`; depth test, depth write e color write são independentes.

Para pesos baricêntricos de tela `λᵢ`, um atributo `a` é reconstruído por:

\[
a = \frac{\sum_i \lambda_i(a_i/w_i)}{\sum_i \lambda_i/w_i}
\]

## Materiais, alfa e transparência

`PbrMaterial` implementa metallic-roughness, com fator base, alpha mode, cutoff, double-sided e mapas de base color, metallic-roughness, metalness, roughness, normal, occlusion, emissive e opacity. Os modos são:

- `Opaque`: alfa final é tratado como opaco.
- `Mask`: fragmentos abaixo de `alpha_cutoff` são descartados.
- `Blend`: alfa do fragmento participa do blending.

Na renderização de cena, objetos transparentes são ordenados back-to-front no nível do objeto. Isso não é OIT e não ordena triângulos dentro de um único mesh; cenas com transparência complexa precisam decompor objetos ou aceitar as limitações do método.

Os estados de pipeline permitem controlar depth test e depth write separadamente. Para superfícies transparentes, normalmente se usa depth test ligado e depth write desligado, mas a configuração correta depende da cena.

## Iluminação, sombras e IBL

O shader PBR aceita até 16 luzes direcionais e 256 pontuais por draw. Cada luz direcional pode possuir seu próprio `ShadowMap`, matriz light-view-projection, bias e raio PCF. O mapa legado global é usado apenas quando há exatamente uma luz direcional, evitando aplicar uma única projeção a múltiplas luzes.

A geração de shadow map respeita o `layer_mask` usado pela renderização de cena. A iluminação baseada em imagem pode receber:

- `environment`: cubemap especular prefiltrado GGX;
- `diffuse_environment`: cubemap de irradiância difusa;
- `brdf_lut`: textura de integração split-sum, R = scale, G = bias.

As funções de geração de IBL são utilitários CPU/offline e podem ser custosas. O chamador deve medir resolução e amostras adequadas para o orçamento da aplicação. A ausência da LUT mantém um caminho aproximado por Fresnel Schlick; para a resposta split-sum use uma LUT gerada e associada ao material.

## Assets e propriedade de recursos

`GltfAsset` e `ObjAsset` são proprietários das malhas/texturas que seus objetos e materiais referenciam. Devem permanecer vivos durante a renderização. A API de baixo nível usa ponteiros não proprietários para texturas, cubemaps, shadow maps e BRDF LUT; o chamador é responsável pela vida útil.

Os carregadores aplicam limites de arquivo, buffers, quantidade de nós/primitivas, vértices/índices, texturas e pixels. Recursos externos são resolvidos dentro do diretório raiz de asset; caminhos absolutos e path traversal são rejeitados. A opção de permissões de recursos externos no glTF pode desativar buffers/imagens laterais.

O parser de glTF atual é interno e não depende de cgltf. Ele implementa um subconjunto explícito da especificação e emite warnings para recursos que não interpreta. O pipeline OBJ/MTL faz aproximações de propriedades MTL clássicas para metallic-roughness; não é um conversor de equivalência física universal.

## Espaço de cor e framebuffer

Dados de material e shading são tratados em RGB linear. Texturas de cor são convertidas de sRGB para linear na importação; texturas numéricas ficam em linear. O framebuffer pode operar com alvo HDR e tone mapping. Resolve MSAA/SSAA combina as amostras em luz linear antes de codificar a cor de saída em sRGB. Alpha é filtrado separadamente e preservado pelas texturas RGBA.

## Formato binário RSMH

A versão 3 grava position, normal, UV, tangent e vertex color por vértice, índices, metadados de submeshes e referências a bibliotecas MTL. O payload tem CRC-32 e a gravação usa arquivo temporário seguido de substituição. O loader mantém suporte a versões 1 e 2, preenchendo vertex color branco para versões antigas. Consulte `PIPELINE_DE_ASSETS.md` para o layout e limitações.

## Segurança e contratos

- Importadores têm limites configuráveis e tetos absolutos internos.
- OBJ/MTL e glTF/GLB restringem recursos locais ao diretório raiz do asset e limitam bytes/pixels/contagens.
- Índices, ranges, dimensões, metadados, CRC e valores finitos são validados antes de publicar objetos na saída.
- Falhas dos importadores não substituem o objeto de saída já existente.
- Recursos referenciados por ponteiro não são proprietários; não devem ser destruídos durante o draw.
- Não mutar meshes, scenes, texturas ou buffers enquanto outra thread estiver renderizando-os.
- Fuzzing e sanitizadores cobrem superfícies específicas; não equivalem a certificação contra todos os arquivos hostis.

## Limitações explícitas da 10.0.0

Não estão implementados: skeletal animation/skinning, morph targets, TAA, filtragem anisotrópica, stencil buffer, order-independent transparency, ordenação transparente por triângulo, cascaded shadow maps, PCSS, ray tracing, SIMD obrigatório, LOD automático completo, viewer para edição/inspeção avançada, container de assets com materiais/texturas embutidos e conformidade total de todas as extensões glTF/MTL. O viewer SDL3 é opcional e precisa de SDL3 instalado. Os headers stb vendorizados permanecem nas versões anotadas em `third_party/README.md` até que a atualização upstream integral seja aplicada e validada.
