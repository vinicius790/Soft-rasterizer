# Pipeline de assets — Soft Rasterizer 10.0.0

## Pipeline recomendado

1. Escolher a entrada: OBJ/MTL, glTF/GLB ou `Mesh` criada pela aplicação.
2. Definir orçamentos antes de carregar arquivos externos. Os defaults limitam bytes, linhas, objetos, primitivas, vértices, índices, texturas e pixels; os importadores também mantêm tetos absolutos internos.
3. Carregar para `ObjAsset` ou `GltfAsset`, mantendo o objeto dono vivo durante o uso da cena. Conferir o relatório de warnings; ativar strict mode quando recursos/diretivas não suportadas devem causar falha.
4. Conferir metadados, materiais, submeshes e bounds. Validar meshes e tratar geometrias degeneradas explicitamente.
5. Calcular tangentes quando o asset não fornecer uma base compatível; usar uma convenção documentada e testar material com normal map.
6. Opcionalmente executar `meshoptimizer` v1.3 para otimização de cache/overdraw/fetch. Essa integração exige pacote upstream real; não é necessária no build padrão.
7. Converter geometria para RSMH `.rmesh` usando `raster_assetc` quando o runtime precisa evitar parsing de OBJ.
8. Preservar MTL e arquivos de textura referenciados separadamente: RSMH armazena os nomes de submesh/material library, mas não embute o material nem a textura.
9. Criar manifesto SHA-256 para assets versionados e verificar com `python tools/python/asset_manifest.py --check`.

## OBJ de baixo nível

`load_obj` e `load_obj_from_memory` carregam posições, UVs, normais, faces triangulares ou polígonos trianguláveis, grupos de suavização, objetos, grupos e `usemtl` como metadados. As opções `ObjLoadLimits` limitam o input, comprimento de linha, contagem de registros, número de faces, vértices por face, vértices únicos e índices. Defaults relevantes:

| Limite | Default |
|---|---:|
| Arquivo OBJ | 128 MiB |
| Linha | 1 MiB |
| Linhas | 8.388.608 |
| Posições / UVs / normais | 2.000.000 cada |
| Faces | 2.000.000 |
| Vértices por face | 128 |
| Vértices únicos | 4.000.000 |
| Índices | 24.000.000 |

Os valores fornecidos pelo chamador são limitados por tetos absolutos do formato/implementação; aumentar um limite não desativa o teto de segurança. Normais zeradas podem ser reconstruídas se a geometria permitir. Polígonos excessivamente complexos, índices inválidos, valores não finitos e geometria que excede os orçamentos são rejeitados.

## OBJ/MTL de alto nível

`load_obj_asset(path, ObjAsset&, ObjAssetOptions, error)`:

- cria um objeto/mesh por submesh OBJ para associar materiais distintos;
- mantém metadados `o`, `g`, `usemtl` e referências `mtllib`;
- lê bibliotecas MTL locais, com limites por arquivo e agregados;
- mapeia `Kd`, `Ke`, `Ns` (aproximação para roughness), `Pr`, `Pm`, `d` e `Tr` para `PbrMaterial`;
- mapeia `map_Kd`, `map_Ke`, `map_d`, `map_Pr`, `map_Pm`, `map_Bump`, `bump`, `norm` e `map_Ns` para mapas suportados;
- interpreta opções comuns de mapa como `-s`, `-o`, `-t`, `-mm`, `-clamp`, `-bm`, `-imfchan` e `-type` para localizar o nome do arquivo; transformações/semânticas completas de todas as opções MTL não são implementadas;
- rejeita caminhos absolutos, `..` e resolução por symlink para fora do diretório raiz do OBJ;
- limita bytes de MTL/imagem e o total de pixels decodificados;
- registra warnings para diretivas não reconhecidas, propriedades clássicas não mapeadas, arquivos ausentes e recursos referenciados indefinidos; strict mode pode transformar essas condições em falha.

O modelo MTL é antigo e não tem uma conversão universal para metallic-roughness. `Ka`, `Ks`, `Tf`, `illum`, `Ni`, `map_Ka`, `map_Ks`, `map_Tf` e outras extensões podem gerar warnings ou não ser mapeadas. Faça revisão visual dos materiais importados.

## glTF 2.0 / GLB 2.0

`load_gltf(path, GltfAsset&, GltfLoadOptions, error)` aceita `.gltf` JSON e `.glb` v2. O loader atual implementa um subconjunto estático:

- buffers GLB BIN, URI data e buffers externos locais;
- accessors numéricos usados por geometria, incluindo sparse accessors;
- primitivas TRIANGLES, TRIANGLE_STRIP e TRIANGLE_FAN;
- `POSITION`, `NORMAL`, `TEXCOORD_0`, `TANGENT`, `COLOR_0` e índices suportados;
- nós/mesh references e transforms estáticas TRS/matriz;
- fatores metallic-roughness, base-color, emissive, normal, occlusion, metallic/roughness maps e alpha mode;
- buffers/imagens limitados por tamanho, quantidade e orçamento total de pixels.

Recursos que não são interpretados — por exemplo animations, skins, morph targets, câmeras, luzes pontuais do extension, UV sets além de `TEXCOORD_0` e extensões opcionais — são reportados por warnings. Os samplers core aceitam wrap modes `REPEAT`, `CLAMP_TO_EDGE` e `MIRRORED_REPEAT`, filtros `NEAREST`/`LINEAR` para mag/min e as seis combinações válidas de minification com mipmaps; valores enum fora da especificação são rejeitados. O modo estrito de extensões rejeita extensões opcionais não suportadas. A implementação precisa ser validada contra Khronos glTF-Validator e Sample Assets antes de alegar conformidade completa.

Opções centrais:

| Campo | Default |
|---|---:|
| `max_file_bytes` | 256 MiB |
| `max_buffer_bytes` | 512 MiB |
| `max_image_bytes` | 64 MiB |
| `max_nodes` | 100.000 |
| `max_primitives` | 100.000 |
| `max_textures` | 4.096 |
| `max_total_vertices` | 8.000.000 |
| `max_total_indices` | 48.000.000 |
| `max_total_texture_pixels` | 64.000.000 |

O loader resolve os recursos locais dentro do diretório do asset e rejeita path traversal e caminhos absolutos. `allow_external_resources=false` desabilita buffers/imagens externos.

## Formato binário RSMH `.rmesh`

A extensão usa um container compacto de geometria indexada. O CRC-32 detecta corrupção acidental, mas não autentica origem nem impede substituição intencional. O header é little-endian.

### Header

| Campo | Offset | Tamanho | Descrição |
|---|---:|---:|---|
| Magic | 0 | 4 | ASCII `RSMH` |
| Version | 4 | 2 | `1`, `2` ou `3` |
| Flags | 6 | 2 | Reservado, deve ser zero |
| Vertex count | 8 | 4 | `uint32`, limitado a 4.000.000 |
| Index count | 12 | 4 | `uint32`, múltiplo de 3, limitado a 24.000.000 |
| Payload CRC-32 | 16 | 4 | CRC-32 de todo o payload |
| Metadata size | 20 | 4 | Só em v2/v3; ausente em v1 |

Header v1 tem 20 bytes; v2/v3 têm 24 bytes.

### Geometria

Os vértices são armazenados em float32 little-endian na ordem: posição float3, normal float3, UV float2, tangente float4. Isso totaliza 48 bytes por vértice em v1/v2. A versão v3 acrescenta cor linear float4 e usa 64 bytes por vértice. Os índices são `uint32` little-endian.

### Metadata v2/v3

Depois dos índices, o metadata payload contém:

1. `uint32 submesh_count`;
2. para cada submesh: `uint32 first_index`, `uint32 index_count` e três strings length-prefixed (`uint32 byte_length` + UTF-8 bytes) para object name, group name e material name;
3. `uint32 material_library_count`;
4. strings length-prefixed para cada referência a biblioteca MTL.

Metadata é limitado a 4 MiB; nomes/caminhos a 4096 bytes; counts e ranges são validados. V1 não possui metadata; v1/v2 carregam `Vertex::color` como branco.

### Atomicidade, limites e limitações

O writer grava arquivo temporário na mesma pasta, faz flush e substituição atômica por mecanismo da plataforma. Falhas removem o temporário e não devem deixar um output parcial no destino. O loader valida tamanho, contagens, CRC, strings, ranges, índices e mesh antes de substituir o objeto de saída.

Limite total de payload: 512 MiB. RSMH v3 não tem chunks independentes, compressão, materiais PBR serializados, payload de textura, LOD, instâncias ou streaming parcial. As strings `material_name`/`material_libraries` são referências, não um pacote autocontido.

## Texturas e espaço de cor

- Base color e emissive: carregar como sRGB, converter para linear na amostragem.
- Normal, metallic, roughness, occlusion e opacity: dados lineares.
- Metallic-roughness glTF: G = roughness, B = metallic.
- Normal map: tangent space, RGB codificado; a base tangente deve seguir a mesma convenção usada na geração do asset.
- Alpha é preservado pela textura e filtrado separadamente para evitar misturar cor transparente de forma incorreta.
- Mipmaps são gerados em espaço linear.

## Manifesto e proveniência

Para assets versionados, registre nome, tamanho, hash SHA-256, licença, fonte e parâmetros de conversão. `tools/python/asset_manifest.py --check` verifica hashes/tamanhos contra `assets/manifest.json`. Não inclua assets sem direito de redistribuição ou origem conhecida.
