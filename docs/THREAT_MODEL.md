# Threat model e limites de confiança — Soft Rasterizer 10.0.0

## Ativos e objetivos de segurança

O projeto processa geometrias, imagens e metadados externos. Os ativos a proteger são a memória do processo consumidor, disponibilidade do processo, arquivos fora do diretório de importação, integridade dos assets e determinismo da renderização.

## Entradas não confiáveis

- OBJ e MTL, inclusive índices relativos/negativos, linhas longas, faces côncavas e diretivas desconhecidas.
- glTF/GLB, JSON, buffers, accessors, imagens embutidas ou referenciadas e samplers.
- PNG/formatos aceitos pelo decoder vendorizado.
- Arquivos binários RSMH `.rmesh`, inclusive dados truncados, CRC incorreto, contagens e metadados inválidos.

## Controles presentes

- Limites absolutos de bytes, vértices, índices, faces, linhas, nós, primitivas, buffers, texturas e pixels são aplicados antes das principais alocações.
- Multiplicações de dimensões/tamanhos são verificadas antes de reservar buffers.
- Caminhos externos são resolvidos relativamente ao diretório-base autorizado; caminhos absolutos, `..` e escape por symlink são rejeitados pelo importador.
- Não há download HTTP/HTTPS automático durante a importação.
- Importadores constroem um resultado temporário e só publicam o asset em caso de sucesso, evitando deixar o objeto de saída parcialmente atualizado.
- RSMH valida versão, tamanhos, limites e CRC antes de concluir a leitura; a gravação usa arquivo temporário e substituição após escrita concluída.
- Fuzzers Clang/libFuzzer exercitam OBJ, JSON e decoder de imagem; sanitizadores são oferecidos como perfis CMake.
- O teste de paralelismo verifica renderização concorrente através de `RenderContext` independentes.

## Limites e responsabilidades do consumidor

- Não execute a biblioteca em processo privilegiado com assets de origem desconhecida sem as proteções do sistema operacional.
- O diretório-base autorizado deve ser um diretório sob controle do aplicativo; a política de symlink depende das garantias do filesystem.
- Shaders fornecidos pelo consumidor são código C++ em processo, não bytecode sandboxed. O chamador é responsável por lifetime, ausência de data races e comportamento sem efeitos colaterais quando habilita cache/execução paralela.
- `RenderContext*`, texturas, cubemaps e recursos referenciados por materiais têm ownership não proprietário nos pontos documentados. Mantenha os objetos donos vivos enquanto houver uso.
- Limites reduzem risco de exaustão, mas podem ser insuficientes em dispositivos com pouca memória; aplicações devem configurar budgets menores para serviços multi-tenant.
- A implementação glTF é um subconjunto estático. Extensões, animações, skinning e formatos não suportados são reportados ou rejeitados; não se deve interpretar o sucesso como conformidade total da especificação.
- Fuzzing finito e sanitizadores não provam ausência de vulnerabilidades.

## Verificações de segurança contínuas

- Rodar os três fuzzers em builds Clang/ASan/UBSan com cópia temporária do corpus.
- Preservar seeds e crashes minimizados; não permitir que uma execução altere silenciosamente o corpus versionado.
- Rodar ASan/UBSan e TSan em jobs separados.
- Validar erros de path traversal, symlink escape, truncamento, overflow e budgets em testes negativos.
- Atualizar dependências vendorizadas somente com origem, licença, hash e regressões registrados.
