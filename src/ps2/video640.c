/* video640.c: a abertura em 640x480, MPEG-2 decodificado pelo IPU (libmpeg do PS2SDK).
 *
 * O fluxo vem repartido nos quadros do STR, no mesmo ritmo de leitura do original (libds.c entrega cada
 * pedaço). Os pedaços vão para um anel; o IPU lê dele por DMA. Cada quadro do jogo pede a imagem do mesmo
 * número: se o jogo pulou quadros, os do meio são decodificados também (os quadros P dependem deles).
 * No vídeo a 30 q/s cada quadro do STR traz duas imagens: a primeira sai com o quadro do jogo; a segunda é
 * decodificada enquanto o jogo espera o disco e vai para a tela 2 VBlanks depois (GsGpu_VideoMeio).
 * Um pedaço perdido para o vídeo na última imagem até o próximo grupo de quadros (1 s no máximo).
 *
 * A libmpeg usa o scratchpad do EE (0x70000000) e os canais 3, 4, 8 e 9 do DMA: nada mais no port os usa. */
#include <dma_tags.h>
#include <gif_tags.h>
#include <gs_gp.h>
#include <gs_psm.h>
#include <kernel.h>
#include <libmpeg.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "video640.h"

#define LARG 640
#define ALT 480
#define MBS ((LARG / 16) * (ALT / 16))
#define ANEL (304u * 1024u) /* múltiplo de BLOCO; a ferramenta adianta no máximo 140 KB, e a fila do jogo tem 8 quadros */
#define BLOCO 2048u
#define GUARDA 256u         /* a libmpeg devolve ao IPU até 10 qwords de antes do endereço do DMA (_ipu_resume) */
#define IMAGEM_BYTES (MBS * 1024u)
#define CADEIA_QW (4 + MBS * 6 + 1)
/* O que a libmpeg pede (_init_seq): 3 quadros de (linhas + 1) macroblocos + 1, e a tabela de posições. */
#define LIBMPEG_BYTES (3u * ((LARG / 16) * (ALT / 16 + 1) + 1) * 384u + MBS * 2u + 256u)

#define D4_CHCR ((volatile uint32_t *)0x1000B400)
#define D4_MADR ((volatile uint32_t *)0x1000B410)
#define D4_QWC ((volatile uint32_t *)0x1000B420)

static uint8_t *anel_mem, *anel, *imagem; /* no rascunho dos menus (Ps2_RascunhoDosMenus) */
static qword_t *cadeia;
static void *reserva; /* segura a memória da libmpeg até a hora: ela não confere a alocação dela */
static int cadeia_qw;
static int ativo, mpeg_on, nova, falhou;
static uint32_t base, chegou, lido; /* posições no fluxo; o anel guarda (posição - base) % ANEL */
static uint32_t saiu;               /* o número da última imagem pronta */
static uint32_t primeiro;           /* a imagem que sai primeiro deste começo */
static s64 pts_atual;
static int trinta;
static uint32_t meio;               /* o número da imagem do meio que falta decodificar; 0: nenhuma */
static int meio_pronta;             /* ela está em `imagem`, à espera da tela */
static unsigned perdas, feitos, pior_us, meios, meios_pulados;

static unsigned agora_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)(t.tv_sec * 1000000 + t.tv_nsec / 1000);
}

static int manda_ipu(void *u)
{
    (void)u;
    int espera = 100000;
    if (chegou - lido < BLOCO) return 0;
    while ((*D4_CHCR & 0x100) && --espera) {} /* o QWC já chegou a 0: falta só o canal fechar */
    if (!espera) return 0;
    *D4_MADR = (uint32_t)(uintptr_t)(anel + (lido - base) % ANEL);
    *D4_QWC = BLOCO / 16;
    *D4_CHCR = 0x101;
    lido += BLOCO;
    return 1;
}

static void *comeca_seq(void *u, MPEGSequenceInfo *si)
{
    (void)u; (void)si;
    return imagem;
}

static void para_mpeg(void)
{
    if (mpeg_on) MPEG_Destroy();
    mpeg_on = 0;
}

static int reserva_mpeg(void)
{
    if (!reserva) reserva = malloc(LIBMPEG_BYTES);
    if (!reserva && !falhou) printf("ps2: video640: sem memoria para o decodificador (%u bytes)\n", LIBMPEG_BYTES);
    falhou = !reserva;
    return !!reserva;
}

static void libera(void)
{
    para_mpeg();
    free(reserva);
    reserva = NULL;
    ativo = nova = meio_pronta = 0;
    meio = 0;
}

/* A cadeia leva os blocos de 16x16 que o IPU escreve; só o endereço de destino muda (Video640_Cadeia). */
static void monta_cadeia(void)
{
    qword_t *q = cadeia;
    uint8_t *img = imagem;
    int x, y;
    DMATAG_CNT(q, 3, 0, 0, 0); q++;
    PACK_GIFTAG(q, GIF_SET_TAG(2, 0, 0, 0, 0, 1), GIF_REG_AD); q++;
    PACK_GIFTAG(q, GS_SET_TRXREG(16, 16), GS_REG_TRXREG); q++;
    q++; /* o BITBLTBUF */
    for (y = 0; y < ALT; y += 16)
        for (x = 0; x < LARG; x += 16, img += 1024) {
            DMATAG_CNT(q, 4, 0, 0, 0); q++;
            PACK_GIFTAG(q, GIF_SET_TAG(2, 0, 0, 0, 0, 1), GIF_REG_AD); q++;
            PACK_GIFTAG(q, GS_SET_TRXPOS(0, 0, x, y, 0), GS_REG_TRXPOS); q++;
            PACK_GIFTAG(q, GS_SET_TRXDIR(0), GS_REG_TRXDIR); q++;
            PACK_GIFTAG(q, GIF_SET_TAG(64, 1, 0, 0, 2, 0), 0); q++;
            DMATAG_REF(q, 64, (uint32_t)(uintptr_t)img, 0, 0, 0); q++;
        }
    DMATAG_END(q, 0, 0, 0, 0); q++;
    cadeia_qw = (int)(q - cadeia);
}

static int prepara(void)
{
    extern void *Ps2_RascunhoDosMenus(size_t *bytes); /* platform_ps2.c */
    size_t tem;
    para_mpeg();
    if (!reserva_mpeg()) { /* a abertura toca com a tela preta */
        libera();
        return 0;
    }
    if (!ativo) {
        imagem = Ps2_RascunhoDosMenus(&tem);
        anel_mem = imagem + IMAGEM_BYTES;
        anel = anel_mem + GUARDA;
        cadeia = (qword_t *)(anel + ANEL);
        if ((uint8_t *)(cadeia + CADEIA_QW) > imagem + tem) return 0;
        memset(imagem, 0, IMAGEM_BYTES);
        monta_cadeia();
        SyncDCache(imagem, imagem + tem);
    }
    return 1;
}

static void guarda_bytes(const uint8_t *de, uint32_t n)
{
    while (n) {
        uint32_t em = (chegou - base) % ANEL, parte = ANEL - em < n ? ANEL - em : n;
        memcpy(anel + em, de, parte);
        SyncDCache(anel + em, anel + em + parte);
        if (em + parte == ANEL) {
            memcpy(anel_mem, anel + ANEL - GUARDA, GUARDA);
            SyncDCache(anel_mem, anel_mem + GUARDA);
        }
        de += parte; n -= parte; chegou += parte;
    }
}

void Video640_Pedaco(const void *dados, unsigned tamanho)
{
    Video640Cab c;
    const uint8_t *corpo = (const uint8_t *)dados + V640_CAB;
    uint32_t em;
    if (tamanho < V640_CAB) return;
    memcpy(&c, dados, sizeof(c));
    if (c.magica != V640_MAGICA || c.bytes > tamanho - V640_CAB) return;
    if (c.quadro == 1) { /* o vídeo começa (ou recomeça) */
        if (!prepara()) return;
        ativo = 1; nova = meio_pronta = 0; meio = 0;
        perdas = feitos = pior_us = meios = meios_pulados = 0;
    } else if (!ativo) {
        return;
    } else if (mpeg_on) {
        if (c.pos + c.bytes <= chegou) return; /* releitura */
        if (c.pos == chegou && chegou + c.bytes - lido <= ANEL - 2 * BLOCO) {
            guarda_bytes(corpo, c.bytes);
            return;
        }
        perdas++;
        para_mpeg();
    }
    if (!reserva_mpeg()) return;
    /* Começo, ou volta depois de uma perda: só num grupo de quadros. */
    em = c.gop & 0xFFFF;
    if (em >= c.bytes) return;
    meio = 0;
    base = chegou = lido = c.pos + em;
    primeiro = c.gop >> 16;
    saiu = primeiro - 1;
    *D4_CHCR = 0;
    MPEG_Initialize(manda_ipu, NULL, comeca_seq, NULL, &pts_atual);
    mpeg_on = 1;
    guarda_bytes(corpo + em, c.bytes - em);
}

/* A próxima imagem do fluxo. */
static int decodifica_uma(void)
{
    extern unsigned long long Ps2_MdecUs;
    void Ps2_PumpAudio(void);
    s64 pts;
    unsigned t = agora_us();
    free(reserva); /* o primeiro quadro: a libmpeg aloca agora */
    reserva = NULL;
    if (!MPEG_Picture(imagem, &pts)) { /* dado ruim: espera o próximo grupo */
        perdas++;
        para_mpeg();
        return 0;
    }
    t = agora_us() - t;
    Ps2_MdecUs += t;
    if (t > pior_us) pior_us = t;
    feitos++;
    saiu++;
    Ps2_PumpAudio();
    return 1;
}

int Video640_Decodifica(const void *dados)
{
    Video640Cab c;
    uint32_t alvo;
    memcpy(&c, dados, sizeof(c));
    if (c.magica != V640_MAGICA) return 0;
    trinta = c.imagens == 2;
    alvo = trinta ? c.quadro * 2 - 1 : c.quadro;
    if (meio || meio_pronta) meios_pulados++; /* o quadro seguinte já chegou: a do meio perdeu a vez */
    meio = 0;
    meio_pronta = 0;
    while (mpeg_on && saiu < alvo && (int32_t)(chegou - c.precisa) >= 0) {
        if (!decodifica_uma()) break;
        nova = 1;
    }
    if (trinta && nova && saiu == alvo) meio = alvo + 1;
    return 1;
}

int Video640_Trinta(void) { return trinta; }

int Video640_Meio(void)
{
    if (nova) return 0; /* a primeira do par ainda está em `imagem` */
    if (meio && mpeg_on && saiu + 1 == meio) {
        meio_pronta = decodifica_uma();
        meio = 0;
    }
    return meio_pronta;
}

void Video640_MeioFoi(void)
{
    meio_pronta = 0;
    meios++;
}

int Video640_Ativo(void) { return ativo; }

int Video640_Nova(void)
{
    int n = nova;
    nova = 0;
    return n;
}

void *Video640_Cadeia(unsigned bp, int *qwords)
{
    qword_t *q = cadeia + 3;
    PACK_GIFTAG(q, GS_SET_BITBLTBUF(0, 0, 0, bp, LARG / 64, GS_PSM_32), GS_REG_BITBLTBUF);
    SyncDCache(cadeia, cadeia + cadeia_qw);
    *qwords = cadeia_qw;
    return cadeia;
}

void Video640_Fim(void)
{
    if (!ativo) return;
    printf("ps2: video640: %u imagens, a pior levou %u us, %u perdas; do meio: %u na tela, %u puladas\n",
           feitos, pior_us, perdas, meios, meios_pulados);
    libera();
}
