/* The PS1 GPU on the PS2's GS.
 *
 * The console's 1 MiB of VRAM (1024x512 words of 15-bit color and the mask
 * bit) is a PSMCT16 buffer at the start of GS memory, the same bit layout,
 * and the TV shows its display area straight from it (the PCRTC reads it).
 * The software GPU's VRAM (src/pc/render/soft_gpu.c) stays the copy the CPU
 * side reads and writes: uploads (LoadImage) go to both.
 *
 * Desde o ramo kit-gpu (21/12/2026) o desenho é o do ps2-port-kit, o mesmo dos
 * outros ports de PS1 (kit/gs_render.c, cópia de kit/comum do ps2-port-kit,
 * ramo largo-16x9): polígonos, retângulos, linhas, preenchimentos, cópias,
 * envios da CPU, o cache de texturas de 4/8 bits, os bancos de textura do port
 * (gsr_banco) e o 16:9 largo (gsr_largo). O kit desenha no contexto 2 do GS
 * com a fila dele; este arquivo continua com a tela (PCRTC, modos de vídeo,
 * posição), os menus do port por cima, a imagem de 24 bits, a tela AJUSTES, a
 * abertura. A leitura da memória do GS (gsr_ler) e o mapa do que só o GS desenhou (gsr_gs_mais_novo) também
 * são do kit desde a parte 2 (kit 0.47.0). Ordem das duas filas: a do kit vai
 * antes de qualquer envio daqui (flush), e o kit esquece o estado dos
 * registradores depois que este arquivo mexe neles (gsr_estado_perdido).
 *
 * Where the GS has drawn what the CPU side has not seen (gsr_gs_mais_novo, by
 * 64x32 block), a CPU read of it (StoreImage) reads the software copy; the
 * game draws into the display buffers, and reads back none of that in the
 * paths seen so far (it is only logged). */
#include <kernel.h>
#include <dma.h>
#include <graph.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pc/render/soft_gpu.h"
#include "gs_gpu.h"
#include "kit/gs_render.h"
#include "kit/pcrtc.h"
#include "video640.h"

typedef uint64_t u64q;

/* GS registers (A+D addresses), context 1 (the kit draws in context 2). */
enum {
    R_PRIM = 0x00, R_RGBAQ = 0x01, R_UV = 0x03, R_XYZ2 = 0x05, R_TEX0 = 0x06, R_CLAMP = 0x08, R_TEX1 = 0x14,
    R_XYOFFSET = 0x18, R_PRMODECONT = 0x1A, R_TEXCLUT = 0x1C, R_TEXA = 0x3B, R_TEXFLUSH = 0x3F, R_SCISSOR = 0x40,
    R_ALPHA = 0x42, R_DIMX = 0x44, R_DTHE = 0x45, R_COLCLAMP = 0x46, R_TEST = 0x47, R_PABE = 0x49, R_FBA = 0x4A,
    R_FRAME = 0x4C, R_ZBUF = 0x4E, R_BITBLTBUF = 0x50, R_TRXPOS = 0x51, R_TRXREG = 0x52, R_TRXDIR = 0x53,
    R_FINISH = 0x61 /* (não usado aqui desde a parte 2) */
};
#define PSM_CT32 0x00
#define PSM_CT24 0x01
#define PSM_CT16 0x02
#define VRAM_FBW 16      /* 1024 / 64 */
#define FBP_24 128       /* the 24-bit picture (movies): 320x256 CT32 */
/* O cache de texturas do kit: páginas 168-471, 38 fatias de 64 KB (8 páginas). Dele saem os bancos (3
 * fatias) e, em 16:9, as 2 imagens largas (16 fatias). */
#define CACHE_PAGE 168
#define CACHE_FATIAS 38
#define COMPOSE_PAGE 472 /* 2 x 320x240 CT16 (FBW 5, 20 pages each): the shown buffer with the port's menus over it */
static int compose_page = COMPOSE_PAGE;
/* O segundo buffer do vídeo de 24 bits (320x256 CT24, FBW 5 = 40 páginas): as páginas da composição,
 * que ninguém usa enquanto um vídeo de 24 bits passa (GsGpu_Show volta logo). Com um buffer só, a imagem
 * nova ia para a página que a TV estava mostrando: metade da tela trocava num VBlank e o resto no
 * seguinte (rasgo em quase todo quadro da abertura, captura de 60 Hz do PS2 real, 24/12/2026). */
#define FBP_24_B COMPOSE_PAGE
/* O vídeo 640x480 CT32 (FBW 10, 150 páginas): dois buffers, das páginas dos vídeos de 24 bits até o meio do
 * cache de texturas, que não trabalha durante o vídeo (gsr_cache_perdido depois). No 240p: a imagem inteira em
 * P640_A e dois buffers de 640x240 (80 páginas cada) depois dela. */
#define P640_A 128
#define P640_B 278
#define P640_MEIA 80
#define OFFSET 1024      /* XYOFFSET (context 1): coordinates are window + 1024 */
#define WIDE_FBW 7       /* a imagem larga de 320 (428 de largura) */
#define WIDE_SHOW 426    /* 2560 / 6: o que o PCRTC mostra com MAGH 5 */

#define GS_DISPFB1 ((volatile uint64_t *)0x12000070)
#define GS_DISPLAY1 ((volatile uint64_t *)0x12000080)
#define GS_DISPLAY2 ((volatile uint64_t *)0x120000A0)
#define GS_DISPFB2 ((volatile uint64_t *)0x12000090)
#define GS_CSR ((volatile uint64_t *)0x12001000)

/* A troca de buffer do vídeo no começo do VBlank (o PCRTC lê o DISPFB a qualquer hora: trocado no
 * meio da varredura, rasga). display() com na_vblank só arma; a interrupção aplica. */
static volatile uint64_t dispfb_pendente;
static volatile int dispfb_armado;
static int na_vblank;
/* Vídeo 640x480: o VBlank em que a troca armada vale, o da última troca e quantas duraram 1, 2, 3, 4 e 5 ou mais. */
static volatile unsigned vblank_n, troca_quando, troca_ultima, duracoes[5];
static int on_vblank_dispfb(int cause)
{
    (void)cause;
    vblank_n++;
    if (dispfb_armado && (int)(vblank_n - troca_quando) >= 0) {
        unsigned d = vblank_n - troca_ultima;
        troca_ultima = vblank_n;
        duracoes[d > 5 ? 4 : d - 1]++;
        *GS_DISPFB1 = dispfb_pendente;
        *GS_DISPFB2 = dispfb_pendente;
        dispfb_armado = 0;
    }
    ExitHandler();
    return 0;
}

static int active;
/* Melhorias visuais do port (GsGpu_SetVisual): sempre 0 (como no PS1) desde
 * 20/11/2026, a Suavização saiu da tela AJUSTES; o kit desenha como o PS1. */
static int visual_mode = 0;
static int wide_on;
int GsGpu_Trace;
int GsGpu_FrameLog; /* frames to summarize: primitives, fills, offsets, clips */
static unsigned log_prims, log_cmds[4];
static char log_text[512]; static size_t log_len;
#define FRAME_NOTE(...) do { if (GsGpu_FrameLog && log_len < sizeof(log_text) - 64) log_len += snprintf(log_text + log_len, sizeof(log_text) - log_len, __VA_ARGS__); } while (0)


/* ---- the GIF packet: A+D register writes, sent by DMA in order ---- */
#define PACKET_QW 8192
static u64q packets[2][PACKET_QW * 2] __attribute__((aligned(64)));
static int current;
static unsigned used = 1; /* qwords; the first is the GIFtag */

static void flush(void)
{
    u64q *packet = packets[current];
    if (active) gsr_flush(); /* o que o kit desenhou vai antes */
    if (used <= 1) return;
    packet[0] = (uint64_t)(used - 1) | (1ull << 15) | (1ull << 60); /* NLOOP, EOP, NREG 1 */
    packet[1] = 0xE;                                           /* A+D */
    FlushCache(0);
    dma_channel_wait(DMA_CHANNEL_GIF, 0);
    dma_channel_send_normal(DMA_CHANNEL_GIF, packet, (int)used, 0, 0);
    current ^= 1;
    used = 1;
}

static inline void reg(int address, uint64_t value)
{
    u64q *packet = packets[current];
    if (used >= PACKET_QW) flush(), packet = packets[current];
    packet[used * 2] = value;
    packet[used * 2 + 1] = (uint64_t)address;
    used++;
}

static inline uint64_t rgbaq(int r, int g, int b, int a)
{
    return (uint64_t)(r & 255) | ((uint64_t)(g & 255) << 8) | ((uint64_t)(b & 255) << 16) | ((uint64_t)(a & 255) << 24) |
           (0x3F800000ull << 32);
}

static void wait_idle(void)
{
    flush();
    dma_channel_wait(DMA_CHANNEL_GIF, 0);
}

/* Antes de cada comando do kit: o que este arquivo deixou na fila dele vai primeiro. */
static inline void antes_do_kit(void)
{
    if (used > 1) flush();
}

/* Host to GS image transfer of w x h pixels of `psm` at (x, y) of the
 * buffer at block `bp`, width `bw` (in 64s). `data` is 16-byte aligned and
 * w * h * bytes a multiple of 16. */
static u64q image_tag[16] __attribute__((aligned(64)));
static void upload(int bp, int bw, int psm, int x, int y, int w, int h, const void *data, unsigned bytes)
{
    unsigned qwc = (bytes + 15) / 16;
    const uint8_t *at = data;
    reg(R_BITBLTBUF, ((uint64_t)bp << 32) | ((uint64_t)bw << 48) | ((uint64_t)psm << 56));
    reg(R_TRXPOS, ((uint64_t)x << 32) | ((uint64_t)y << 48));
    reg(R_TRXREG, (uint64_t)w | ((uint64_t)h << 32));
    reg(R_TRXDIR, 0);
    flush();
    while (qwc) {
        unsigned part = qwc > 32767 ? 32767 : qwc;
        dma_channel_wait(DMA_CHANNEL_GIF, 0);
        image_tag[0] = (uint64_t)part | (1ull << 15) | (2ull << 58); /* NLOOP, EOP, IMAGE */
        image_tag[1] = 0;
        FlushCache(0);
        dma_channel_send_normal(DMA_CHANNEL_GIF, image_tag, 1, 0, 0);
        dma_channel_wait(DMA_CHANNEL_GIF, 0);
        dma_channel_send_normal(DMA_CHANNEL_GIF, (void *)at, (int)part, 0, 0);
        at += part * 16;
        qwc -= part;
    }
    dma_channel_wait(DMA_CHANNEL_GIF, 0);
    reg(R_TEXFLUSH, 0);
}

/* GS to host: a leitura é a do kit (gsr_ler, pelo VIF1 virado ao contrário, a mesma de antes). */
static void download_from(int bp, int fbw, int x, int y, int w, int h, uint16_t *out)
{
    if (used > 1) flush();
    gsr_ler((uint32_t)bp * 256u, (unsigned)fbw, (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, out);
}
static void download(int x, int y, int w, int h, uint16_t *out)
{
    if (used > 1) flush(); /* a fila daqui vai antes, como na leitura antiga */
    gsr_ler_vram((unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, out);
}

/* ---- the PS1 GPU's state, in the kit's words (GsrEstado) ---- */
static struct {
    uint32_t modo;     /* E1: página, semi, profundidade, dither (bits 0-10) */
    uint32_t janela;   /* E2: máscara x/y, deslocamento x/y (5 bits cada) */
    uint32_t area_ini, area_fim; /* E3/E4: x | y << 10 */
    uint32_t mascara;  /* E6: bit 0 grava a máscara, bit 1 respeita */
    int ox, oy;        /* E5 */
    int bank;          /* bits 11-14 do E1 ou da página de um polígono: o banco de textura do port */
    int clip_x1, clip_y1, clip_x2, clip_y2;
} gpu;
static unsigned primitives;
static unsigned frame_number;

/* Um desenho (o kit marca a área como desenhada pelo GS: gsr_gs_mais_novo). */
static inline void desenhou(void) { primitives++; }

static inline GsrEstado estado(void)
{
    GsrEstado e = {gpu.modo, gpu.janela, gpu.area_ini, gpu.area_fim, gpu.mascara};
    return e;
}

/* O banco de textura dos próximos desenhos (0: a VRAM). Um banco que nunca foi feito lê a VRAM. */
static void usar_banco(int bank)
{
    const uint16_t *pixels = bank ? SoftGpu_BankPixels(bank) : NULL;
    gsr_banco(pixels ? bank : 0, pixels, pixels ? SoftGpu_BankGeneration(bank) : 0);
}

static void set_draw_mode(uint32_t word)
{
    gpu.modo = word & 0x7FF;
    /* Bits 11-14: the port's texture bank (soft_gpu.h; an E1 names banks
     * 0-15), not the texture-off bit, which retail never sets: the added
     * letters of a translation (bank 15) came out as blank boxes. */
    gpu.bank = (word >> 11) & 15;
}

static inline int sx11(uint32_t value) { return (int32_t)(value << 21) >> 21; }

static inline GsrVertice vertice(uint32_t pos, uint32_t cor, uint32_t uv)
{
    GsrVertice v;
    v.x = sx11(pos) + gpu.ox;
    v.y = sx11(pos >> 16) + gpu.oy;
    v.u = (int)(uv & 255u);
    v.v = (int)((uv >> 8) & 255u);
    v.r = (int)(cor & 255u);
    v.g = (int)((cor >> 8) & 255u);
    v.b = (int)((cor >> 16) & 255u);
    return v;
}

static size_t polygon(const uint32_t *words, size_t count)
{
    uint32_t command = words[0] >> 24, clut = 0;
    int gouraud = command & 0x10, quad = command & 8, textured = command & 4, n = quad ? 4 : 3;
    size_t per = 1 + (textured ? 1 : 0) + (gouraud ? 1 : 0), need = 1 + n * per - (gouraud ? 1 : 0);
    GsrEstado e;
    if (count < need) return 0;
    if (textured) {
        /* The polygon's own page and depth for itself and after it (2nd vertex); its bank too, with bit 10
         * for banks 16-31 (SOFT_GPU_BANK_TPAGE). */
        uint32_t page = words[gouraud ? 5 : 4] >> 16;
        clut = words[2] >> 16;
        gpu.modo = (gpu.modo & ~0x1FFu) | (page & 0x1FFu);
        gpu.bank = (page >> 11) & 15;
        usar_banco(gpu.bank | (int)(((page >> 10) & 1) << 4));
    }
    e = estado();
    gsr_poligono_pk(&e, words, command, clut, gpu.ox, gpu.oy);
    desenhou();
    return need;
}

static size_t rectangle(const uint32_t *words, size_t count)
{
    static const int sizes[4] = {0, 1, 8, 16};
    uint32_t command = words[0] >> 24, uvw = 0;
    int textured = command & 4, kind = (command >> 3) & 3, w, h;
    size_t need = 2 + (textured ? 1u : 0u) + (kind == 0 ? 1u : 0u);
    GsrVertice a;
    GsrEstado e;
    if (count < need) return 0;
    if (textured) uvw = words[2];
    w = h = sizes[kind];
    if (kind == 0) {
        w = words[2 + (textured ? 1 : 0)] & 0x3FF;
        h = (words[2 + (textured ? 1 : 0)] >> 16) & 0x1FF;
    }
    if (!w || !h) return need;
    if (textured) usar_banco(gpu.bank);
    a = vertice(words[1], words[0], uvw);
    e = estado();
    gsr_sprite(&e, &a, w, h, command, uvw >> 16);
    desenhou();
    return need;
}

static size_t lines(const uint32_t *words, size_t count)
{
    uint32_t command = words[0] >> 24;
    int shaded = command & 0x10, poly = command & 8;
    size_t at = 0;
    GsrVertice a, b;
    GsrEstado e = estado();
    uint32_t cor;
    if (count < (shaded ? 4u : 3u)) return 0;
    cor = words[at++];
    a = vertice(words[at++], cor, 0);
    for (;;) {
        if (poly && at < count && (words[at] & 0xF000F000u) == 0x50005000u) return at + 1;
        if (shaded) {
            if (at >= count) return 0;
            cor = words[at++];
        }
        if (at >= count) return 0;
        b = vertice(words[at++], cor, 0);
        if (!shaded && (a.y == b.y || a.x == b.x)) {
            /* Level or upright: a sprite over the pixels, both ends included
             * as the PS1 draws them. */
            GsrVertice p = a;
            p.x = a.x < b.x ? a.x : b.x;
            p.y = a.y < b.y ? a.y : b.y;
            gsr_sprite(&e, &p, (a.x < b.x ? b.x - a.x : a.x - b.x) + 1, (a.y < b.y ? b.y - a.y : a.y - b.y) + 1,
                       0x60u | (command & 2u), 0);
        } else {
            gsr_linha(&e, &a, &b, command);
        }
        desenhou();
        a = b;
        if (!poly) return at;
        if (at >= count) return 0;
    }
}

static inline uint16_t cor15(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 3) & 0x1F) | (((rgb >> 11) & 0x1F) << 5) | (((rgb >> 19) & 0x1F) << 10));
}

/* GP0(02): a fill, ignoring the drawing area, offset and mask. */
static void fill(int x, int y, int w, int h, uint32_t rgb)
{
    if (w <= 0 || h <= 0) return;
    gsr_preencher((unsigned)x & 1023u, (unsigned)y & 511u, (unsigned)w, (unsigned)h, cor15(rgb));
}

size_t GsGpu_Gp0(const uint32_t *words, size_t count)
{
    size_t at = 0;
    antes_do_kit();
    while (at < count) {
        uint32_t word = words[at], command = word >> 24;
        size_t used = 1;
        if (GsGpu_Trace && command >= 0x02) {
            GsGpu_Trace--;
            printf("ps2: gp0 %08x %08x %08x %08x %08x modo %03x banco %d area %05x-%05x off %d,%d\n", word,
                   count - at > 1 ? words[at + 1] : 0, count - at > 2 ? words[at + 2] : 0,
                   count - at > 3 ? words[at + 3] : 0, count - at > 4 ? words[at + 4] : 0, (unsigned)gpu.modo,
                   gpu.bank, (unsigned)gpu.area_ini, (unsigned)gpu.area_fim, gpu.ox, gpu.oy);
        }
        if (GsGpu_FrameLog && command >= 0x20 && command < 0x80) log_prims++, log_cmds[command >> 5]++;
        if (command >= 0x20 && command < 0x40) used = polygon(words + at, count - at);
        else if (command >= 0x40 && command < 0x60) used = lines(words + at, count - at);
        else if (command >= 0x60 && command < 0x80) used = rectangle(words + at, count - at);
        else if (command == 0x02) {
            if (count - at < 3) return at;
            {
                int x = words[at + 1] & 0x3F0, y = (words[at + 1] >> 16) & 0x1FF;
                int w = ((words[at + 2] & 0x3FF) + 15) & ~15, h = (words[at + 2] >> 16) & 0x1FF;
                fill(x, y, w, h, word & 0xFFFFFF);
            }
            used = 3;
        } else if (command == 0xE1) {
            set_draw_mode(word);
        } else if (command == 0xE2) {
            gpu.janela = word & 0xFFFFF;
        } else if (command == 0xE3) {
            gpu.area_ini = word & 0xFFFFF;
            gpu.clip_x1 = word & 1023;
            gpu.clip_y1 = (word >> 10) & 511;
        } else if (command == 0xE4) {
            gpu.area_fim = word & 0xFFFFF;
            gpu.clip_x2 = word & 1023;
            gpu.clip_y2 = (word >> 10) & 511;
            FRAME_NOTE(" clip%d,%d-%d,%d", gpu.clip_x1, gpu.clip_y1, gpu.clip_x2, gpu.clip_y2);
        } else if (command == 0xE5) {
            gpu.ox = sx11(word);
            gpu.oy = sx11(word >> 11);
            FRAME_NOTE(" off%d,%d", gpu.ox, gpu.oy);
        } else if (command == 0xE6) {
            gpu.mascara = word & 3;
        } else if (command == 0x80 || command == 0xA0 || command == 0xC0) {
            /* VRAM transfers come through SoftGpu_Load/Store/Move, not packets. */
            used = command == 0x80 ? 4 : 3;
        }
        if (!used) return at;
        at += used;
    }
    return at;
}

/* ---- the CPU side (soft_gpu.c calls these after its own copy changed) ---- */

/* While a 24-bit picture (a movie) is shown, the GS's copy of VRAM is not:
 * the movie's strips (LoadImage, 20 a frame) only change the CPU side, and
 * the rows they cover go to the GS in one transfer when anything next needs
 * the GS's VRAM (gsr_enviar_adiado: o kit manda antes do próximo comando). */
static int shown_24_now;

void GsGpu_Load(int x, int y, int w, int h)
{
    if (!active || w <= 0 || h <= 0) return;
    if (GsGpu_Trace) printf("ps2: load %d,%d %dx%d\n", x, y, w, h);
    antes_do_kit();
    x &= 1023;
    y &= 511;
    if (shown_24_now) gsr_enviar_adiado(SoftGpu_Vram(), (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h);
    else gsr_enviar(SoftGpu_Vram(), (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h);
}

void GsGpu_Fill(int x, int y, int w, int h, uint32_t rgb)
{
    if (!active) return;
    if (GsGpu_Trace) printf("ps2: fill %d,%d %dx%d %06x\n", x, y, w, h, (unsigned)rgb);
    FRAME_NOTE(" fill%d,%d,%dx%d:%06x", x, y, w, h, (unsigned)rgb);
    antes_do_kit();
    fill(x, y, w, h, rgb);
}

void GsGpu_Move(int sx, int sy, int dx, int dy, int w, int h)
{
    if (!active || w <= 0 || h <= 0) return;
    if (GsGpu_Trace) printf("ps2: move %d,%d -> %d,%d %dx%d\n", sx, sy, dx, dy, w, h);
    /* A cópia local do GS (o kit divide onde a VRAM dá a volta): vale também para o que só o GS desenhou. */
    antes_do_kit();
    gsr_copiar((unsigned)sx, (unsigned)sy, (unsigned)dx, (unsigned)dy, (unsigned)w, (unsigned)h);
}

/* Whether the CPU side's copy of this rectangle is stale (the GS drew it). */
int GsGpu_Stale(int x, int y, int w, int h)
{
    if (!active || w <= 0 || h <= 0) return 0;
    return gsr_gs_mais_novo((unsigned)x & 1023u, (unsigned)y & 511u, (unsigned)w, (unsigned)h);
}

/* Tudo o que o kit tem para o GS (o envio adiado dos vídeos também), antes de mostrar ou ler a VRAM. */
static void flush_pending(void)
{
    if (!active) return;
    gsr_descarregar_adiado();
    gsr_flush();
}

/* ---- the picture ---- */
static int shown_x = -1, shown_y, shown_w, shown_h, shown_24;
static uint32_t picture24[320 * 256] __attribute__((aligned(64)));

static int shown_fbp, shown_fbw, shown_psm, shown_dx, shown_dy, shown_dw, shown_dh;
static void environment(void);
/* O modo de vídeo da tela AJUSTES (ajustes.c): 0 240p, 1 480p, 2 480i. */
static int video_mode;
void GsGpu_SetVideo(int mode) { video_mode = mode < 0 || mode > 2 ? 0 : mode; }
int GsGpu_Video(void) { return video_mode; }

/* A largura na tela: no 480p o PCRTC tem 1440 pontos por linha, e a imagem
 * (320 ou 426) é ampliada pelo inteiro que cabe e centrada. */
/* Posição da imagem na TV (AJUSTES, como o ajuste de tela de um monitor):
 * pos_x em pontos do quadro de 320 (8 VCK no NTSC, 4 no 480p), pos_y em
 * linhas do quadro de 240. Só muda onde o PCRTC começa a mostrar: não custa
 * nada e não perde nitidez. */
static int pos_x, pos_y, pos_mudou;

static void screen_for(int key, int w, int h)
{
    int x = 0, y = 0;
    pos_mudou = 0;
    if (key == 1) x = (1440 - (1440 / w) * w) / 2;
    /* O libgraph põe o NTSC na linha 26 com 224 linhas; o PS1 mostra 240:
     * sobe a imagem o que passa de 224 (senão a caixa do FIELD era cortada
     * embaixo na TV). */
    if ((key == 0 || key == 2) && h > 224) y = -((h - 224) / 2);
    graph_set_screen(x + (key == 1 ? 4 : 8) * pos_x, y + pos_y, w, h);
    if (key == 2) {
        /* 480i com o quadro de 240 linhas (FFMD campo): a TV tem 480 linhas,
         * então cada linha do quadro vale duas (MAGV 1) e a altura na tela é
         * 2h. O libgraph não amplia (448 / 240 = 1) e mandava só h linhas:
         * no console a imagem ocupava a metade de cima da TV (o PCSX2 estica
         * e escondia). Os mesmos números da gsKit (port do SMW): NTSC
         * começa na linha 26 do campo, 50 em linhas de quadro; o ajuste y
         * acima também dobra. */
        uint64_t display = pcrtc_display(0, 1, (unsigned)w, h == 480 ? 240u : (unsigned)h, 0, x + 8 * pos_x, 2 * pos_y); /* kit/pcrtc.h */
        if (h == 480) display &= ~(3ull << 27); /* o vídeo 640x480: a mesma área, uma linha do quadro por linha */
        *GS_DISPLAY1 = display;
        *GS_DISPLAY2 = display;
    } else if (key == 1) {
        /* 480p com o quadro de 240 linhas: a mesma conta. O libgraph calcula
         * MAGV 2 (480 / 240) mas manda só h linhas de tela, que leem h / 2
         * linhas do quadro: a metade de cima com o dobro da altura (era o que
         * o PCSX2 mostrava). Altura na tela 2h, a partir da linha 35. A largura
         * é a da imagem ampliada (magh * w), não a do modo inteiro (1440):
         * senão o PCRTC lia pontos da VRAM além do quadro (lixo à direita). */
        uint64_t display = pcrtc_display(1, 0, (unsigned)w, (unsigned)h, h != 480, 4 * pos_x, 2 * pos_y); /* kit/pcrtc.h */
        *GS_DISPLAY1 = display;
        *GS_DISPLAY2 = display;
    }
}

/* O modo de vídeo que o PCRTC tem agora (display() só o refaz quando muda).
 * O GsGpu_Init esquece: o graph_initialize põe o modo padrão. */
static int mode_w = -1, mode_h = -1, mode_key = -1;

static void display(int fbp, int fbw, int psm, int x, int y, int w, int h, int interlace)
{
    /* Imagens de 480 linhas (raras) ficam no entrelaçado de quadro inteiro;
     * as outras, no modo escolhido nos AJUSTES. */
    int key = interlace ? 99 : video_mode;
    uint64_t dispfb = (uint64_t)fbp | ((uint64_t)fbw << 9) | ((uint64_t)psm << 15) | ((uint64_t)x << 32) | ((uint64_t)y << 43);
    int mudou = h != mode_h || key != mode_key || w != mode_w || pos_mudou;
    shown_fbp = fbp, shown_fbw = fbw, shown_psm = psm, shown_dx = x, shown_dy = y, shown_dw = w, shown_dh = h;
    /* Entrar e sair do vídeo 640x480 no 480p e no 480i não troca o modo (a TV apagaria): só o DISPLAY. */
    int so_linhas = key == mode_key && (key == 1 || key == 2) && (h == 480 || mode_h == 480);
    if (key != mode_key || (h != mode_h && !so_linhas)) {
        if (key == 99) graph_set_mode(GRAPH_MODE_INTERLACED, GRAPH_MODE_NTSC, GRAPH_MODE_FRAME, GRAPH_DISABLE);
        else if (key == 1) graph_set_mode(GRAPH_MODE_NONINTERLACED, GRAPH_MODE_HDTV_480P, GRAPH_MODE_FRAME, GRAPH_DISABLE);
        else if (key == 2) graph_set_mode(GRAPH_MODE_INTERLACED, GRAPH_MODE_NTSC, GRAPH_MODE_FIELD, GRAPH_DISABLE);
        else graph_set_mode(GRAPH_MODE_NONINTERLACED, GRAPH_MODE_NTSC, GRAPH_MODE_FRAME, GRAPH_DISABLE);
        screen_for(key, w, h);
        graph_set_bgcolor(0, 0, 0);
        graph_set_output(1, 0, 1, 0, 1, 0xFF);
        mode_w = w, mode_h = h, mode_key = key;
        environment(); /* a mode change resets the GS's drawing registers */
    } else if (mudou) {
        /* Só a largura (4:3 <-> 16:9): a ampliação horizontal do PCRTC muda
         * (320: MAGH 7; 426: MAGH 5), o modo de vídeo não. Ou a posição. */
        screen_for(key, w, h);
        mode_w = w, mode_h = h;
    }
    if (na_vblank && !mudou) {
        dispfb_pendente = dispfb;
        dispfb_armado = 1;
    } else {
        int e = DIntr();
        dispfb_armado = 0;
        *GS_DISPFB1 = dispfb;
        *GS_DISPFB2 = dispfb;
        if (e) EIntr();
    }
}

/* The port's own menus (the save slots, the deck slots, a question):
 * platform_ps2.c renders them into a 320x240 picture with alpha (GS order,
 * alpha 0x80 opaque) and they are blended over the buffer about to be shown. */
extern const uint16_t *Ps2_OverlayBox(int *changed, int *bx, int *by, int *bw, int *bh);
static int overlay_lost = 1; /* kept for the movie path, which still marks it */
/* The buffer the game shows is copied aside and the menu's box written over
 * the copy, which is shown instead: the game's own buffers stay as it drew
 * them. Two copies alternate, so the one on screen is never written. */
static int draw_overlay_to(int page, int x, int y)
{
    int changed = 0, bx, by, bw, bh;
    const uint16_t *box = Ps2_OverlayBox(&changed, &bx, &by, &bw, &bh);
    if (!box) return 0;
    reg(R_BITBLTBUF, 0 | ((uint64_t)VRAM_FBW << 16) | ((uint64_t)PSM_CT16 << 24) | ((uint64_t)(page * 32) << 32) |
                         (5ull << 48) | ((uint64_t)PSM_CT16 << 56));
    reg(R_TRXPOS, (uint64_t)(x & 2047) | ((uint64_t)(y & 2047) << 16));
    reg(R_TRXREG, 320ull | (240ull << 32));
    reg(R_TRXDIR, 2);
    upload(page * 32, 5, PSM_CT16, bx, by, bw, bh, box, (unsigned)(bw * bh * 2));
    (void)changed;
    return 1;
}
static int draw_overlay(int x, int y) { return draw_overlay_to(compose_page, x, y); }

/* ---- Tamanho da imagem (tela AJUSTES): a TV pelo AV corta as bordas
 * (overscan); com o tamanho abaixo de 100% cada quadro mostrado é
 * redesenhado menor, centrado, com borda preta, numa de duas imagens de
 * saída (uma é mostrada enquanto a outra é desenhada). O PCRTC só amplia
 * por inteiros, por isso o desenho com textura (sem filtro) no próprio GS.
 * Saída: em 4:3, as duas imagens de composição (páginas 472 e 492, FBW 5);
 * em 16:9 (até 426 de largura, FBW 7, 28 páginas cada) 472 e 376, com o
 * cache de texturas em 13 slots. Com menu do port por cima, a imagem 1:1 é
 * montada antes nas páginas dos vídeos de 24 bits (128-147), que não tocam
 * junto com um menu. */
static int escala_h = 100, escala_v = 100, saida_b; /* largura e altura, % */
#define REDUZIDA (escala_h < 100 || escala_v < 100)
static void cache_limit(void);

/* Ramo kit-gpu: nada chama GsGpu_SetTamanho hoje (o tamanho saiu da tela AJUSTES), então a saída
 * reduzida não é usada. Se voltar: em 16:9 a página 376 agora é do cache de texturas do kit. */
static int saida_pagina(void)
{
    saida_b = !saida_b;
    if (wide_on) return saida_b ? 376 : COMPOSE_PAGE;
    return saida_b ? COMPOSE_PAGE + 20 : COMPOSE_PAGE;
}

/* Desenha a área (sx, sy, sw x sh) da imagem em src_page/src_fbw/src_psm
 * reduzida (largura escala_h %, altura escala_v %) numa imagem de saída, e a mostra. */
static void mostra_reduzida(int src_page, int src_fbw, int src_psm, int sx, int sy, int sw, int sh)
{
    const int page = saida_pagina(), fbw = sw > 320 ? WIDE_FBW : 5;
    int ow = (sw * escala_h / 100) & ~1, oh = (sh * escala_v / 100) & ~1;
    int ox = (sw - ow) / 2, oy = (sh - oh) / 2;
    int tw = src_fbw * 64 > 512 ? 10 : 9;
#define XY_SAIDA(px, py) ((uint64_t)((((px) + OFFSET) << 4) & 0xFFFF) | ((uint64_t)((((py) + OFFSET) << 4) & 0xFFFF) << 16))
    reg(R_TEXFLUSH, 0);
    reg(R_FRAME, (uint64_t)page | ((uint64_t)fbw << 16) | ((uint64_t)PSM_CT16 << 24));
    reg(R_XYOFFSET, ((uint64_t)OFFSET << 4) | ((uint64_t)(OFFSET << 4) << 32));
    reg(R_SCISSOR, (uint64_t)(sw - 1) << 16 | ((uint64_t)(sh - 1) << 48));
    reg(R_TEST, (1ull << 16) | (1ull << 17));
    reg(R_FBA, 0);
    /* Um quadro de 24/32 bits vira 16 bits: com o pontilhado do GS. */
    reg(R_DTHE, src_psm != PSM_CT16 ? 1 : 0);
    /* Só as bordas ficam pretas (nunca a imagem toda): se a saída for
     * desenhada enquanto a TV ainda a lê, apagar tudo antes aparecia como
     * faixas pretas correndo pela tela (console, 20/11/2026). */
    reg(R_PRIM, 6);
    reg(R_RGBAQ, rgbaq(0, 0, 0, 0x80));
    if (oy > 0) {
        reg(R_XYZ2, XY_SAIDA(0, 0));
        reg(R_XYZ2, XY_SAIDA(sw, oy));
        reg(R_XYZ2, XY_SAIDA(0, oy + oh));
        reg(R_XYZ2, XY_SAIDA(sw, sh));
    }
    if (ox > 0) {
        reg(R_XYZ2, XY_SAIDA(0, oy));
        reg(R_XYZ2, XY_SAIDA(ox, oy + oh));
        reg(R_XYZ2, XY_SAIDA(ox + ow, oy));
        reg(R_XYZ2, XY_SAIDA(sw, oy + oh));
    }
    reg(R_TEX0, (uint64_t)(src_page * 32) | ((uint64_t)src_fbw << 14) | ((uint64_t)src_psm << 20) | ((uint64_t)tw << 26) |
                    (9ull << 30) | (1ull << 35)); /* TCC 0 (só a cor), TFX decal */
    /* Sem filtro (ponto mais próximo): com o bilinear a imagem reduzida
     * ficava borrada no console (pelo AV, 20/11/2026); assim os pixels e o
     * texto ficam nítidos, e só algumas linhas/colunas somem ou dobram. */
    reg(R_TEX1, 0);
    reg(R_CLAMP, 2 | (2 << 2) | ((uint64_t)sx << 4) | ((uint64_t)(sx + sw - 1) << 14) | ((uint64_t)sy << 24) |
                     ((uint64_t)(sy + sh - 1) << 34));
    reg(R_PRIM, 6 | (1 << 4) | (1 << 8)); /* sprite com textura, UV */
    reg(R_UV, (uint64_t)((sx << 4) & 0x3FFF) | ((uint64_t)((sy << 4) & 0x3FFF) << 16));
    reg(R_XYZ2, XY_SAIDA(ox, oy));
    reg(R_UV, (uint64_t)(((sx + sw) << 4) & 0x3FFF) | ((uint64_t)(((sy + sh) << 4) & 0x3FFF) << 16));
    reg(R_XYZ2, XY_SAIDA(ox + ow, oy + oh));
#undef XY_SAIDA
    environment(); /* devolve FRAME, XYOFFSET, recorte e TEX1 do jogo (e envia) */
    wait_idle();
    display(page, fbw, PSM_CT16, 0, 0, sw, sh, 0);
}

void GsGpu_SetTamanho(int largura, int altura)
{
    largura = largura < 80 ? 80 : largura > 100 ? 100 : largura;
    altura = altura < 80 ? 80 : altura > 100 ? 100 : altura;
    if (largura == escala_h && altura == escala_v) return;
    if (active) {
        flush_pending();
        wait_idle();
    }
    escala_h = largura, escala_v = altura;
    cache_limit();
}
int GsGpu_Largura(void) { return escala_h; }

void GsGpu_SetPosicao(int x, int y)
{
    x = x < -16 ? -16 : x > 16 ? 16 : x;
    y = y < -16 ? -16 : y > 16 ? 16 : y;
    if (x != pos_x || y != pos_y) pos_x = x, pos_y = y, pos_mudou = 1;
}
int GsGpu_PosicaoX(void) { return pos_x; }
int GsGpu_PosicaoY(void) { return pos_y; }
int GsGpu_Altura(void) { return escala_v; }

void GsGpu_Show(int x, int y, int w, int h, int rgb24)
{
    if (!active) return;
    shown_24_now = rgb24;
    if (rgb24) return;
    flush_pending();
    if (shown_psm == PSM_CT24 && shown_fbp == FBP_24_B) {
        /* O vídeo terminou nas páginas da composição: a TV vai para o outro buffer (o quadro anterior)
         * antes de a composição escrever nelas. */
        wait_idle();
        display(FBP_24, 5, PSM_CT24, 0, 0, shown_dw, shown_dh, 0);
    }
    x &= 1023;
    y &= 511;
    if (REDUZIDA && h <= 256) {
        if (draw_overlay_to(FBP_24, x & 1023, y & 511)) {
            mostra_reduzida(FBP_24, 5, PSM_CT16, 0, 0, w, h);
            return;
        }
        if (wide_on) {
            uint32_t fbp;
            unsigned fbw, m;
            if (w == 320 && gsr_largo_imagem((unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, &fbp, &fbw, &m)) {
                mostra_reduzida((int)fbp, (int)fbw, PSM_CT16, (w + 2 * (int)m - WIDE_SHOW) / 2, 0, WIDE_SHOW, h);
                return;
            }
        }
        mostra_reduzida(0, VRAM_FBW, PSM_CT16, x & 1023, y & 511, w, h);
        return;
    }
    if (draw_overlay(x & 1023, y & 511)) {
        wait_idle();
        display(compose_page, 5, PSM_CT16, 0, 0, w, h, h > 256);
        /* The next composition goes to the other page: never into the one
         * being scanned out (that tore the menu). */
        compose_page = compose_page == COMPOSE_PAGE ? COMPOSE_PAGE + 20 : COMPOSE_PAGE;
        return;
    }
    if (wide_on) {
        /* A imagem larga do kit (gsr_largo): 428 de largura, o PCRTC mostra 426 dela. Os lados de uma
         * imagem sem desenho novo (vídeo, imagem direto na VRAM) o kit pinta de preto. */
        uint32_t fbp;
        unsigned fbw, m;
        if (w == 320 && gsr_largo_imagem((unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, &fbp, &fbw, &m)) {
            wait_idle();
            display((int)fbp, (int)fbw, PSM_CT16, (w + 2 * (int)m - WIDE_SHOW) / 2, 0, WIDE_SHOW, h, h > 256);
            gsr_estado_perdido();
            return;
        }
    }
    wait_idle();
    display(0, VRAM_FBW, PSM_CT16, x & 1023, y & 511, w, h, h > 256);
}

/* A imagem nova do vídeo 640x480 (video640.c) na tela, no próximo VBlank. A 30 q/s, 2 VBlanks depois da anterior:
 * o quadro do jogo varia de 3 a 5 VBlanks (disco), e sem isto o movimento tremia. A espera a mais é de 1 VBlank. */
static void mostra_640(void)
{
    extern void gsr_cache_perdido(void); /* kit_gs_render.c */
    int qw, page, h = 480;
    void *cadeia;
    while (dispfb_armado) {} /* a troca anterior ainda não foi aplicada */
    if (video_mode) page = shown_fbw == 10 && shown_fbp == P640_A ? P640_B : P640_A;
    else page = P640_A;
    wait_idle();
    cadeia = Video640_Cadeia((unsigned)page * 32u, &qw);
    dma_channel_send_chain(DMA_CHANNEL_GIF, cadeia, qw, 0, 0);
    dma_channel_wait(DMA_CHANNEL_GIF, 0);
    if (!video_mode) {
        /* 240p: a média de cada duas linhas (bilinear no meio delas); a largura fica nos 640. */
        page = shown_fbw == 10 && shown_fbp == P640_B ? P640_B + P640_MEIA : P640_B;
        h = 240;
        reg(R_TEXFLUSH, 0);
        reg(R_FRAME, (uint64_t)page | (10ull << 16));
        reg(R_SCISSOR, (639ull << 16) | (239ull << 48));
        reg(R_TEST, (1ull << 16) | (1ull << 17));
        reg(R_TEX0, (uint64_t)(P640_A * 32) | (10ull << 14) | (10ull << 26) | (9ull << 30) | (1ull << 35));
        reg(R_TEX1, (1 << 5) | (1 << 6));
        reg(R_CLAMP, 1 | (1 << 2));
        reg(R_PRIM, 6 | (1 << 4) | (1 << 8));
        reg(R_UV, 8 | (16ull << 16));
        reg(R_XYZ2, (uint64_t)(OFFSET << 4) | ((uint64_t)(OFFSET << 4) << 16));
        reg(R_UV, (640 * 16 + 8) | ((uint64_t)(481 * 16) << 16));
        reg(R_XYZ2, (uint64_t)((OFFSET + 640) << 4) | ((uint64_t)((OFFSET + 240) << 4) << 16));
        environment();
    }
    gsr_cache_perdido();
    wait_idle();
    troca_quando = vblank_n;
    if (Video640_Trinta()) {
        unsigned par = troca_ultima + 2;
        int falta = (int)(par - vblank_n);
        if (falta == 1 || falta == 2) troca_quando = par;
    }
    na_vblank = 1;
    display(page, 10, PSM_CT32, 0, 0, 640, h, 0);
    na_vblank = 0;
}

/* A segunda imagem de cada quadro do vídeo a 30 q/s: chamada enquanto o jogo espera o disco
 * (Platform_PollTime), fora de qualquer interrupção. */
void GsGpu_VideoMeio(void)
{
    if (!active || !Video640_Ativo() || shown_fbw != 10) return;
    if (!Video640_Meio() || dispfb_armado) return; /* a primeira do par ainda não entrou na tela */
    flush();
    Video640_MeioFoi();
    mostra_640();
}

/* Para o log do fim do vídeo: quantos VBlanks cada imagem ficou na tela. */
void GsGpu_VideoDuracoes(unsigned saida[5])
{
    int i;
    for (i = 0; i < 5; i++) saida[i] = duracoes[i], duracoes[i] = 0;
}

void GsGpu_Present(const uint16_t *vram, int x, int y, int w, int h, int rgb24)
{
    if (!active) return;
    {
        extern void Ps2_MovieFrame(int rgb24);
        Ps2_MovieFrame(rgb24);
    }
    if (GsGpu_Trace) printf("ps2: present %d,%d %dx%d %d\n", x, y, w, h, rgb24);
    if (GsGpu_FrameLog) {
        GsGpu_FrameLog--;
        printf("ps2: frame show %d,%d prims %u (poly %u line %u rect %u)%s\n", x, y, log_prims, log_cmds[1],
               log_cmds[2], log_cmds[3], log_text);
        log_prims = 0, log_len = 0, log_text[0] = 0;
        memset(log_cmds, 0, sizeof(log_cmds));
    }
    flush();
    frame_number++;
    if (rgb24 && Video640_Ativo()) {
        if (Video640_Nova()) mostra_640(); /* sem imagem nova: fica a anterior */
        overlay_lost = 1;
    } else if (rgb24) {
        /* The PS1's 24-bit picture is the GS's PSMCT24 byte for byte: rows
         * copied as they are, no conversion on the EE. */
        int row, cw = w > 320 ? 320 : w, ch = h > 256 ? 256 : h;
        uint8_t *out = (uint8_t *)picture24;
        for (row = 0; row < ch; row++)
            memcpy(out + row * 960, (const uint8_t *)(vram + ((y + row) & 511) * 1024 + x), (size_t)cw * 3);
        /* Dois buffers, trocados no VBlank (o tamanho reduzido já desenha noutro buffer; as raras
         * imagens de 480 linhas trocam de modo e ficam num só). */
        int dois = h <= 256 && !REDUZIDA, page = FBP_24;
        if (dois) {
            while (dispfb_armado) {} /* a troca anterior ainda não foi aplicada (dois quadros num VBlank) */
            page = shown_psm == PSM_CT24 && shown_fbp == FBP_24 ? FBP_24_B : FBP_24;
        }
        upload(page * 32, 5, PSM_CT24, 0, 0, 320, ch, picture24, (unsigned)(960 * ch));
        overlay_lost = 1;
        flush();
        if (REDUZIDA && h <= 256) mostra_reduzida(FBP_24, 5, PSM_CT24, 0, 0, cw, ch);
        else {
            if (dois) wait_idle(), na_vblank = 1;
            display(page, 5, PSM_CT24, 0, 0, cw, ch, h > 256);
            na_vblank = 0;
        }
    } else {
        GsGpu_Show(x, y, w, h, 0); /* with the port's menus, redrawn at each VBlank */
    }
    static unsigned display_notes;
    if ((w != shown_w || h != shown_h || rgb24 != shown_24) && display_notes++ < 16)
        printf("ps2: display %d,%d %dx%d%s\n", x, y, w, h, rgb24 ? " 24-bit" : "");
    shown_x = x, shown_y = y, shown_w = w, shown_h = h, shown_24 = rgb24;
    shown_24_now = rgb24;
}

unsigned GsGpu_Stats(unsigned *tiles)
{
    unsigned count = primitives;
    if (tiles) *tiles = 0; /* o cache do kit não conta */
    primitives = 0;
    return count;
}

int GsGpu_Active(void) { return active; }

void GsGpu_SetVisual(int mode) { visual_mode = mode < 0 ? 0 : mode > 2 ? 2 : mode; }

void GsGpu_SetWide(int on)
{
    on = on != 0;
    if (on == wide_on) return;
    flush_pending();
    wait_idle();
    wide_on = on;
    if (active && !gsr_largo(on)) wide_on = 0; /* sem memória para a imagem larga: fica no 4:3 */
}

/* (O tamanho reduzido não muda o cache do kit.) */
static void cache_limit(void) {}
int GsGpu_Wide(void) { return wide_on; }
int GsGpu_Visual(void) { return visual_mode; }

/* A imagem exibida agora (16 bits; a larga em 16:9, a com menu por cima),
 * para depuração: até 448 x 256 em `out`. Retorna 0 num vídeo de 24 bits. */
int GsGpu_ReadShown(uint16_t *out, int *w, int *h)
{
    int dw = shown_dw > 448 ? 448 : shown_dw, dh = shown_dh > 256 ? 256 : shown_dh, row;
    if (!active || shown_psm != PSM_CT16 || dw <= 0 || dh <= 0) return 0;
    flush_pending();
    for (row = 0; row < dh; row += 32)
        download_from(shown_fbp * 32, shown_fbw, shown_dx, shown_dy + row, (dw + 7) & ~7, dh - row < 32 ? dh - row : 32,
                      out + row * ((dw + 7) & ~7));
    *w = (dw + 7) & ~7, *h = dh;
    return 1;
}

/* The GS's VRAM into `out` (1024 x 512 words), for debugging. */
void GsGpu_ReadVram(uint16_t *out)
{
    flush_pending();
    int y;
    for (y = 0; y < 512; y += 64) download(0, y, 1024, 64, out + y * 1024);
}

/* `rows` rows from `y` (a multiple of 16), for a dump in strips. */
void GsGpu_ReadVramRows(int y, int rows, uint16_t *out)
{
    if (y == 0) flush_pending();
    download(0, y, 1024, rows, out);
}

static void environment(void)
{
    static const int dither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
    uint64_t dimx = 0;
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) dimx |= (uint64_t)(dither[i][j] & 7) << (i * 16 + j * 4);
    reg(R_PRMODECONT, 1);
    reg(R_FRAME, 0 | ((uint64_t)VRAM_FBW << 16) | ((uint64_t)PSM_CT16 << 24));
    reg(R_ZBUF, (uint64_t)400 | (1ull << 32)); /* no Z: masked */
    reg(R_XYOFFSET, ((uint64_t)OFFSET << 4) | ((uint64_t)(OFFSET << 4) << 32));
    reg(R_TEXA, 0x40 | (1ull << 15) | (0x80ull << 32));
    reg(R_TEX1, 0);
    reg(R_COLCLAMP, 1);
    reg(R_DIMX, dimx);
    reg(R_DTHE, 0);
    reg(R_PABE, 0);
    reg(R_SCISSOR, 0 | (1023ull << 16) | (0ull << 32) | (511ull << 48));
    reg(R_FBA, 0);
    flush();
    if (active) gsr_estado_perdido(); /* TEXA, DIMX, DTHE, PABE... são comuns aos dois contextos */
}

/* Um quadro 320 x 240 de 32 bits (0xRRGGBB) na tela, fora do jogo: a tela
 * AJUSTES. Usa a área dos vídeos de 24 bits (páginas 128-167). O quadro é
 * convertido ali mesmo para a ordem do GS (sem outro buffer: a memória do
 * port é apertada) e deve estar alinhado em 16 bytes. */
void GsGpu_ShowPicture(uint32_t *rgb)
{
    int i;
    if (!active) return;
    for (i = 0; i < 320 * 240; i++) {
        uint32_t c = rgb[i];
        rgb[i] = ((c >> 16) & 0xFF) | (c & 0xFF00) | ((c & 0xFF) << 16) | 0x80000000u; /* GS: R no byte baixo */
    }
    upload(FBP_24 * 32, 5, PSM_CT32, 0, 0, 320, 240, rgb, 320 * 240 * 4);
    wait_idle();
    if (REDUZIDA) mostra_reduzida(FBP_24, 5, PSM_CT32, 0, 0, 320, 240); /* a prévia do tamanho */
    else display(FBP_24, 5, PSM_CT32, 0, 0, 320, 240, 0);
}

/* A abertura (intro_ps2.c), antes do jogo: quadros 640 x 448 CT32 enviados
 * direto para um de dois framebuffers (paginas 0 e 140) e mostrados no
 * proximo vsync, em modo entrelacado. NULL: fim (GsGpu_Init refaz tudo). */
void GsGpu_IntroFrame(const uint32_t *abgr)
{
    static int started, back;
    if (!abgr) {
        if (started) {
            wait_idle();
            *GS_DISPFB1 = *GS_DISPFB2 = 0;
            /* A tela AJUSTES (antes da abertura) já tinha ligado o renderizador:
             * a abertura refez o GS, então o GsGpu_Init faz tudo de novo. */
            active = 0;
        }
        started = 0;
        return;
    }
    if (!started) {
        dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
        dma_channel_fast_waits(DMA_CHANNEL_GIF);
        graph_initialize(0, 640, 448, PSM_CT32, 0, 0);
        started = 1, back = 140;
    }
    FlushCache(0);
    upload(back * 32, 10, PSM_CT32, 0, 0, 640, 448, abgr, 640 * 448 * 4);
    wait_idle();
    graph_wait_vsync();
    display(back, 10, PSM_CT32, 0, 0, 640, 448, 1);
    if (started == 1) {
        /* 448 linhas entrelacadas: cada campo le uma linha sim, outra nao
         * (FFMD campo), com o filtro anti-tremido para o texto. */
        graph_set_mode(GRAPH_MODE_INTERLACED, GRAPH_MODE_NTSC, GRAPH_MODE_FIELD, GRAPH_ENABLE);
        graph_set_screen(0, 0, 640, 448);
        graph_set_output(1, 0, 1, 0, 1, 0xFF);
        started = 2;
    }
    back = back ? 0 : 140;
}

void GsGpu_Init(void)
{
    if (active) return; /* a tela AJUSTES já ligou */
    dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
    dma_channel_fast_waits(DMA_CHANNEL_GIF);
    graph_initialize(0, 320, 240, PSM_CT16, 0, 0);
    mode_w = mode_h = mode_key = -1;
    gpu.clip_x2 = 1023;
    gpu.clip_y2 = 511;
    gpu.area_fim = 1023u | (511u << 10);
    environment();
    wait_idle();
    /* O desenho do kit: a VRAM do PS1 na página 0 (FBW 16, CT16, como antes), o cache de texturas nas
     * páginas 168-471. O gsr_init pinta a VRAM de preto (como a cópia da CPU começa). */
    gsr_init(0, CACHE_PAGE * 8192u, CACHE_FATIAS);
    gsr_definir_sombra(SoftGpu_Vram());
    if (!gsr_bancos_reservar()) printf("ps2: kit sem fatias para os bancos de textura\n");
    active = 1;
    {
        static int vblank_dispfb = -1;
        if (vblank_dispfb < 0) {
            vblank_dispfb = AddIntcHandler(INTC_VBLANK_S, on_vblank_dispfb, 0);
            EnableIntc(INTC_VBLANK_S);
        }
    }
    if (wide_on && !gsr_largo(1)) wide_on = 0;
    printf("ps2: GS renderer on (kit)\n");
    if (getenv("PS2_GS_SELFTEST")) {
        static const uint32_t test[] = {
            0x020000FF, 0x00000000, 0x00400040,                   /* fill red 64x64 at 0,0 */
            0x6000FF00, 0x00000040, 0x00400040,                   /* green sprite at 64,0 */
            0xE1000000,                                           /* page 0,0 15-bit? depth from bits 7-8: 0 */
            0xE1000100,                                           /* page 0,0 depth 2 (15-bit) */
            0x65808080, 0x00000080, 0x00000000, 0x00400040,       /* raw textured sprite at 128,0 from page */
            0x2A0000FF, 0x00800000, 0x00800040, 0x00C00000, 0x00C00040, /* blue quad semi (mode 0) at 0,128 */
        };
        static uint16_t out[1024 * 256] __attribute__((aligned(64)));
        static uint16_t indices[4 * 16], clut[16];
        static const uint32_t test4[] = {
            0xE100000F,                                           /* page 960,0, 4-bit */
            0x64808080, 0x00800000, 0x3D000000, 0x00100010,       /* 16x16 sprite at 0,128 clut (0,244) */
            0x2C808080, 0x00800040, 0x3D000000, 0x00800050, 0x000F000F, 0x00900040, 0x00000F00, 0x00900050, 0x00000F0F,
        };
        FILE *file;
        int k;
        for (k = 0; k < 4 * 16; k++) indices[k] = (uint16_t)(((k % 4) * 4) | (((k % 4) * 4 + 1) << 4) | (((k % 4) * 4 + 2) << 8) | (((k % 4) * 4 + 3) << 12));
        for (k = 0; k < 16; k++) clut[k] = (uint16_t)(k == 0 ? 0 : (k << 1) | ((31 - k * 2) << 10));
        SoftGpu_Load(960, 0, 4, 16, indices);
        SoftGpu_Load(0, 244, 16, 1, clut);
        GsGpu_Gp0(test, sizeof(test) / 4);
        GsGpu_Gp0(test4, sizeof(test4) / 4);
        wait_idle();
        download(0, 0, 1024, 256, out);
        printf("ps2: selftest pixels: %04x %04x %04x %04x 4bit: %04x %04x %04x | quad %04x %04x\n", out[10 * 1024 + 10],
               out[10 * 1024 + 74], out[10 * 1024 + 138], out[140 * 1024 + 10], out[130 * 1024 + 0],
               out[130 * 1024 + 5], out[130 * 1024 + 15], out[130 * 1024 + 70], out[140 * 1024 + 75]);
        if ((file = fopen("host:selftest.bin", "wb"))) {
            fwrite(out, 2, 1024 * 256, file);
            fclose(file);
        }
    }
}
