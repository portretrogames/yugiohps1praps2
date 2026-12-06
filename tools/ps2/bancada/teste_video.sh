#!/bin/bash
# Teste do port na bancada num modo de vídeo do kit 0.17.0 (rodar dentro de Codigo/).
# Normalmente chamado pelo matriz_video.sh do kit, que roda os 4 modos:
#   ../../../ps2-port-kit/ferramentas/bancada/matriz_video.sh -- tools/ps2/bancada/teste_video.sh
# Sozinho: KIT_TESTE_VIDEO=0 KIT_TESTE_VIDEO_NOME=480p43 KIT_SEM_FOTO=0 tools/ps2/bancada/teste_video.sh
#
# 1. Compila o ELF de teste (KIT_TESTE_VIDEO no ambiente -> -DKIT_TESTE_VIDEO no platform_ps2.c) sem
#    tocar no release/ e o põe em Codigo/YFM_TESTE.ELF, ao lado da imagem do jogo.
# 2. rgforge console --pasta (trava da bancada, PS2LINK, foto, ps2ctl off no fim).
# 3. Confere o log: a linha do modo, quadros/s do jogo e do vídeo, nenhum erro do port.
#    No 240p (KIT_SEM_FOTO=1) a captura não sincroniza: vale só o log.
# Resultados: ../ELF OU ISO TESTE/resultados/bancada/video/<data>/<modo>/ (tela.jpg, tela.log, resumo.txt).
# BOTOES no ambiente troca a sequência do controle (padrão: chega ao menu da tela-título).
set -uo pipefail
: "${KIT_TESTE_VIDEO:?rode pelo matriz_video.sh ou defina KIT_TESTE_VIDEO (0..3)}"
NOME="${KIT_TESTE_VIDEO_NOME:-modo$KIT_TESTE_VIDEO}"
SEM_FOTO="${KIT_SEM_FOTO:-0}"
[ -f build.sh ] && [ -f ps2/build_ps2.py ] || { echo "ERRO: rode dentro de Codigo/"; exit 2; }
ls ./*.bin >/dev/null 2>&1 || { echo "ERRO: falta a imagem do jogo (.bin) em Codigo/"; exit 2; }
export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}"
export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"

DATA="${TESTE_VIDEO_DATA:-$(date +%Y-%m-%d_%H%M)}"
OUT="$(realpath -m "../ELF OU ISO TESTE/resultados/bancada/video/$DATA/$NOME")"
mkdir -p "$OUT"
trap 'rm -f YFM_TESTE.ELF' EXIT

echo "--- compilando o ELF de teste ($NOME)"
python3 ps2/build_ps2.py -j "${JOBS:-8}" > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 2; }
cp tmp/ps2/YFM_PS2.ELF YFM_TESTE.ELF

# Abertura, vídeo e tela-título; START pula o vídeo; START no título abre o menu.
BOTOES="${BOTOES:-WAIT:25000 START WAIT:6000 START WAIT:6000 START WAIT:4000}"
rgforge console YFM_TESTE.ELF --pasta --seg "${SEG:-8}" --botoes "$BOTOES" --saida "$OUT/tela.jpg"
RG=$?

LOG="$OUT/tela.log"
{
  echo "modo: $NOME (KIT_TESTE_VIDEO=$KIT_TESTE_VIDEO)  rgforge: $RG"
  grep -a "ps2: teste de video" "$LOG" || echo "SEM a linha do modo de teste"
  grep -a "ps2: frame .*q/s" "$LOG" | tail -4
  grep -a "ps2: video [0-9]* quadros" "$LOG" | tail -2
  grep -a -i "fatal\|exception\|tlb miss\|bus error" "$LOG" | head -5
} > "$OUT/resumo.txt"
cat "$OUT/resumo.txt"

ok=1
grep -aq "ps2: teste de video: $NOME" "$LOG" || ok=0
grep -aq "ps2: frame .*q/s" "$LOG" || ok=0
grep -a -i -q "fatal\|exception\|tlb miss\|bus error" "$LOG" && ok=0
if [ "$SEM_FOTO" = 1 ]; then
  # 240p: a foto sai "sem sinal" e o veredito da tela não vale; o PS2 tem que ter desligado (3 = não desligou).
  [ "$RG" = 3 ] && ok=0
  mv -f "$OUT/tela.jpg" "$OUT/sem_sinal_240p.jpg" 2>/dev/null
  echo "240p: conferido só pelo log"
else
  [ "$RG" = 0 ] || ok=0
fi
[ $ok = 1 ] && { echo "TESTE $NOME: PASSA"; exit 0; }
echo "TESTE $NOME: FALHA (veja $OUT)"; exit 1
