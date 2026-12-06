/* Cópia de ps2-port-kit/include/kit/teste_video.h (kit 0.17.0, uso interno da Retrogames).
 * Este port ainda não usa o kit: quando migrar, trocar por #include "kit/teste_video.h". */
/* kit/teste_video.h — modos de vídeo padrão dos testes na bancada (kit 0.17.0, 04/12/2026).
 *
 * Decisão do Guilherme (04/12/2026), para todos os ports: o teste roda em
 *   480p 4:3  e  480p 16:9   (com fotos da captura)
 *   240p 4:3                 (só pelo log: a captura UGREEN da bancada não sincroniza 240p)
 *   480i 4:3                 (só para FOTOGRAFAR o que o 240p desenha: mesmo tempo de quadro, 224 linhas)
 * O 16:9 só existe no 480p (kit 0.9.6), então não há 240p 16:9.
 *
 * Como o port usa: o ELF de TESTE é compilado com -DKIT_TESTE_VIDEO=<n> (um dos KIT_TV_* abaixo; o script
 * ferramentas/bancada/matriz_video.sh passa o número em $KIT_TESTE_VIDEO para o script de compilar do port).
 * No começo, antes de abrir o vídeo, o port chama kit_teste_video(&video, &tela, &entrelacado):
 *   - sem -DKIT_TESTE_VIDEO devolve 0, não mexe em video/tela e só zera "entrelacado" (ELF de verdade igual);
 *   - com ele, troca as escolhas salvas pelo modo do teste e devolve 1: o port então NÃO pede confirmação
 *     ("a imagem apareceu?") e NÃO grava os ajustes (o save do cartão da bancada fica como está);
 *   - "video" usa os números do kit/ajustes.h (0 = 240p, 1 = 480p); "tela" 0 = 4:3, 1 = 16:9;
 *     "entrelacado" = 1 só no 480i (o port abre o NTSC entrelaçado em vez do 240p).
 * E escreve no log a linha de kit_teste_video_nome(), para o script e quem lê o log saberem o modo. */
#ifndef KIT_TESTE_VIDEO_H
#define KIT_TESTE_VIDEO_H

enum {
  KIT_TV_480P_43 = 0,
  KIT_TV_480P_169 = 1,
  KIT_TV_240P_43 = 2,
  KIT_TV_480I_43 = 3,
  KIT_TV_QUANTOS
};

/* nome curto do modo (o mesmo que o matriz_video.sh usa): "480p43", "480p169", "240p43", "480i43" */
static inline const char *kit_teste_video_nome(int modo) {
  static const char *const n[KIT_TV_QUANTOS] = {"480p43", "480p169", "240p43", "480i43"};
  return modo >= 0 && modo < KIT_TV_QUANTOS ? n[modo] : "?";
}

/* traduz um modo de teste para as escolhas do port (video: 0 = 240p, 1 = 480p; tela: 0 = 4:3, 1 = 16:9) */
static inline void kit_teste_video_modo(int modo, int *video, int *tela, int *entrelacado) {
  *video = (modo == KIT_TV_480P_43 || modo == KIT_TV_480P_169) ? 1 : 0;
  *tela = modo == KIT_TV_480P_169 ? 1 : 0;
  *entrelacado = modo == KIT_TV_480I_43 ? 1 : 0;
}

#ifdef KIT_TESTE_VIDEO
#if KIT_TESTE_VIDEO < 0 || KIT_TESTE_VIDEO >= 4
#error "KIT_TESTE_VIDEO: use 0 (480p 4:3), 1 (480p 16:9), 2 (240p 4:3) ou 3 (480i 4:3)"
#endif
#define KIT_TESTE_VIDEO_ATIVO 1
/* o #if acima vê nome de enum como 0: esta conferência pega -DKIT_TESTE_VIDEO=KIT_TV_QUANTOS e afins */
#ifdef __cplusplus
static_assert((KIT_TESTE_VIDEO) >= 0 && (KIT_TESTE_VIDEO) < KIT_TV_QUANTOS, "KIT_TESTE_VIDEO: use 0, 1, 2 ou 3");
#else
_Static_assert((KIT_TESTE_VIDEO) >= 0 && (KIT_TESTE_VIDEO) < KIT_TV_QUANTOS, "KIT_TESTE_VIDEO: use 0, 1, 2 ou 3");
#endif
#else
#define KIT_TESTE_VIDEO_ATIVO 0
#endif

/* 1 = ELF de teste: as escolhas foram trocadas pelo modo do teste (não confirmar, não gravar); 0 = ELF normal */
static inline int kit_teste_video(int *video, int *tela, int *entrelacado) {
#ifdef KIT_TESTE_VIDEO
  kit_teste_video_modo(KIT_TESTE_VIDEO, video, tela, entrelacado);
  return 1;
#else
  (void)video; (void)tela;
  *entrelacado = 0;
  return 0;
#endif
}

#endif
