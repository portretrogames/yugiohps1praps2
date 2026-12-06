/* Telas AJUSTES e "A imagem apareceu?" (ajustes.c), no visual do port de
 * Super Mario World. Quadro de 320 x 240 pontos, 0xRRGGBB. */
#ifndef MEMORIES_PS2_AJUSTES_H
#define MEMORIES_PS2_AJUSTES_H
#include <stdint.h>
#include "trapacas.h"

#define AJUSTES_W 320
#define AJUSTES_H 240

/* Modos de vídeo, na ordem do port do Mario (o arquivo guarda o número). */
enum { VIDEO_240P = 0, VIDEO_480P = 1, VIDEO_480I = 2 };
/* A Suavização saiu da tela em 20/11/2026 (pedido do usuário): o jogo fica como no PS1. */
/* O ajuste de tamanho (altura/largura) saiu em 20/11/2026: em 240p diminuir a
 * altura embaça ou corta linhas. Fica só a posição, para centralizar na TV. */
enum { AJUSTE_VIDEO, AJUSTE_TELA, AJUSTE_IDIOMA, AJUSTE_POSICAO, AJUSTE_TRAPACAS, AJUSTE_JOGAR, AJUSTE_LINHAS };
/* Tamanho da imagem na TV, largura e altura separadas: de 100% a 80%, de 2
 * em 2 (no arquivo, uma letra cada: 'a' = 100%, 'k' = 80%). */
#define AJUSTE_TAM_MIN 80
#define AJUSTE_TAM_PASSO 2
/* Posição: de 2 em 2 pontos/linhas, de -16 a 16 (no arquivo, uma letra cada:
 * 'A' = -16, 'I' = 0, 'Q' = 16). */
#define AJUSTE_POS_PASSO 2
#define AJUSTE_POS_MAX 16

typedef struct {
    int linha;            /* AJUSTE_* marcada */
    int video, tela, suave;
    int idioma;           /* 0 português, 1 English (o original) */
    int sem_traducao;     /* falta o languages/pt-br.txt: só o inglês */
    int segundos;         /* contagem para começar sozinho; -1 sem contagem */
    const char *aviso;    /* em laranja, por exemplo "A TV não mostrou o 480p" */
    const char *situacao; /* em cinza: onde ficam os saves */
    int largura, altura;  /* tamanho na TV, % */
    int ajustando;        /* no modo de ajuste (setas nas bordas) */
    int movendo;          /* no ajuste: as setas movem a imagem (Quadrado alterna) */
    int pos_x, pos_y;     /* posição na TV */
    int trapacas;         /* quantas ligadas */
} Ajustes;

/* O tema (kit 0.21.0): artes de cartas no fundo, a fonte do jogo, as caixas
 * de pedra e a carta girando, lidos do disco do jogador (tema_disco.h).
 * NULL volta o fundo azul com estrelas e a fonte 8x8. O TemaDisco é do
 * chamador e precisa durar enquanto as telas forem desenhadas. */
#include "tema_disco.h"
void ajustes_tema(const TemaDisco *t);
/* A transição em círculo entre as telas: fora do raio (pontos, do centro), preto. */
void ajustes_iris(uint32_t *destino, int raio);
/* A abertura com o tema (intro_ps2.c, no mesmo quadro de 320 x 240): 1 = há tema. */
int ajustes_com_tema(void);
void ajustes_titulo(uint32_t *destino, const unsigned char *letras, const char *versao, int frame);
/* qr: n linhas de n caracteres '0'/'1', cada uma seguida de um '\0' (intro_qr.h). */
void ajustes_apoio(uint32_t *destino, const unsigned char *letras, int frame, int pode_seguir, const char *qr, int n);

void ajustes_desenha(uint32_t *destino, const unsigned char *letras, const Ajustes *a, int frame);
/* A lista das trapaças: `cursor` a marcada, `codigos` quantas vieram do
 * TRAPACAS.TXT (-1: o arquivo não foi achado). */
void ajustes_trapacas(uint32_t *destino, const unsigned char *letras, const Trapacas *t, int cursor, int codigos,
                      int frame);
void ajustes_confirma(uint32_t *destino, const unsigned char *letras, int video, int segundos, int frame);
void ajustes_carregando(uint32_t *destino, const unsigned char *letras, int frame);
#endif
