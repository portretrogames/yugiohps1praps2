/* O tema das telas antes do jogo (kit 0.21.0), lido na hora do disco do
 * jogador: nada do jogo fica no repositório nem no pacote.
 *
 * Tudo vem do \DATA\WA_MRG.MRG do Forbidden Memories (USA), que começa no
 * setor 10102 (posições do docs/asset-catalog.json e da VRAM do jogo):
 * - artes de cartas para o fundo (102 x 96, 8 bits, paleta de 256);
 * - a página das fontes do jogo (4 bits): a pequena 8x12 e a grande 16x16,
 *   nas posições que o func_80035E20 usa (src/pc/text/glyphs.c);
 * - o verso das cartas (o redemoinho), para o ícone que gira;
 * - a pedra com hieróglifos, para as bordas das caixas, como as do jogo.
 * Também compila no PC (tests/ps2/telas_pc.c), para ver as telas. */
#ifndef MEMORIES_PS2_TEMA_DISCO_H
#define MEMORIES_PS2_TEMA_DISCO_H
#include <stdint.h>

#define TEMA_ARTES 8
#define TEMA_ARTE_W 102
#define TEMA_ARTE_H 96
#define TEMA_FONTE_W 256 /* a página: 4 bits por ponto, 128 bytes por linha */
#define TEMA_FONTE_H 168 /* a pequena em 0..71, a grande em 72..167 */
#define TEMA_VERSO_W 128 /* o redemoinho do verso, 8 bits */
#define TEMA_VERSO_H 64
#define TEMA_PEDRA_W 64  /* 4 bits, 32 bytes por linha */
#define TEMA_PEDRA_H 128

typedef struct {
    uint8_t arte[TEMA_ARTES][TEMA_ARTE_W * TEMA_ARTE_H];
    uint16_t arte_pal[TEMA_ARTES][256];
    uint8_t fonte[TEMA_FONTE_H][TEMA_FONTE_W / 2];
    uint8_t verso[TEMA_VERSO_H][TEMA_VERSO_W];
    uint16_t verso_pal[256];
    uint8_t pedra[TEMA_PEDRA_H][TEMA_PEDRA_W / 2];
    uint16_t pedra_pal[16];
} TemaDisco;

/* Lê do .bin (MODE2/2352) do jogador. 1 = tudo lido. */
int tema_disco_le(const char *caminho_bin, TemaDisco *t);

#endif
