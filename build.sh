#!/bin/sh
# Compila o port: gera tmp/ps2/YFM_PS2.ELF e copia para release/.
# Requer PS2DEV apontando para o ps2dev (ee-gcc, PS2SDK, gsKit, libpng, zlib, freetype).
set -e
cd "$(dirname "$0")"
: "${PS2DEV:?defina PS2DEV (ex.: export PS2DEV=/usr/local/ps2dev)}"
python3 ps2/build_ps2.py -j "${JOBS:-4}"
mkdir -p release tmp/elf-completo
# O ELF que se distribui vai sem símbolos nem dados de depuração (tinham a pasta deste PC dentro; o que é carregado
# na memória não muda). O completo fica em tmp/, fora do git, com os 8 primeiros dígitos do sha256 do ELF entregue no
# nome: é ele que o addr2line precisa para um travamento. Não é apagado sozinho.
"$PS2DEV/ee/bin/mips64r5900el-ps2-elf-strip" -o release/YFM_PS2.ELF tmp/ps2/YFM_PS2.ELF
python3 tools/ps2/confere_strip.py tmp/ps2/YFM_PS2.ELF release/YFM_PS2.ELF
COMPLETO="tmp/elf-completo/YFM_PS2_$(tr -d '\r\n' < VERSAO | tr ' ' '-')_$(sha256sum release/YFM_PS2.ELF | cut -c1-8).ELF"
cp tmp/ps2/YFM_PS2.ELF "$COMPLETO"
# A página que cria o port (ISO ou aplicativo) a partir do .bin/.cue do jogador.
python3 tools/ps2/make_creator.py release/YFM_PS2.ELF release/criar-port.html
echo "pronto: release/YFM_PS2.ELF e release/criar-port.html (completo: $COMPLETO)"
