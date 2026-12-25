# Roadmap e estado real — Soft Rasterizer 10.0.0

Este documento não apresenta funcionalidades futuras como se já estivessem implementadas. A versão 10.0.0 entrega a fundação de renderização/asset pipeline descrita em `ARQUITETURA.md`; a lista abaixo registra o que permanece fora de escopo e como deve ser desenvolvido sem comprometer o núcleo CPU-only.

## Estado consolidado na versão 10.0.0

- Pipeline programável CPU, clipping homogêneo, culling, rasterização top-left, interpolação perspectiva-correta, gradients de UV, depth test/write independentes e tiles.
- `RenderContext` com scheduler por contexto, pool persistente e contextos independentes; cache opcional de outputs do vertex shader.
- Culling conservador de frustum por AABB transformada em espaço homogêneo, cacheando bounds por malha durante cada chamada de cena e expondo estatísticas de objetos descartados.
- Seleção de LOD por distância usando malhas alternativas fornecidas pela aplicação, com validação de limiares e estatísticas do nível selecionado.
- MSAA/SSAA, framebuffer HDR, tone mapping e saída PNG.
- Texturas alpha-aware, mipmaps e samplers Repeat/Clamp/Mirror.
- PBR metallic-roughness, alpha `OPAQUE`/`MASK`/`BLEND`, blend alpha/additive, cubemap seamless, irradiância difusa, GGX prefilter e BRDF LUT.
- Shadow maps associados por luz direcional e filtro layer coerente entre scene pass e shadow pass.
- OBJ/MTL com submeshes, materiais/mapas e avisos/strict mode; glTF/GLB estático com limites e avisos de recursos não interpretados.
- RSMH `.rmesh` v3 com vertex color e metadata, leitura v1/v2 e gravação transacional.
- `raster_assetc`, viewer SDL3 opcional, benchmark com distribuição de latência, pacote CMake e consumidor externo. `meshoptimizer` opcional oferece reordenação e simplificação geométrica por submesh para preparar níveis LOD.
- CTest, ASan/UBSan, TSan opcional, três fuzzers Clang/libFuzzer, clang-tidy opcional e workflow multiplataforma.

## Pendências prioritárias de manutenção

1. **Atualizar stb vendorizado:** substituir `stb_image.h` e `stb_image_write.h` pelos arquivos upstream completos de versões recentes, preservar licença, registrar hashes e executar os testes de decode/write, ASan/UBSan e fuzzing. A revisão 10.0.0 não substitui esses headers porque a transferência upstream integral não foi possível durante esta sessão.
2. **Executar a CI remota:** confirmar os jobs Windows/Linux/macOS, static/shared, TSan, clang-tidy, fuzz e meshoptimizer. Arquivo de workflow preparado não equivale a execução aprovada.
3. **Validar SDL3 viewer:** compilar e executar em pelo menos um ambiente com SDL3 instalado; depois adicionar smoke tests de carregamento e resize onde houver display/headless backend.
4. **Conformidade glTF:** executar o glTF-Validator oficial e uma matriz de Khronos Sample Assets em CI, registrando explicitamente a lista de extensões aceitas/ignoradas. O loader atual é um subconjunto estático.
5. **MikkTSpace:** comparar a convenção atual de tangentes com MikkTSpace e adicionar fixtures normal-map; integrar uma implementação oficial se o benefício de compatibilidade for demonstrado.

## Próxima linha de desenvolvimento

### 10.1.x — endurecimento e interoperabilidade

- Atualização integral dos headers stb e validação de cadeia de suprimentos.
- Testes de conformidade oficiais glTF/GLB, OBJ/MTL adversarial e RSMH com geração de casos limite.
- Validação real da dependência meshoptimizer em pacotes instalados estático/compartilhado.
- Compilação e execução do viewer SDL3 em Linux/Windows/macOS.
- MikkTSpace ou declaração formal da convenção tangent-space suportada.

### 11.x — materiais e cenas avançadas

- glTF: extensões selecionadas com critérios de suporte explícitos (clearcoat, IOR, transmission, sheen, emissive strength), sem aceitar extensões silenciosamente.
- Skinning, animações e morph targets com formatos de dados e atualização de pose desacoplados da rasterização.
- UV sets adicionais e `KHR_texture_transform`.
- Instancing/batching real com agrupamento por mesh/material e culling hierárquico/occlusion; o frustum culling básico por objeto já está implementado na 10.0.0.
- Transparência por triângulo ou OIT apenas após definição do método, memória adicional e casos de regressão.

### 12.x — desempenho CPU

- Profiling com Tracy opcional e counters por fase: transform, clip, setup, binning, raster, fragment, blend, texture samples e shadow.
- Scratch arenas e buffers temporários por `RenderContext` para reduzir alocações por draw.
- Batching/instancing real e integração da simplificação offline ao `raster_assetc`. A API opcional `simplify_mesh` usa meshoptimizer para gerar malhas LOD por submesh/material, e `SceneObject::lods` permite seleção runtime por distância; a geração/serialização de uma cadeia completa ainda exige ferramenta de pipeline dedicada.
- Early-Z/hierarchical-Z com testes de equivalência, ordem e comportamento de fragment shader.
- SIMD opcional (Highway/xsimd ou intrínsecos por arquitetura) com fallback escalar, dispatch por CPU e tolerâncias numéricas.
- Workloads realistas, múltiplas cenas, percentis de frame-time e orçamento de memória, não somente uma grade de triângulos.

### 13.x — pipeline de produção

- Container de asset com chunks independentes, compressão opcional, materiais serializados, texturas/URIs, LODs e versionamento de migração.
- HDR/EXR e texturas KTX2 via decoder/transcoder opcional, com política de espaço de cor e memória.
- Ferramentas de inspeção de malhas, texturas, tangentes e material; viewer SDL com UI opcional.
- Exportação de métricas, capturas e diagnósticos reproduzíveis.

## Critérios para aceitar qualquer recurso

- Problema e contrato documentados; decisão de arquitetura registrada quando o impacto for grande.
- Dependência com upstream, versão/tag/commit, licença e política de atualização identificados.
- Build offline padrão preservado, salvo decisão explícita e justificada.
- Testes unitários, integração, casos negativos e golden images quando pertinente.
- Fuzzing/sanitizers para parsers, formatos e operações com buffers.
- Benchmark antes/depois para otimizações; fallback escalar/correto para SIMD.
- Documentação, exemplo e changelog atualizados no mesmo commit.
- Sem regressão conhecida de alto impacto no escopo oficialmente suportado.

## Garantias e limites

“Zero bugs para sempre” não é uma propriedade demonstrável de software não trivial. O objetivo é manter zero defeitos críticos/altos conhecidos no escopo coberto, falhar de modo controlado em entradas inválidas, documentar recursos não suportados e executar CI contínua em plataformas reais. Um release só pode ser chamado de aprovado multiplataforma depois de os jobs remotos correspondentes terminarem com sucesso.
