// SPDX-License-Identifier: MIT
/* pcrtc.h — o registrador DISPLAY do PCRTC do PS2 (kit/comum, 0.48.0).
 *
 * Os números testados no console (vindos do port do Yu-Gi-Oh): 480p com 1440 pontos por linha a partir do
 * ponto 232 e da linha 35; NTSC com 2560 pontos a partir de 652, a partir da linha 26 com o quadro de 240
 * linhas subindo as 16 que passam de 224 (a TV cortava embaixo); no 480i com um quadro de h linhas (campo)
 * cada linha vale duas (MAGV 1) e começa na linha 50 (em linhas de quadro). Só a conta, sem gsKit nem
 * libgraph: serve para a tela do kit (tela_gs.c) e para o port que liga o PCRTC direto num buffer.
 *
 * p480: 480p (senão NTSC). entrelacado: 480i com o quadro de h linhas. w, h: pontos e linhas do quadro.
 * dobra: 480p com o quadro de 240 linhas (cada linha vale duas). dx_vck, dy_linhas: a posição na TV (pontos
 * do PCRTC e linhas da TV). A largura na TV é a da imagem ampliada (magh * w), não a do modo inteiro: senão
 * o PCRTC lê pontos além do quadro (lixo à direita). */
#ifndef KIT_PCRTC_H
#define KIT_PCRTC_H

#include <stdint.h>

static inline uint64_t pcrtc_display(int p480, int entrelacado, unsigned w, unsigned h, int dobra, int dx_vck,
                                     int dy_linhas)
{
    uint64_t dx, dy, magh, magv = 0, dh = h, sobe = h > 224u ? (h - 224u) / 2u : 0u;
    if (p480) {
        magh = 1440u / w;
        dx = 232u + (1440u - magh * w) / 2u;
        dy = 35u;
        if (dobra) magv = 1u, dh = 2u * (uint64_t)h;
    } else {
        magh = 2560u / w;
        dx = 652u;
        if (entrelacado) {
            dy = 50u - 2u * sobe;
            magv = 1u;
            dh = 2u * (uint64_t)h;
        } else {
            dy = 26u - sobe;
        }
    }
    dx = (uint64_t)((int)dx + dx_vck);
    dy = (uint64_t)((int)dy + dy_linhas);
    return dx | (dy << 12) | ((magh - 1u) << 23) | (magv << 27) | ((magh * w - 1u) << 32) | ((dh - 1u) << 44);
}

#endif
