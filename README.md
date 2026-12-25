# 05-02 — Soft Rasterizer

**Versão 10.0.0 · C++17 · CPU-only · CMake · MIT**

Soft Rasterizer é uma biblioteca C++17 de rasterização 3D por software. O pipeline de geometria, cobertura, profundidade, shading, iluminação, texturas, materiais e framebuffer é executado na CPU. O núcleo não depende de OpenGL, Vulkan, Direct3D, WebGPU ou de uma GPU. Um viewer de janela baseado em SDL3 é opcional e permanece separado da biblioteca principal.

A versão 10.0.0 consolida um salto funcional sobre a linha 6.x: contexto independente de renderização, scheduler reutilizável, cache opcional de vertex shader, materiais transparentes, pipeline PBR com IBL, importadores OBJ/MTL e glTF/GLB, formato RSMH `.rmesh` v3, conversor de assets e embalagem CMake estática/compartilhada.

## Capacidades

### Pipeline CPU

- Vertex shader e fragment shader programáveis por `std::function`.
- Clipping homogêneo nos seis planos canônicos, divisão por `w`, viewport e culling compatível com transformações refletidas.
- Rasterização por coordenadas baricêntricas, regra top-left e interpolação perspectiva-correta de atributos.
- Derivadas de UV por fragmento, seleção de LOD, filtros `NEAREST`/`LINEAR` e seleção de mip `None`/`Nearest`/`Linear` (bilinear/trilinear).
- Depth test e depth write independentes, color write configurável, blend modes opaque/alpha/additive.
- Tiles com ordem estável, renderização serial/paralela, `RenderContext` independente, culling conservador por frustum e seleção de LOD por distância.
- Pool persistente de workers por contexto; draws pequenos podem percorrer caminho serial.
- Cache opcional dos outputs do vertex shader para shaders determinísticos e sem efeitos colaterais.
- MSAA 1/2/4/8 amostras, SSAA e resolve em luz linear.

### Materiais, iluminação e cor

- BRDF Cook–Torrance metallic-roughness com GGX, Smith/Schlick.
- Fatores e mapas base-color, metallic-roughness, metallic, roughness, normal, occlusion, emissive e opacity.
- Alpha modes `OPAQUE`, `MASK` e `BLEND`; transparência alpha e additive configuráveis no pipeline.
- Iluminação direcional e pontual, com shadow map associado individualmente às luzes direcionais.
- Cubemap com remapeamento de amostragem contínua entre faces e cadeia de mipmaps.
- Geração offline de cubemap de irradiância difusa, prefiltragem especular GGX e LUT de integração BRDF split-sum.
- Framebuffer HDR opcional, exposição e tone mapping LinearClamp, Reinhard ou ACES.
- Texturas PNG com preservação de alpha, conversão sRGB/linear, mipmaps e Repeat/Clamp/Mirror.

### Geometria e assets

- OBJ com índices positivos/negativos, referências parciais, triangulação côncava limitada, grupos de suavização, normais recuperadas e metadados de objeto/grupo/material.
- Importador de alto nível OBJ/MTL, com submeshes, propriedades metallic-roughness aproximadas e mapas de textura locais sujeitos a sandbox e limites de recursos.
- glTF 2.0 JSON e GLB 2.0: buffers externos/data URI/GLB, accessors e sparse accessors, primitivas triangulares, nós estáticos, transformações e materiais metallic-roughness básicos.
- Malhas procedurais: cubo, plano, esfera UV e toro; geração de normais/tangentes, bounds e validação.
- Formato RSMH `.rmesh` v3 com CRC-32, cor por vértice e metadados de submesh/material library; leitura retrocompatível v1/v2.
- Otimização opcional de cache/overdraw/fetch e simplificação geométrica por submesh via meshoptimizer 1.3 quando o pacote upstream real está disponível; a aplicação pode associar as malhas simplificadas aos níveis LOD da cena.

## Arquitetura do repositório

```text
.
├── .github/workflows/     CI, sanitizadores, fuzzing e validação de pacotes
├── assets/                malhas, materiais, texturas, previews e manifesto SHA-256
├── cmake/                 configuração de exportação do pacote CMake
├── docs/                  arquitetura, API, guias, segurança e relatórios
├── examples/              exemplos básicos e PBR
├── include/raster/        API pública C++17
├── src/                   implementação privada do núcleo e parser interno
├── tests/
│   ├── unit/              testes unitários
│   ├── integration/       testes de integração e regressão
│   ├── fuzz/              harnesses e corpus de fuzzing
│   ├── fixtures/          dados binários de referência
│   ├── support/           helpers de teste
│   └── package_consumer/  consumidor CMake externo
├── third_party/           bibliotecas vendorizadas e implementações upstream
└── tools/
    ├── cpp/               conversor, benchmark e gerador de malhas
    ├── python/            manifestos, SBOM e geradores de texturas
    └── viewer/            viewer SDL3 opcional
```

Os arquivos CMake de cada diretório (`examples/`, `tools/` e `tests/`) definem os alvos locais, mantendo o `CMakeLists.txt` da raiz focado na biblioteca, nas opções globais e na instalação.

## Fluxo de desenvolvimento local

`tools/dev.py` automatiza o fluxo CMake do projeto sem introduzir outro sistema de build:

```bash
python tools/dev.py configure --config Release
python tools/dev.py build --config Release
python tools/dev.py test --config Release
python tools/dev.py package
```

Use `--build-dir` para selecionar outra pasta de build e repita `--cmake-arg RASTER_BUILD_BENCHMARKS=ON` para passar definições adicionais ao CMake. O comando `package` exclui árvores de build, caches e binários gerados. Para os geradores de texturas PBR, instale opcionalmente as dependências com `python -m pip install -r requirements-assets.txt`.

## Requisitos

- CMake 3.16 ou superior (os presets de CMake exigem 3.21 ou superior).
- Compilador C++17: GCC, Clang ou MSVC.
- Threads da plataforma.
- O build padrão é offline e usa os headers stb vendorizados. Python é necessário somente para verificar/regenerar determinados assets.
- SDL3 é opcional e necessário apenas quando `RASTER_BUILD_VIEWER=ON`.
- meshoptimizer é opcional; habilitá-lo exige um pacote CMake instalado ou FetchContent/rede na primeira configuração.

## Build e testes

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
python tools/python/asset_manifest.py --check
```

Para Visual Studio:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

### Perfis opcionais

```bash
# ASan + UBSan
cmake -S . -B build-asan -DRASTER_ENABLE_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug

# ThreadSanitizer (separado de ASan/UBSan)
cmake -S . -B build-tsan -DRASTER_ENABLE_THREAD_SANITIZER=ON -DCMAKE_BUILD_TYPE=Debug

# Fuzzers: Clang/libFuzzer
cmake -S . -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DRASTER_BUILD_FUZZERS=ON

# Análise estática
cmake -S . -B build-tidy -DRASTER_ENABLE_CLANG_TIDY=ON

# Benchmark
cmake -S . -B build-bench -DRASTER_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release

# Viewer SDL3 (SDL3 CMake package deve estar instalado)
cmake -S . -B build-viewer -DRASTER_BUILD_VIEWER=ON

# meshoptimizer upstream (opcional; requer rede ou pacote já instalado)
cmake -S . -B build-meshopt -DRASTER_ENABLE_MESHOPTIMIZER=ON -DRASTER_MESHOPTIMIZER_FETCHCONTENT=ON
```

## Executáveis e ferramentas

Render básico:

```bash
./build/soft_raster output/cube.png 1280 720 2
```

Demo PBR:

```bash
./build/soft_raster_pbr_demo output/pbr-material-grid.png 1280 960
```

Importar OBJ/MTL e converter geometria/submeshes para `.rmesh`:

```bash
./build/raster_assetc scene.obj output/scene.rmesh
# Modo estrito: falha diante de recursos ausentes ou diretivas OBJ não suportadas
./build/raster_assetc scene.obj output/scene.rmesh --strict
```

O formato `.rmesh` guarda geometria, cor por vértice e nomes/referências de submesh/material library; não incorpora os valores completos dos materiais nem o payload de texturas. Preserve os `.mtl` e imagens referenciados no pipeline de distribuição.

Gerar malhas e conferir o inventário:

```bash
./build/raster_generate_assets assets/meshes
python tools/python/asset_manifest.py --check
```

Viewer opcional:

```bash
./build-viewer/soft_raster_viewer [scene.gltf|scene.glb|scene.obj|mesh.rmesh]
```

## Uso como biblioteca

O header agregador está disponível em `raster/raster.hpp`:

```cpp
#include <raster/raster.hpp>

int main() {
    raster::RenderContext context(4); // contexto independente com até quatro workers
    raster::Pipeline pipeline;
    pipeline.context = &context;
    pipeline.config.worker_threads = 0; // utiliza o limite do contexto
    // Configure shaders e renderize uma raster::Mesh em raster::Framebuffer.
}
```

Instalação e consumidor CMake:

```bash
cmake --install build --prefix install
```

```cmake
find_package(soft_raster 10.0.0 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE raster::core)
```

Consulte `tests/package_consumer` para um consumidor executável, `docs/GUIA_DE_USO.md` para exemplos, `docs/MIGRACAO_6_X_PARA_10_0.md` para a migração, `docs/API_REFERENCE.md` para o índice da API pública, `docs/CONTRATOS_API.md` para os contratos de cor/coordenadas/ownership, `docs/THREAT_MODEL.md` para limites de confiança, `THIRD_PARTY_NOTICES.md` e `sbom.cdx.json` para inventário de terceiros.

## Contratos e limitações conhecidas

- Shaders personalizados precisam ser thread-safe quando executados em mais de uma thread. `cache_vertex_outputs` só deve ser habilitado quando o vertex shader é determinístico e não possui efeitos colaterais.
- `RenderContext*`, ponteiros de mapas/texturas/luzes e recursos referenciados por materiais são não proprietários; devem permanecer vivos durante a renderização. Não altere cenas/malhas/recursos concorrentemente com um draw.
- A transparência usa ordenação de objetos transparentes e blending convencional; não implementa order-independent transparency. Triângulos transparentes dentro de uma mesma malha não são ordenados individualmente.
- OBJ/MTL suporta um subconjunto explícito de diretivas; extensões e recursos ausentes geram avisos ou falha no modo estrito. Alguns parâmetros MTL clássicos são aproximados ou ignorados no modelo metallic-roughness.
- glTF suporta a base estática de primitivas triangulares e materiais metallic-roughness. Animações, skinning, morph targets, câmeras/luzes importadas, múltiplos conjuntos UV além de `TEXCOORD_0` e extensões não interpretadas geram avisos ou são ignorados.
- `.rmesh` v3 não é um container completo de projeto: não empacota texturas, materiais completos, LODs ou chunks independentes. O loader mantém compatibilidade com v1/v2.
- Não há skeletal animation, morph targets, TAA, filtragem anisotrópica, cascaded shadow maps, PCSS, stencil, ray tracing ou SIMD obrigatório.
- O viewer SDL3 é opcional; não é dependência do núcleo headless. A seleção de LOD runtime usa meshes alternativas fornecidas pela aplicação; a simplificação geométrica offline está disponível no adaptador opcional meshoptimizer.
- A biblioteca vendorizada stb permanece nas versões identificadas em `third_party/README.md`; a atualização dos headers oficiais completos ainda é uma pendência de manutenção.
- A CI contém matrizes Windows/Linux/macOS, static/shared, TSan, ASan/UBSan, fuzzing, clang-tidy e meshoptimizer. Os resultados remotos só podem ser declarados após execução efetiva no GitHub Actions.
- Testes e sanitizadores reduzem riscos, mas não provam ausência absoluta de defeitos. Limites, cobertura e limitações devem permanecer explícitos.

## Licença

Código do projeto sob MIT. Consulte `LICENSE` e `third_party/README.md` para os avisos e termos das bibliotecas vendorizadas.
