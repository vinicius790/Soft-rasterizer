# Third-party notices — Soft Rasterizer 10.0.0

O núcleo mantém dependências de terceiros pequenas. As versões abaixo descrevem o conteúdo deste pacote, não a versão mais recente disponível upstream.

## Componentes incorporados

### stb_image
- Arquivo: `third_party/stb_image.h`
- Versão vendorizada: 2.30
- Uso: decodificação de imagens (o fluxo configurado pelo projeto utiliza PNG).
- Licença: dedicação ao domínio público ou MIT, conforme o cabeçalho upstream.
- SHA-256: calculado a partir do header incluído no `sbom.cdx.json`.

### stb_image_write
- Arquivo: `third_party/stb_image_write.h`
- Versão vendorizada: 1.16
- Uso: escrita PNG.
- Licença: dedicação ao domínio público ou MIT, conforme o cabeçalho upstream.
- O cabeçalho oficial contém o texto completo da licença e histórico.

## Componentes opcionais, não incorporados ao código-fonte padrão

### meshoptimizer
- Versão/commit usado pela opção FetchContent: 1.3 / `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`.
- Licença: MIT.
- Ativação: `RASTER_ENABLE_MESHOPTIMIZER=ON`.
- É obtido por package CMake instalado ou FetchContent opt-in; não é necessário para o build offline padrão.

### SDL3
- Uso: viewer opcional para apresentar o framebuffer CPU.
- Licença upstream: zlib.
- Dependência fornecida pelo ambiente consumidor; não é incluída no pacote fonte.

## Observações

- Os avisos completos e históricos dos headers stb permanecem dentro dos próprios arquivos.
- O projeto é MIT; essa licença não substitui nem remove as condições de terceiros.
- Os headers stb desta revisão permanecem em 2.30 e 1.16. A atualização para versões upstream posteriores está explicitamente pendente em `third_party/README.md` e `docs/ROADMAP.md`.
- O inventário CycloneDX está em `sbom.cdx.json`. Ele é um inventário do pacote e das integrações opcionais, não certifica a segurança dos componentes.
