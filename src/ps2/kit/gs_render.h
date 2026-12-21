// SPDX-License-Identifier: MIT
/*
 * gs_render.h — desenha os comandos da GPU do PS1 no GS do PS2.
 *
 * A VRAM do PS1 (1024x512, 16 bits) vive na memória do GS como um buffer
 * PSMCT16; os comandos do PS1 desenham direto nele (contexto 2 do GS).
 * - texturas de 15 bits: lidas da própria VRAM no GS;
 * - texturas de 4/8 bits: os índices vão para um cache (PSMT4/PSMT8) e a
 *   CLUT é lida da VRAM no GS pelo modo CSM2;
 * - transparência: ALPHA/PABE/TEXA; máscara: FBA/DATE; corte: SCISSOR.
 * A cópia de RAM da VRAM (sombra) continua em gpu.c para uploads, cópias
 * e leituras; a rasterização em software não é usada quando o GS está ativo.
 */
#ifndef PS2_GS_RENDER_H
#define PS2_GS_RENDER_H

#include <stdint.h>

typedef struct { int x, y, u, v, r, g, b; } GsrVertice;
typedef struct { uint32_t modo, janela, area_ini, area_fim, mascara; } GsrEstado;

/* vram_bytes/livre: memória do GS já reservada pelo chamador */
int  gsr_init(uint32_t vram_bytes, uint32_t cache_bytes, unsigned slots);
extern int g_gsr_ativo;

void gsr_poligono(const GsrEstado *e, const GsrVertice *v, int n, unsigned op, uint32_t clut);
/* V29: direto do pacote GP0 (sem montar vértices intermediários) */
void gsr_poligono_pk(const GsrEstado *e, const uint32_t *pk, unsigned op, uint32_t clut, int ox, int oy);
void gsr_sprite(const GsrEstado *e, const GsrVertice *a, int w, int h, unsigned op, uint32_t clut);
void gsr_linha(const GsrEstado *e, const GsrVertice *a, const GsrVertice *b, unsigned op);
void gsr_preencher(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t cor);
/* 1 se a área toca blocos da VRAM já usados como textura de 4/8 bits */
int  gsr_area_com_textura(unsigned x, unsigned y, unsigned w, unsigned h);
void gsr_copiar(unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned w, unsigned h);
/* Envia ao GS um retângulo da VRAM-sombra (depois de um upload da CPU). */
void gsr_enviar(const uint16_t *sombra, unsigned x, unsigned y, unsigned w, unsigned h);
/* 0.37.0: como gsr_enviar, mas junta as áreas e só envia antes do próximo comando ao GS (vídeo de 24 bits) */
void gsr_enviar_adiado(const uint16_t *sombra, unsigned x, unsigned y, unsigned w, unsigned h);
void gsr_descarregar_adiado(void);
void gsr_definir_sombra(const uint16_t *sombra);
void gsr_exibir(uint32_t tela_bytes, unsigned tela_fbw, unsigned tela_psm, unsigned tela_w, unsigned tela_h,
                unsigned x, unsigned y, unsigned w, unsigned h);
/* 0.36.0: com a imagem a partir da coluna tela_x (16:9 no 480p) */
void gsr_exibir_em(uint32_t tela_bytes, unsigned tela_fbw, unsigned tela_psm, unsigned tela_x, unsigned tela_w,
                   unsigned tela_h, unsigned x, unsigned y, unsigned w, unsigned h);
/* 0.44.0: 16:9 largo (o 3D até as bordas da tela larga, como no port do Yu-Gi-Oh). Cede fatias do cache de
 * texturas; 0 se não houver. Escolha de cada port: jogo que descarta o que sai do 4:3 deixa os lados vazios. */
int  gsr_largo(int ligado);
int  gsr_largo_ligado(void);
/* 0.46.0: a imagem larga da área de desenho em (x, y) de largura w (e >= h linhas), para o port que liga o
 * PCRTC direto nela: fbp em páginas de 8 KB, fbw em 64 px, margem de cada lado. 0 se não houver. */
int  gsr_largo_imagem(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t *fbp, unsigned *fbw, unsigned *margem);
/* 0.45.0: bancos de textura do port ("VRAMs" extras na RAM que um desenho pode ler no lugar da VRAM). Reservar
 * logo depois do gsr_init (antes do gsr_largo); gsr_banco vale para os desenhos seguintes (id 0 = a VRAM). */
int  gsr_bancos_reservar(void);
void gsr_banco(int id, const uint16_t *pixels, unsigned geracao);
/* 0.47.0: leitura de volta. gsr_gs_mais_novo: o GS desenhou ali depois da última cópia da CPU (a sombra está
 * velha). gsr_ler: w x h pixels de 16 bits (CT16) de (x, y) do buffer em `bytes` com largura fbw (em 64 px) para
 * `saida` (alinhada em 16 bytes, w * h * 2 múltiplo de 16); 1 se leu. gsr_ler_vram: da VRAM do PS1. */
int  gsr_gs_mais_novo(unsigned x, unsigned y, unsigned w, unsigned h);
int  gsr_ler(uint32_t bytes, unsigned fbw, unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *saida);
int  gsr_ler_vram(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *saida);
void gsr_autoteste(void);                /* boot: caminho direto x antigo dos polígonos */
void gsr_flush(void);            /* manda o que estiver na fila */
void gsr_estado_perdido(void);   /* outro código (gsKit) mexeu nos registradores */

#endif
