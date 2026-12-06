/* As telas antes do jogo no PC, com o tema lido do disco (como o kit faz em
 * testes/telas_pc.c), para ver sem o PS2. Grava PPM 320 x 240.
 *   gcc -std=c99 -Wall -Wextra -fsanitize=address,undefined -Isrc/ps2 -o /tmp/telas tests/ps2/telas_pc.c \
 *       src/ps2/ajustes.c src/ps2/tema_disco.c src/ps2/trapacas.c -lm
 *   /tmp/telas "Yu-Gi-Oh! Forbidden Memories (USA).bin" /tmp/telas_
 * Sem o .bin (ou com "-"), as telas sem o tema. Imprime "ok" e sai 0. */
#include "ajustes.h"
#include "tema_disco.h"
#include "intro_qr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t quadro[AJUSTES_W * AJUSTES_H];
static unsigned char msx[256 * 8]; /* a fonte 8x8 não vem aqui: sem o tema, só blocos */

static void grava(const char *prefixo, const char *nome) {
  char caminho[512];
  snprintf(caminho, sizeof caminho, "%s%s.ppm", prefixo, nome);
  FILE *f = fopen(caminho, "wb");
  if (!f) { perror(caminho); exit(1); }
  fprintf(f, "P6\n%d %d\n255\n", AJUSTES_W, AJUSTES_H);
  for (int i = 0; i < AJUSTES_W * AJUSTES_H; i++) {
    unsigned char rgb[3] = {(unsigned char)(quadro[i] >> 16), (unsigned char)(quadro[i] >> 8), (unsigned char)quadro[i]};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

int main(int argc, char **argv) {
  static TemaDisco tema;
  const char *prefixo = argc > 2 ? argv[2] : "/tmp/telas_";
  for (int i = 0; i < 256 * 8; i++) msx[i] = (unsigned char)((i & 7) == 7 ? 0 : 0x7C);
  if (argc > 1 && strcmp(argv[1], "-")) {
    if (!tema_disco_le(argv[1], &tema)) { printf("tema não lido de %s\n", argv[1]); return 1; }
    ajustes_tema(&tema);
  }
  Ajustes a = {AJUSTE_VIDEO, 1, 0, 0, 0, 0, -1, NULL, "Saves: pendrive, ao lado do jogo", 100, 100, 0, 0, 0, 0, 2};
  ajustes_desenha(quadro, msx, &a, 10);
  grava(prefixo, "1_video");
  a.linha = AJUSTE_TELA, a.tela = 1;
  ajustes_desenha(quadro, msx, &a, 40);
  grava(prefixo, "2_tela");
  a.linha = AJUSTE_JOGAR, a.segundos = 3, a.tela = 0;
  ajustes_desenha(quadro, msx, &a, 20);
  grava(prefixo, "3_jogar");
  a.linha = AJUSTE_IDIOMA, a.segundos = -1;
  ajustes_desenha(quadro, msx, &a, 50);
  ajustes_iris(quadro, 90);
  grava(prefixo, "4_iris");
  ajustes_confirma(quadro, msx, 1, 7, 30);
  grava(prefixo, "5_confirma");
  ajustes_carregando(quadro, msx, 0);
  grava(prefixo, "6_carregando");
  Trapacas t;
  memset(&t, 0, sizeof t);
  trapacas_inicia(&t);
  t.t[1].ligada = 1;
  ajustes_trapacas(quadro, msx, &t, 1, -1, 12);
  grava(prefixo, "7_trapacas");
  ajustes_titulo(quadro, msx, "versão 0.3.3 beta", 30);
  grava(prefixo, "8_titulo");
  ajustes_apoio(quadro, msx, 0, 1, &intro_qr[0][0], INTRO_QR_N);
  grava(prefixo, "9_apoio");
  printf("ok\n");
  return 0;
}
