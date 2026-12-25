# Third-party notices

The default renderer vendors two single-header libraries from the `stb` project so that normal builds work offline:

- `stb_image.h` — image loading (the project configures use for PNG input).
- `stb_image_write.h` — PNG writing.

These files are distributed under the dual MIT License / public-domain dedication terms provided by their upstream author. The full notices and source history are embedded in each header. Upstream: <https://github.com/nothings/stb>.

Do not remove or replace the license notices when updating these files. The project source itself is MIT-licensed; that does not override third-party terms.


## Versões vendorizadas nesta revisão

- `stb_image.h`: v2.30.
- `stb_image_write.h`: v1.16.

Em 24/12/2026, o upstream oficial já identifica v2.34 e v1.19, respectivamente. A atualização ainda não foi aplicada porque os arquivos brutos completos não puderam ser transferidos para o ambiente de edição. Os headers existentes foram preservados integralmente; não use esta nota como indicação de que estão atualizados. A pendência está documentada em `docs/TECNOLOGIAS.md` e no changelog.
