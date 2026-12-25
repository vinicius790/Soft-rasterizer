# Especificação funcional — Soft Rasterizer 10.0.0

## Objetivo

Disponibilizar uma biblioteca C++17 de rasterização 3D por software, executada integralmente na CPU, com API de shaders, materiais, cenas, importação de assets, framebuffer e ferramentas de conversão/validação. O build padrão deve permanecer offline e independente de APIs gráficas de GPU.

## Entradas

- `Mesh` em memória ou `.rmesh` RSMH v1/v2/v3.
- OBJ de baixo nível via `load_obj` e pipeline OBJ/MTL via `load_obj_asset`.
- glTF 2.0 JSON/GLB 2.0 via `load_gltf`.
- Texturas PNG em memória/arquivo e cubemaps preparados pelo caller.
- Vertex shader e fragment shader C++ (`std::function`).
- Matrizes de modelo, visão, projeção e luz, câmeras, cenas e configurações do pipeline.
- Recursos PBR opcionais: mapas, cubemap especular prefiltrado, irradiância difusa e BRDF LUT.

## Saídas

- `Framebuffer` com cor RGBA8, depth float e modo HDR opcional.
- PNG por `write_png`.
- Hash FNV-1a para regressão no mesmo ambiente/binário.
- `ShadowMap` gerado sob demanda.
- Estatísticas de cena, relatórios de importação e metadados de malha.

## Requisitos funcionais

1. Validar dimensões de framebuffer, amostras e limites de memória.
2. Executar vertex shader, descartar outputs não finitos e recortar seis planos homogêneos.
3. Transformar para viewport, lidar com culling/winding sob reflexão e preparar triângulos.
4. Distribuir triângulos em tiles por binning contíguo e estável.
5. Aplicar cobertura top-left, MSAA, interpolação perspectiva-correta e derivadas UV.
6. Permitir depth test, depth write, color write e blending com controle independente.
7. Executar shader de fragmento com descarte/alfa; integrar alpha OPAQUE/MASK/BLEND no PBR.
8. Resolver MSAA/SSAA em espaço de luz linear, preservar alfa e codificar saída.
9. Executar render serial/paralelo com scheduler reutilizável e contextos independentes.
10. Carregar OBJ com índices positivos/negativos, grupos, triangulação limitada e reparo de normais ausentes/zeradas.
11. Carregar OBJ/MTL com submeshes, mapas locais, sandbox, limites e warnings/strict mode.
12. Carregar glTF/GLB com buffers/accessors suportados, primitivas triangulares, static nodes, materiais básicos e limites.
13. Validar meshes, gerar normais/tangentes/bounds e serializar RSMH `.rmesh` v3.
14. Ler RSMH v1/v2/v3, validar CRC e metadata e só substituir saída em sucesso.
15. Oferecer IBL CPU/offline: irradiância difusa, ambiente GGX prefilter e BRDF integration LUT.
16. Fornecer pacote CMake com header agregador/versionamento e consumidor externo instalável.
17. Disponibilizar testes, sanitizers, fuzzers, benchmark, asset manifest e viewer SDL3 opcional.

## Contratos e limites

- Núcleo C++17, CMake 3.16+ e Threads.
- SDL3 e meshoptimizer são opcionais; não devem bloquear o build padrão offline.
- Shaders executados em paralelo precisam ser thread-safe. `cache_vertex_outputs` requer shader determinístico e sem efeitos colaterais.
- `RenderContext*` e ponteiros de recursos em materiais/luzes são não proprietários.
- `ObjAsset` e `GltfAsset` devem permanecer vivos durante o uso dos recursos que possuem.
- A importação glTF atual é estática e não implementa toda a especificação/extensões. OBJ/MTL também suporta um subconjunto documentado.
- Transparência ordena objetos, não triângulos individuais; não há OIT.
- `.rmesh` v3 guarda geometry, vertex color e metadata, não materiais PBR/bytes de texturas/LODs/chunks independentes.
- Não há skeletal animation, morph targets, TAA, anisotropia, cascaded shadow maps, PCSS, stencil, ray tracing ou SIMD obrigatório.
- A biblioteca stb vendorizada tem versão conhecida e pendência documentada de atualização.

## Critérios de aceitação

- Build Debug/Release com avisos.
- Todas as suítes CTest passam; ASan/UBSan e TSan avaliados separadamente.
- Fuzzers exercitam parser OBJ, JSON glTF e decoder de imagens.
- Serial/paralelo produzem resultado equivalente nas fixtures cobertas.
- Dois `RenderContext` independentes podem renderizar concorrentemente nos testes cobertos.
- Importadores rejeitam path traversal e entradas acima dos orçamentos internos.
- Instalação estática/compartilhada e consumidor CMake externo são validados por OS na CI.
- Manifesto SHA-256 dos assets corresponde ao conteúdo versionado.
- Demonstrações produzem PNGs válidos; benchmark publica percentis e hash.
- Documentação descreve fielmente capacidades, limitações, dependências e estado de validação.

## Não garantia

Testes finitos não provam ausência absoluta de bugs. A aceitação significa que os critérios explicitamente testados passaram no ambiente/execução identificados, não que todo compilador, dispositivo, asset ou sequência de shaders esteja certificada.
