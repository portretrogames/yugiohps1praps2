#!/usr/bin/env bash
# Verificação rápida do port do Yu-Gi-Oh! FM (rodar dentro de Codigo/):
#   ./check.sh    compila (JOBS=8 sh build.sh) e confere o git status
# Limite: só compila; o PCSX2 perdoa erros que travam o console (desalinhado, fora da
# RAM, TLB). O que for de hardware se confirma na bancada. Os testes de tests/ps2/
# (sha256, trapaças) são rodados à parte, como no CLAUDE.md.
set -euo pipefail

[ -f build.sh ] && [ -f ps2/build_ps2.py ] || { echo "ERRO: rode dentro de Codigo/"; exit 1; }
export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}"
export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin"
# o build não lê flag de teste do ambiente; as de execução (env.txt, input.txt...) são
# conferidas no git status abaixo. Variáveis de diagnóstico esquecidas no terminal saem:
unset PS2_GUEST_DUMP PS2_GS_SELFTEST PS2_DUMP_FRAME PS2_SOFT_PICTURE MEMORIES_MODE_AT MEMORIES_TRACE MEMORIES_INPUT

LOG_BUILD=$(mktemp /tmp/yfm_check_build.XXXXXX)
echo "=== 1. Build (JOBS=8 sh build.sh) ==="
if ! JOBS=8 sh build.sh > "$LOG_BUILD" 2>&1; then
    awk '/ error|ERRO|FAILED/ { print; if (++n == 20) exit }' "$LOG_BUILD"
    tail -20 "$LOG_BUILD"
    echo "❌ build falhou (log completo em $LOG_BUILD)"
    exit 1
fi
AVISOS=$(awk '/warning:/ { n++ } END { print n + 0 }' "$LOG_BUILD")
echo "✅ build ok: release/YFM_PS2.ELF ($(wc -c < release/YFM_PS2.ELF) bytes), avisos do gcc: $AVISOS"
# awk em vez de grep | head: com pipefail, o head fechando o pipe derrubaria o script
if [ "$AVISOS" -gt 0 ]; then
    awk '/warning:/ { print; if (++n == 15) exit }' "$LOG_BUILD"
fi
rm -f "$LOG_BUILD"

echo "=== 2. Git ==="
STATUS=$(git -c core.quotepath=false status --porcelain -uall) ||
    { echo "❌ git status falhou"; exit 1; }
# release/YFM_PS2.ELF versionado é exceção intencional (o workflow usa); o resto de
# imagem/ISO/save/log/arquivo de diagnóstico do host: nunca pode aparecer.
PROIBIDOS=$(printf '%s\n' "$STATUS" | cut -c4- |
    grep -Ei '\.(bin|cue|iso|img|ppf|mcr|str|xa)$|(^|/)(ROM|ELF OU ISO TESTE|YFM-SAVE|dumps)/|(^|/)(YFM-LOG\.txt|YFM-VISUAL\.txt|env\.txt|input\.txt|cmd\.txt|shot\.bin|YFM_TESTE\.ELF)$|SLUS_' || true)
if [ -n "$PROIBIDOS" ]; then
    echo "🚨 arquivo do jogo ou de diagnóstico no git status:"
    echo "$PROIBIDOS"
    exit 1
fi
echo "✅ nada do jogo nem de diagnóstico no git status"
if printf '%s\n' "$STATUS" | grep -q 'release/YFM_PS2.ELF'; then
    echo "ℹ️  release/YFM_PS2.ELF mudou: só commitar numa versão nova (junto com VERSAO)"
fi
exit 0
