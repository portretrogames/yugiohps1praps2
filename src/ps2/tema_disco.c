/* O tema das telas antes do jogo, lido do disco do jogador (tema_disco.h). */
#include "tema_disco.h"
#include <stdio.h>
#include <string.h>

/* Posições no WA_MRG.MRG (docs/asset-catalog.json e a VRAM do jogo, 06/12/2026). */
#define MRG_SETOR 10102u
#define ARTE_POS 1478656u   /* a carta n em + (n - 1) * 14336; a paleta em + 9792 */
#define ARTE_PASSO 14336u
#define ARTE_PAL 9792u
#define FONTE_POS 11829248u /* a página do jogo em (640, 0) da VRAM, 128 bytes por linha */
#define VERSO_POS 17647616u /* card_frames/card_back: 128 bytes por linha */
#define VERSO_PAL 17733632u
#define PEDRA_POS 11911232u /* UI/panel_hieroglyph: 64 x 128, na folha de 128 bytes por linha */
#define PEDRA_PAL 11927712u

/* Olhos Azuis, Mago Negro, Olhos Vermelhos, Caveira, Gaia, Exódia, Kuriboh, Dragão Milenar */
static const int cartas[TEMA_ARTES] = {1, 35, 82, 22, 38, 21, 58, 69};

/* n bytes do WA_MRG a partir de pos: setores de 2352 bytes, dados do 24 ao 2071. */
static int le_mrg(FILE *f, uint32_t pos, void *destino, size_t n)
{
    uint8_t *d = destino;
    while (n) {
        uint32_t setor = MRG_SETOR + pos / 2048, dentro = pos % 2048;
        size_t parte = 2048 - dentro < n ? 2048 - dentro : n;
        if (fseek(f, (long)setor * 2352 + 24 + (long)dentro, SEEK_SET) || fread(d, 1, parte, f) != parte) return 0;
        d += parte, pos += (uint32_t)parte, n -= parte;
    }
    return 1;
}

/* Uma imagem da folha de 128 bytes por linha. */
static int le_folha(FILE *f, uint32_t pos, uint8_t *destino, int linhas, int bytes)
{
    for (int y = 0; y < linhas; y++)
        if (!le_mrg(f, pos + (uint32_t)y * 128u, destino + (size_t)y * (size_t)bytes, (size_t)bytes)) return 0;
    return 1;
}

int tema_disco_le(const char *caminho_bin, TemaDisco *t)
{
    FILE *f;
    int ok = 1;
    if (!caminho_bin || !t || !(f = fopen(caminho_bin, "rb"))) return 0;
    for (int k = 0; ok && k < TEMA_ARTES; k++) {
        uint32_t pos = ARTE_POS + (uint32_t)(cartas[k] - 1) * ARTE_PASSO;
        ok = le_mrg(f, pos, t->arte[k], sizeof t->arte[k]) && le_mrg(f, pos + ARTE_PAL, t->arte_pal[k], 512);
    }
    ok = ok && le_folha(f, FONTE_POS, &t->fonte[0][0], TEMA_FONTE_H, TEMA_FONTE_W / 2);
    ok = ok && le_folha(f, VERSO_POS, &t->verso[0][0], TEMA_VERSO_H, TEMA_VERSO_W);
    ok = ok && le_mrg(f, VERSO_PAL, t->verso_pal, 512);
    ok = ok && le_folha(f, PEDRA_POS, &t->pedra[0][0], TEMA_PEDRA_H, TEMA_PEDRA_W / 2);
    ok = ok && le_mrg(f, PEDRA_PAL, t->pedra_pal, 32);
    fclose(f);
    /* O disco certo tem a letra 'A' grande onde ela deve estar (não vazia). */
    if (ok) {
        int tinta = 0;
        for (int y = 0x68; y < 0x78; y++)
            for (int x = 8; x < 16; x++) tinta += t->fonte[y][x] != 0;
        ok = tinta > 8;
    }
    return ok;
}
