/* troca_abertura640.c - põe a abertura em 640x480 (MPEG-2) numa CÓPIA do disco (.bin 2352) do jogador.
 *
 *   cc -O2 -o /tmp/troca_abertura640 tools/ps2/abertura/troca_abertura640.c
 *   /tmp/troca_abertura640 <copia.bin> novo.m2v
 *
 * novo.m2v: MPEG-2 progressivo 640x480, só quadros I e P, grupos fechados com cabeçalho de sequência em cada
 * um. 693 quadros: 30 q/s, dois por quadro do original. 347: 15 q/s, um por quadro. Nos dois casos o último é
 * repetido, porque o decodificador entrega cada quadro quando o seguinte chega. Como gerar: tools/ps2/abertura/LEIA-ME.md.
 * O fluxo é repartido nos mesmos setores dos quadros do original (src/ps2/video640.h); a leitura, o ritmo e o
 * áudio XA não mudam. Só o port com o video640.c mostra a imagem (num mais antigo, a abertura toca sem ela).
 * NUNCA rode na cópia única do jogo: o programa recusa o arquivo se ele for um atalho. */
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
#define CAB 40               /* V640_CAB */
#define MAGICA 0x30343659u   /* V640_MAGICA */
#define ADIANTE (140 * 1024) /* quanto o fluxo pode chegar antes da hora (o anel do port tem 304 KB) */
#define MARGEM 4608          /* o IPU lê em blocos de 2048 e adianta a leitura: dois blocos e a fila dele */
#define MAX_FLUXO (8 << 20)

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
static void le32(uint8_t *p, uint32_t v) { le16(p, v & 0xffff); le16(p + 2, v >> 16); }
static unsigned de16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void morre(const char *m) { fprintf(stderr, "ERRO: %s\n", m); exit(1); }

int main(int argc, char **argv)
{
    static uint8_t copia[POR_COPIA * SETOR], outra[POR_COPIA * SETOR], teste[SETOR], fluxo[MAX_FLUXO + 65536];
    static uint32_t grupo[QUADROS * 2 + 2], fim[QUADROS * 2 + 2]; /* por imagem: onde começa o grupo que ele abre; onde acaba */
    struct stat st; FILE *disco, *video; size_t tam; uint32_t pos = 0, seq = UINT32_MAX, folga = UINT32_MAX;
    int n = 0, setor = 0, m; /* m: imagens por quadro do original */
    if (argc != 3) morre("uso: troca_abertura640 <copia do disco.bin> <novo.m2v>");
    if (lstat(argv[1], &st) || !S_ISREG(st.st_mode)) morre("o disco precisa ser uma cópia comum, não um atalho");
    if (!(video = fopen(argv[2], "rb"))) morre("não abri o vídeo novo");
    tam = fread(fluxo, 1, MAX_FLUXO, video);
    if (tam < 1000 || tam == MAX_FLUXO) morre("vídeo novo vazio ou grande demais");
    fclose(video);
    for (size_t i = 0; i + 8 < tam; i++) {
        if (fluxo[i] || fluxo[i + 1] || fluxo[i + 2] != 1) continue;
        if (fluxo[i + 3] == 0xb3) {
            if ((fluxo[i + 4] << 4 | fluxo[i + 5] >> 4) != 640 || ((fluxo[i + 5] & 15) << 8 | fluxo[i + 6]) != 480) morre("o vídeo não é 640x480");
            seq = (uint32_t)i;
        } else if (fluxo[i + 3] == 0) {
            int tipo = fluxo[i + 5] >> 3 & 7;
            if (n > QUADROS * 2) morre("quadros demais: são 347 ou 693");
            if (tipo != 1 && tipo != 2) morre("só quadros I e P");
            if (n) fim[n - 1] = seq != UINT32_MAX ? seq : (uint32_t)i;
            grupo[n] = seq;
            if (seq != UINT32_MAX && tipo != 1) morre("um grupo não começa com quadro I");
            seq = UINT32_MAX; n++;
        }
    }
    m = n == QUADROS * 2 + 1 ? 2 : 1;
    if (n != QUADROS * m + 1) morre("o vídeo precisa ter 347 (15 q/s) ou 693 quadros (30 q/s), com o último repetido");
    if (grupo[0] != 0) morre("o vídeo não começa com um cabeçalho de sequência");
    fim[QUADROS * m] = (uint32_t)tam;
    memcpy(fluxo + tam, "\0\0\1\xb7", 4); tam += 4 + MARGEM * 2; /* fim de sequência e zeros */

    if (!(disco = fopen(argv[1], "r+b"))) morre("não abri o disco para gravar");
    fseek(disco, (long)INICIO * SETOR, SEEK_SET);
    if (fread(copia, 1, sizeof(copia), disco) != sizeof(copia)) morre("disco curto");
    for (int c = 1; c < COPIAS; c++) {
        if (fread(outra, 1, sizeof(outra), disco) != sizeof(outra)) morre("disco curto");
        for (int i = 0; i < POR_COPIA; i++)
            if (memcmp(copia + i * SETOR + 24, outra + i * SETOR + 24, 2048)) morre("as cópias do vídeo não são iguais: é o disco americano?");
    }
    tabelas_cd();
    memcpy(teste, outra, SETOR); fecha_setor(teste);
    if (memcmp(teste, outra, SETOR)) morre("a conta do EDC/ECC não bate com a do disco");

    for (int q = 1, g = 0; q <= QUADROS; q++) {
        static uint8_t dados[40 * 2016];
        int lista[40], k = 0, total = 0; uint32_t cabe, usado, gop = 0xffff;
        while (setor < POR_COPIA && k < (total ? total : 40)) {
            uint8_t *s = copia + setor * SETOR;
            if (!(s[18] & 4)) {
                if (de16(s + 24) != 0x160 || de16(s + 32) != (unsigned)q || de16(s + 28) != (unsigned)k) morre("setor de vídeo inesperado");
                total = (int)de16(s + 30); lista[k++] = setor;
                if (total < 1 || total > 32) morre("quadro com número de setores inesperado");
            }
            setor++;
        }
        if (!total || k != total) morre("quadro incompleto no disco");
        /* As imagens do quadro q saem quando a seguinte (índice q * m) está inteira no anel, com a margem. */
        uint32_t precisa = fim[q * m] + MARGEM, gasto = q > 1 ? fim[(q - 1) * m] : 0;
        cabe = (uint32_t)total * 2016 - CAB;
        usado = (uint32_t)tam - pos < cabe ? (uint32_t)tam - pos : cabe;
        if (pos + usado > gasto + ADIANTE) usado = gasto + ADIANTE > pos ? gasto + ADIANTE - pos : 0;
        if (pos + usado < precisa) { fprintf(stderr, "ERRO: o quadro %d precisa de %u bytes e só chegaram %u: baixe a taxa\n", q, precisa, pos + usado); return 1; }
        if (pos + usado - precisa < folga) folga = pos + usado - precisa;
        while (g <= QUADROS * m && (grupo[g] == UINT32_MAX || grupo[g] < pos)) g++;
        if (g <= QUADROS * m && grupo[g] < pos + usado) gop = (grupo[g] - pos) | (uint32_t)(g + 1) << 16;
        memset(dados, 0, sizeof(dados));
        le16(dados, 32); le16(dados + 2, 0x3800); le16(dados + 4, 1); le16(dados + 6, 2); le16(dados + 8, 0x7fc0); /* MDEC: quadro vazio */
        le32(dados + 12, MAGICA); le32(dados + 16, (uint32_t)q); le32(dados + 20, pos); le32(dados + 24, usado);
        le32(dados + 28, precisa); le32(dados + 32, gop); le32(dados + 36, (uint32_t)m);
        memcpy(dados + CAB, fluxo + pos, usado);
        pos += usado;
        for (int i = 0; i < total; i++) {
            uint8_t *s = copia + lista[i] * SETOR;
            le32(s + 24 + 12, (uint32_t)total * 2016);
            memcpy(s + 24 + 20, dados, 8);
            memcpy(s + 24 + 32, dados + i * 2016, 2016);
        }
    }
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
    printf("ok: %d imagens, %d q/s, %u bytes de vídeo, menor folga %u bytes\n", QUADROS * m, 15 * m, (unsigned)fim[QUADROS * m], (unsigned)folga);
    return 0;
}
