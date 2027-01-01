/* O desenho do ps2-port-kit (kit/gs_render.c, de kit/comum do ps2-port-kit, MIT). Fila de 256 KB: o port tem
 * pouca RAM livre. */
#define GSR_FILA_QW 8192u
#include "kit/gs_render.c"

/* O vídeo em 640x480 (gs_gpu.c) escreve por cima do cache de texturas: esquece o que o kit tinha lá (e nas
 * imagens largas e bancos), sem mexer na divisão da memória nem na VRAM do PS1. */
void gsr_cache_perdido(void)
{
    unsigned i;
    cp_limpar(meias, 0, n_fatias * 2u);
    for (i = 0; i < LARGO_ALVOS; i++) alvos[i].usado = 0;
    b15_id = bclut_id = -1;
    ultima_fatia = NULL;
    chave_valida = 0;
    c_validos = 0;
    textura_versao++;
}
