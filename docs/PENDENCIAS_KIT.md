# Pendências do kit para este port

Cada item é do agente deste port: um por vez, com teste na bancada.

## Testes na bancada: modos de vídeo padrão (kit 0.17.0, 04/12/2026)

> **FEITO em 06/12/2026** (Claude): `src/ps2/kit_teste_video.h` (cópia do kit), `tela_ajustes()` pula a tela no ELF de
> teste, `ps2/build_ps2.py` lê `KIT_TESTE_VIDEO` (e recompila quando a flag muda), `tools/ps2/bancada/teste_video.sh`.
> Rodar de `Codigo/`: `../../../ps2-port-kit/ferramentas/bancada/matriz_video.sh -- tools/ps2/bancada/teste_video.sh`.
> Primeira rodada: os 4 modos ok (~59 q/s no jogo, vídeo 15 fps, áudio sem folga 0); fotos em
> `ELF OU ISO TESTE/resultados/bancada/video/2026-12-06_1719/`.

**Decisão do Guilherme para todos os ports:** o teste na bancada roda em
- **480p 4:3** e **480p 16:9**, com fotos;
- **240p 4:3**, conferido **só pelo log** (quadros/s, VRAM, erros), porque a captura UGREEN não sincroniza 240p;
- **480i 4:3**, só para **fotografar** o que o 240p desenha (mesmo tempo de quadro).

Não há 240p 16:9: o 16:9 só existe no 480p (kit 0.9.6). O ELF de verdade não muda nada.

**O que fazer neste port** (agente do port, com teste na bancada):
1. ELF de teste compilado com `-DKIT_TESTE_VIDEO=$KIT_TESTE_VIDEO` (vem do ambiente; 0 = 480p 4:3, 1 = 480p 16:9,
   2 = 240p 4:3, 3 = 480i 4:3).
2. No começo, antes de abrir o vídeo: `kit_teste_video(&video, &tela, &entrelacado)` de `kit/teste_video.h`.
   Se devolver 1:
   - usar esse modo;
   - não pedir "a imagem apareceu?";
   - não gravar os ajustes;
   - escrever `kit_teste_video_nome(KIT_TESTE_VIDEO)` no log.
3. Script de bancada: com `KIT_SEM_FOTO=1` (240p) não tirar foto, só guardar o log; usar
   `$KIT_TESTE_VIDEO_NOME` no rótulo da pasta de resultados.
4. Rodar tudo com:
   ```sh
   kit/ferramentas/bancada/matriz_video.sh -- <script de teste do port>
   ```
   Ele roda os 4 modos e mostra a tabela.

**No Yu-Gi-Oh:**
- O port tem os ajustes próprios (`src/ps2/ajustes.c` e `src/ps2/platform_ps2.c`, `VIDEO_240P`/`VIDEO_480P`) e
  não usa o kit.
- Copiar só `kit/teste_video.h` ou esperar a migração.
- O 480i para a foto do 240p é novo aqui.

## Kit 0.21.0 — telas com o tema do jogo (como no Mario)

> **FEITO em parte, 06/12/2026** (Claude), pelo primeiro caminho (tema no código do port, sem as telas do kit):
> fundo com as artes de cartas, a fonte do jogo com os acentos desenhados no estilo dela, caixas com a pedra
> de hieróglifos e o azul das janelas, a carta girando ao lado da linha marcada e a íris na entrada e na
> saída. Tudo lido do disco do jogador (`src/ps2/tema_disco.c`). **Falta:** os sons do menu do jogo e o tema
> na abertura (`intro_ps2.c`, com o QR) e na tela de erro.

Pedido do Guilherme: as telas antes do jogo (AJUSTES, teste do vídeo, trapaças, carregando, erro, o título e a
tela de apoio com o QR) com a cara **deste** jogo, como no port do Super Mario World (cena do jogo atrás, caixas no
estilo das mensagens do jogo, a fonte do jogo, a moeda girando ao lado da linha marcada, os sons do jogo no menu).

O kit 0.21.0 traz `kit/tema.h`. **Este port tem telas próprias** (`src/ps2/ajustes.c`, `intro_ps2.c`), não as
do kit: ou faz o tema no código dele, com a mesma ideia, ou passa a usar as telas do kit e o `kit/tema.h`. Os passos
abaixo valem para o segundo caminho; para o primeiro, valem as ideias (arte só do disco do jogador, fonte e caixas
do jogo, sons do jogo no menu, transição em círculo).

**O que fazer neste port** (agente do port, conferindo na bancada):
1. Montar um `KitTema` a partir de `kit_tema_padrao()` e chamar `kit_tema(&t)` antes da abertura. Quando a arte
   do jogo ficar pronta (depois de achar e ler o jogo), chamar `kit_tema()` de novo com os ganchos ligados.
2. **Arte só dos arquivos do jogador**, lida na hora (disco/ROM). Nada de imagem do jogo no repositório, no
   pacote ou no site. Antes de achar o jogo, `fundo()` devolve 0 (fica o fundo padrão, ou um desenho do port feito
   por ele, como a paisagem do Mario).
3. Ganchos:
   - `fundo(ctx, px, 320, 224, frame)`: a cena do jogo em 320 x 224 (0x00RRGGBB). Guarde pronta e só copie: é
     chamado a cada quadro. O kit escurece por cima (`escurece`, Mario usa 0 a 140).
   - `letra(ctx, latin1, &g)`: a fonte do jogo (até 16 x 16, bit 15 = coluna da esquerda; altura perto de 8 para
     caber nas linhas das telas). Precisa das acentuadas do português (á à â ã é ê í ó ô õ ú ç); as que o jogo
     não tem, desenhe no estilo da fonte (o Mario faz assim). Letra que faltar sai na do PS2SDK.
   - `icone`: quadros de até 16 x 16 de algo do jogo, girando ao lado da linha marcada.
4. Cores e caixas: `destaque`, `texto`, `caixa`, `borda`... com a paleta do jogo; `caixa_estilo`
   (`KIT_CAIXA_DUPLA` = como as caixas de mensagem), `caixa_opaca` (Mario 215), `sem_moldura = 1` e
   `contorno_texto = 1` quando há a cena atrás.
5. Fica com o port: os **efeitos sonoros do jogo** ao mexer no menu e confirmar, e a **transição** entre as telas
   (`kit_tema_iris(px, 320, 224, raio)`, como no Mario).
6. Conferir na bancada em 480p 4:3, 480p 16:9 e 240p (`matriz_video.sh`) que tudo se lê no cabo AV e que o menu
   não fica lento (o fundo é copiado a cada quadro).
7. `testes/telas_pc.c` do kit mostra como fica um tema no PC (grava as telas em PPM).

**Ideias para o Yu-Gi-Oh** (o agente decide):
- Fundo: o tabuleiro de duelo ou a tela de título, do disco do jogador; caixas como as janelas do jogo;
  ícone: uma carta virando; sons do menu do jogo.

## Estudos (não é do kit)

Ver `docs/PENDENCIAS_ESTUDOS.md`: decompilação completa do Yu-Gi-Oh! FM achada em 04/12/2026 (referência; atenção à licença).

## Kit 0.22.0 — modelo do PS2 no log + ideias das pesquisas de 04/12/2026

> **FEITO em 06/12/2026** (Claude): `src/ps2/kit_console.h` (cópia do kit) e a linha `PS2: BIOS ...` no log,
> logo depois de achar o disco.

Relatórios: `Playstation 2/_ESTUDO/estudos/pesquisa-ps1-ps2-dev-2026-12-04.md` e `pesquisa-snes-dev-2026-12-04.md`.

**1. Pôr no log qual PS2 está rodando** (`kit/console.h`, só cabeçalho):
```c
#include "kit/console.h"
KitConsole pc; char linha[KIT_CONSOLE_RESUMO_TAM];
kit_console_ler(&pc);                       /* depois de iniciar o acesso a arquivos */
printf("%s\n", kit_console_resumo(&pc, linha, sizeof linha));
```
Sai, por exemplo: `PS2: BIOS 2.20 E C 2006-09-05 (ROMVER 0220EC20060905), IOP provavelmente PowerPC (SCPH-75000+)`.
Motivo: do SCPH-75000 em diante o IOP é um PowerPC imitando o processador do PS1; som, CD e memory card podem ter
tempo diferente. Com essa linha, um erro que só um jogador vê fica fácil de ligar ao modelo dele.

(Este port não usa o kit: o `kit/console.h` é só cabeçalho e pode ser copiado com o aviso de origem, se quiser a
linha no log.) Ver também `docs/PENDENCIAS_ESTUDOS.md` (decompilação completa do Yu-Gi-Oh! FM).
