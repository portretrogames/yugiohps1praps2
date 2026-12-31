// SPDX-License-Identifier: MIT
/* gs_render.c — GPU do PS1 no GS, a MESMA para todos os ports de PS1 (kit/comum, 0.39.0).
 * Base: kit/ps1/gs_render.c 0.38 (Tekken/Crash: scratchpad, envio adiado do MDEC, VRAM que dá a volta,
 * vértice sem limite, sync.l "memory"). Trazido de kit/psyz/gs_render.c (SOTN): meio texel nos
 * quadriláteros "de sprite" (faixas pretas no Drácula no PS2 real, 21/11/2026).
 * Registradores: GS User's Manual. */
#if defined(__has_include)
#if __has_include("quente.h")
#include "quente.h"        /* recomp (kit/ps1 no include path): variáveis no .bss.quente */
#endif
#endif
#ifndef PS2_QUENTE
#define PS2_QUENTE
#endif
#include "gs_render.h"
#include "cache_paginas.h"

#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <dmaKit.h>

int g_gsr_ativo;

/* ---------------- registradores e formatos do GS ---------------- */
enum {
    R_PRIM = 0x00, R_RGBAQ = 0x01, R_UV = 0x03, R_XYZ2 = 0x05,
    R_TEX0_2 = 0x07, R_CLAMP_2 = 0x09, R_TEX1_2 = 0x15, R_XYOFFSET_2 = 0x19,
    R_PRMODECONT = 0x1A, R_TEXCLUT = 0x1C, R_TEXA = 0x3B, R_TEXFLUSH = 0x3F,
    R_SCISSOR_2 = 0x41, R_ALPHA_2 = 0x43, R_DIMX = 0x44, R_DTHE = 0x45,
    R_COLCLAMP = 0x46, R_TEST_2 = 0x48, R_PABE = 0x49, R_FBA_2 = 0x4B,
    R_FRAME_2 = 0x4D, R_ZBUF_2 = 0x4F, R_BITBLTBUF = 0x50, R_TRXPOS = 0x51,
    R_TRXREG = 0x52, R_TRXDIR = 0x53, R_FINISH = 0x61,
};
enum { PSM_CT16 = 0x02, PSM_T8 = 0x13, PSM_T4 = 0x14 };
#define OFS 2048            /* coordenadas do PS1 podem ser negativas */

/* ---------------- fila de pacotes (2 buffers, DMA para o GIF) ---------------- */
/* 0.46.0: o port pode pedir uma fila menor (-DGSR_FILA_QW=8192: 256 KB em vez de 1 MB; o Yu-Gi-Oh tem
 * pouca RAM livre). A fila cheia só é enviada antes (gsr_flush), nada se perde. */
#ifdef GSR_FILA_QW
#define FILA_QW GSR_FILA_QW
#else
#define FILA_QW 32768u
#endif
static uint64_t fila[2][FILA_QW * 2] __attribute__((aligned(64)));
static PS2_QUENTE int      fila_atual;
static PS2_QUENTE uint32_t fila_n;              /* qwords usados no buffer atual */
static PS2_QUENTE int      dma_ocupado;

/*
 * A fila é escrita pelo segmento UCAB (0x30000000): sem cache e com buffer
 * de escrita. Não suja o cache de dados nem precisa de FlushCache antes do
 * DMA (no PS2 real isso custava ~350 KB de faltas de cache por quadro).
 */
#define UCAB(p) ((uint64_t *)(((uintptr_t)(p) & 0x0FFFFFFFu) | 0x30000000u))
static uint64_t *fila_ptr(void) { return UCAB(&fila[fila_atual][fila_n * 2u]); }

void gsr_flush(void)
{
    if (!fila_n) return;
    if (dma_ocupado) dmaKit_wait(DMA_CHANNEL_GIF, 0);
    /* esvazia o buffer de escrita UCAB; "memory": as escritas na fila não
     * podem ser movidas para depois do sync.l (V61, revisão da equipe) */
    __asm__ volatile("sync.l" ::: "memory");
    dmaKit_send_ucab(DMA_CHANNEL_GIF, fila_ptr() - fila_n * 2u, fila_n);
    dma_ocupado = 1;
    fila_atual ^= 1;
    fila_n = 0;
}

/* 0.37.0: envio adiado (ver gsr_enviar_adiado). Qualquer comando novo para o GS passa por reservar: antes
 * dele vai o que estava adiado, então o GS nunca desenha nem lê uma área da VRAM sem os dados da CPU. */
static int adi_ativo, adi_descarregando;
static void adi_descarregar(void);

static void reservar(uint32_t qw)
{
    if (adi_ativo && !adi_descarregando) adi_descarregar();
    if (fila_n + qw > FILA_QW) gsr_flush();
}

/* GIFtag PACKED com n registradores A+D */
static void tag_ad(uint32_t n)
{
    uint64_t *p = fila_ptr();
    p[0] = (uint64_t)n | (1ull << 60);  /* NLOOP=n, NREG=1, FLG=PACKED */
    p[1] = 0xEull;                      /* REGS: A+D */
    fila_n++;
}
static void ad(uint32_t reg, uint64_t valor)
{
    uint64_t *p = fila_ptr();
    p[0] = valor; p[1] = reg;
    fila_n++;
}

/* ---------------- memória do GS ---------------- */
static PS2_QUENTE uint32_t vram_fbp, vram_tbp;     /* buffer da VRAM do PS1 */

/* Cache de páginas de 4/8 bits (cache_paginas.h, 0.51.0): cada fatia de 64 KB são duas meias. */
#define MAX_FATIAS 40
static PS2_QUENTE MeiaFatia meias[MAX_FATIAS * 2];
static uint8_t meia_onde[64];                      /* última meia de cada página da VRAM */
static uint32_t cache_tbp;                         /* começo do cache no GS (blocos de 256 bytes) */
#define MEIA_TBP(i) (cache_tbp + (uint32_t)(i) * (32768u / 256u))
#define FATIA_TBP(i) MEIA_TBP((i) * 2u)
static PS2_QUENTE unsigned n_fatias;
static PS2_QUENTE uint32_t relogio_uso;
static PS2_QUENTE uint32_t versao_col[16][2];      /* colunas de 64 px x metades de 256 linhas */

/* ---------------- estado atual (para não repetir registradores) ---------------- */
static PS2_QUENTE uint64_t c_tex0, c_clamp, c_texclut, c_alpha, c_test, c_scissor;
static int c_pabe = -1, c_fba = -1, c_dthe = -1;
static PS2_QUENTE int c_validos;
static PS2_QUENTE uint32_t textura_versao;         /* muda quando a VRAM/cache muda: recarrega CLUT */
/* TEXFLUSH esvazia o pipeline do GS: só quando a memória de textura mudou
 * (uploads, cópias, preenchimentos) ou, para texturas de 15 bits lidas da
 * própria VRAM, depois de algum desenho. Antes ia em toda troca de textura. */
static int textura_suja = 1, desenhou_desde_flush = 1;
static PS2_QUENTE uint32_t c_tex_versao;

void gsr_estado_perdido(void) { c_validos = 0; }
static PS2_QUENTE int chave_valida;

static void base(void)
{
    /* registradores do contexto 2 e globais que o gsKit pode ter mexido */
    reservar(16);
    tag_ad(12);
    ad(R_FRAME_2, (uint64_t)vram_fbp | (16ull << 16) | ((uint64_t)PSM_CT16 << 24));
    ad(R_ZBUF_2, (1ull << 32));                          /* sem escrita de Z */
    ad(R_XYOFFSET_2, (uint64_t)(OFS << 4) | ((uint64_t)(OFS << 4) << 32));
    ad(R_PRMODECONT, 1);
    ad(R_COLCLAMP, 1);
    ad(R_TEX1_2, 0);                                     /* vizinho mais próximo */
    /* TEXA: bit 15 = 0 -> alfa 1; bit 15 = 1 -> 0x80; preto sem bit 15 -> 0 */
    ad(R_TEXA, 0x01ull | (1ull << 15) | (0x80ull << 32));
    /* matriz de dither do PS1 (valores de -4 a 3, 3 bits) */
    {
        static const int m[4][4] = { {-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2} };
        uint64_t d = 0; int i, j;
        for (i = 0; i < 4; i++) for (j = 0; j < 4; j++)
            d |= (uint64_t)(m[i][j] & 7) << (i * 16 + j * 4);
        ad(R_DIMX, d);
    }
    ad(R_DTHE, 0);
    ad(R_PABE, 0);
    ad(R_FBA_2, 0);
    ad(R_TEST_2, 0);
    c_tex0 = c_clamp = c_texclut = c_alpha = c_test = c_scissor = ~0ull;
    c_pabe = 0; c_fba = 0; c_dthe = 0;
    c_validos = 1;
}

/* 0.47.0: blocos de 64 x 32 da VRAM em que o GS desenhou depois da última cópia vinda da CPU (gsr_enviar).
 * A sombra da CPU está velha neles (gsr_gs_mais_novo); gsr_ler traz o que o GS tem. */
static PS2_QUENTE uint8_t gs_novo[16 * 16];
static uint64_t gs_area_marcada = ~0ull;             /* SCISSOR da área já marcada */
static void marcar_gs(unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    unsigned bx, by;
    if (x1 > 1023u) x1 = 1023u;         /* quem chama não dá a volta; até a borda */
    if (y1 > 511u) y1 = 511u;
    if (x0 > x1 || y0 > y1) return;
    for (by = y0 >> 5; by <= y1 >> 5; by++)
        for (bx = x0 >> 6; bx <= x1 >> 6; bx++) gs_novo[by * 16u + bx] = 1;
}
static void desmarcar_gs(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned bx, by;
    for (by = y >> 5; by <= (y + h - 1u) >> 5 && by < 16u; by++)
        for (bx = x >> 6; bx <= (x + w - 1u) >> 6 && bx < 16u; bx++)
            if ((by << 5) >= y && ((by + 1u) << 5) <= y + h && (bx << 6) >= x && ((bx + 1u) << 6) <= x + w)
                gs_novo[by * 16u + bx] = 0;
    gs_area_marcada = ~0ull;
}

static void reiniciar_extras(void);   /* 0.46.0: bancos e 16:9 largo (abaixo) */

int gsr_init(uint32_t vram_bytes, uint32_t cache_bytes, unsigned slots)
{
    if (g_gsr_ativo) {                  /* 0.46.0: de novo (o Yu-Gi-Oh refaz o GS depois da abertura) */
        gsr_flush();
        dmaKit_wait(DMA_CHANNEL_GIF, 0);
    }
    reiniciar_extras();
    memset(gs_novo, 0, sizeof(gs_novo));
    gs_area_marcada = ~0ull;
    FlushCache(0);                      /* nada da fila pode estar no cache */
    vram_fbp = vram_bytes / 8192u;
    vram_tbp = vram_bytes / 256u;
    if (slots > MAX_FATIAS) slots = MAX_FATIAS;
    cache_tbp = cache_bytes / 256u;
    n_fatias = slots;
    base();
    /* V49: a memória do GS no console vem com o que o OPL/navegador deixou lá
     * (no PCSX2 vem zerada). A sombra da VRAM começa zerada, então a cópia no
     * GS também: antes, área ainda não escrita pelo jogo aparecia como lixo
     * colorido (tela verde antes do "NAMCO PRESENTS" e linha no pé dela). */
    gsr_preencher(0, 0, 1024u, 512u, 0);
    gsr_flush();
    dmaKit_wait(DMA_CHANNEL_GIF, 0);
    g_gsr_ativo = 1;
    return 1;
}

/* ---------------- invalidação de texturas ---------------- */
static void invalidar(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned c0 = (x & 1023u) / 64u, c1 = ((x + w - 1u) & 1023u) / 64u, c, l;
    unsigned l0 = (y & 511u) / 256u, l1 = ((y + h - 1u) & 511u) / 256u;
    if (!w || !h) return;
    if (w >= 1024u) { c0 = 0; c1 = 15; }
    if (h >= 512u) { l0 = 0; l1 = 1; }
    for (l = 0; l < 2; l++) {
        if (l0 <= l1 ? (l < l0 || l > l1) : (l > l1 && l < l0)) continue;
        for (c = 0; c < 16; c++) {
            if (c0 <= c1 ? (c < c0 || c > c1) : (c > c1 && c < c0)) continue;
            versao_col[c][l]++;
        }
    }
    textura_versao++;
    textura_suja = 1;
}

static uint64_t versao_pagina(int tx, int ty, int prof)
{
    /* V51: 8 bits ocupa 2 colunas: as duas versões lado a lado em 64 bits
     * (a + b<<16 em 32 bits repetia depois de 65536 envios numa coluna e a
     * textura podia sair velha). Achado na revisão do port do SOTN. */
    unsigned c = (unsigned)tx / 64u, l = (unsigned)ty / 256u;
    uint64_t v = versao_col[c][l];
    if (prof == 1) v |= (uint64_t)versao_col[(c + 1u) & 15u][l] << 32;
    return v;
}

static const uint16_t *sombra_vram;      /* para enviar páginas ao cache */
/* blocos (colunas de 64 px x metades de 256 linhas) já lidos como textura de
 * 4/8 bits: só neles a sombra em RAM precisa refletir preenchimentos */
static PS2_QUENTE uint32_t blocos_textura;
#define BLOCO_TEX(c, l) (1u << (((l) & 1u) * 16u + ((c) & 15u)))

int gsr_area_com_textura(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned c, l, c0, c1, l0, l1;
    if (!w || !h) return 0;
    c0 = (x & 1023u) / 64u; c1 = c0 + (((x & 63u) + w - 1u) / 64u);
    l0 = (y & 511u) / 256u; l1 = l0 + (((y & 255u) + h - 1u) / 256u);
    if (c1 - c0 > 15u) c1 = c0 + 15u;
    if (l1 - l0 > 1u) l1 = l0 + 1u;
    for (l = l0; l <= l1; l++)
        for (c = c0; c <= c1; c++)
            if (blocos_textura & BLOCO_TEX(c, l)) return 1;
    return 0;
}

static void upload_imagem(uint32_t dbp, uint32_t dbw, uint32_t dpsm, unsigned dx, unsigned dy,
                          unsigned w, unsigned h, const void *linhas, unsigned passo_bytes,
                          unsigned bytes_linha)
{
    unsigned y = 0;
    reservar(8);
    tag_ad(4);
    ad(R_BITBLTBUF, ((uint64_t)dbp << 32) | ((uint64_t)dbw << 48) | ((uint64_t)dpsm << 56));
    ad(R_TRXPOS, ((uint64_t)dx << 32) | ((uint64_t)dy << 48));
    ad(R_TRXREG, (uint64_t)w | ((uint64_t)h << 32));
    ad(R_TRXDIR, 0);
    while (y < h) {
        /* quantas linhas cabem neste pedaço (dados em qwords) */
        unsigned total = bytes_linha * (h - y);
        unsigned max = (FILA_QW - 2u) * 16u, linhas_aqui, bytes, qw;
        uint8_t *dst;
        if (total > max) total = (max / bytes_linha) * bytes_linha;
        linhas_aqui = total / bytes_linha;
        bytes = linhas_aqui * bytes_linha;
        qw = (bytes + 15u) / 16u;
        reservar(qw + 1u);
        {
            uint64_t *p = fila_ptr();
            p[0] = (uint64_t)qw | (2ull << 58);      /* FLG = IMAGE */
            p[1] = 0;
            fila_n++;
        }
        dst = (uint8_t *)fila_ptr();
        {
            unsigned k;
            for (k = 0; k < linhas_aqui; k++)
                memcpy(dst + k * bytes_linha,
                       (const uint8_t *)linhas + (size_t)(y + k) * passo_bytes, bytes_linha);
            if (bytes & 15u) memset(dst + bytes, 0, 16u - (bytes & 15u));
        }
        fila_n += qw;
        y += linhas_aqui;
    }
}

/* ---------------- bancos de textura (0.45.0, ramo largo-16x9; vem do port do Yu-Gi-Oh) ----------------
 * Um banco é uma "VRAM" extra (1024 x 512, 16 bits) na RAM do port, que um polígono pode ler no lugar da VRAM
 * do PS1 (no Yu-Gi-Oh: as letras da tradução, os modelos do campo, os mods). gsr_banco(id, pixels, geracao)
 * vale para os desenhos seguintes (id 0 = a VRAM); a geração muda quando o port mexe nos pixels. Páginas de
 * 4/8 bits: os índices vão para o cache como os da VRAM e a CLUT vem do próprio banco (enviada para uma linha
 * reservada); 15 bits: a página de 256 x 256 vai inteira para uma área reservada (CT16). A memória (3 fatias
 * do fim do cache) é reservada por gsr_bancos_reservar(), logo depois do gsr_init e antes do gsr_largo. */
static const uint16_t *banco_px;
static int banco_id, banco_mem;
static unsigned banco_ger;
static uint32_t banco_tbp15, banco_cbp;
static int b15_id = -1, b15_tx, b15_ty;
static unsigned b15_ger;
static int bclut_id = -1, bclut_n;
static uint32_t bclut_clut;
static unsigned bclut_ger;

int gsr_bancos_reservar(void)
{
    if (banco_mem) return 1;
    if (n_fatias < 3u + 8u) return 0;
    n_fatias -= 3u;
    banco_tbp15 = FATIA_TBP(n_fatias);          /* 2 fatias: 256 x 256 CT16 = 128 KB */
    banco_cbp = FATIA_TBP(n_fatias + 2u);       /* 1 fatia: a CLUT (uma linha de 256) */
    banco_mem = 1;
    return 1;
}

void gsr_banco(int id, const uint16_t *pixels, unsigned geracao)
{
    if (!pixels || !banco_mem) id = 0, pixels = NULL;
    if (id == banco_id && pixels == banco_px && geracao == banco_ger) return;
    banco_id = id; banco_px = pixels; banco_ger = geracao;
    chave_valida = 0;
}

/* Um retângulo (sx, sy, w, h) de 16 bits do banco para (dx, dy) de uma área CT16 do GS, dando a volta na
 * "VRAM" do banco (1024 x 512). */
static void banco_enviar(uint32_t dbp, uint32_t dbw, unsigned sx, unsigned sy, unsigned w, unsigned h,
                         unsigned dx, unsigned dy)
{
    sx &= 1023u; sy &= 511u;
    if (sy + h > 512u) {
        unsigned a = 512u - sy;
        banco_enviar(dbp, dbw, sx, sy, w, a, dx, dy);
        banco_enviar(dbp, dbw, sx, 0, w, h - a, dx, dy + a);
        return;
    }
    if (sx + w > 1024u) {
        unsigned a = 1024u - sx;
        banco_enviar(dbp, dbw, sx, sy, a, h, dx, dy);
        banco_enviar(dbp, dbw, 0, sy, w - a, h, dx + a, dy);
        return;
    }
    if ((w * 2u) & 15u) {                        /* a fila quer múltiplos de 16 bytes: linha a linha */
        unsigned k;
        for (k = 0; k < h; k++)
            upload_imagem(dbp, dbw, PSM_CT16, dx, dy + k, w, 1, &banco_px[(sy + k) * 1024u + sx], 2048u, w * 2u);
    } else
        upload_imagem(dbp, dbw, PSM_CT16, dx, dy, w, h, &banco_px[sy * 1024u + sx], 2048u, w * 2u);
}

static PS2_QUENTE MeiaFatia *ultima_fatia;
/* Garante a página de índices no cache e devolve onde ela está (TBP). */
static uint32_t pagina_indices(int tx, int ty, int prof)
{
    int banco = banco_px ? banco_id : 0, achou;
    uint64_t v = banco ? ((1ull << 63) | (uint64_t)banco_ger) : versao_pagina(tx, ty, prof);
    const uint16_t *fonte = banco ? banco_px : sombra_vram;
    uint32_t chave = cp_chave(tx, ty, prof, banco), tbp;
    MeiaFatia *f = ultima_fatia;
    if (f && f->chave == chave && f->versao == v) return MEIA_TBP(f - meias);
    achou = cp_procurar(meias, n_fatias * 2u, meia_onde, chave);
    if (achou < 0) f = &meias[cp_reservar(meias, n_fatias * 2u, meia_onde, chave)];
    else f = &meias[achou];
    f->uso = ++relogio_uso;
    ultima_fatia = f;
    tbp = MEIA_TBP(f - meias);
    if (achou >= 0 && f->versao == v) return tbp;
    f->versao = v;
    if (!banco) {   /* 256 linhas a partir de ty; 4 bits = 1 coluna de 64 px, 8 bits = 2 */
        unsigned c, l = (unsigned)ty / 256u, nc = prof ? 2u : 1u, k;
        if ((unsigned)tx & 63u) nc++;           /* (páginas do PS1 são múltiplas de 64) */
        for (k = 0; k < nc; k++) {
            c = (unsigned)tx / 64u + k;
            blocos_textura |= BLOCO_TEX(c, l);
            if ((unsigned)ty & 255u) blocos_textura |= BLOCO_TEX(c, l + 1u);
        }
    }
    {
        /* linhas de 128 (4 bits) ou 256 bytes (8 bits) tiradas da sombra */
        static uint16_t tmp[256 * 128] __attribute__((aligned(16)));
        unsigned largura = prof ? 128u : 64u, y;
        if ((unsigned)tx + largura <= 1024u && (unsigned)ty + 256u <= 512u) {
            /* 0.50.0: a página está inteira na sombra: vai direto para a fila, sem passar pelo tmp (as linhas têm
             * 128 ou 256 bytes, múltiplos de 16). No Crash 2 a cópia do meio gastava 6,5% do tempo do EE. */
            upload_imagem(tbp, 4, prof ? PSM_T8 : PSM_T4, 0, 0, 256, 256,
                          &fonte[(unsigned)ty * 1024u + (unsigned)tx], 2048u, largura * 2u);
            goto enviada;
        }
        for (y = 0; y < 256u; y++) {
            const uint16_t *lin = &fonte[(((unsigned)ty + y) & 511u) * 1024u];
            if ((unsigned)tx + largura <= 1024u)
                memcpy(&tmp[y * largura], &lin[tx], largura * 2u);
            else {
                unsigned a = 1024u - (unsigned)tx;
                memcpy(&tmp[y * largura], &lin[tx], a * 2u);
                memcpy(&tmp[y * largura + a], lin, (largura - a) * 2u);
            }
        }
        upload_imagem(tbp, 4, prof ? PSM_T8 : PSM_T4, 0, 0, 256, 256,
                      tmp, largura * 2u, largura * 2u);
    }
enviada:
    textura_versao++;
    textura_suja = 1;
    return tbp;
}

/* ---------------- estado de desenho ---------------- */
static void set_reg(uint32_t reg, uint64_t v, uint64_t *cache)
{
    if (*cache == v) return;
    *cache = v;
    reservar(2);
    tag_ad(1);
    ad(reg, v);
}

static void estado_comum(const GsrEstado *e, int semi, int textura, int dither)
{
    unsigned x0 = e->area_ini & 1023u, y0 = (e->area_ini >> 10) & 511u;
    unsigned x1 = e->area_fim & 1023u, y1 = (e->area_fim >> 10) & 511u;
    uint64_t test, sc;
    if (!c_validos) base();
    if (x1 > 1023u) x1 = 1023u;
    if (y1 > 511u) y1 = 511u;
    sc = (uint64_t)x0 | ((uint64_t)x1 << 16) | ((uint64_t)y0 << 32) | ((uint64_t)y1 << 48);
    set_reg(R_SCISSOR_2, sc, &c_scissor);
    if (sc != gs_area_marcada) {        /* 0.47.0: a área inteira vale como desenhada pelo GS */
        marcar_gs(x0, y0, x1, y1);
        gs_area_marcada = sc;
    }
    /* alfa >= 1 passa (descarta texel transparente); máscara: DATE */
    test = 1u | (5u << 1) | (1u << 4) | (1u << 16) | (1u << 17);
    if (e->mascara & 2u) test |= 1u << 14;
    set_reg(R_TEST_2, test, &c_test);
    if (semi) {
        static const uint64_t modos[4] = {
            0u | (1u << 2) | (2u << 4) | (1u << 6) | (0x40ull << 32),
            0u | (2u << 2) | (2u << 4) | (1u << 6) | (0x80ull << 32),
            1u | (0u << 2) | (2u << 4) | (2u << 6) | (0x80ull << 32),
            0u | (2u << 2) | (2u << 4) | (1u << 6) | (0x20ull << 32),
        };
        set_reg(R_ALPHA_2, modos[(e->modo >> 5) & 3u], &c_alpha);
    }
    {
        int pabe = semi && textura;     /* textura: só texels com bit 15 */
        int fba = (int)(e->mascara & 1u);
        if (pabe != c_pabe || fba != c_fba || dither != c_dthe) {
            reservar(4);
            tag_ad(3);
            ad(R_PABE, (uint64_t)pabe);
            ad(R_FBA_2, (uint64_t)fba);
            ad(R_DTHE, (uint64_t)dither);
            c_pabe = pabe; c_fba = fba; c_dthe = dither;
        }
    }
}

/* Configura a textura; devolve o deslocamento de UV (página de 15 bits). */
static void estado_textura(const GsrEstado *e, unsigned op, uint32_t clut, int *du, int *dv)
{
    int tx = (int)(e->modo & 15u) * 64, ty = (int)((e->modo >> 4) & 1u) * 256;
    unsigned prof = (e->modo >> 7) & 3u;
    uint64_t tfx = (op & 1u) ? 1u : 0u;              /* bruto: DECAL; senão MODULATE */
    uint64_t tex0, clamp;
    if (banco_px && prof >= 2u) {
        /* 0.45.0: página de 15 bits de um banco: inteira na área reservada (UV a partir da página) */
        if (b15_id != banco_id || b15_tx != tx || b15_ty != ty || b15_ger != banco_ger) {
            banco_enviar(banco_tbp15, 4u, (unsigned)tx, (unsigned)ty, 256u, 256u, 0, 0);
            b15_id = banco_id; b15_tx = tx; b15_ty = ty; b15_ger = banco_ger;
            textura_suja = 1;
            c_tex0 = ~0ull;
        }
        tex0 = (uint64_t)banco_tbp15 | (4ull << 14) | ((uint64_t)PSM_CT16 << 20) |
               (8ull << 26) | (8ull << 30) | (1ull << 34) | (tfx << 35);
        clamp = 2u | (2u << 2) | (255ull << 14) | (255ull << 34);
        *du = 0; *dv = 0;
    } else if (banco_px) {
        /* 0.45.0: 4/8 bits de um banco: índices no cache, CLUT do banco na linha reservada */
        uint32_t tbp = pagina_indices(tx, ty, (int)prof);
        unsigned um = e->janela & 31u, vm = (e->janela >> 5) & 31u;
        unsigned uf = (e->janela >> 10) & 31u, vf = (e->janela >> 15) & 31u;
        unsigned n = prof ? 256u : 16u;
        if (bclut_id != banco_id || bclut_clut != clut || bclut_ger != banco_ger || bclut_n != (int)n) {
            banco_enviar(banco_cbp, 4u, (clut & 63u) * 16u, (clut >> 6) & 511u, n, 1u, 0, 0);
            bclut_id = banco_id; bclut_clut = clut; bclut_ger = banco_ger; bclut_n = (int)n;
            textura_suja = 1;
            c_tex0 = ~0ull;
        }
        set_reg(R_TEXCLUT, 4u, &c_texclut);              /* CBW 4 (256), COU 0, COV 0 */
        tex0 = (uint64_t)tbp | (4ull << 14) | ((uint64_t)(prof ? PSM_T8 : PSM_T4) << 20) |
               (8ull << 26) | (8ull << 30) | (1ull << 34) | (tfx << 35) |
               ((uint64_t)banco_cbp << 37) | ((uint64_t)PSM_CT16 << 51) | (1ull << 55) |
               (1ull << 61);                               /* CSM2, carrega a CLUT */
        clamp = 3u | (3u << 2) |
                ((uint64_t)((~(um << 3)) & 0xFFu) << 4) | ((uint64_t)((uf & um) << 3) << 14) |
                ((uint64_t)((~(vm << 3)) & 0xFFu) << 24) | ((uint64_t)((vf & vm) << 3) << 34);
        *du = 0; *dv = 0;
    } else if (prof >= 2u) {
        /* 0.60.0: a textura começa na página (UV de 0 a 255), como nas de 4/8 bits: dá a volta na página e respeita
         * a janela (E2). Antes o UV levava a posição na VRAM: em U + largura >= 1024 passava dos 14 bits do registrador
         * e o desenho inteiro virava faixas (ps1-tests, gpu/texture-overflow). Falta: página 13 a 15 lida além da
         * coluna 1023 continua 64 linhas abaixo; no PS1 volta para a coluna 0 da mesma linha. */
        unsigned um = e->janela & 31u, vm = (e->janela >> 5) & 31u;
        unsigned uf = (e->janela >> 10) & 31u, vf = (e->janela >> 15) & 31u;
        tex0 = (uint64_t)(vram_tbp + 32u * ((unsigned)tx / 64u + 16u * ((unsigned)ty / 64u))) | (16ull << 14) |
               ((uint64_t)PSM_CT16 << 20) | (8ull << 26) | (8ull << 30) | (1ull << 34) | (tfx << 35);
        clamp = 3u | (3u << 2) |
                ((uint64_t)((~(um << 3)) & 0xFFu) << 4) | ((uint64_t)((uf & um) << 3) << 14) |
                ((uint64_t)((~(vm << 3)) & 0xFFu) << 24) | ((uint64_t)((vf & vm) << 3) << 34);
        *du = 0; *dv = 0;
    } else {
        uint32_t tbp = pagina_indices(tx, ty, (int)prof);
        unsigned um = e->janela & 31u, vm = (e->janela >> 5) & 31u;
        unsigned uf = (e->janela >> 10) & 31u, vf = (e->janela >> 15) & 31u;
        uint64_t texclut = 16u | ((uint64_t)(clut & 63u) << 6) | ((uint64_t)((clut >> 6) & 511u) << 12);
        if (texclut != c_texclut) c_tex0 = ~0ull;     /* nova CLUT: recarregar */
        set_reg(R_TEXCLUT, texclut, &c_texclut);
        tex0 = (uint64_t)tbp | (4ull << 14) | ((uint64_t)(prof ? PSM_T8 : PSM_T4) << 20) |
               (8ull << 26) | (8ull << 30) | (1ull << 34) | (tfx << 35) |
               ((uint64_t)vram_tbp << 37) | ((uint64_t)PSM_CT16 << 51) | (1ull << 55) |
               (1ull << 61);                               /* CSM2, carrega a CLUT */
        clamp = 3u | (3u << 2) |
                ((uint64_t)((~(um << 3)) & 0xFFu) << 4) | ((uint64_t)((uf & um) << 3) << 14) |
                ((uint64_t)((~(vm << 3)) & 0xFFu) << 24) | ((uint64_t)((vf & vm) << 3) << 34);
        *du = 0; *dv = 0;
    }
    set_reg(R_CLAMP_2, clamp, &c_clamp);
    if (textura_suja || (prof >= 2u && desenhou_desde_flush)) {
        reservar(2); tag_ad(1); ad(R_TEXFLUSH, 0);
        textura_suja = 0; desenhou_desde_flush = 0;
    }
    if (tex0 != c_tex0 || c_tex_versao != textura_versao) {
        c_tex0 = tex0;
        c_tex_versao = textura_versao;
        reservar(2);
        tag_ad(1);
        ad(R_TEX0_2, tex0);
    }
}

/* V51: X/Y do GS são 12.4 sem sinal em 16 bits. Com OFS=2048 o PS1 cabe
 * (-2048..2046), mas sprite + largura passa de 4095 e vazaria para o Y:
 * prende em 0..4095 (achado na revisão do port do SOTN). */
static inline uint32_t coord(int c)
{
    c += OFS;
    if (__builtin_expect((unsigned)c > 4095u, 0)) c = c < 0 ? 0 : 4095;
    return (uint32_t)c << 4;
}
static uint64_t xyz(int x, int y) { return (uint64_t)coord(x) | ((uint64_t)coord(y) << 16); }
/* Vértice de polígono: 11 bits com sinal + deslocamento de 11 bits com sinal
 * (gpu.c vertice() / gsr_poligono_pk) = -2048..2046, + OFS = 0..4094: sempre
 * cabe, sem o limite (que custava ~57 ciclos por polígono no bench). */
#ifdef GSR_COM_GPU_PS1
static inline uint64_t xyz_vert(int x, int y)
{
    return (uint64_t)((uint32_t)(x + OFS) << 4) | ((uint64_t)((uint32_t)(y + OFS) << 4) << 16);
}
#else
/* psyz/: os vértices vêm em int da API Psy-Q (sem o corte de 11 bits da GPU):
 * fora de -2048..2047 vazariam para o Y; aqui passam pelo limite. */
#define xyz_vert(x, y) xyz((x), (y))
#endif
static uint64_t uv(int u, int v)  { return (uint64_t)((u << 4) & 0x3FFF) | ((uint64_t)((v << 4) & 0x3FFF) << 16); }
#define MEIO_TEXEL (8ull | (8ull << 16))   /* +0,5 texel em U e V (somado a um uv() inteiro) */
/* 0.60.0: vale para todo desenho com textura, polígono também. O PS1 soma meio texel ao U/V antes de cortar a fração:
 * na foto da VRAM de um console (ps1-tests, gpu/uv-interpolation) um quadrilátero de 8 pontos com U de 0 a 1 troca
 * de texel no ponto 4, não no 8. Sem isto a textura do 3D saía até 1 texel fora do lugar (no Tekken 3, 1 ponto em
 * cada 5 da tela com a cor errada). Conferir: ps1/testes/replay/replay_gpu.sh ps1.
 * Antes (0.39.0) só o quadrilátero alinhado aos eixos com a textura 1:1 levava o meio texel: sem ele o GS de verdade
 * arredonda para baixo em cima do inteiro e os sprites espelhados do SOTN saíam com faixas (console, 21/11/2026). */
static uint64_t rgba(int r, int g, int b, int a)
{
    return (uint64_t)((uint32_t)(r & 0xFFu) | (uint32_t)(g & 0xFFu) << 8 | (uint32_t)(b & 0xFFu) << 16 | (uint32_t)(a & 0xFFu) << 24) | (0x3F800000ull << 32);
}

/* ---------------- chave de estado ---------------- */
/* Se nada que afeta os registradores mudou desde o último desenho, pula
 * estado_comum/estado_textura (a maior parte dos polígonos de uma lista). */
typedef struct { uint32_t modo, janela, area_ini, area_fim, mascara, op, clut, versao; } Chave;
static PS2_QUENTE Chave ultima_chave;
static PS2_QUENTE int du_ult, dv_ult;

static inline int mesma_chave(const GsrEstado *e, unsigned op_bits, uint32_t clut)
{
    /* V25: caminho comum (nada mudou) sem montar a chave */
    if (chave_valida && c_validos &&
        e->modo == ultima_chave.modo && op_bits == ultima_chave.op &&
        clut == ultima_chave.clut && textura_versao == ultima_chave.versao &&
        e->janela == ultima_chave.janela && e->area_ini == ultima_chave.area_ini &&
        e->area_fim == ultima_chave.area_fim && e->mascara == ultima_chave.mascara)
        return 1;
    ultima_chave.modo = e->modo; ultima_chave.janela = e->janela;
    ultima_chave.area_ini = e->area_ini; ultima_chave.area_fim = e->area_fim; ultima_chave.mascara = e->mascara;
    ultima_chave.op = op_bits; ultima_chave.clut = clut; ultima_chave.versao = textura_versao;
    chave_valida = 1;
    return 0;
}

/* ---------------- 16:9 largo (0.44.0, ramo largo-16x9; vem do gs_gpu.c do port do Yu-Gi-Oh) ----------------
 * Com gsr_largo(1), cada área de desenho do tamanho de uma tela (largura 256..640, altura 192..512) ganha
 * uma imagem larga: a mesma área com uma margem de 1/6 da largura de cada lado (320 -> 428, a conta do
 * 16:9). Polígonos e linhas são desenhados de novo nela até as bordas largas; sprites (2D) ficam no corte
 * do 4:3, menos os de cor sólida da largura toda (fades, limpeza), que vão até as bordas. Preenchimentos,
 * cópias e envios da CPU na área são espelhados no centro (cópia local do GS). A VRAM do PS1 nunca muda:
 * nada que o jogo lê é diferente. gsr_exibir_em mostra a imagem larga na tela toda (sem as faixas).
 * Os lados só têm o que o jogo mandou para a GPU: um jogo que descarta o que sai do 4:3 antes (comum nos
 * de recompilação) deixa os lados em parte vazios. Por isso é escolha de cada port.
 * A memória vem das últimas fatias do cache de texturas (até 16, deixando 8 para as texturas): 2 imagens
 * se couberem (320 x 240: 224 KB cada), senão 1 (368 x 480 do Tekken 3: 512 KB). */
#define LARGO_ALVOS 2
typedef struct {
    int usado;
    unsigned x1, y1, x2, y2, m, fbw, desenhos;
    uint32_t fbp, carimbo;
} AlvoLargo;
static AlvoLargo alvos[LARGO_ALVOS];
static int largo_on;
static unsigned largo_cedidas;
static uint32_t largo_relogio, largo_pool_fbp, largo_pool_pag, largo_tam;   /* em páginas de 8 KB */

static unsigned largo_margem(unsigned w) { return ((w / 6u) + 1u) & ~1u; }

/* Volta FRAME/XYOFFSET/SCISSOR para a VRAM do PS1 (o resto do estado não muda). */
static void largo_fim(void)
{
    reservar(4);
    tag_ad(3);
    ad(R_FRAME_2, (uint64_t)vram_fbp | (16ull << 16) | ((uint64_t)PSM_CT16 << 24));
    ad(R_XYOFFSET_2, (uint64_t)(OFS << 4) | ((uint64_t)(OFS << 4) << 32));
    ad(R_SCISSOR_2, c_scissor != ~0ull ? c_scissor : 0);
}

/* Desenho na imagem larga com coordenadas do PS1 (janela = x - x1 + m), corte em [sx0, sx1] da janela. */
static void largo_inicio(const AlvoLargo *a, unsigned sx0, unsigned sx1)
{
    reservar(4);
    tag_ad(3);
    ad(R_FRAME_2, (uint64_t)a->fbp | ((uint64_t)a->fbw << 16) | ((uint64_t)PSM_CT16 << 24));
    ad(R_XYOFFSET_2, ((uint64_t)(OFS + a->x1 - a->m) << 4) | ((uint64_t)((OFS + a->y1) << 4) << 32));
    ad(R_SCISSOR_2, (uint64_t)sx0 | ((uint64_t)sx1 << 16) | ((uint64_t)(a->y2 - a->y1) << 48));
}

/* Retângulo de cor sólida na imagem larga, em coordenadas da janela. Deixa TEST/FBA/DTHE/PRIM mudados:
 * quem chama invalida o estado (c_validos = 0 ou restaura). */
static void largo_ret(const AlvoLargo *a, unsigned wx, unsigned wy, unsigned ww, unsigned wh, uint64_t cor)
{
    unsigned W = a->x2 - a->x1 + 1u + 2u * a->m;
    if (!ww || !wh) return;
    largo_inicio(a, 0, W - 1u);
    reservar(8);
    tag_ad(7);
    ad(R_TEST_2, (1u << 16) | (1u << 17));
    ad(R_FBA_2, 0);
    ad(R_DTHE, 0);
    ad(R_PRIM, 6u | (1u << 9));
    ad(R_RGBAQ, cor);
    ad(R_XYZ2, xyz((int)(a->x1 - a->m + wx), (int)(a->y1 + wy)));
    ad(R_XYZ2, xyz((int)(a->x1 - a->m + wx + ww), (int)(a->y1 + wy + wh)));
    largo_fim();
}

/* Volta TEST/FBA/DTHE ao que o cache de estado diz (depois de largo_ret). */
static void largo_restaura_estado(void)
{
    reservar(4);
    tag_ad(3);
    ad(R_TEST_2, c_test != ~0ull ? c_test : 0);
    ad(R_FBA_2, (uint64_t)(c_fba > 0));
    ad(R_DTHE, (uint64_t)(c_dthe > 0));
}

/* O que a VRAM tem no retângulo vai para o centro da imagem larga (cópia local do GS). Com `lados`, as
 * mesmas linhas dos lados recebem `cor` quando o retângulo cobre a largura toda. */
static void largo_copia(AlvoLargo *a, unsigned x, unsigned y, unsigned w, unsigned h, int lados, uint64_t cor)
{
    unsigned x0 = x > a->x1 ? x : a->x1, y0 = y > a->y1 ? y : a->y1;
    unsigned xe = x + w - 1u < a->x2 ? x + w - 1u : a->x2, ye = y + h - 1u < a->y2 ? y + h - 1u : a->y2;
    if (x0 > xe || y0 > ye) return;
    reservar(6);
    tag_ad(4);
    ad(R_BITBLTBUF, (uint64_t)vram_tbp | (16ull << 16) | ((uint64_t)PSM_CT16 << 24) |
       ((uint64_t)(a->fbp * 32u) << 32) | ((uint64_t)a->fbw << 48) | ((uint64_t)PSM_CT16 << 56));
    ad(R_TRXPOS, (uint64_t)x0 | ((uint64_t)y0 << 16) | ((uint64_t)(x0 - a->x1 + a->m) << 32) |
       ((uint64_t)(y0 - a->y1) << 48));
    ad(R_TRXREG, (uint64_t)(xe - x0 + 1u) | ((uint64_t)(ye - y0 + 1u) << 32));
    ad(R_TRXDIR, 2);
    if (lados && x0 == a->x1 && xe == a->x2) {
        unsigned w4 = a->x2 - a->x1 + 1u;
        largo_ret(a, 0, y0 - a->y1, a->m, ye - y0 + 1u, cor);
        largo_ret(a, w4 + a->m, y0 - a->y1, a->m, ye - y0 + 1u, cor);
        largo_restaura_estado();
    }
}

/* Espelha na imagem larga o que mudou na VRAM (preenchimento, cópia, envio da CPU). */
static void largo_espelhar(unsigned x, unsigned y, unsigned w, unsigned h, int lados, uint64_t cor)
{
    int t;
    if (!largo_on) return;
    for (t = 0; t < LARGO_ALVOS; t++)
        if (alvos[t].usado) largo_copia(&alvos[t], x & 1023u, y & 511u, w, h, lados, cor);
}

/* A imagem larga da área de desenho de `e`, criada no primeiro uso (começa com o que a VRAM tem e os lados
 * pretos); NULL fora de uma área do tamanho de uma tela. Chamar ANTES de montar o estado: criar mexe em
 * TEST/FBA/DTHE/PRIM (invalida o cache de estado). */
static AlvoLargo *largo_alvo(const GsrEstado *e)
{
    unsigned x1 = e->area_ini & 1023u, y1 = (e->area_ini >> 10) & 511u;
    unsigned x2 = e->area_fim & 1023u, y2 = (e->area_fim >> 10) & 511u, w, h, m, fbw, tam, cabem;
    int t, velho = 0;
    AlvoLargo *a;
    if (x2 < x1 || y2 < y1) return NULL;
    w = x2 - x1 + 1u; h = y2 - y1 + 1u;
    if (w < 256u || w > 640u || h < 192u || h > 512u) return NULL;
    for (t = 0; t < LARGO_ALVOS; t++) {
        a = &alvos[t];
        if (a->usado && a->x1 == x1 && a->y1 == y1 && a->x2 == x2 && a->y2 == y2) {
            a->carimbo = ++largo_relogio;
            return a;
        }
    }
    m = largo_margem(w);
    fbw = (w + 2u * m + 63u) / 64u;
    tam = fbw * ((h + 63u) / 64u);                   /* páginas de 64 x 64 (CT16) */
    cabem = largo_pool_pag / tam;
    if (!cabem) return NULL;
    if (cabem > LARGO_ALVOS) cabem = LARGO_ALVOS;
    if (tam != largo_tam) {                          /* outro tamanho de tela: recomeça a divisão */
        for (t = 0; t < LARGO_ALVOS; t++) alvos[t].usado = 0;
        largo_tam = tam;
    }
    for (t = 0; t < (int)cabem; t++) {
        if (!alvos[t].usado) { velho = t; break; }
        if (alvos[t].carimbo < alvos[velho].carimbo) velho = t;
    }
    a = &alvos[velho];
    a->usado = 1;
    a->x1 = x1; a->y1 = y1; a->x2 = x2; a->y2 = y2;
    a->m = m;
    a->fbw = fbw;
    a->fbp = largo_pool_fbp + (uint32_t)velho * tam;
    a->desenhos = 0;
    a->carimbo = ++largo_relogio;
    largo_ret(a, 0, 0, w + 2u * m, h, rgba(0, 0, 0, 0));
    largo_copia(a, x1, y1, w, h, 0, 0);
    c_validos = 0;
    chave_valida = 0;
    return a;
}

/* Desenha de novo na imagem larga o pacote que acabou de ir para a fila (nq qwords a partir de pac,
 * cópia local). corte: 1 = só o 4:3 (sprites). */
static void largo_repetir(AlvoLargo *a, const uint64_t *pac, unsigned nq, int corte)
{
    unsigned w = a->x2 - a->x1 + 1u;
    largo_inicio(a, corte ? a->m : 0u, corte ? a->m + w - 1u : w + 2u * a->m - 1u);
    reservar(nq);
    memcpy(fila_ptr(), pac, nq * 16u);
    fila_n += nq;
    largo_fim();
    a->desenhos++;
}

/* O mesmo, a partir do pacote na fila (UCAB): sync.l para as escritas saírem do buffer antes de ler. */
static void largo_pacote(AlvoLargo *a, const uint64_t *p0, unsigned nq, int corte)
{
    uint64_t pac[2 * 16];
    if (nq > 16u) return;
    __asm__ volatile("sync.l" ::: "memory");
    memcpy(pac, p0, nq * 16u);
    largo_repetir(a, pac, nq, corte);
}

/* Liga/desliga. Ligar cede as últimas fatias do cache (texturas de 4/8 bits) para as 2 imagens largas;
 * 0 se não houver fatias que bastem (fica como estava). */
int gsr_largo(int ligado)
{
    unsigned i, precisa;
    static int falhou;                                   /* não tenta de novo a cada quadro */
    if (!ligado == !largo_on) return 1;
    if (ligado && falhou) return 0;
    gsr_flush();
    dmaKit_wait(DMA_CHANNEL_GIF, 0);
    if (ligado) {
        precisa = n_fatias > 8u ? n_fatias - 8u : 0u;
        if (precisa > 16u) precisa = 16u;
        if (precisa < 4u) {                              /* 4 fatias = 32 páginas: 1 imagem de 320 x 240 */
            printf("gs_render: sem fatias para o 16:9 largo (%u)\n", n_fatias);
            falhou = 1;
            return 0;
        }
        n_fatias -= precisa;
        largo_cedidas = precisa;
        largo_pool_fbp = FATIA_TBP(n_fatias) * 256u / 8192u;
        largo_pool_pag = precisa * 8u;
        largo_tam = 0;
        for (i = 0; i < LARGO_ALVOS; i++) alvos[i].usado = 0;
        cp_limpar(meias, n_fatias * 2u, (n_fatias + precisa) * 2u);
        largo_on = 1;
        printf("gs_render: 16:9 largo ligado (%u fatias do cache, %u páginas)\n", precisa, (unsigned)largo_pool_pag);
    } else {
        cp_limpar(meias, n_fatias * 2u, (n_fatias + largo_cedidas) * 2u);
        n_fatias += largo_cedidas;
        largo_cedidas = 0;
        largo_on = 0;
        memset(alvos, 0, sizeof(alvos));
    }
    ultima_fatia = NULL;
    textura_versao++;
    c_validos = 0;
    chave_valida = 0;
    return 1;
}
int gsr_largo_ligado(void) { return largo_on; }

/* 0.46.0: para o port que mostra a tela por conta própria (o Yu-Gi-Oh liga o PCRTC direto na memória do GS):
 * a imagem larga da área de desenho que começa em (x, y), com largura w e pelo menos h linhas. Devolve 1 e
 * fbp (páginas de 8 KB), fbw (em 64 px) e a margem de cada lado; 0 se não houver. Se nada foi desenhado nela
 * desde a última vez (vídeo, imagem posta direto na VRAM), pinta os lados de preto (ficariam velhos). */
int gsr_largo_imagem(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t *fbp, unsigned *fbw, unsigned *margem)
{
    int t;
    if (!largo_on) return 0;
    x &= 1023u; y &= 511u;
    for (t = 0; t < LARGO_ALVOS; t++) {
        AlvoLargo *a = &alvos[t];
        if (!a->usado || a->x1 != x || a->y1 != y || a->x2 - a->x1 + 1u != w || a->y2 - a->y1 + 1u < h) continue;
        if (!a->desenhos) {
            unsigned ah = a->y2 - a->y1 + 1u;
            largo_ret(a, 0, 0, a->m, ah, rgba(0, 0, 0, 0));
            largo_ret(a, w + a->m, 0, a->m, ah, rgba(0, 0, 0, 0));
            c_validos = 0;
            chave_valida = 0;
        }
        a->desenhos = 0;
        *fbp = a->fbp; *fbw = a->fbw; *margem = a->m;
        return 1;
    }
    return 0;
}

/* 0.46.0: gsr_init de novo começa sem bancos e sem o largo (as fatias voltam todas para o cache). */
static void reiniciar_extras(void)
{
    banco_mem = 0; banco_px = NULL; banco_id = 0; banco_ger = 0;
    b15_id = -1; bclut_id = -1;
    largo_on = 0; largo_cedidas = 0; largo_tam = 0;
    memset(alvos, 0, sizeof(alvos));
    cp_limpar(meias, 0, MAX_FATIAS * 2u);
    ultima_fatia = NULL;
    chave_valida = 0;
    c_validos = 0;
    textura_versao++;
}

/* ---------------- primitivas ---------------- */
void gsr_poligono(const GsrEstado *e, const GsrVertice *v, int n, unsigned op, uint32_t clut)
{
    int tex = (op & 4u) != 0, semi = (op & 2u) != 0, gouraud = (op & 16u) != 0;
    int du = 0, dv = 0, i, a = tex ? 0x80 : 0x7F;
    uint64_t prim = 4u /* tristrip */ | (1u << 9) /* CTXT 2 */ | (1u << 8) /* UV */;
    AlvoLargo *la = largo_on ? largo_alvo(e) : NULL;     /* 0.44.0: antes do estado (criar mexe nele) */
    desenhou_desde_flush = 1;
    /* op relevante para o estado: semi, textura, bruto, gouraud (dither) */
    /* textura de 15 bits ignora a CLUT (lixo no pacote não troca o estado) */
    if (!mesma_chave(e, (op & 0x17u) | 0x100u, (tex && ((e->modo >> 7) & 3u) < 2u) ? clut : 0u)) {
        estado_comum(e, semi, tex, gouraud && (e->modo & 0x200u));
        if (tex) estado_textura(e, op, clut, &du, &dv);
        /* estado_textura pode subir textura_versao (página nova): atualiza a chave */
        ultima_chave.versao = textura_versao;
        du_ult = du; dv_ult = dv;
    } else { du = du_ult; dv = dv_ult; }
    if (gouraud) prim |= 1u << 3;
    if (tex) prim |= 1u << 4;
    if (semi) prim |= 1u << 6;
    /* (V27 testou REGLIST aqui: no console cada polígono ficou ~700 ciclos
     * mais caro. Voltou o PACKED A+D.) */
    reservar(2u + 3u * (unsigned)n);
    {
        uint64_t *p = fila_ptr();
        int por_vert = gouraud && !(tex && (op & 1u));     /* cor chapada: o RGBAQ vai uma vez só */
        unsigned k = 1u + (tex ? 2u : 1u) * (unsigned)n + (por_vert ? (unsigned)n : 1u);
        uint64_t cor0 = rgba(v[0].r, v[0].g, v[0].b, a);
        uint64_t *p0 = p;
        if (tex && (op & 1u)) cor0 = rgba(0x80, 0x80, 0x80, a);
        p[0] = (uint64_t)k | (1ull << 60); p[1] = 0xEull;
        p[2] = prim; p[3] = R_PRIM;
        p += 4;
        for (i = 0; i < n; i++) {
            if (por_vert || !i) {
                p[0] = por_vert ? rgba(v[i].r, v[i].g, v[i].b, a) : cor0;
                p[1] = R_RGBAQ;
                p += 2;
            }
            if (tex) {
                p[0] = uv(v[i].u + du, v[i].v + dv) | MEIO_TEXEL; p[1] = R_UV;
                p += 2;
            }
            p[0] = xyz_vert(v[i].x, v[i].y); p[1] = R_XYZ2;
            p += 2;
        }
        fila_n += 1u + k;
        if (la) largo_pacote(la, p0, 1u + k, 0);
    }
}

static inline int s11(uint32_t n) { return (int)((int32_t)(n << 21) >> 21); }

#ifdef GSR_COM_GPU_PS1
/* Um qword da fila (UCAB) numa escrita só (sq). Em C não dá: o GCC trata 128 bits como par de registradores e grava em
 * duas metades (dois sd), que era o que se queria evitar. */
typedef struct { uint64_t d[2]; } __attribute__((aligned(16), may_alias)) Qw;
static inline __attribute__((always_inline)) void qw(uint64_t *p, uint64_t valor, uint64_t reg)
{
    uint64_t t;
    __asm__("pcpyld %1, %2, %3\n\tsq %1, %0" : "=m"(*(Qw *)p), "=&r"(t) : "r"(reg), "r"(valor));
}

/* V29: mesmo resultado de gpu.c poligono() + gsr_poligono(), lendo o pacote GP0 direto (cor 0x00BBGGRR já está no
 * formato do RGBAQ). X e Y andam juntos, em meias palavras (MMI): o par "11 bits com sinal + deslocamento + OFS"
 * deslocado 4 bits já é o XYZ2 (0..4094, sempre cabe). O UV não tem deslocamento: estado_textura devolve du = dv = 0
 * em todos os caminhos. */
void gsr_poligono_pk(const GsrEstado *e, const uint32_t *pk, unsigned op, uint32_t clut, int ox, int oy)
{
    const int tex = (op & 4u) != 0, por_vert = (op & 16u) && (op & 5u) != 5u;
    const unsigned n = (op & 8u) ? 4u : 3u, passo = 1u + !!(op & 4u) + !!(op & 16u);
    const uint32_t *q = pk + 1, *fim = q + passo * n;       /* q: a posição do vértice */
    const uint32_t *t = q;
    uint32_t desl = (uint32_t)((ox + OFS) & 0xFFFF) | (uint32_t)(oy + OFS) << 16, fora;
    uint32_t xy[4];
    AlvoLargo *la;
    {
        uint64_t mn, mx, v, lim = 1023u | (511u << 16);
        uint32_t *o = xy;
#define VERT(d, w) __asm__("psllh %0, %1, 5\n\tpsrah %0, %0, 5\n\tpaddh %0, %0, %2" : "=&r"(d) : "r"((uint64_t)(w)), "r"((uint64_t)desl))
        VERT(v, *t);
        mn = mx = v;
        for (;;) {
            uint32_t s;
            __asm__("psllh %0, %1, 4" : "=r"(s) : "r"(v));
            *o++ = s;
            t += passo;
            if (t == fim) break;
            VERT(v, *t);
            __asm__("pminh %0, %0, %2\n\tpmaxh %1, %1, %2" : "+r"(mn), "+r"(mx) : "r"(v));
        }
#undef VERT
        __asm__("psubh %0, %1, %2\n\tpcgth %0, %0, %3" : "=&r"(fora) : "r"(mx), "r"(mn), "r"(lim));
    }
    if (fora) return;                                       /* mais de 1023 x 511: a GPU não desenha */
    la = largo_on ? largo_alvo(e) : NULL;
    desenhou_desde_flush = 1;
    if (!mesma_chave(e, (op & 0x17u) | 0x100u, (tex && ((e->modo >> 7) & 3u) < 2u) ? clut : 0u)) {
        int du = 0, dv = 0;
        estado_comum(e, (op & 2u) != 0, tex, (op & 16u) && (e->modo & 0x200u));
        if (tex) estado_textura(e, op, clut, &du, &dv);
        ultima_chave.versao = textura_versao;
        du_ult = du; dv_ult = dv;
    }
    if (__builtin_expect(adi_ativo || fila_n + 2u + 3u * n > FILA_QW, 0)) reservar(2u + 3u * n);
    {
        uint64_t *p = fila_ptr(), *p0 = p;
        const uint32_t *o = xy;
        const uint64_t alfa = (0x3F800000ull << 32) | (tex ? 0x80000000u : 0x7F000000u), rgb = 0xFFFFFFu;
        const uint64_t rcor = R_RGBAQ, rxyz = R_XYZ2;
        unsigned k = 1u + (tex ? 2u : 1u) * n + (por_vert ? n : 1u);
        /* PRIM: tira de triângulos, contexto 2, UV; IIP = gouraud, TME = textura, ABE = semi */
        uint64_t prim = 4u | (1u << 9) | (1u << 8) | ((op & 16u) >> 1) | ((op & 4u) << 2) | ((op & 2u) << 5);
        qw(p, (uint64_t)k | (1ull << 60), 0xEull);
        qw(p + 2, prim, R_PRIM);
        qw(p + 4, ((op & 5u) == 5u ? 0x808080u : (pk[0] & rgb)) | alfa, rcor);
        p += 6;
        if (tex) {
            const uint64_t ruv = R_UV;
            for (;;) {
                uint32_t c = q[1];
                qw(p, ((c & 0xFFu) << 4) | ((c & 0xFF00u) << 12) | MEIO_TEXEL, ruv);
                qw(p + 2, *o++, rxyz);
                p += 4;
                q += passo;
                if (q == fim) break;
                if (por_vert) { qw(p, (q[-1] & rgb) | alfa, rcor); p += 2; }
            }
        } else
            for (;;) {
                qw(p, *o++, rxyz);
                p += 2;
                q += passo;
                if (q == fim) break;
                if (por_vert) { qw(p, (q[-1] & rgb) | alfa, rcor); p += 2; }
            }
        fila_n += 1u + k;
        if (la) largo_pacote(la, p0, 1u + k, 0);
    }
}
#else
/* V29: mesmo resultado de gpu.c poligono() + gsr_poligono(), lendo o pacote
 * GP0 direto (cor 0x00BBGGRR já está no formato do RGBAQ). */
void gsr_poligono_pk(const GsrEstado *e, const uint32_t *pk, unsigned op, uint32_t clut, int ox, int oy)
{
    int tex = (op & 4u) != 0, semi = (op & 2u) != 0, gouraud = (op & 16u) != 0;
    unsigned n = (op & 8u) ? 4u : 3u, i;
    uint32_t cor[4], uvw[4] = { 0, 0, 0, 0 };
    int xs[4], ys[4], minx, maxx, miny, maxy;
    int du = 0, dv = 0;
    uint32_t a = tex ? 0x80u : 0x7Fu;
    uint64_t prim = 4u | (1u << 9) | (1u << 8);
    const uint32_t *q = pk + 1;
    AlvoLargo *la;
    cor[0] = pk[0];
    for (i = 0; i < n; i++) {
        uint32_t pos;
        if (i) cor[i] = gouraud ? *q++ : cor[0];
        pos = *q++;
        if (tex) uvw[i] = *q++;
        xs[i] = s11(pos) + ox;
        ys[i] = s11(pos >> 16) + oy;
    }
    minx = maxx = xs[0]; miny = maxy = ys[0];
    for (i = 1; i < n; i++) {
        if (xs[i] < minx) minx = xs[i];
        if (xs[i] > maxx) maxx = xs[i];
        if (ys[i] < miny) miny = ys[i];
        if (ys[i] > maxy) maxy = ys[i];
    }
    if (maxx - minx > 1023 || maxy - miny > 511) return;
    la = largo_on ? largo_alvo(e) : NULL;
    desenhou_desde_flush = 1;
    if (!mesma_chave(e, (op & 0x17u) | 0x100u, (tex && ((e->modo >> 7) & 3u) < 2u) ? clut : 0u)) {
        estado_comum(e, semi, tex, gouraud && (e->modo & 0x200u));
        if (tex) estado_textura(e, op, clut, &du, &dv);
        ultima_chave.versao = textura_versao;
        du_ult = du; dv_ult = dv;
    } else { du = du_ult; dv = dv_ult; }
    if (gouraud) prim |= 1u << 3;
    if (tex) prim |= 1u << 4;
    if (semi) prim |= 1u << 6;
    reservar(2u + 3u * n);
    {
        uint64_t *p = fila_ptr();
        unsigned k = 1u + (tex ? 3u : 2u) * n;
        int bruto = tex && (op & 1u);
        uint64_t q32 = 0x3F800000ull << 32, aa = (uint64_t)(a << 24);
        uint64_t cor0 = bruto ? (0x808080u | aa | q32) : ((cor[0] & 0xFFFFFFu) | aa | q32);
        uint64_t *p0 = p;
        p[0] = (uint64_t)k | (1ull << 60); p[1] = 0xEull;
        p[2] = prim; p[3] = R_PRIM;
        p += 4;
        for (i = 0; i < n; i++) {
            p[0] = (gouraud && !bruto) ? ((cor[i] & 0xFFFFFFu) | aa | q32) : cor0;
            p[1] = R_RGBAQ;
            p += 2;
            if (tex) {
                uint32_t u = ((uvw[i] & 255u) + (uint32_t)du) << 4, v = (((uvw[i] >> 8) & 255u) + (uint32_t)dv) << 4;
                p[0] = (uint64_t)(u & 0x3FFFu) | ((uint64_t)(v & 0x3FFFu) << 16) | MEIO_TEXEL; p[1] = R_UV;
                p += 2;
            }
            p[0] = xyz_vert(xs[i], ys[i]);
            p[1] = R_XYZ2;
            p += 2;
        }
        fila_n += 1u + k;
        if (la) largo_pacote(la, p0, 1u + k, 0);
    }
}
#endif

void gsr_sprite(const GsrEstado *e, const GsrVertice *p, int w, int h, unsigned op, uint32_t clut)
{
    int tex = (op & 4u) != 0, semi = (op & 2u) != 0;
    int du = 0, dv = 0, uw = w, vh = h, a = tex ? 0x80 : 0x7F, r = p->r, g = p->g, b = p->b;
    uint64_t prim = 6u /* sprite */ | (1u << 9) | (1u << 8), *p0;
    AlvoLargo *la;
    if (!w || !h) return;
    la = largo_on ? largo_alvo(e) : NULL;
    desenhou_desde_flush = 1;
    if (!mesma_chave(e, (op & 0x07u) | 0x200u, (tex && ((e->modo >> 7) & 3u) < 2u) ? clut : 0u)) {
        estado_comum(e, semi, tex, 0);
        if (tex) estado_textura(e, op, clut, &du, &dv);
        ultima_chave.versao = textura_versao;
        du_ult = du; dv_ult = dv;
    } else { du = du_ult; dv = dv_ult; }
    if (tex) prim |= 1u << 4;
    if (semi) prim |= 1u << 6;
    if (tex && (op & 1u)) r = g = b = 0x80;
    /* 0.60.0: sprite espelhado (bits 12 e 13 do E1): o UV anda para trás; + 256 para não ficar negativo.
     * Na horizontal o PS1 começa num U ímpar (foto do console, ps1-tests, gpu/texture-flip). */
    if (tex && (e->modo & 0x1000u)) { du += 256 + !(p->u & 1); uw = -w; }
    if (tex && (e->modo & 0x2000u)) { dv += 256; vh = -h; }
    reservar(9);
    p0 = fila_ptr();
    tag_ad(tex ? 6u : 4u);
    ad(R_PRIM, prim);
    ad(R_RGBAQ, rgba(r, g, b, a));
    /* V50: UV no centro do texel (+8 = meio texel). Testes no GS de verdade
     * (PCSX2 PR 14029): num sprite de largura/altura que não é potência de 2,
     * o U/V interpolado em cima de um inteiro arredonda PARA BAIXO, menos na
     * 1ª coluna/linha. Com UV inteiro, cada letra do texto do PUSH START saía
     * deslocada 1 texel (1ª coluna e 1ª linha repetidas, parte de baixo
     * "puxada"); o PCSX2 arredonda para cima e mostrava certo. O sprite do
     * PS1 é sempre 1:1, então o meio texel escolhe o mesmo texel nos dois. */
    if (tex) ad(R_UV, uv(p->u + du, p->v + dv) + MEIO_TEXEL);
    ad(R_XYZ2, xyz(p->x, p->y));
    if (tex) ad(R_UV, uv(p->u + du + uw, p->v + dv + vh) + MEIO_TEXEL);
    ad(R_XYZ2, xyz(p->x + w, p->y + h));
    if (la) {
        /* 0.44.0: sprites no corte do 4:3; os de cor sólida da largura toda (fade, limpeza) até as bordas */
        if (!tex && p->x <= (int)la->x1 && p->x + w > (int)la->x2) {
            int m = (int)la->m;
            largo_inicio(la, 0, la->x2 - la->x1 + 2u * la->m);
            reservar(6);
            tag_ad(4);
            ad(R_PRIM, prim);
            ad(R_RGBAQ, rgba(r, g, b, a));
            ad(R_XYZ2, xyz(p->x - m, p->y));
            ad(R_XYZ2, xyz(p->x + w + m, p->y + h));
            largo_fim();
            la->desenhos++;
        } else largo_pacote(la, p0, tex ? 7u : 5u, 1);
    }
}

void gsr_linha(const GsrEstado *e, const GsrVertice *p, const GsrVertice *q, unsigned op)
{
    int semi = (op & 2u) != 0, gouraud = (op & 16u) != 0;
    uint64_t prim = 1u /* linha */ | (1u << 9) | (1u << 8);
    AlvoLargo *la = largo_on ? largo_alvo(e) : NULL;
    uint64_t *p0;
    chave_valida = 0;
    desenhou_desde_flush = 1;       /* V51: textura de 15 bits lida depois precisa de TEXFLUSH */
    estado_comum(e, semi, 0, 0);
    if (gouraud) prim |= 1u << 3;
    if (semi) prim |= 1u << 6;
    reservar(7);
    p0 = fila_ptr();
    tag_ad(5);
    ad(R_PRIM, prim);
    ad(R_RGBAQ, rgba(p->r, p->g, p->b, 0x7F));
    ad(R_XYZ2, (uint64_t)(coord(p->x) + 8u) | ((uint64_t)(coord(p->y) + 8u) << 16));
    ad(R_RGBAQ, gouraud ? rgba(q->r, q->g, q->b, 0x7F) : rgba(p->r, p->g, p->b, 0x7F));
    ad(R_XYZ2, (uint64_t)(coord(q->x) + 8u) | ((uint64_t)(coord(q->y) + 8u) << 16));
    if (la) largo_pacote(la, p0, 6u, 0);
}

void gsr_preencher(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t cor)
{
    unsigned r = (cor & 31u) << 3, g = ((cor >> 5) & 31u) << 3, b = ((cor >> 10) & 31u) << 3;
    unsigned x1 = x + w - 1u, y1 = y + h - 1u;
    if (!w || !h) return;
    if (!c_validos) base();
    if (x1 > 1023u) x1 = 1023u;
    if (y1 > 511u) y1 = 511u;
    reservar(16);
    tag_ad(11);
    ad(R_SCISSOR_2, (uint64_t)x | ((uint64_t)x1 << 16) | ((uint64_t)y << 32) | ((uint64_t)y1 << 48));
    ad(R_TEST_2, (1u << 16) | (1u << 17));          /* sem teste de alfa nem máscara */
    ad(R_FBA_2, 0);
    ad(R_DTHE, 0);
    ad(R_PRIM, 6u | (1u << 9));
    ad(R_RGBAQ, rgba((int)r, (int)g, (int)b, 0));
    ad(R_XYZ2, xyz((int)x, (int)y));
    ad(R_XYZ2, xyz((int)x1 + 1, (int)y1 + 1));
    ad(R_SCISSOR_2, c_scissor != ~0ull ? c_scissor : 0);
    ad(R_TEST_2, c_test != ~0ull ? c_test : 0);
    ad(R_FBA_2, (uint64_t)(c_fba > 0));
    if (c_dthe > 0) { reservar(2); tag_ad(1); ad(R_DTHE, 1); }
    largo_espelhar(x, y, w, h, 1, rgba((int)r, (int)g, (int)b, 0));
    invalidar(x, y, w, h);
    marcar_gs(x, y, x1, y1);
    chave_valida = 0;
}

static void copiar_pedaco(unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned w, unsigned h);

/* V51: a VRAM do PS1 dá a volta em 1024x512 (a sombra em gpu.c também); no
 * GS um retângulo que passa da borda iria para fora da área. Divide nas
 * bordas da origem e do destino, em ordem compatível com a direção. */
void gsr_copiar(unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned w, unsigned h)
{
    unsigned cx[4], cy[4], nx = 0, ny = 0, a, b, k, t;
    if (!w || !h) return;
    sx &= 1023u; dx &= 1023u; sy &= 511u; dy &= 511u;
    cx[nx++] = 0;
    if (sx + w > 1024u) cx[nx++] = 1024u - sx;
    if (dx + w > 1024u && 1024u - dx != (nx > 1 ? cx[1] : 0u)) cx[nx++] = 1024u - dx;
    if (nx == 3 && cx[2] < cx[1]) { t = cx[1]; cx[1] = cx[2]; cx[2] = t; }
    cx[nx] = w;
    cy[ny++] = 0;
    if (sy + h > 512u) cy[ny++] = 512u - sy;
    if (dy + h > 512u && 512u - dy != (ny > 1 ? cy[1] : 0u)) cy[ny++] = 512u - dy;
    if (ny == 3 && cy[2] < cy[1]) { t = cy[1]; cy[1] = cy[2]; cy[2] = t; }
    cy[ny] = h;
    for (b = 0; b < ny; b++) {
        unsigned yb = dy > sy ? ny - 1u - b : b;
        for (k = 0; k < nx; k++) {
            unsigned xa = dx > sx ? nx - 1u - k : k;
            a = cx[xa];
            copiar_pedaco((sx + a) & 1023u, (sy + cy[yb]) & 511u, (dx + a) & 1023u, (dy + cy[yb]) & 511u,
                          cx[xa + 1u] - a, cy[yb + 1u] - cy[yb]);
        }
    }
}

static void copiar_pedaco(unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned w, unsigned h)
{
    unsigned dir = 0;
    if (!w || !h) return;
    if (!c_validos) base();
    /* V51: TRXPOS.DIR (GS User's Manual): bit 0 = começa embaixo (de baixo
     * para cima), bit 1 = começa à direita. Estava trocado: cópia com
     * sobreposição saía errada (achado na revisão do port do SOTN). */
    if (dy > sy) dir |= 1u;          /* de baixo para cima */
    if (dx > sx) dir |= 2u;          /* da direita para a esquerda */
    reservar(6);
    tag_ad(4);
    ad(R_BITBLTBUF, (uint64_t)vram_tbp | (16ull << 16) | ((uint64_t)PSM_CT16 << 24) |
       ((uint64_t)vram_tbp << 32) | (16ull << 48) | ((uint64_t)PSM_CT16 << 56));
    ad(R_TRXPOS, (uint64_t)sx | ((uint64_t)sy << 16) | ((uint64_t)dx << 32) |
       ((uint64_t)dy << 48) | ((uint64_t)dir << 59));
    ad(R_TRXREG, (uint64_t)w | ((uint64_t)h << 32));
    ad(R_TRXDIR, 2);
    largo_espelhar(dx, dy, w, h, 0, 0);
    invalidar(dx, dy, w, h);
    marcar_gs(dx, dy, dx + w - 1u, dy + h - 1u);
}

void gsr_enviar(const uint16_t *sombra, unsigned x, unsigned y, unsigned w, unsigned h)
{
    sombra_vram = sombra;
    if (!w || !h) return;
    if (!c_validos) base();
    y &= 511u; x &= 1023u;
    if (y + h > 512u) {                           /* cruza a última linha: a VRAM dá a volta */
        unsigned a = 512u - y;
        gsr_enviar(sombra, x, y, w, a);
        gsr_enviar(sombra, x, 0, w, h - a);
        return;
    }
    if (x + w > 1024u) {
        unsigned a = 1024u - x;
        gsr_enviar(sombra, x, y, a, h);
        gsr_enviar(sombra, 0, y, w - a, h);
        return;
    }
    {
        /* linhas de largura w; a fila exige múltiplos de 16 bytes por pedaço,
         * então para larguras ímpares de 8 pixels envia linha a linha */
        unsigned bytes_linha = w * 2u;
        if (bytes_linha & 15u) {
            unsigned k;
            for (k = 0; k < h; k++)
                upload_imagem(vram_tbp, 16, PSM_CT16, x, y + k, w, 1,
                              &sombra[(y + k) * 1024u + x], 2048u, bytes_linha);
        } else
            upload_imagem(vram_tbp, 16, PSM_CT16, x, y, w, h,
                          &sombra[y * 1024u + x], 2048u, bytes_linha);
    }
    largo_espelhar(x, y, w, h, 0, 0);
    invalidar(x, y, w, h);
    desmarcar_gs(x, y, w, h);
}

/* 0.37.0 (vídeo da abertura do Yu-Gi-Oh engasgando; o envio das faixas ao GS era 9% do tempo no PS2 real):
 * no vídeo (exibição de 24 bits) cada faixa que o jogo manda para a VRAM (LoadImage) ia logo para o GS: uma
 * cópia para a fila e um envio por faixa, para nada, porque a imagem de 24 bits é mostrada a partir da
 * sombra da VRAM (video_gs.c). Agora as faixas só juntam um retângulo; ele vai para o GS de uma vez quando
 * o GS for usado de novo (reservar, acima) ou com gsr_descarregar_adiado. As texturas guardadas da área
 * já são invalidadas aqui. */
static const uint16_t *adi_sombra;
static unsigned adi_x0, adi_y0, adi_x1, adi_y1;     /* [x0, x1) x [y0, y1) */

static void adi_descarregar(void)
{
    if (!adi_ativo || adi_descarregando) return;
    adi_ativo = 0;
    adi_descarregando = 1;
    gsr_enviar(adi_sombra, adi_x0, adi_y0, adi_x1 - adi_x0, adi_y1 - adi_y0);
    adi_descarregando = 0;
}

void gsr_descarregar_adiado(void) { adi_descarregar(); }

void gsr_enviar_adiado(const uint16_t *sombra, unsigned x, unsigned y, unsigned w, unsigned h)
{
    if (!w || !h) return;
    x &= 1023u; y &= 511u;
    if (x + w > 1024u || y + h > 512u || (adi_ativo && sombra != adi_sombra)) {
        adi_descarregar();                          /* dá a volta na VRAM: envia já, como antes */
        gsr_enviar(sombra, x, y, w, h);
        return;
    }
    if (!adi_ativo) {
        adi_ativo = 1; adi_sombra = sombra;
        adi_x0 = x; adi_y0 = y; adi_x1 = x + w; adi_y1 = y + h;
    } else {
        if (x < adi_x0) adi_x0 = x;
        if (y < adi_y0) adi_y0 = y;
        if (x + w > adi_x1) adi_x1 = x + w;
        if (y + h > adi_y1) adi_y1 = y + h;
    }
    invalidar(x, y, w, h);
    desmarcar_gs(x, y, w, h);
}

/* ---------------- 0.47.0: leitura de volta (GS -> RAM), vinda do port do Yu-Gi-Oh ---------------- */
int gsr_gs_mais_novo(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned bx, by;
    unsigned x1, y1;
    if (!g_gsr_ativo || !w || !h) return 0;
    x &= 1023u; y &= 511u;
    x1 = x + w - 1u > 1023u ? 1023u : x + w - 1u;   /* sem dar a volta: até a borda */
    y1 = y + h - 1u > 511u ? 511u : y + h - 1u;
    for (by = y >> 5; by <= y1 >> 5; by++)
        for (bx = x >> 6; bx <= x1 >> 6; bx++)
            if (gs_novo[by * 16u + bx]) return 1;
    return 0;
}

/* O GS manda a imagem pelo VIF1 virado ao contrário (BUSDIR), como no port do Yu-Gi-Oh desde a v0.1 (testado
 * no PS2 real). Espera tudo o que está na fila (e o envio adiado) ir antes. */
#define GSR_VIF1_STAT ((volatile uint32_t *)0x10003C00)
#define GSR_D1_CHCR ((volatile uint32_t *)0x10009000)
#define GSR_D1_MADR ((volatile uint32_t *)0x10009010)
#define GSR_D1_QWC ((volatile uint32_t *)0x10009020)
#define GSR_BUSDIR ((volatile uint64_t *)0x12001040)
/* 0.60.0: o DMA do VIF1 ao contrário só entrega blocos de 8 qwords; o resto fica na FIFO e tem de ser tirado pela CPU.
 * Antes, uma leitura de tamanho que não é múltiplo de 128 bytes (8x1 pontos, por exemplo) esperava o DMA até o limite e
 * voltava com erro no PS2 real. O PCSX2 entrega qualquer tamanho e não mostra. */
#define GSR_VIF1_FIFO 0x10005000u
#define GSR_CSR ((volatile uint64_t *)0x12001000)
#define GSR_GIF_STAT ((volatile uint32_t *)0x10003020)
int gsr_ler(uint32_t bytes, unsigned fbw, unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *saida)
{
    unsigned qwc = (w * h * 2u + 15u) / 16u, espera = 0, i;
    int ok;
    if (!g_gsr_ativo || !w || !h) return 0;
    reservar(7);
    tag_ad(5);
    ad(R_BITBLTBUF, (uint64_t)(bytes / 256u) | ((uint64_t)fbw << 16) | ((uint64_t)PSM_CT16 << 24));
    ad(R_TRXPOS, (uint64_t)x | ((uint64_t)y << 16));
    ad(R_TRXREG, (uint64_t)w | ((uint64_t)h << 32));
    ad(R_FINISH, 0);
    ad(R_TRXDIR, 1);
    /* 0.60.0: o fim do DMA não é o fim do desenho: até 16 qwords ainda esperam na FIFO do GIF atrás de um desenho grande.
     * Virar o barramento nessa hora prendia o próprio pedido de leitura lá dentro e o GS nunca respondia. Espera o FINISH
     * (tudo o que veio antes acabou) e a FIFO vazia (o TRXDIR chegou). */
    *GSR_CSR = 2;
    gsr_flush();
    dmaKit_wait(DMA_CHANNEL_GIF, 0);
    while ((!(*GSR_CSR & 2u) || ((*GSR_GIF_STAT >> 24) & 0x1Fu)) && ++espera < 50000000u) {}
    FlushCache(0);
    *GSR_VIF1_STAT = 1u << 23;            /* FDR: o VIF1 lê do GS */
    *GSR_BUSDIR = 1;
    if (qwc & ~7u) {
        *GSR_D1_QWC = qwc & ~7u;
        *GSR_D1_MADR = (uint32_t)(uintptr_t)saida & 0x0FFFFFFFu;
        *GSR_D1_CHCR = 0x100;             /* começa, para a memória */
        while ((*GSR_D1_CHCR & 0x100) && ++espera < 50000000u) {}
    }
    for (i = qwc & ~7u; i < qwc && espera < 50000000u; i++) {
        while (!((*GSR_VIF1_STAT >> 24) & 0x1Fu) && ++espera < 50000000u) {}
        if (espera < 50000000u)           /* 128 bits de uma vez, sem passar pelo cache */
            __asm__ volatile("lq $8, 0(%0)\n sq $8, 0(%1)\n sync" : : "r"(GSR_VIF1_FIFO),
                             "r"((((uint32_t)(uintptr_t)saida & 0x0FFFFFFFu) | 0x20000000u) + i * 16u) : "$8", "memory");
    }
    ok = espera < 50000000u;
    if (!ok)
        printf("gs_render: leitura do GS %u,%u %ux%u travou (falta %u qw, CHCR %x, VIF1 %x, GIF %x, CSR %x)\n", x, y, w, h,
               (unsigned)*GSR_D1_QWC, (unsigned)*GSR_D1_CHCR, (unsigned)*GSR_VIF1_STAT,
               (unsigned)*GSR_GIF_STAT, (unsigned)*GSR_CSR);
    espera = 0;
    while (((*GSR_VIF1_STAT >> 24) & 0x1Fu) && ++espera < 50000000u) {}
    *GSR_VIF1_STAT = 0;
    *GSR_BUSDIR = 0;
    FlushCache(0);
    reservar(3);
    tag_ad(1);
    ad(R_TRXDIR, 3);
    return ok;
}

int gsr_ler_vram(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *saida)
{
    return gsr_ler(vram_fbp * 8192u, 16u, x, y, w, h, saida);
}

/* A sombra também é usada ao montar páginas do cache. */
void gsr_definir_sombra(const uint16_t *sombra) { sombra_vram = sombra; }

/* Copia a área exibida da VRAM do PS1 para a tela (buffer do gsKit). */
void gsr_exibir(uint32_t tela_bytes, unsigned tela_fbw, unsigned tela_psm, unsigned tela_w, unsigned tela_h,
                unsigned x, unsigned y, unsigned w, unsigned h)
{
    gsr_exibir_em(tela_bytes, tela_fbw, tela_psm, 0u, tela_w, tela_h, x, y, w, h);
}

/* Faixas de sprites texturizados: a área (x, y, w, h) da textura (tbp, tbw) vai para as linhas [ty0, ty0 + th) da
 * tela, colunas [tx, tx + tw). Em faixas de 32 linhas da tela (sprites grandes texturizados no GS são mais lentos
 * e, no teste, a amostragem travava depois de ~100 linhas). 0.33.0: e em colunas de 32 pixels, cada uma com o U
 * do começo e do fim calculado exato: num sprite da largura toda o GS acumula o erro do passo de U ao longo da
 * linha, e com a escala 512 -> 640 a amostra do lado direito trocava de texel conforme o buffer do jogo (x=0 ou
 * x=512): as colunas da direita tremiam a cada quadro. */
static void exibir_faixas(uint32_t tbp, unsigned tbw, uint64_t clamp, unsigned x, unsigned y, unsigned w, unsigned h,
                          unsigned tx, unsigned tw, unsigned ty0, unsigned th, uint32_t meio_u, uint32_t meio_v)
{
    unsigned faixa, col, n = (th + 31u) / 32u, m = (tw + 31u) / 32u;
    reservar(4);
    tag_ad(3);
    ad(R_CLAMP_2, clamp);
    ad(R_TEX0_2, (uint64_t)tbp | ((uint64_t)tbw << 14) | ((uint64_t)PSM_CT16 << 20) |
                 (10ull << 26) | (9ull << 30) | (1ull << 35));      /* DECAL, RGB */
    ad(R_PRIM, 6u | (1u << 4) | (1u << 8) | (1u << 9));
    reservar(1u + n * m * 4u);
    tag_ad(n * m * 4u);
    for (faixa = 0; faixa < n; faixa++) {
        unsigned y0 = faixa * 32u, y1 = y0 + 32u > th ? th : y0 + 32u;
        /* V em 1/16 de texel: y + h * linha / th (+ meio pixel) */
        uint32_t v0 = (y << 4) + (uint32_t)(((uint64_t)(h << 4) * y0) / th) + meio_v;
        uint32_t v1 = (y << 4) + (uint32_t)(((uint64_t)(h << 4) * y1) / th) + meio_v;
        for (col = 0; col < m; col++) {
            unsigned x0 = col * 32u, x1 = x0 + 32u > tw ? tw : x0 + 32u;
            uint32_t u0 = (x << 4) + (uint32_t)(((uint64_t)(w << 4) * x0) / tw) + meio_u;
            uint32_t u1 = (x << 4) + (uint32_t)(((uint64_t)(w << 4) * x1) / tw) + meio_u;
            if (u0 > 16383u) u0 = 16383u;
            if (u1 > 16383u) u1 = 16383u;
            ad(R_UV, (uint64_t)u0 | ((uint64_t)v0 << 16));
            ad(R_XYZ2, (uint64_t)((x0 + tx) << 4) | ((uint64_t)((y0 + ty0) << 4) << 16));
            ad(R_UV, (uint64_t)u1 | ((uint64_t)v1 << 16));
            ad(R_XYZ2, (uint64_t)((x1 + tx) << 4) | ((uint64_t)((y1 + ty0) << 4) << 16));
        }
    }
}

/* 0.36.0: o mesmo, com a imagem a partir da coluna tela_x do buffer (16:9 no 480p: imagem 4:3 de 480
 * pontos no meio dos 640, faixas pretas dos lados).
 * 0.44.0: com o 16:9 largo, a imagem larga da área de desenho que está na área exibida vai por cima, nas
 * linhas dela, na largura toda do buffer (o Tekken 3 desenha em 0,20-367,467 e mostra 0,0-367,479). */
void gsr_exibir_em(uint32_t tela_bytes, unsigned tela_fbw, unsigned tela_psm, unsigned tela_x, unsigned tela_w,
                   unsigned tela_h, unsigned x, unsigned y, unsigned w, unsigned h)
{
    /* V49: amostra no centro de cada pixel da tela (meio texel de folga) e
     * prende a leitura na área exibida (REGION_CLAMP): no GS de verdade a
     * amostra em cima da borda de um texel pode cair no vizinho, e a última
     * linha/coluna lia a VRAM fora da tela */
    uint64_t clamp = 0;                 /* REPEAT: a área que dá a volta na VRAM continua do outro lado */
    uint32_t meio_u, meio_v, tbp_exibir;
    unsigned tela_toda = tela_w + 2u * tela_x;
    AlvoLargo *la = NULL;
    if (!w || !h || !tela_w || !tela_h) return;
    x &= 1023u; y &= 511u;
    if (largo_on) {
        int t;
        for (t = 0; t < LARGO_ALVOS && !la; t++) {
            AlvoLargo *a = &alvos[t];
            if (a->usado && a->x1 == x && a->x2 - a->x1 + 1u == w && a->y1 >= y && a->y1 < y + h) la = a;
        }
    }
    /* 0.33.0: com o começo da área exibida em página inteira (64x64 no
     * CT16), a textura passa a começar nela (TBP0 deslocado) e o U/V sai de
     * 0: os dois buffers do jogo (x=0 e x=512) dão exatamente as mesmas
     * amostras, inclusive a última coluna (antes a do buffer em x=512 batia
     * no limite de 16383 do U e tremia).
     * 0.40.0: só na ps1/ (GSR_EXIBIR_PAGINA). No SOTN (psyz/) o PS2 real mostra certo, mas o PCSX2 só
     * mostrava uma barra na tela do título, e o PCSX2 é o teste de todo build (check.sh). */
#ifndef GSR_EXIBIR_PAGINA
#ifdef GSR_COM_GPU_PS1
#define GSR_EXIBIR_PAGINA 1
#else
#define GSR_EXIBIR_PAGINA 0
#endif
#endif
    {
        unsigned xv = x, yv = y;
        if (GSR_EXIBIR_PAGINA && !(x & 63u) && !(y & 63u) && x + w <= 1024u && y + h <= 512u) {
            tbp_exibir = vram_tbp + (((y >> 6) * 16u) + (x >> 6)) * 32u;
            xv = 0; yv = 0;
        } else tbp_exibir = vram_tbp;
        meio_u = (w * 8u) / tela_w; meio_v = (h * 8u) / tela_h;
        /* 0.33.0 (lado direito tremendo): 512 -> 640 (0,8 texel por pixel) com a
         * amostra no centro do pixel cai em 0,4 / 1,2 / 2,0 / 2,8 / 3,6: uma em
         * cima da borda do texel. Com o buffer do PS1 em x=0 a conta do GS dava um
         * texel e com o buffer em x=512 dava o vizinho: a cada quadro (troca de
         * buffer do jogo) as colunas da metade direita pulavam de um lado para o
         * outro. Fora da escala inteira a amostra começa em 1/8 de texel: as
         * posições ficam a >= 1/16 de texel das bordas. */
        if (w * 2u != tela_w && w != tela_w) meio_u = 2u;
        if (xv + w <= 1024u) clamp |= 2u | ((uint64_t)xv << 4) | ((uint64_t)(xv + w - 1u) << 14);
        if (yv + h <= 512u) clamp |= (2u << 2) | ((uint64_t)yv << 24) | ((uint64_t)(yv + h - 1u) << 34);
        reservar(10);
        tag_ad(8);
        ad(R_PRMODECONT, 1);            /* V51: PRIM manda nos atributos (o gsKit pode ter mudado) */
        ad(R_TEX1_2, 0);
        ad(R_FRAME_2, (uint64_t)(tela_bytes / 8192u) | ((uint64_t)tela_fbw << 16) | ((uint64_t)tela_psm << 24));
        ad(R_XYOFFSET_2, 0);
        ad(R_SCISSOR_2, (uint64_t)(la ? 0u : tela_x) | (uint64_t)((la ? tela_toda : tela_x + tela_w) - 1u) << 16 |
                        (uint64_t)(tela_h - 1u) << 48);
        ad(R_TEST_2, (1u << 16) | (1u << 17));
        ad(R_DTHE, 0);
        ad(R_FBA_2, 0);
        if (la) {
            /* nada desenhado desde a última vez (vídeo, imagem direto na VRAM): os lados estão velhos */
            if (!la->desenhos) {
                unsigned ah = la->y2 - la->y1 + 1u, wa = la->x2 - la->x1 + 1u;
                largo_ret(la, 0, 0, la->m, ah, rgba(0, 0, 0, 0));
                largo_ret(la, wa + la->m, 0, la->m, ah, rgba(0, 0, 0, 0));
                reservar(4);
                tag_ad(3);
                ad(R_FRAME_2, (uint64_t)(tela_bytes / 8192u) | ((uint64_t)tela_fbw << 16) | ((uint64_t)tela_psm << 24));
                ad(R_XYOFFSET_2, 0);
                ad(R_SCISSOR_2, (uint64_t)(tela_toda - 1u) << 16 | (uint64_t)(tela_h - 1u) << 48);
                reservar(4);
                tag_ad(3);
                ad(R_TEST_2, (1u << 16) | (1u << 17));
                ad(R_DTHE, 0);
                ad(R_FBA_2, 0);
            }
            la->desenhos = 0;
        }
        reservar(2);
        tag_ad(1);
        ad(R_TEXFLUSH, 0);
        exibir_faixas(tbp_exibir, 16u, clamp, xv, yv, w, h, tela_x, tela_w, 0, tela_h, meio_u, meio_v);
    }
    if (la) {
        /* a imagem larga nas linhas da área de desenho, na largura toda */
        unsigned ah = la->y2 - la->y1 + 1u, wl = w + 2u * la->m, ty0, ty1;
        uint64_t cl;
        if (la->y1 + ah > y + h) ah = y + h - la->y1;
        ty0 = (unsigned)(((uint64_t)(la->y1 - y) * tela_h) / h);
        ty1 = (unsigned)(((uint64_t)(la->y1 - y + ah) * tela_h) / h);
        cl = 2u | ((uint64_t)(wl - 1u) << 14) | (2u << 2) | ((uint64_t)(ah - 1u) << 34);
        if (ty1 > ty0)
            exibir_faixas(la->fbp * 32u, la->fbw, cl, 0, 0, wl, ah, 0, tela_toda, ty0, ty1 - ty0,
                          wl * 2u != tela_toda && wl != tela_toda ? 2u : (wl * 8u) / tela_toda, meio_v);
    }
    c_validos = 0;              /* base() restaura FRAME_2 etc. */
    gsr_flush();
}

/* Autoteste no boot: o caminho direto de cada polígono (lista -> fila do GS)
 * contra o caminho antigo, 3000 polígonos aleatórios. Qualquer diferença deixa
 * o caminho antigo ligado. */
void gsr_autoteste(void)
{
#ifdef GSR_COM_GPU_PS1  /* só a camada ps1/ (recomp) tem a GPU emulada (ps2_gpu_gp0_bloco) */
    {   /* autoteste V29: caminho direto x caminho antigo, polígonos aleatórios */
        extern void ps2_gpu_gp0_bloco(const uint32_t *p, unsigned n);
        extern int g_ps2_gpu_pk;
        static uint32_t pk[16];
        static uint64_t ref[256];
        uint32_t sem = 777u; unsigned k, j, w, dif = 0, nref;
        for (k = 0; k < 3000u; k++) {
            uint32_t op;
            sem = sem * 1103515245u + 12345u; op = 0x20u + ((sem >> 16) & 31u);
            pk[0] = (op << 24) | (sem & 0xFFFFFFu);
            for (w = 1; w < 16u; w++) {
                sem = sem * 1103515245u + 12345u;
                pk[w] = (sem >> 4);
            }
            {   /* posições moderadas (às vezes grandes, para testar o descarte) */
                unsigned nv = (op & 8u) ? 4u : 3u, pi = 1;
                for (j = 0; j < nv; j++) {
                    if (j && (op & 16u)) pi++;
                    if (k % 5u) pk[pi] = ((pk[pi] & 0x1FFu) - 0x80u) | (((pk[pi] >> 16) & 0xFFu) << 16);
                    pi++;
                    if (op & 4u) { if (j == 1) pk[pi] = (pk[pi] & 0x00FFFFu) | ((pk[pi] & 0x09FF0000u)); pi++; }
                }
            }
            g_ps2_gpu_pk = 0;
            gsr_estado_perdido(); chave_valida = 0; fila_n = 0;
            ps2_gpu_gp0_bloco(pk, 16u > 0 ? (unsigned)((op & 8u) ? 4u : 3u) * (1u + !!(op & 4u)) + 1u + ((op & 16u) ? ((op & 8u) ? 3u : 2u) : 0u) : 0u);
            gsr_estado_perdido(); chave_valida = 0; fila_n = 0;
            ps2_gpu_gp0_bloco(pk, (unsigned)((op & 8u) ? 4u : 3u) * (1u + !!(op & 4u)) + 1u + ((op & 16u) ? ((op & 8u) ? 3u : 2u) : 0u));
            nref = fila_n * 2u; if (nref > 256u) nref = 256u;
            for (w = 0; w < nref; w++) ref[w] = UCAB(&fila[fila_atual][0])[w];
            g_ps2_gpu_pk = 1;
            gsr_estado_perdido(); chave_valida = 0; fila_n = 0;
            ps2_gpu_gp0_bloco(pk, (unsigned)((op & 8u) ? 4u : 3u) * (1u + !!(op & 4u)) + 1u + ((op & 16u) ? ((op & 8u) ? 3u : 2u) : 0u));
            if (fila_n * 2u != nref && nref < 256u) dif++;
            else for (w = 0; w < nref; w++) if (UCAB(&fila[fila_atual][0])[w] != ref[w]) {
                dif++;
                break;
            }
            fila_n = 0;
        }
        g_ps2_gpu_pk = dif == 0;
        gsr_estado_perdido(); chave_valida = 0;
    }
#endif
    {   /* V61 (revisão da equipe): os polígonos aleatórios passaram pelo cache
         * de texturas de verdade, mas a fila foi descartada. Sem isto, as
         * fatias ficavam como "no GS" sem o envio ter ido (acerto falso de
         * cache) e blocos_textura ficava com quase todos os bits ligados
         * desde a V29: toda limpeza de tela voltava a escrever ~350 KB na
         * sombra em RAM (a economia da V19 2.1 estava anulada). */
        cp_limpar(meias, 0, n_fatias * 2u);
        ultima_fatia = NULL;
        relogio_uso = 0;
        blocos_textura = 0;
        textura_suja = 1;
    }
}
