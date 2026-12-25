# Relatório de organização do Soft Rasterizer 10.0.0

## Objetivo

Reorganizar o repositório sem alterar a versão pública, o contrato da biblioteca ou o comportamento funcional esperado. A revisão preserva os assets e o código existente, corrige nomes/caminhos inconsistentes e distribui os alvos CMake por seus diretórios de responsabilidade.

## Estrutura final

```text
.
├── .github/workflows/       automação de CI
├── assets/                  exemplos, meshes, materiais, previews e manifesto
├── cmake/                   configuração do pacote CMake
├── docs/                    documentação, índices e relatórios
├── examples/                demos básica e PBR + CMake local
├── include/raster/          API pública C++17
├── src/                     implementação privada do núcleo
│   └── internal/            parser JSON interno
├── tests/                   testes por escopo e finalidade
│   ├── unit/                testes unitários
│   ├── integration/         testes do pipeline e importadores
│   ├── fuzz/                fuzzers e corpus OBJ
│   ├── fixtures/            fixtures binárias estáveis
│   ├── support/             auxiliares de teste
│   ├── python/              testes Python independentes
│   └── package_consumer/    consumidor CMake externo
├── third_party/             headers stb e implementação única
└── tools/                   ferramentas de desenvolvimento
    ├── cpp/                 ferramentas C++
    ├── python/              manutenção e geração de assets/SBOM
    └── viewer/              viewer SDL3 opcional
```

## Mudanças aplicadas

- Movido o demo básico de `src/main.cpp` para `examples/basic_demo.cpp`; o núcleo agora contém apenas a implementação da biblioteca.
- Movido o parser JSON privado para `src/internal/minijson.hpp`.
- Movida a unidade de implementação stb para `third_party/stb_impl.cpp`; as bibliotecas vendorizadas permanecem intactas.
- Separados os alvos CMake locais em `examples/CMakeLists.txt`, `tools/CMakeLists.txt` e `tests/CMakeLists.txt`, reduzindo a concentração do arquivo raiz.
- Agrupados os programas C++ em `tools/cpp/`, o viewer em `tools/viewer/` e os scripts Python em `tools/python/`.
- Agrupados os testes unitários, de integração, fuzzing, fixtures, helpers e validação Python em diretórios próprios.
- Preservados os 61 seeds originais do corpus OBJ; o workflow de fuzzing agora opera sobre cópia temporária, sem modificar o corpus versionado.
- Movidos `golden.py` e `vectors.bin` para `tests/support/` e `tests/fixtures/`; adicionado teste Python CTest para verificar cabeçalho, tamanho e fingerprint FNV-1a da fixture.
- Renomeada a imagem que estava solta na raiz como `--help` para `assets/previews/pbr-material-grid-alternate.png`, preservando seus bytes e incorporando-a ao manifesto.
- Atualizado o manifesto de assets para 34 arquivos, com SHA-256 e tamanhos.
- Tornados os scripts de manutenção e geração de materiais independentes do diretório de trabalho atual.
- Reescrito `tools/dev.py` para oferecer somente os comandos pertinentes ao Soft Rasterizer: configure, build, test, package e clean.
- Adicionados `.editorconfig`, requisitos opcionais dos geradores PBR, índices e READMEs de diretório.
- Atualizados README, changelog, documentação de testes, CI e comandos de execução para refletir os novos caminhos.

## Validação realizada

| Verificação | Resultado |
|---|---|
| Configuração CMake Release, GCC 14.2 | Aprovada |
| Compilação com warnings habilitados | Aprovada |
| CTest | 9/9 aprovados |
| Fixture Python VEC1/FNV-1a | 2/2 aprovados |
| Manifesto de assets | 34/34 SHA-256 aprovados |
| SBOM CycloneDX e hashes stb | Aprovada |
| CMake presets | 7 presets listados |
| Scripts Python executados de outro diretório | Aprovado |
| Demos básica e PBR | PNGs RGBA válidos, 640×480 |
| Instalação CMake estática | Aprovada |
| Consumidor CMake externo estático | Build e teste aprovados |
| Instalação CMake compartilhada | Aprovada |
| Consumidor CMake externo compartilhado | Build e teste aprovados |
| Clang 17 / libFuzzer | 250 execuções por fuzzer (OBJ, JSON, imagem), sem crash reportado |
| Integridade do ZIP | 196 entradas, CRC/estrutura ZIP aprovados; assets OBJ preservados |

## Observações e limites

- O build local foi validado em Linux/GCC. A reorganização não equivale à execução remota de Windows/macOS; a CI continua configurada para essas plataformas.
- O viewer SDL3 e o caminho meshoptimizer continuam opcionais e exigem suas dependências específicas.
- Os arquivos `.git` não foram adicionados porque o ZIP de entrada não continha um repositório Git nem histórico de commits.
- Os headers stb foram apenas realocados no repositório; seu conteúdo e suas versões não foram alterados nesta tarefa.
- A reorganização não pretende garantir ausência absoluta de defeitos; ela preserva e valida os caminhos cobertos pelos testes atuais.
