/* troca_abertura.c - troca a imagem do vídeo de abertura numa CÓPIA do disco (.bin 2352) do jogador.
 *
 *   cc -O2 -o /tmp/troca_abertura tools/ps2/abertura/troca_abertura.c -lm
 *   ffmpeg -i novo.mp4 -vf "scale=320:240:flags=lanczos:in_color_matrix=bt601:in_range=tv,format=rgb24" \
 *          -fps_mode passthrough -f rawvideo novo.rgb
 *   /tmp/troca_abertura <copia.bin> novo.rgb
 *
 * O MOVIE.STR tem 5 cópias iguais do mesmo vídeo (346 quadros, 320x240, 15 q/s; 3460 setores cada).
 * Só os setores de imagem mudam, e cada quadro novo cabe nos mesmos setores do antigo (8 ou 9):
 * a leitura, o ritmo e o áudio XA ficam como no original. O áudio não é tocado.
 * NUNCA rode na cópia única do jogo: o programa recusa o arquivo se ele for um atalho. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SETOR 2352
#define INICIO 202734 /* DATA/MOVIE.STR (notes/disc-layout.md) */
#define POR_COPIA 3460
#define COPIAS 5
#define QUADROS 346
#define W 320
#define H 240
#define MBS ((W / 16) * (H / 16))
#define MAX_CODIGOS 28000 /* o buffer do jogo tem 0xE000 bytes (src/pc/sdk/libpress.c) */

typedef struct { uint16_t code; uint8_t bits, run, level; } Vlc;
/* As três tabelas abaixo são as do src/pc/sdk/libpress.c. */
static const Vlc vlc_table[] = {
    {0x3, 2, 0, 1}, {0x3, 3, 1, 1}, {0x4, 4, 0, 2}, {0x5, 4, 2, 1}, {0x5, 5, 0, 3}, {0x7, 5, 3, 1},
    {0x6, 5, 4, 1}, {0x6, 6, 1, 2}, {0x7, 6, 5, 1}, {0x5, 6, 6, 1}, {0x4, 6, 7, 1}, {0x6, 7, 0, 4},
    {0x4, 7, 2, 2}, {0x7, 7, 8, 1}, {0x5, 7, 9, 1}, {0x26, 8, 0, 5}, {0x21, 8, 0, 6}, {0x25, 8, 1, 3},
    {0x24, 8, 3, 2}, {0x27, 8, 10, 1}, {0x23, 8, 11, 1}, {0x22, 8, 12, 1}, {0x20, 8, 13, 1},
    {0xa, 10, 0, 7}, {0xc, 10, 1, 4}, {0xb, 10, 2, 3}, {0xf, 10, 4, 2}, {0x9, 10, 5, 2},
    {0xe, 10, 14, 1}, {0xd, 10, 15, 1}, {0x8, 10, 16, 1},
    {0x1d, 12, 0, 8}, {0x18, 12, 0, 9}, {0x13, 12, 0, 10}, {0x10, 12, 0, 11}, {0x1b, 12, 1, 5},
    {0x14, 12, 2, 4}, {0x1c, 12, 3, 3}, {0x12, 12, 4, 3}, {0x1e, 12, 6, 2}, {0x15, 12, 7, 2},
    {0x11, 12, 8, 2}, {0x1f, 12, 17, 1}, {0x1a, 12, 18, 1}, {0x19, 12, 19, 1}, {0x17, 12, 20, 1},
    {0x16, 12, 21, 1},
    {0x1a, 13, 0, 12}, {0x19, 13, 0, 13}, {0x18, 13, 0, 14}, {0x17, 13, 0, 15}, {0x16, 13, 1, 6},
    {0x15, 13, 1, 7}, {0x14, 13, 2, 5}, {0x13, 13, 3, 4}, {0x12, 13, 5, 3}, {0x11, 13, 9, 2},
    {0x10, 13, 10, 2}, {0x1f, 13, 22, 1}, {0x1e, 13, 23, 1}, {0x1d, 13, 24, 1}, {0x1c, 13, 25, 1},
    {0x1b, 13, 26, 1},
    {0x1f, 14, 0, 16}, {0x1e, 14, 0, 17}, {0x1d, 14, 0, 18}, {0x1c, 14, 0, 19}, {0x1b, 14, 0, 20},
    {0x1a, 14, 0, 21}, {0x19, 14, 0, 22}, {0x18, 14, 0, 23}, {0x17, 14, 0, 24}, {0x16, 14, 0, 25},
    {0x15, 14, 0, 26}, {0x14, 14, 0, 27}, {0x13, 14, 0, 28}, {0x12, 14, 0, 29}, {0x11, 14, 0, 30},
    {0x10, 14, 0, 31},
    {0x18, 15, 0, 32}, {0x17, 15, 0, 33}, {0x16, 15, 0, 34}, {0x15, 15, 0, 35}, {0x14, 15, 0, 36},
    {0x13, 15, 0, 37}, {0x12, 15, 0, 38}, {0x11, 15, 0, 39}, {0x10, 15, 0, 40}, {0x1f, 15, 1, 8},
    {0x1e, 15, 1, 9}, {0x1d, 15, 1, 10}, {0x1c, 15, 1, 11}, {0x1b, 15, 1, 12}, {0x1a, 15, 1, 13},
    {0x19, 15, 1, 14},
    {0x13, 16, 1, 15}, {0x12, 16, 1, 16}, {0x11, 16, 1, 17}, {0x10, 16, 1, 18}, {0x14, 16, 6, 3},
    {0x1a, 16, 11, 2}, {0x19, 16, 12, 2}, {0x18, 16, 13, 2}, {0x17, 16, 14, 2}, {0x16, 16, 15, 2},
    {0x15, 16, 16, 2}, {0x1f, 16, 27, 1}, {0x1e, 16, 28, 1}, {0x1d, 16, 29, 1}, {0x1c, 16, 30, 1},
    {0x1b, 16, 31, 1}};
static const uint8_t zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const uint8_t quant[64] = {
    2, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
static uint16_t vlc_de[64][41]; static uint8_t vlc_bits[64][41];
static float cosseno[8][8];

typedef struct { uint16_t w[16384]; size_t bits; } Saida;
static void poe(Saida *s, unsigned valor, int n)
{
    while (n--) {
        if (s->bits / 16 < 16384 && (valor >> n & 1)) s->w[s->bits / 16] |= (uint16_t)(0x8000u >> (s->bits % 16));
        s->bits++;
    }
}

static void dct(const float *in, float *out)
{
    float t[64];
    for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) {
        float s = 0; for (int x = 0; x < 8; x++) s += in[y * 8 + x] * cosseno[u][x];
        t[y * 8 + u] = s;
    }
    for (int u = 0; u < 8; u++) for (int v = 0; v < 8; v++) {
        float s = 0; for (int y = 0; y < 8; y++) s += t[y * 8 + u] * cosseno[v][y];
        out[v * 8 + u] = s / 4;
    }
}

/* RGB -> blocos na ordem do MDEC: colunas de macroblocos, de cima para baixo; Cr, Cb, Y0..Y3. */
static void blocos(const uint8_t *rgb, float (*f)[64])
{
    int n = 0;
    for (int mx = 0; mx < W; mx += 16) for (int my = 0; my < H; my += 16, n += 6) {
        float b[6][64] = {{0}};
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            const uint8_t *p = rgb + ((my + y) * W + mx + x) * 3;
            float l = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
            b[0][(y / 2) * 8 + x / 2] += (p[0] - l) / 1.402f / 4;
            b[1][(y / 2) * 8 + x / 2] += (p[2] - l) / 1.772f / 4;
            b[2 + (y / 8) * 2 + x / 8][(y % 8) * 8 + x % 8] = l - 128;
        }
        for (int i = 0; i < 6; i++) dct(b[i], f[n + i]);
    }
}

/* Codifica com a escala q e o arredondamento `corte`; devolve o erro, ou -1 se não couber. */
static double codifica(float (*f)[64], int q, float corte, size_t limite, Saida *s, unsigned *codigos)
{
    double erro = 0;
    memset(s, 0, sizeof(*s));
    *codigos = 0;
    for (int b = 0; b < MBS * 6; b++) {
        int dc = (int)lrintf(f[b][0] / 2), run = 0;
        dc = dc < -511 ? -511 : dc > 510 ? 510 : dc; /* 511 (0x1ff) é a marca de fim do quadro */
        erro += (f[b][0] - dc * 2) * (f[b][0] - dc * 2);
        poe(s, (unsigned)dc & 0x3ff, 10); ++*codigos;
        for (int i = 1; i < 64; i++) {
            float c = f[b][zigzag[i]], passo = quant[i] * q / 8.0f, d;
            int n = (int)(fabsf(c) / passo + corte);
            if (n > 511) n = 511;
            d = fabsf(c) - n * passo; erro += d * d;
            if (!n) { run++; continue; }
            if (n <= 40 && vlc_bits[run][n]) {
                poe(s, vlc_de[run][n], vlc_bits[run][n]); poe(s, c < 0, 1);
            } else {
                poe(s, 1, 6); poe(s, (unsigned)run << 10 | ((unsigned)(c < 0 ? -n : n) & 0x3ff), 16);
            }
            run = 0; ++*codigos;
        }
        poe(s, 2, 2); ++*codigos;
        if (s->bits / 8 + 16 > limite) return -1;
    }
    poe(s, 0x1ff, 10);
    return *codigos > MAX_CODIGOS ? -1 : erro;
}

/* EDC e ECC do CD-ROM XA modo 2 forma 1 (ECMA-130), para o setor continuar válido em qualquer leitor. */
static uint8_t ecc_f[256], ecc_b[256]; static uint32_t edc_t[256];
static void tabelas_cd(void)
{
    for (unsigned i = 0; i < 256; i++) {
        unsigned j = (i << 1) ^ (i & 0x80 ? 0x11d : 0); uint32_t e = i;
        ecc_f[i] = (uint8_t)j; ecc_b[i ^ (j & 255)] = (uint8_t)i;
        for (int k = 0; k < 8; k++) e = (e >> 1) ^ (e & 1 ? 0xd8018001u : 0);
        edc_t[i] = e;
    }
}
static void ecc(const uint8_t *src, int maior, int menor, int mult, int inc, uint8_t *dest)
{
    int tam = maior * menor;
    for (int m = 0; m < maior; m++) {
        int i = (m >> 1) * mult + (m & 1); uint8_t a = 0, b = 0;
        for (int k = 0; k < menor; k++) {
            uint8_t t = src[i]; i += inc; if (i >= tam) i -= tam;
            a ^= t; b ^= t; a = ecc_f[a];
        }
        a = ecc_b[ecc_f[a] ^ b]; dest[m] = a; dest[m + maior] = a ^ b;
    }
}
static void fecha_setor(uint8_t *s)
{
    uint8_t cab[4]; uint32_t e = 0;
    for (int i = 16; i < 2072; i++) e = (e >> 8) ^ edc_t[(e ^ s[i]) & 255];
    for (int i = 0; i < 4; i++) s[2072 + i] = (uint8_t)(e >> (8 * i));
    memcpy(cab, s + 12, 4); memset(s + 12, 0, 4); /* na forma 1 o endereço conta como zero */
    ecc(s + 12, 86, 24, 2, 86, s + 2076);
    ecc(s + 12, 52, 43, 86, 88, s + 2248);
    memcpy(s + 12, cab, 4);
}

static void le16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned de16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void morre(const char *m) { fprintf(stderr, "ERRO: %s\n", m); exit(1); }

int main(int argc, char **argv)
{
    static uint8_t copia[POR_COPIA * SETOR], outra[POR_COPIA * SETOR], rgb[W * H * 3], teste[SETOR];
    static float f[MBS * 6][64]; static Saida atual, melhor;
    struct stat st; FILE *disco, *video; int setor = 0; double soma_q = 0; unsigned max_cod = 0;
    if (argc != 3) morre("uso: troca_abertura <copia do disco.bin> <novo.rgb 320x240 rgb24>");
    if (lstat(argv[1], &st) || !S_ISREG(st.st_mode)) morre("o disco precisa ser uma cópia comum, não um atalho");
    if (!(video = fopen(argv[2], "rb"))) morre("não abri o vídeo novo");
    fseek(video, 0, SEEK_END);
    if (ftell(video) != (long)QUADROS * W * H * 3) morre("o vídeo novo precisa ter 346 quadros de 320x240 em rgb24");
    rewind(video);
    if (!(disco = fopen(argv[1], "r+b"))) morre("não abri o disco para gravar");
    fseek(disco, (long)INICIO * SETOR, SEEK_SET);
    if (fread(copia, 1, sizeof(copia), disco) != sizeof(copia)) morre("disco curto");
    for (int c = 1; c < COPIAS; c++) { /* as 5 cópias têm de ser o mesmo vídeo, fora o cabeçalho do setor (a última tem a marca de fim) */
        if (fread(outra, 1, sizeof(outra), disco) != sizeof(outra)) morre("disco curto");
        for (int i = 0; i < POR_COPIA; i++)
            if (memcmp(copia + i * SETOR + 24, outra + i * SETOR + 24, 2048)) morre("as cópias do vídeo não são iguais: é o disco americano?");
    }
    tabelas_cd();
    for (size_t i = 0; i < sizeof(vlc_table) / sizeof(*vlc_table); i++) {
        vlc_de[vlc_table[i].run][vlc_table[i].level] = vlc_table[i].code;
        vlc_bits[vlc_table[i].run][vlc_table[i].level] = vlc_table[i].bits;
    }
    for (int u = 0; u < 8; u++) for (int x = 0; x < 8; x++)
        cosseno[u][x] = (float)(cos((2 * x + 1) * u * M_PI / 16) * (u ? 1 : M_SQRT1_2));

    for (int q0 = 1; q0 <= QUADROS; q0++) {
        int lista[40], n = 0, total = 0, melhor_q = 0, falhas = 0; double erro = -1; unsigned cod = 0;
        while (setor < POR_COPIA && n < (total ? total : 40)) {
            uint8_t *s = copia + setor * SETOR;
            if (!(s[18] & 4)) {
                if (de16(s + 24) != 0x160 || de16(s + 32) != (unsigned)q0 || de16(s + 28) != (unsigned)n) morre("setor de vídeo inesperado");
                total = (int)de16(s + 30); lista[n++] = setor;
                if (total < 1 || total > 40) morre("quadro com número de setores inesperado");
            }
            setor++;
        }
        if (!total || n != total) morre("quadro incompleto no disco");
        if (fread(rgb, 1, sizeof(rgb), video) != sizeof(rgb)) morre("vídeo curto");
        blocos(rgb, f);
        for (int q = 1; q < 64 && falhas < 3; q++) {
            int coube = 0;
            for (float corte = 0.5f; corte > 0.14f; corte -= 0.05f) {
                unsigned k; double e = codifica(f, q, corte, (size_t)total * 2016, &atual, &k);
                if (e < 0) continue;
                coube = 1;
                if (erro < 0 || e < erro) { erro = e; melhor = atual; melhor_q = q; cod = k; }
            }
            if (coube) falhas++; /* mais duas escalas depois da primeira que coube: dali em diante só piora */
        }
        if (erro < 0) morre("um quadro não coube");
        soma_q += melhor_q; if (cod > max_cod) max_cod = cod;

        static uint8_t dados[40 * 2016]; size_t palavras = (melhor.bits + 15) / 16, bytes = 8 + palavras * 2;
        bytes = (bytes + 3) & ~(size_t)3;
        memset(dados, 0, sizeof(dados));
        le16(dados, (cod / 2 + 32) & ~31u); le16(dados + 2, 0x3800); le16(dados + 4, (unsigned)melhor_q); le16(dados + 6, 2);
        for (size_t i = 0; i < palavras; i++) le16(dados + 8 + i * 2, melhor.w[i]);
        for (int i = 0; i < total; i++) {
            uint8_t *s = copia + lista[i] * SETOR;
            le16(s + 24 + 12, (unsigned)bytes & 0xffff); le16(s + 24 + 14, (unsigned)(bytes >> 16));
            memcpy(s + 24 + 20, dados, 8);
            memcpy(s + 24 + 32, dados + i * 2016, 2016);
        }
    }
    /* Confere a conta do EDC/ECC num setor original antes de gravar qualquer coisa. */
    memcpy(teste, outra, SETOR); fecha_setor(teste);
    if (memcmp(teste, outra, SETOR)) morre("a conta do EDC/ECC não bate com a do disco");
    for (int c = 0; c < COPIAS; c++) {
        fseek(disco, (long)(INICIO + c * POR_COPIA) * SETOR, SEEK_SET);
        if (fread(outra, 1, sizeof(outra), disco) != sizeof(outra)) morre("leitura falhou");
        for (int i = 0; i < POR_COPIA; i++) {
            uint8_t *s = outra + i * SETOR;
            if (s[18] & 4) continue; /* áudio: intocado */
            memcpy(s + 24, copia + i * SETOR + 24, 2048); fecha_setor(s);
        }
        fseek(disco, (long)(INICIO + c * POR_COPIA) * SETOR, SEEK_SET);
        if (fwrite(outra, 1, sizeof(outra), disco) != sizeof(outra)) morre("gravação falhou");
    }
    if (fclose(disco)) morre("gravação falhou ao fechar");
    printf("ok: %d quadros, escala média %.2f, até %u códigos por quadro\n", QUADROS, soma_q / QUADROS, max_cod);
    return 0;
}
