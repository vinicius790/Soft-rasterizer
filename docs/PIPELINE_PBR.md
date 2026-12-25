# Materiais, iluminação e HDR — 10.0.0

## Metallic-roughness

`PbrMaterial` armazena fatores lineares e mapas opcionais de base color, metallic-roughness, roughness, metallic, normal, occlusion, emissive e opacity. O mapa packed de metallic-roughness segue a convenção glTF: G = roughness, B = metallic. O modelo direto usa Cook–Torrance, NDF GGX, geometria Smith/Schlick e Fresnel de Schlick; `F0 = mix(0.04, baseColor, metallic)`.

A textura de cor base/emissive deve ser carregada como sRGB. Mapas numéricos e vetoriais devem usar espaço linear. Os mapas normal-space exigem UVs e uma base TBN válida. A função `compute_tangents` fornece tangentes para malhas que tenham UVs apropriados; a malha procedural `make_cube()` já calcula tangentes por face.

## Alpha e blending

Os modos do material são `Opaque`, `Mask` e `Blend`:

- `Opaque`: a saída é tratada como opaca.
- `Mask`: alfa abaixo de `alpha_cutoff` descarta o fragmento.
- `Blend`: emite alfa para o estado `BlendMode::Alpha`/`Additive` do pipeline.

A cena ordena objetos transparentes back-to-front. Esse é um método convencional de ordenação de objetos; não é OIT e não ordena triângulos dentro de uma mesma malha. Para meshes transparentes complexos, divida o asset ou use um pipeline externo de sorting apropriado.

## Luzes e shadow maps

`PbrLighting` admite até 16 luzes direcionais e 256 pontuais por draw. Cada `DirectionalLight` pode possuir seu próprio mapa de sombras, matriz `shadow_view_projection`, bias e raio PCF. O campo global antigo `PbrLighting::shadow_map` permanece para compatibilidade e só é utilizado quando há uma única luz direcional.

`render_scene_shadow_map` recebe `layer_mask` e aplica o mesmo filtro usado no passe de cor. A matriz luz-view-projection é responsabilidade da aplicação; ela precisa ser igual à usada no shader que consulta aquele mapa. PCF suaviza a comparação, mas não implementa cascaded shadow maps nem PCSS.

## IBL: irradiância, GGX prefilter e BRDF LUT

O PBR aceita três recursos não proprietários:

- `environment`: cubemap especular prefiltrado, com mip levels representando roughness;
- `diffuse_environment`: cubemap de irradiância difusa;
- `brdf_lut`: LUT 2D split-sum, canal R = escala e G = bias, amostrada por N·V e roughness.

Funções de geração CPU/offline:

```cpp
raster::CubeMap diffuse = raster::make_diffuse_irradiance_cubemap(environment, 16, 128);
raster::CubeMap specular = raster::make_ggx_prefiltered_cubemap(environment, 128, 256);
raster::Texture lut = raster::make_brdf_integration_lut(128, 256);
```

O custo cresce com resolução e quantidade de amostras. Gere os dados uma vez, salve/empacote fora do caminho de frame e reutilize-os. O cubemap tem amostragem que remapeia os footprints além das bordas das faces, evitando seams típicos de clamp independente por face.

Se não houver `brdf_lut`, o shader mantém um caminho de fallback com Fresnel de Schlick; para usar a integração split-sum, defina explicitamente a LUT. O método implementado é uma aproximação prática de IBL, não uma implementação certificada de todas as opções de um renderer de referência.

## Câmeras e cenas

`Camera` oferece perspectiva e ortográfica. `Scene` agrupa objetos, ambiente e luzes; a câmera é passada separadamente a `render_scene`. Os recursos de ambiente/shadow/LUT são ponteiros não proprietários e precisam permanecer vivos durante o draw. `SceneRenderOptions::context` pode apontar para um `RenderContext` independente.

## HDR e tone mapping

`Framebuffer::enable_hdr` aloca armazenamento linear HDR por sample. Tone mappers:

- `LinearClamp`: corte direto para [0,1].
- `Reinhard`: compressão `x / (1 + x)`.
- `ACES`: aproximação da curva de tone mapping ACES.

A exposição usa EV. MSAA/SSAA combina amostras em luz linear. O PNG final é RGBA8 sRGB; a exportação não preserva faixa dinâmica HDR.

## Limites

O material system é metallic-roughness de escopo controlado. Ainda não há glTF clearcoat/IOR/transmission/sheen/anisotropy completos, anisotropic sampling, subsurface, volumetrics, OIT, caustics ou certificação visual contra uma implementação Khronos de referência. `Ns` do MTL vira uma estimativa de roughness; materiais clássicos não têm equivalência exata com metallic-roughness.
