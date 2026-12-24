// SPDX-License-Identifier: MIT
/* cache_paginas.h — onde cada página de textura de 4/8 bits do PS1 fica no cache do GS (kit/comum, 0.51.0).
 *
 * Uma página de 256 x 256 ocupa 32 KB em 4 bits e 64 KB em 8 bits. O cache é dividido em meias fatias de 32 KB:
 * a de 4 bits usa uma, a de 8 bits usa um par (a meia par e a ímpar seguinte). Antes toda página gastava 64 KB e
 * faltava lugar (Crash 2: ~11 páginas reenviadas por quadro).
 * Só a conta, sem ps2sdk: testada no PC por ps1/testes/cache_paginas_test.c. Quem usa: gs_render.c. */
#ifndef KIT_CACHE_PAGINAS_H
#define KIT_CACHE_PAGINAS_H

#include <stdint.h>

typedef struct {                /* 16 bytes: o vetor inteiro fica do tamanho que tinha (quente.h) */
    uint64_t versao;            /* versão dos pixels enviados */
    uint32_t chave;             /* cp_chave da página, ou CP_LIVRE / CP_PAR */
    uint32_t uso;               /* relógio do último uso */
} MeiaFatia;

#define CP_LIVRE 0xFFFFFFFFu
#define CP_PAR   0xFFFFFFFEu    /* metade ímpar de uma página de 8 bits */

/* tx: múltiplo de 64 (0..960); ty: 0 ou 256; prof: 0 = 4 bits, 1 = 8 bits; banco: 0 = VRAM do PS1 */
static inline uint32_t cp_chave(int tx, int ty, int prof, int banco)
{
    return ((uint32_t)banco << 6) | ((uint32_t)(prof != 0) << 5) | ((uint32_t)(ty != 0) << 4) |
           (((uint32_t)tx >> 6) & 15u);
}
static inline int cp_prof(uint32_t chave) { return (int)((chave >> 5) & 1u); }

static inline void cp_limpar(MeiaFatia *m, unsigned ini, unsigned fim)
{
    for (; ini < fim; ini++) { m[ini].chave = CP_LIVRE; m[ini].uso = 0; }
}

/* Índice da meia em que a página está, ou -1. onde[64] é a última posição de cada página da VRAM. */
static inline int cp_procurar(const MeiaFatia *m, unsigned meias, const uint8_t *onde, uint32_t chave)
{
    unsigned i;
    if (chave < 64u) {
        i = onde[chave];
        return i < meias && m[i].chave == chave ? (int)i : -1;
    }
    for (i = 0; i < meias; i++) if (m[i].chave == chave) return (int)i;
    return -1;
}

/* Reserva o lugar de uma página que não está no cache, tirando a usada há mais tempo; devolve a meia. */
static inline unsigned cp_reservar(MeiaFatia *m, unsigned meias, uint8_t *onde, uint32_t chave)
{
    unsigned i, melhor = 0;
    uint32_t menor = 0xFFFFFFFFu;
    if (cp_prof(chave)) {
        for (i = 0; i + 1u < meias; i += 2u) {          /* o par vale o uso mais recente das duas metades */
            uint32_t u = m[i].uso > m[i + 1u].uso ? m[i].uso : m[i + 1u].uso;
            if (u < menor) { menor = u; melhor = i; if (!u) break; }
        }
        m[melhor + 1u].chave = CP_PAR;
        m[melhor + 1u].uso = 0;
    } else {
        int livre = -1;
        for (i = 0; i < meias; i++) {
            if (m[i].chave == CP_LIVRE) {               /* de preferência ao lado de outra ocupada */
                if (m[i ^ 1u].chave != CP_LIVRE) { livre = (int)i; break; }
                if (livre < 0) livre = (int)i;
            } else if (m[i].chave != CP_PAR && m[i].uso < menor) { menor = m[i].uso; melhor = i; }
        }
        if (livre >= 0) melhor = (unsigned)livre;
        else if (cp_prof(m[melhor].chave)) {            /* saiu uma de 8 bits: a outra metade fica livre */
            m[melhor + 1u].chave = CP_LIVRE;
            m[melhor + 1u].uso = 0;
        }
    }
    m[melhor].chave = chave;
    if (chave < 64u) onde[chave] = (uint8_t)melhor;
    return melhor;
}

#endif
