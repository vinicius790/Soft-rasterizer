# Testes, qualidade e validação — Soft Rasterizer 10.0.0

## Matriz de build

| Perfil | Opções | Finalidade |
|---|---|---|
| Debug | `CMAKE_BUILD_TYPE=Debug` | Diagnóstico e testes durante desenvolvimento |
| Release | `CMAKE_BUILD_TYPE=Release` | Configuração de distribuição |
| ASan + UBSan | `RASTER_ENABLE_SANITIZERS=ON` | Erros de memória e comportamento indefinido |
| ThreadSanitizer | `RASTER_ENABLE_THREAD_SANITIZER=ON` | Corridas de dados nos caminhos instrumentados; build separado de ASan |
| Fuzz | `RASTER_BUILD_FUZZERS=ON`, Clang | OBJ, parser JSON e decoder de imagem |
| clang-tidy | `RASTER_ENABLE_CLANG_TIDY=ON` | Análise estática no build |
| Benchmark | `RASTER_BUILD_BENCHMARKS=ON` | Latência serial/paralela, percentis e equivalência por hash |
| meshoptimizer | `RASTER_ENABLE_MESHOPTIMIZER=ON` e, se necessário, `RASTER_MESHOPTIMIZER_FETCHCONTENT=ON` | Integração opcional com upstream real |
| Viewer | `RASTER_BUILD_VIEWER=ON` | Apresentação interativa via SDL3 opcional |

## Suítes CTest

| Teste | Escopo |
|---|---|
| `raster_core_regression` | Matemática, parser OBJ básico, culling/reflexão, contexto de render, exceções e regressões do núcleo |
| `framebuffer_resolve` | Resolve MSAA/SSAA, cor e profundidade |
| `renderer_features` | Pipeline, clipping, raster, sombras, camadas, limites e paralelismo |
| `professional_renderer_systems` | Malhas procedurais, tangentes, RSMH v1/v2/v3, materiais, assets de exemplo, texturas, IBL, HDR e cenas |
| `gltf_asset_pipeline` | glTF JSON/GLB, accessors, nodes, materiais, budgets e paths inseguros |
| `obj_mtl_asset_pipeline` | OBJ/MTL, submeshes, materiais/mapas, limites e path traversal |
| `python_golden_fixture` | Header, comprimento e fingerprint FNV-1a da fixture binária |
| `mesh_optimization` | Criado quando meshoptimizer real está habilitado; inclui preservação de submesh ranges |

O build padrão com ferramentas de assets habilitadas registra nove testes CTest: seis suítes C++, dois smoke tests do conversor `.obj` → `.rmesh` e round-trip, e um teste Python opcional de fixture/fingerprint (quando um interpretador Python é encontrado). A integração opcional meshoptimizer adiciona uma décima suíte.

## Fuzzers

Alvos disponíveis quando `RASTER_BUILD_FUZZERS=ON` com Clang/libFuzzer:

```bash
./build-fuzz/raster_obj_fuzzer tests/fuzz/corpus/obj -runs=1500 -max_len=4096
./build-fuzz/raster_json_fuzzer -runs=3000 -max_len=65536
./build-fuzz/raster_image_fuzzer -runs=1500 -max_len=1048576
```

Não execute fuzzer com o corpus versionado em workflows que devam preservar a árvore: libFuzzer pode adicionar/minimizar arquivos. Copie o corpus para diretório temporário e use essa cópia. Os targets exercitam, respectivamente, parser OBJ, parser JSON interno usado pelo glTF e decodificador de imagens em memória.

## Benchmark

```bash
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DRASTER_BUILD_BENCHMARKS=ON
cmake --build build-bench --target raster_bench --parallel
./build-bench/raster_bench 15 192
```

O comando executa duas iterações de warm-up e depois mede configurações de 1, 2, 4 e limite automático de workers. Reporta mínimo, mediana, p95, máximo, FPS estimado e hash. O hash deve coincidir entre configurações na mesma compilação/ambiente. Não compare hashes absolutos entre arquiteturas/compiladores como contrato de ABI/visão.

## Instalação e consumidor externo

A instalação inclui headers públicos, export CMake, executáveis selecionados, assets e documentação.

```bash
cmake --install build --prefix stage
cmake -S tests/package_consumer -B build-consumer -DCMAKE_PREFIX_PATH="$PWD/stage"
cmake --build build-consumer --parallel
ctest --test-dir build-consumer --output-on-failure
```

A CI executa isso em matriz Linux/Windows/macOS e static/shared. A validação local nesta sessão foi executada em Linux/GCC para as variantes estática e compartilhada.

## Verificação de assets e demos

```bash
python tools/python/asset_manifest.py --check
python tests/python/test_golden.py
./build/soft_raster output/basic.png 640 480 2
./build/soft_raster_pbr_demo output/pbr.png 640 480
```

O manifesto confere 34 arquivos com SHA-256 e tamanho. As demos devem produzir PNG válido; a demo PBR reporta contagem de objetos e triângulos.

## Validação original da versão 10.0.0 (24/12/2026)

Esta tabela preserva os resultados registrados no momento em que a versão 10.0.0 foi montada, antes da reorganização de diretórios. Para os resultados posteriores e a estrutura atual, consulte a seção de manutenção abaixo e `RELATORIO_ORGANIZACAO_10.0.0.md`.

Data do ambiente: 24/12/2026. Compilador local principal: GCC 14.2; CMake 3.31. Fuzzer: Clang 17.

| Verificação | Execução | Resultado observado |
|---|---|---|
| Release | GCC 14.2, build padrão, warnings ON, benchmark habilitado | Build concluído |
| CTest Release | 8 testes | 8/8 aprovados após os testes novos de sampler e frustum culling |
| Assets | `tools/python/asset_manifest.py --check` | 34 arquivos, SHA-256 correspondente |
| Static package | Instalar em prefixo limpo e compilar/rodar consumidor externo | Aprovado |
| Shared package | Instalar `libraster_core.so` em prefixo limpo e compilar/rodar consumidor externo | Aprovado |
| ASan + UBSan | Debug: sete suítes CTest em 1,00 s e `professional_tests` executado diretamente em 17,57 s | Todas as 8 suítes aprovadas, sem diagnóstico ASan/UBSan |
| ThreadSanitizer | Debug separado: sete suítes CTest em 1,20 s e `professional_tests` executado diretamente em 26,57 s | Todas as 8 suítes aprovadas, sem diagnóstico TSan |
| Fuzz OBJ | Clang 17, corpus temporário com 61 seeds, 1.500 execuções, max 4.096 bytes | Sem crash reportado |
| Fuzz JSON | Clang 17, corpus temporário inicialmente vazio, 3.000 execuções, max 65.536 bytes | Sem crash reportado |
| Fuzz imagem | Clang 17, corpus temporário inicialmente vazio, 1.500 execuções, max 1 MiB | Sem crash reportado |
| Benchmark Release | 37.249 vértices, 73.728 triângulos, framebuffer 768×768, 15 iterações medidas + 2 warm-up | 1 worker: mediana 179,113 ms; 2: 94,412 ms; 4: 75,371 ms; automático: 75,100 ms. Hash idêntico `0x58cdc7af82fb95cc` em todos |
| Demo básica/PBR | 640×480 | Dois PNGs RGBA válidos; PBR 26/26 objetos, 76.802 triângulos |

As regressões de frustum culling verificam um objeto fora da câmera, um AABB parcialmente intersectante e a opção de desativação. Os testes de LOD verificam a seleção pelo limiar de distância, o número de triângulos da malha selecionada e a rejeição de limiares não monotônicos; tudo isso é exercitado em `professional_renderer_systems`.

Os números de performance são específicos deste ambiente e carga. Para publicar comparações reproduzíveis, registre CPU, SO, compilador, configuração, número de iterações e temperatura/estado de energia.

## Verificações ainda não executadas localmente

- Windows e macOS: workflows foram configurados, mas esta sessão não dispõe desses runners.
- SDL3 viewer: SDL3 não está instalado no ambiente atual; o target é opcional e não foi compilado aqui.
- clang-tidy: executável não encontrado neste ambiente; job de CI instala e executa a ferramenta.
- meshoptimizer upstream: container sem rede de build; o commit está fixado e a CI possui job que baixa e valida upstream real, mas a execução remota ainda deve ser confirmada.
- Khronos glTF-Validator e Khronos Sample Assets: não foram executados nesta sessão; suporte glTF é subconjunto estático documentado, não conformidade completa.
- stb: headers vendorizados permanecem `stb_image v2.30` e `stb_image_write v1.16`; atualização para headers upstream completos recentes continua pendente e explicitada em `third_party/README.md`.

## Como tratar falhas

1. Registrar a entrada mínima, versão do compilador, sistema e opções CMake.
2. Reproduzir primeiro em Debug e acrescentar regressão antes de corrigir.
3. Executar CTest, ASan/UBSan e TSan conforme o tipo de falha.
4. Para parsers, copiar corpus e executar o fuzzer do domínio correspondente.
5. Para renderização, comparar serial/paralelo e golden images; não usar hash como comparação universal entre plataformas.
6. Para desempenho, medir antes/depois com a mesma cena, configuração, warm-up e percentis.

## Limite das garantias

Testes finitos e sanitizadores não provam ausência absoluta de defeitos, nem cobrem shaders arbitrários, todas as imagens/modelos, drivers de apresentação ou todo hardware. A liberação exige zero defeitos críticos/altos conhecidos dentro do escopo suportado, documentação das limitações e CI aprovada em plataformas reais.


## Validação após a reorganização (25/12/2026)

| Verificação | Resultado observado |
|---|---|
| CMake Release, GCC 14.2, warnings ON | Configuração e build concluídos com sucesso |
| CTest | 9/9 testes aprovados |
| Fixture Python | 2/2 checks aprovados (header, tamanho e FNV-1a) |
| Manifesto SHA-256 | 34/34 assets verificados |
| SBOM CycloneDX | 4 componentes e hashes de headers vendorizados verificados |
| CMake presets | 7 presets reconhecidos pelo CMake |
| Scripts Python fora do diretório do projeto | Manifesto, SBOM e help dos geradores/dev helper executados com sucesso |
| Geração de materiais de teste | 25 PNGs gerados em diretório temporário externo a partir de scripts chamados de `/tmp` |
| Instalação estática + consumidor externo | Build, link e teste aprovados |
| Instalação compartilhada + consumidor externo | Build, link e teste aprovados |
| Fuzzers com Clang 17 | OBJ, JSON e imagem: 250 execuções por alvo, sem crash reportado |
| Demonstrações | Basic e PBR produziram PNGs RGBA válidos de 640×480 a partir da raiz do projeto |
| Pacote ZIP | 196 entradas; integridade ZIP aprovada; layout essencial verificado |

A validação local foi realizada em Linux/GCC e Clang. A matriz remota Windows/macOS e alvos opcionais que dependem de SDL3/meshoptimizer ainda exigem runners e dependências próprias.
