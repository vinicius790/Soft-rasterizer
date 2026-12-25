> **Nota de manutenção:** este relatório registra a composição inicial da versão 10.0.0 em 24/12/2026. A árvore foi posteriormente reorganizada sem mudar a versão pública. Os caminhos atuais, o inventário atualizado de 34 assets e os resultados posteriores estão registrados em [`RELATORIO_ORGANIZACAO_10.0.0.md`](RELATORIO_ORGANIZACAO_10.0.0.md).

# Relatório final de implementação — Soft Rasterizer 10.0.0

**Base:** `05-02-soft-raster-6.0.1-corrigido.zip`  
**Versão entregue:** 10.0.0  
**Linguagem/arquitetura:** C++17, rasterização por software na CPU, CMake  
**Data da validação local:** 24/12/2026

## 1. Resultado geral

A linha 6.0.1 foi expandida para a versão 10.0.0 com mudanças reais no núcleo de renderização, gerenciamento de cenas, materiais, importação de assets, serialização, desempenho, distribuição e documentação. O pacote mantém o modelo CPU-only: SDL3 é opcional para apresentação em janela e não é dependência do núcleo.

As principais correções de 6.0.1 foram preservadas e ampliadas: transformações refletidas e TBN, limites e transações de `.rmesh`, normais OBJ inválidas, importação com orçamento de recursos, filtragem de camadas em sombras, pool persistente de workers, exportação CMake e workflows.

A versão foi compilada e testada localmente em Linux com GCC 14.2/CMake 3.31. Isso não equivale a certificação multiplataforma nem prova ausência absoluta de bugs.

## 2. Implementações aplicadas

### Núcleo, cena e desempenho

- `RenderContext` não copiável com scheduler e pool persistente de workers por contexto; contextos independentes podem renderizar concorrentemente.
- Limite de workers explícito, fallback serial para trabalhos pequenos e cache opcional de saídas do vertex shader para shaders determinísticos/sem efeitos colaterais.
- Culling conservador de frustum por AABB transformada em clip space; o objeto só é eliminado se os oito cantos estiverem fora de um mesmo plano.
- Cache de bounds por malha durante a renderização da cena.
- Seleção de LOD por distância com `SceneObject::lods`, limiares crescentes, validação de malhas e estatísticas do nível escolhido.
- Estatísticas de objetos submetidos, renderizados, ignorados/cullados, LODs selecionados e triângulos efetivamente enviados.
- Benchmark com warm-up, min/mediana/p95/máximo e hash de framebuffer por configuração de workers.

### Materiais e renderização

- Materiais PBR metallic-roughness com mapas base color, metallic, roughness, metallic-roughness, normal, occlusion, emissive e opacity.
- Alpha modes `OPAQUE`, `MASK` e `BLEND`, alpha blending e additive blending, depth test e depth write independentes.
- Ordenação back-to-front por objeto transparente.
- Shadow maps associados individualmente às luzes direcionais e filtro de layer coerente entre renderização e passe de sombras.
- Cubemap com remapeamento contínuo nas bordas, mipmaps, irradiância difusa, prefiltragem especular GGX e LUT BRDF split-sum.
- Samplers `NEAREST`/`LINEAR`, filtros de mipmap e modos de endereço Repeat/Clamp/Mirror; enums glTF inválidos são rejeitados.
- Alpha preservado nas texturas e filtragem de mipmaps em espaço apropriado.

### Assets e formatos

- OBJ/MTL de alto nível, com objetos/grupos/materiais separados em submeshes, mapas locais, avisos e modo estrito; diretórios externos são limitados ao root autorizado.
- Importador glTF 2.0/GLB 2.0 para o subconjunto estático implementado: buffers/data URI/GLB BIN, accessors/sparse accessors, primitivas, nós e transformações estáticas, cores por vértice e materiais metallic-roughness básicos.
- `.rmesh` RSMH v3 com vertex color e metadata, leitura retrocompatível v1/v2, CRC-32 e gravação transacional.
- `raster_assetc` importa OBJ/MTL e mantém nomes/ranges dos submeshes ao combinar geometria; documenta que materiais e texturas não são embutidos no RSMH.
- Opção meshoptimizer fixada em commit upstream; API opcional `optimize_mesh()` e `simplify_mesh()` preserva fronteiras de submesh/material. `simplify_mesh()` prepara malhas simplificadas para LOD, mas não existe ainda uma ferramenta que gere e empacote automaticamente uma cadeia completa.

### Distribuição, qualidade e documentação

- API agregadora `raster/raster.hpp`, constantes públicas de versão e anotações de exportação para biblioteca estática/compartilhada.
- Pacote CMake `soft_raster` com target `raster::core`; consumidores externos testados após instalação.
- Viewer SDL3 opcional, sem dependência de GUI/GPU no núcleo.
- Matriz CI configurada para Windows/Linux/macOS, bibliotecas estáticas/compartilhadas, sanitizadores, clang-tidy, fuzzers e meshoptimizer.
- Documentação de arquitetura, referência da API, contratos, migração 6.x→10.0.0, threat model, pipeline de assets/PBR, testes, roadmap e avisos de terceiros.
- SBOM CycloneDX 1.5 e verificador dos hashes dos componentes vendorizados.
- Manifesto SHA-256 de assets preservado e conferido.

## 3. Validações executadas

| Verificação | Resultado local |
|---|---|
| GCC 14.2 / CMake 3.31 Release, avisos rigorosos | Build concluído |
| CTest Release | 8/8 aprovados |
| ASan + UBSan | 7 testes CTest aprovados (1,00 s) e `professional_tests` executado diretamente (17,57 s); 8/8 aprovados no conjunto |
| ThreadSanitizer | 7 testes CTest aprovados (1,20 s) e `professional_tests` executado diretamente (26,57 s); 8/8 aprovados no conjunto |
| Fuzzer OBJ / Clang 17 | 1.500 execuções, corpus temporário com 61 seeds, sem crash reportado |
| Fuzzer JSON / Clang 17 | 3.000 execuções, sem crash reportado |
| Fuzzer de imagem / Clang 17 | 1.500 execuções, sem crash reportado |
| Pacote CMake estático | Instalação limpa e consumidor externo: aprovado |
| Pacote CMake compartilhado | Instalação limpa e consumidor externo: aprovado |
| Manifesto de assets | 33/33 arquivos com SHA-256 correspondente |
| SBOM | JSON válido; quatro componentes; hashes dos headers vendorizados conferidos |
| Demonstração básica | PNG RGBA válido, 640×480 |
| Demonstração PBR | PNG RGBA válido, 640×480; 26/26 objetos, 76.802 triângulos |

### Benchmark de referência

Carga: 37.249 vértices, 73.728 triângulos, framebuffer 768×768, 15 iterações medidas e 2 warm-ups.

| Workers | Mediana | Hash |
|---:|---:|---|
| 1 | 179,113 ms | `0x58cdc7af82fb95cc` |
| 2 | 94,412 ms | `0x58cdc7af82fb95cc` |
| 4 | 75,371 ms | `0x58cdc7af82fb95cc` |
| Automático | 75,100 ms | `0x58cdc7af82fb95cc` |

Os quatro caminhos produziram o mesmo hash. Os tempos dependem do hardware, SO, estado de energia, compilador e carga; não são uma promessa universal de desempenho.

### Checagem de sintaxe da integração meshoptimizer

A unidade `src/mesh_optimization.cpp` e o teste opcional foram compilados em modo `-fsyntax-only` com avisos rigorosos e protótipos locais. A assinatura de `meshopt_simplify` e o enum `meshopt_SimplifyLockBorder` foram conferidos no header do commit upstream pinado. **Isso não equivale a compilar, linkar e executar contra a biblioteca upstream real.** A validação real permanece no job de CI dedicado.

## 4. Pendências e limites conhecidos

Os itens abaixo são deliberadamente explícitos; não devem ser interpretados como funcionalidades concluídas.

1. **Headers stb:** `stb_image` permanece na versão 2.30 e `stb_image_write` na 1.16. A substituição por headers upstream completos mais recentes não foi concluída porque não foi possível transferir/verificar os arquivos integrais nesta sessão. Os arquivos originais foram preservados, e suas versões/hashes constam em `THIRD_PARTY_NOTICES.md`/`sbom.cdx.json`.
2. **Plataformas:** Windows e macOS estão configurados na CI, mas não foram executados nesta sessão. A aprovação local vale para Linux/GCC.
3. **Viewer:** o target SDL3 é opcional; SDL3 não estava instalado para executar o build e a aplicação de janela. Não há inspector avançado Dear ImGui.
4. **meshoptimizer:** a integração real (incluindo `simplify_mesh`) é opcional e fixada por commit; seu build/teste upstream requer rede/dependência disponível e ainda precisa de execução do job CI.
5. **clang-tidy:** configuração e job existem; o executável não estava disponível para execução local.
6. **glTF:** o loader cobre um subconjunto estático; não implementa animações, skinning, morph targets, câmeras/luzes importadas, UV sets adicionais nem todas as extensões. Khronos glTF-Validator e Sample Assets ainda não foram executados.
7. **OBJ/MTL:** há um subconjunto explícito. Algumas propriedades MTL são aproximadas no modelo metallic-roughness; diretivas não suportadas são reportadas ou rejeitadas em strict mode.
8. **Transparência:** o blending é convencional, com ordenação por objeto. Não há order-independent transparency ou ordenação de triângulos transparentes dentro da malha.
9. **LOD/instancing:** a cena seleciona malhas LOD fornecidas pela aplicação e `simplify_mesh()` prepara simplificações quando meshoptimizer está habilitado. Não há ainda geração/serialização automática de cadeia LOD, batching/instancing real ou occlusion culling hierárquico.
10. **Recursos gráficos ainda fora do escopo:** TAA, filtragem anisotrópica, cascaded shadow maps, PCSS, stencil buffer, ray tracing, backend SIMD dedicado, skinning/animações/morph targets e container RSMH autossuficiente com materiais/texturas/LODs embutidos.
11. **MikkTSpace:** não foi integrado; a convenção atual de tangentes precisa de comparação/conformidade adicional com fixtures de normal map.

## 5. Conclusão de release

O projeto agora possui uma base 10.0.0 substancialmente expandida, com os principais itens de hardening, pipeline de assets, PBR, paralelismo, culling/LOD, distribuição e documentação implementados e verificados localmente.

**Status:** versão 10.0.0 empacotada e validada no ambiente Linux descrito. Não é correto declarar certificação multiplataforma completa, compatibilidade integral glTF, validação upstream de meshoptimizer/SDL3, atualização dos headers stb ou ausência absoluta de bugs antes de fechar as pendências listadas acima.
