# Relatório de correções e validação — Soft Rasterizer 6.0.1

**Data:** 24/12/2026  
**Base:** projeto `05-02-soft-raster` extraído do arquivo RAR original  
**Revisão:** 6.0.1 — C++17 / CMake

## Escopo e preservação

As alterações foram aplicadas em uma cópia de trabalho. O arquivo RAR original não foi modificado. A estrutura do repositório, exemplos, assets, corpus de fuzzing, arquivos de CI e documentação foram preservados; foram acrescentados testes, documentação de correções e um consumidor CMake externo.

## Correções implementadas

### 1. Transformações espelhadas e base tangente

- Adicionado cálculo do determinante da parte linear 3×3 da matriz de modelo, em precisão dupla.
- A orientação (sinal do determinante) é propagada pelo vertex shader e pelo clipping.
- O backface culling agora compensa a inversão de winding provocada por determinante negativo.
- A handedness da tangente é ajustada em transformações espelhadas; a tangente transformada é ortogonalizada em relação à normal transformada.
- O caminho usa a mesma regra de orientação nos draws convencionais e no passe de sombras.
- Teste de regressão cobre a direção da bitangente e a equivalência de cobertura de uma face original e de sua versão espelhada.

### 2. Formato binário `.rmesh`

- Criados limites compartilhados de 4.000.000 vértices, 24.000.000 índices e 512 MiB de payload.
- Validação, gravação e carregamento usam os mesmos limites.
- Malhas fora desses limites são recusadas de forma consistente; foi acrescentado teste para cabeçalho que declara contagem acima do máximo.

### 3. Importação OBJ

- Normais declaradas com comprimento praticamente zero são tratadas como ausentes; o parser tenta gerar uma normal geométrica válida.
- Se uma normal válida não puder ser gerada, a importação falha de modo transacional, sem substituir a malha anterior do chamador.
- Introduzida a estrutura pública `ObjLoadLimits`, com limites para bytes de entrada, tamanho de linha, posições, UVs, normais, faces, vértices por face, vértices únicos e índices.
- Os valores configuráveis podem restringir o carregamento, mas não ultrapassam os limites absolutos da estrutura `Mesh`.
- O orçamento de índices é verificado antes da triangulação adicionar dados, evitando crescimento desnecessário quando uma entrada excede o orçamento.
- O limite padrão de 128 vértices por face restringe o custo do ear clipping.
- Foram adicionados testes para normal zero, limite de bytes, limite de face, limite de índices e preservação da saída quando a importação falha.

### 4. Paralelismo e desempenho

- Substituída a criação e destruição de threads por draw por um pool persistente, inicializado sob demanda, com máximo de 32 workers.
- O trabalho é dividido dinamicamente entre os workers e a thread chamadora.
- Draws pequenos, cenas com poucos tiles e chamadas aninhadas a partir de um worker usam caminho serial para evitar overhead e deadlock.
- Exceções levantadas pelos shaders continuam sendo propagadas ao chamador.
- Foi acrescentado teste que compara hash de framebuffer serial/paralelo e repete submissões ao pool.

**Benchmark de referência (Release):** 37.249 vértices, 73.728 triângulos e framebuffer 768×768. Caminho serial: mediana de 116,065 ms; pool automático: 84,030 ms. Ambos produziram o hash `0x58cdc7af82fb95cc`. O resultado é específico do ambiente desta execução e não garante aceleração para todas as cenas, máquinas ou shaders.

### 5. Filtros de camada no shadow map

- `render_scene_shadow_map()` recebeu um parâmetro `layer_mask`, com valor padrão que preserva compatibilidade e inclui todas as camadas.
- Objetos invisíveis, sem malha ou fora da máscara são excluídos do passe de profundidade.
- Teste cobre exclusão e inclusão de objeto por camada.

### 6. Dependências e cadeia de CI

- A dependência opcional meshoptimizer foi fixada ao commit upstream imutável correspondente à release v1.3.
- Adicionado job de CI dedicado para baixar, compilar e testar a dependência upstream real, em vez de depender somente de stub local.
- `actions/checkout` e `actions/setup-python` foram fixadas por SHA completo.
- Adicionado job de CI que instala a biblioteca em prefixo separado e compila/executa um consumidor CMake com `find_package(soft_raster)`.
- Os headers stb foram preservados intactos. **Pendência conhecida:** o repositório ainda contém `stb_image` v2.30 e `stb_image_write` v1.16, enquanto o upstream consultado em 24/12/2026 identifica v2.34 e v1.19. Os arquivos brutos completos não puderam ser transferidos para este ambiente, então não foram substituídos parcialmente nem reconstruídos manualmente. A atualização integral e a repetição dos testes de imagem/sanitizadores permanecem necessárias.

### 7. Documentação e inventário

- Corrigida a explicação de que a câmera é passada separadamente ao renderizador de cena.
- Documentados o tratamento de escalas negativas, a política de layer mask no passe de sombras, os limites OBJ e os limites `.rmesh`.
- Atualizados README, especificação, guia de uso, arquitetura, pipeline de assets, tecnologias, testes e changelog.
- Corrigida a contagem documental de assets para 33, correspondente ao manifesto SHA-256.
- Criado este relatório para registrar as alterações, evidências e pendências remanescentes.

## Verificações realizadas

| Verificação | Resultado |
|---|---|
| GCC 14.2 / Debug, avisos rigorosos | Build aprovado; CTest 4/4 |
| GCC 14.2 / Release, avisos rigorosos | Build aprovado; CTest 4/4 |
| AddressSanitizer + UndefinedBehaviorSanitizer | CTest 4/4; sem diagnósticos dos sanitizadores |
| Clang 17 / libFuzzer | 2.500 execuções com corpus original de 61 entradas; sem crash ou violação de invariantes |
| Integridade dos assets | 33 arquivos verificados por SHA-256 |
| Instalação CMake | Instalação em prefixo separado concluída |
| Consumidor externo | `find_package(soft_raster)`, compilação e execução aprovadas |
| Demo básica | PNG válido em 640×480 |
| Demo PBR | PNG válido em 640×480; 26/26 objetos e 76.802 triângulos renderizados |
| Benchmark serial/paralelo | Hash idêntico nos dois caminhos |

## Verificações que ainda dependem de execução externa

- A matriz de CI em Windows, Linux e macOS foi configurada, mas precisa rodar no GitHub Actions após a publicação. Esta sessão executou os testes locais em Linux; não representa certificação dos outros sistemas operacionais.
- O job com meshoptimizer upstream real foi configurado e usa commit imutável, mas o ambiente de edição não conseguiu baixar essa dependência; sua confirmação final depende da execução do job no GitHub Actions ou de um ambiente com rede disponível.
- A atualização dos dois headers stb permanece aberta, conforme detalhado acima.

## Limites de escopo — funcionalidades futuras, não defeitos corrigidos

Esta revisão concentra-se nos defeitos, riscos, integrações e inconsistências identificados na auditoria. Ela não converte o rasterizador em uma engine gráfica completa. Continuam fora do escopo atual: importação glTF/GLB e MTL, transparência geral/alpha blending, extensões PBR como clearcoat/transmission/sheen/anisotropy, IBL fisicamente pré-filtrada, cascaded shadows/PCSS, filtragem anisotrópica, skeletal animation/morph targets, TAA, viewer interativo e backend SIMD. Esses itens devem ser tratados como evolução de produto, com projeto e testes próprios, e não como defeitos silenciosamente considerados resolvidos.

## Garantia

Os testes e sanitizadores aprovados demonstram os resultados observados neste ambiente e nas entradas executadas. Eles não provam ausência absoluta de defeitos futuros nem substituem CI multiplataforma, revisão de código e validação com workloads reais.
