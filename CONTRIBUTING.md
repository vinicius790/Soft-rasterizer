# Contribuindo

1. Use C++17 e mantenha o núcleo sem dependências de download obrigatório.
2. Corrija a causa do problema; não esconda falhas com fallback silencioso.
3. Adicione um teste de regressão para toda correção de comportamento.
4. Execute `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug`, `cmake --build build --parallel` e `ctest --test-dir build --output-on-failure`.
5. Antes de mudanças de memória, execute ASan + UBSan (`-DRASTER_ENABLE_SANITIZERS=ON`). Para concorrência, execute também TSan em build separado (`-DRASTER_ENABLE_THREAD_SANITIZER=ON`).
6. Para importadores/decoders, rode os fuzzers OBJ, JSON e imagem com Clang/libFuzzer. Copie o corpus para pasta temporária porque libFuzzer pode alterá-lo.
7. Para mudanças de desempenho, execute `raster_bench` em Release; compare min/mediana/p95 e os hashes serial/paralelo.
8. Se alterar meshoptimizer, teste com a dependência upstream real (`RASTER_ENABLE_MESHOPTIMIZER=ON`, `RASTER_MESHOPTIMIZER_FETCHCONTENT=ON`) e consumidor instalado. Não use stub para declarar integração upstream aprovada.
9. Se alterar API ou exportação, compile um consumidor externo tanto com pacote estático quanto compartilhado.
10. Não faça shaders ou buffers dependerem de estado global mutável. Shaders chamados por múltiplos workers devem ser thread-safe; habilite `cache_vertex_outputs` só para shader determinístico e puro.
11. Meça otimizações com cenas e comandos reproduzíveis; preserve um caminho escalar de referência e documente a plataforma de benchmark.

Relatórios de bug devem incluir sistema operacional, compilador, versão do CMake, comando de build, comando de teste e menor arquivo de entrada que reproduz o problema. Não envie assets de terceiros sem verificar a licença.


O helper `python tools/dev.py test --config Debug` automatiza o fluxo CMake local. Novos testes devem ser colocados em `tests/unit/`, `tests/integration/` ou `tests/python/` conforme o tipo; seeds de fuzzing devem permanecer em `tests/fuzz/corpus/` e nunca ser executados diretamente contra o corpus versionado em um workflow que precise preservar a árvore.
