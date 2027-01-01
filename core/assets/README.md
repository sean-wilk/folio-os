The Daily build embeds a Latin and punctuation subset of Noto Serif Regular. It is used for brief text and the Reading card. DejaVu Sans supplies fallback glyphs. Paper omits this file from its binary.

Source is NotoSerif-Regular.ttf in [the reference font directory](https://github.com/crosspoint-reader/crosspoint-reader/tree/82bb8a3cb7d0d711afc2a3d360c9c61e00d95171/lib/EpdFont/builtinFonts/source/NotoSerif). Copyright 2022 The Noto Project Authors, under the [SIL Open Font License 1.1](OFL.txt). The bundled subset can be regenerated with FontTools 4.65.0.

```sh
pyftsubset NotoSerif-Regular.ttf --output-file=brief.ttf --unicodes='U+0020-007E,U+00A0-017F,U+2000-206F,U+20AC' --no-hinting --name-IDs='*' --layout-features='kern'
```
