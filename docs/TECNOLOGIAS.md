# Tecnologias, dependências e decisões — 10.0.0

## 1. Princípios de arquitetura

- Manter o núcleo C++17, CPU-only e headless.
- Preservar build padrão offline; dependências adicionais são opcionais e explícitas.
- Adicionar bibliotecas apenas quando resolvem uma lacuna identificada e possuem versão/licença/upstream claros.
- Evitar SIMD obrigatório ou dependência de GPU no núcleo.
- Não declarar interoperabilidade total com um formato quando apenas um subconjunto está implementado.

## 2. Tecnologias efetivamente usadas

| Tecnologia | Uso | Estado |
|---|---|---|
| C++17 / STL | API, containers, filesystem, threads, funções | Obrigatória |
| CMake 3.16+ | Build, export, instalação e integração CTest | Obrigatória |
| `std::thread` | Scheduler/pool persistente por RenderContext | Obrigatória |
| stb_image | Decodificação de PNG | Vendorizada; versão 2.30 no pacote |
| stb_image_write | Exportação PNG | Vendorizada; versão 1.16 no pacote |
| meshoptimizer 1.3 | Otimização cache/overdraw/fetch | Opcional, commit fixado |
| SDL3 | Janela, eventos e apresentação do framebuffer | Opcional, viewer separado |
| libFuzzer | Fuzzing de OBJ, parser JSON e decoder de imagem | Opcional, Clang |
| ASan / UBSan | Memória e comportamento indefinido | Opcional, GCC/Clang |
| ThreadSanitizer | Data races em caminhos cobertos | Opcional, GCC/Clang |
| clang-tidy | Análise estática C++ | Opcional |

O loader glTF atual usa um parser JSON interno e não exige cgltf/fastgltf. Essa decisão mantém o núcleo sem uma dependência adicional, mas aumenta a responsabilidade do projeto de validar rigorosamente o subconjunto implementado e a conformidade via fixtures/upstream tools.

## 3. Integrações opcionais avaliadas

| Projeto | Possível uso | Decisão |
|---|---|---|
| Khronos glTF-Validator | Conformidade e validação externa de `.gltf`/`.glb` | Adotar em CI/QA, não é dependência runtime |
| Khronos Sample Assets | Fixtures reais e casos de conformidade | Adotar em CI com subconjunto suportado documentado |
| cgltf | Loader glTF em C99, MIT | Alternativa ao parser interno; não integrado nesta linha |
| fastgltf | Loader C++ moderno | Exige cuidado com linha de versão e requisito de linguagem; não integrado |
| MikkTSpace | Tangent-space usado amplamente em DCC/glTF | Prioridade futura de interoperabilidade; convenção atual precisa de comparação por fixtures |
| Google Highway / xsimd | SIMD multiplataforma | Candidato para kernels medidos, nunca obrigatório; manter fallback escalar |
| Tracy | Profiling de CPU | Útil para analisar fase/draw; não incluído no núcleo |
| OpenImageIO | Formatos, metadata e color management | Candidato para pipeline de produção, runtime atual é PNG/stb |
| OpenEXR | Entrada/saída HDR | Candidato para ampliar HDR persistente; framebuffer atual exporta PNG 8-bit |
| KTX-Software / Basis Universal | Texturas KTX2 comprimidas | Deferido até haver decodificação/transcodificação e perfil de memória CPU definidos |
| Dear ImGui | UI de inspeção | Pode ser adicionado ao viewer sem acoplar ao core |
| SDL3 | Apresentação e input | Viewer já possui target opcional; precisa de build/run em ambiente com SDL3 |
| oneTBB | Scheduler avançado | Não usado; pool próprio atende o modelo atual sem runtime adicional |
| GoogleTest / Catch2 | Framework de testes | Não obrigatório; CTest + testes próprios mantêm build offline |
| Vulkan / OpenGL / Direct3D / WebGPU | Renderização GPU | Explicitamente fora do núcleo/propósito |
| Intel Embree | Ray tracing CPU | Fora do renderer raster; só faria sentido em módulo independente de ray queries |

## 4. Dependências e cadeia de suprimentos

### stb vendorizado

Os arquivos incluídos no pacote identificam `stb_image v2.30` e `stb_image_write v1.16`. A atualização para versões upstream mais recentes não foi aplicada na 10.0.0 porque não foi possível transferir e conferir os headers completos durante esta sessão. Não foram produzidos stubs nem substituições parciais. Essa é uma pendência de manutenção explícita: obter os arquivos oficiais completos, manter avisos de licença, registrar SHA-256 e repetir regressões, ASan/UBSan e fuzzing.

### meshoptimizer

O CMake fixa a dependência upstream v1.3 por commit `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`. O build padrão não ativa FetchContent. Para integrar:

```bash
cmake -S . -B build-meshopt \
  -DRASTER_ENABLE_MESHOPTIMIZER=ON \
  -DRASTER_MESHOPTIMIZER_FETCHCONTENT=ON
```

A matriz CI contém um job dedicado que baixa a dependência upstream real, compila, testa e instala um consumidor. Esse job precisa ser executado no GitHub Actions para receber status remoto; a configuração local offline não comprova o fetch upstream.

### GitHub Actions

O workflow usa checkout v7.0.1 e setup-python v7.1.0 com SHAs completos. A atualização periódica deve revisar release notes, commit SHA, requisitos de runner e política de permissões antes de atualizar as referências.

## 5. Perfis de qualidade

- CTest para regressão de math/core, framebuffer resolve, funcionalidades, sistemas profissionais, glTF e OBJ/MTL.
- ASan + UBSan em uma configuração própria.
- ThreadSanitizer em configuração separada de ASan/UBSan.
- Três fuzzers Clang/libFuzzer: OBJ, parser JSON e decoder de imagem.
- Benchmark serial/2/4/auto com warm-up, mediana, p95, mínimo/máximo e hash.
- clang-tidy em build separado.
- Instalação e consumidor externo CMake em matriz static/shared por OS.
- Manifesto SHA-256 para os assets do repositório.

## 6. Regras para novas integrações

1. Identificar problema que não esteja resolvido pela STL/código existente.
2. Registrar upstream, versão/tag/commit, licença, política de atualização e superfície de segurança.
3. Fixar dependência de forma reproduzível; não usar branch móvel em FetchContent de produto.
4. Manter build padrão offline e fallback quando for otimização opcional.
5. Testar com a dependência upstream real; stubs não validam ABI ou comportamento real.
6. Medir desempenho antes/depois e incluir casos adversariais quando houver parsing/buffers externos.
7. Documentar limitações e não prometer suporte a extensões não implementadas.

## 7. Referências upstream

- CMake FetchContent: https://cmake.org/cmake/help/latest/module/FetchContent.html
- CMake CTest: https://cmake.org/cmake/help/latest/module/CTest.html
- Khronos glTF Registry: https://registry.khronos.org/glTF/
- glTF-Validator: https://github.com/KhronosGroup/glTF-Validator
- Khronos glTF Sample Assets: https://github.com/KhronosGroup/glTF-Sample-Assets
- meshoptimizer v1.3: https://github.com/zeux/meshoptimizer/releases/tag/v1.3
- stb: https://github.com/nothings/stb
- SDL3: https://github.com/libsdl-org/SDL
- MikkTSpace: https://github.com/mmikk/MikkTSpace
- Google Highway: https://github.com/google/highway
- xsimd: https://github.com/xtensor-stack/xsimd
- Tracy: https://github.com/wolfpld/tracy
- OpenImageIO: https://github.com/AcademySoftwareFoundation/OpenImageIO
- OpenEXR: https://github.com/AcademySoftwareFoundation/openexr
- KTX-Software: https://github.com/KhronosGroup/KTX-Software

## 8. Declaração de qualidade

Uma biblioteca de software não pode demonstrar ausência absoluta de todos os bugs. O objetivo prático é evitar defeitos críticos conhecidos no escopo suportado, validar inputs e limites, manter regressões reproduzíveis, verificar dependências reais e publicar o estado das matrizes com honestidade. Um workflow configurado não deve ser descrito como aprovação até a execução correspondente terminar com sucesso.


## LOD e simplificação geométrica

A integração opcional com `meshoptimizer` oferece `optimize_mesh()` para cache/overdraw/fetch e `simplify_mesh()` para reduzir triângulos por submesh sem misturar fronteiras de materiais. A cena seleciona meshes LOD fornecidas pela aplicação por limiares de distância; a geração e serialização de uma cadeia completa de LODs ainda é responsabilidade do pipeline de assets. A dependência upstream está fixada no commit documentado em `CMakeLists.txt` e no SBOM.
