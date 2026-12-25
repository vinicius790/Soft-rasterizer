# Contratos públicos de API — Soft Rasterizer 10.0.0

## 1. Coordenadas e transformações

- O espaço de mundo usa coordenadas cartesianas 3D; as cenas e exemplos adotam Y como eixo vertical.
- Câmera e projeção são right-handed. A câmera observa a direção `target - position`; a projeção perspectiva usa NDC Z em `[-1, 1]`.
- O espaço de clip é homogêneo e é recortado contra `±X`, `±Y` e `±Z` usando `w`.
- A viewport converte NDC para pixels com Y de tela crescente para baixo.
- Triângulos usam lista de índices (3 índices por primitiva). Transformações com determinante linear negativo invertem winding e o sinal da tangente para preservar culling/TBN.
- `make_normal_matrix()` usa a inversa transposta da parte linear da matriz de modelo; transformações singulares não fornecem uma normal válida.

## 2. Cor, textura e alpha

- `Vec3` de shaders/materiales representa RGB linear, salvo quando explicitamente documentado como sRGB codificado.
- `Texture::from_rgb8()` e `TextureColorSpace::SRGB` decodificam sRGB para linear. `from_rgb8_linear()` e `TextureColorSpace::Linear` preservam valores normalizados como dados lineares.
- Base color e emissive de imagens glTF são interpretadas como sRGB; normal, metallic-roughness e occlusion são dados lineares.
- `Framebuffer::color` é RGBA8 sRGB para apresentação/PNG. Quando HDR está habilitado, `hdr_color` guarda RGB linear HDR por sample; resolve ocorre em luz linear e o PNG final aplica tone mapping.
- Alpha é straight na representação de textura (`Level::alpha`); mipmaps filtram cor em espaço premultiplicado e restauram a representação straight.
- `Texture::sample()` combina minification/magnification e mip selection conforme `TextureFilter` e `MipFilter`. O estado do sampler pertence à textura importada; texturas podem ser compartilhadas apenas se o sampler for compatível com todos os consumidores.
- `AlphaMode::Mask` descarta abaixo do cutoff; `Blend` usa blending ordenado convencional. Não há OIT.

## 3. Geometria, normais e tangentes

- A malha interna usa `Vertex` com posição, normal, UV0, tangente `xyz + handedness` e cor RGBA linear.
- `validate_mesh()` verifica finitude, índices, comprimento/unidade de normais, tangentes, ortogonalidade e triângulos degenerados. A estrutura de retorno separa contadores, enquanto `valid` indica que não há defeitos estruturais/frames inválidos segundo o validador.
- `compute_vertex_normals()` gera normais geométricas; `compute_tangents()` gera uma base tangent-space compatível com os UVs fornecidos, com fallback para casos degenerados.
- A convenção atual é validada pelas primitivas e casos de regressão, mas ainda não há equivalência formal MikkTSpace. Para interoperabilidade de normal maps produzidos por DCCs, valide assets de referência antes de assumir igualdade de convenção.

## 4. Ownership, lifetime e concorrência

- `SceneObject::mesh` é `shared_ptr<const Mesh>`; a cena compartilha ownership da malha.
- Materiais e luzes carregam ponteiros não proprietários para texturas, cubemaps, LUTs e shadow maps. O aplicativo deve manter esses recursos vivos durante o draw.
- `ObjAsset` e `GltfAsset` mantêm as texturas/malhas carregadas vivas enquanto a cena importada for usada. Não destrua o wrapper antes de terminar a renderização.
- `Pipeline::context` e `SceneRenderOptions::context` são ponteiros não proprietários. O `RenderContext` precisa permanecer vivo até que todos os draws terminem.
- Um `RenderContext` tem orçamento de workers independente. Não altere simultaneamente malhas, cenas, framebuffers ou recursos lidos por um draw.
- Vertex/fragment shaders fornecidos pelo cliente são código C++ dentro do processo. Quando há paralelismo, eles precisam ser thread-safe. O cache de vertex outputs exige shader determinístico e sem efeitos colaterais.
- Exceções lançadas por shaders podem ser propagadas ao chamador; funções de importação retornam `bool` e escrevem diagnóstico opcional em `std::string*`.

## 5. Erros e validação

- Entrada inválida de programação (por exemplo, dimensão de framebuffer inválida, opções incompatíveis ou malha estruturalmente inválida) pode lançar `std::invalid_argument`.
- Importadores e conversores de asset retornam `false`/código diferente de zero e oferecem mensagem de erro; não presumem que todo aviso implica falha.
- Recursos ausentes ou diretivas desconhecidas podem gerar warning no modo permissivo; modo estrito deve ser usado no pipeline de baking/CI.
- Nenhum importador faz download automático de URLs remotas.

## 6. Compatibilidade

- `RASTER_VERSION_*` identifica a versão da distribuição; `raster::version` expõe os mesmos valores em C++.
- `RASTER_API` é gerado pelo CMake e controla import/export em builds compartilhados; inclua os headers públicos e não redefina a macro.
- A versão 10.0.0 requer recompilação de consumidores 6.x; não existe promessa de ABI compatível com a linha anterior.
- O formato `.rmesh` é versionado de forma independente: gravações novas usam RSMH v3; leitura v1/v2 é mantida.
