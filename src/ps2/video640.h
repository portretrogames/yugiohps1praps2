/* video640.h: o vídeo de abertura em 640x480 (MPEG-2 pelo IPU) dentro dos setores do MOVIE.STR.
 * O disco original não tem a marca e segue pelo MDEC de sempre (src/pc/sdk/libpress.c). */
#ifndef VIDEO640_H
#define VIDEO640_H
#include <stdint.h>

/* O começo dos dados de cada quadro do STR (tools/ps2/abertura/troca_abertura640.c). Os 12 primeiros
 * bytes são um quadro vazio válido para o MDEC; depois dos 40, `bytes` do fluxo MPEG-2. */
#define V640_MAGICA 0x30343659u /* "Y640" */
#define V640_CAB 40
typedef struct Video640Cab {
    uint8_t mdec[12];
    uint32_t magica;
    uint32_t quadro;   /* de 1 em diante, como no STR */
    uint32_t pos;      /* onde o pedaço começa no fluxo */
    uint32_t bytes;
    uint32_t precisa;  /* até onde o fluxo precisa ter chegado para as imagens deste quadro saírem */
    uint32_t gop;      /* baixo: onde começa um grupo de quadros neste pedaço (0xFFFF: não há); alto: a imagem dele */
    uint32_t imagens;  /* por quadro do STR: 2 no vídeo a 30 q/s; 0 ou 1 no vídeo a 15 */
} Video640Cab;

void Video640_Pedaco(const void *dados, unsigned tamanho); /* um quadro do STR chegou inteiro (libds.c) */
int Video640_Decodifica(const void *dados);                /* 1: o quadro é do 640x480 (DecDCTvlc2) */
int Video640_Ativo(void);                                  /* há um vídeo 640x480 em curso */
int Video640_Nova(void);                                   /* 1 uma vez por imagem nova */
int Video640_Trinta(void);                                 /* o vídeo é de 30 q/s */
int Video640_Meio(void);                                   /* 1: a imagem do meio (30 q/s) espera ir para a tela */
void Video640_MeioFoi(void);
void *Video640_Cadeia(unsigned bp, int *qwords);           /* a cadeia de DMA que leva a imagem ao GS */
void Video640_Fim(void);
#endif
