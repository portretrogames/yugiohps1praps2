# libmpeg do PS2SDK com a cor corrigida

`libmpeg.c` e `libmpeg_internal.h` são do ps2sdk (`ee/mpeg/src`, baixados em 01/01/2027 do ramo `master`), de Eugene
Plotnikov, licença **Academic Free License 2.0** (`LICENSE` do ps2sdk). O `rg_do_mc.S` é nosso (MIT). O resto
(`libmpeg_core.o`, `libmpeg_op.o`) vem do `-lmpeg` do SDK instalado.

O que estava errado, só em quadros P e B:
1. **Vetor da cor**: a norma (ISO 13818-2, 7.6.3.7) divide o vetor do brilho por 2 arredondando para zero; o SDK
   arredondava para baixo. Todo vetor negativo ímpar punha a cor meio ponto fora. Correção em `_mpeg12_get_ref` e `_rg_do_mc`.
2. **`_MPEG_put_chroma_XY`**: a 1ª linha do bloco era lida sempre em x = 1. Correção em `_rg_put_chroma_XY`.

O erro somava a cada quadro P: bordas azuis e amarelas que sumiam no quadro I seguinte. Conferido no PCSX2: depois da
correção, a diferença para o ffmpeg fica em ~1 nível por cor (máximo 19) nos quadros 29, 59, 89, 119, 149 e 179.
`_MPEG_avg_chroma_XY` (quadros B) não foi conferida: os nossos vídeos não têm quadros B.
