# Pendências de estudos (para o agente deste port)

## 04/12/2026 — decompilação completa do Yu-Gi-Oh! FM achada na pesquisa

Relatório: `Playstation 2/_ESTUDO/estudos/pesquisa-ps1-ps2-dev-2026-12-04.md`.

> **Nota de 06/12/2026 (Claude):** este port **já é feito sobre esse projeto** (CREDITOS.md: `src/game/`, `src/pc/`,
> `tools/` e `notes/` vêm do Unchiga, commit `36d499c`); a pesquisa achou o commit mais novo, `b816ea6`. O tema das
> telas (06/12) usou as `notes/` e o `docs/asset-catalog.json` daqui. O cuidado com a licença vale para o
> `src/game/` que já está no repositório (ver CREDITOS.md e LICENSE).

> **Decisão do Guilherme (06/12/2026):** não fazer decompilação própria nem pedir autorização formal; manter os
> créditos ao Unchiga e ao memories-decomp (CREDITOS.md, README, site e LEIA-ME do pacote) e, se algum autor pedir
> para retirar ou mudar algo, atender. Plano B, só nesse caso: base recompilada (modelo psxrecomp + `ps1/` do kit,
> como no Tekken 3), religando o `src/pc` pelos endereços.

**O que é:** github.com/Unchiga/Yu-Gi-Oh-Forbidden-Memories-Recompiled (clonado em
`~/estudos/Unchiga_YGO-FM-Recompiled`, commit `b816ea6` de 04/12/2026, 80 MB, sem dados do jogo).
- Decompilação "matching" do SLUS_014.11 (USA): 1.134 de 1.134 funções do jogo em C que compila igual, byte a
  byte, ao executável original; overlays de duelo livre, menu, mapa (antes/depois do golpe) e senha a 100%.
- Port nativo de PC em cima dela (Windows/Linux): resolução 4x, widescreen, modelos 3D, mods (cartas além das 722,
  fusões, texturas, músicas).
- `notes/` tem **108 documentos** do jogo, entre eles: `memory-map.md`, `function-map.md`,
  `semantic-symbol-map.csv` (nomes das funções), `card-catalog.csv/md`, `gameplay-tables.md`, `fusion-helper.md`,
  `card-drops.md`, `rng.md`, `ai-structures.md`, `duel-*` (estado do duelo), `text-control-bytecode.md` e
  `translation.md` (texto e tradução), `mrg-files.md` e `disc-layout.md` (arquivos do disco),
  `memory-card-runtime.md`, `sound-driver-state.md`, `graphics-frame-environments.md`, `psyq.md`.

**Licença — atenção:**
- Só a parte de PC (`src/pc/`, `tools/pc/`, `tests/pc/`, `mods/`, `examples/`, scripts) é **MIT**.
- A decompilação vem do **krystalgamer/memories-decomp**, que **não tem arquivo de licença** (= todos os direitos
  dos autores). O jogo e os dados são da Konami.
- Então: **ler e usar como referência pode; copiar o C decompilado para o nosso port, não** (sem autorização dos
  autores). Da parte MIT dá para aproveitar ideias e código, mantendo o aviso de copyright.

**O que fazer neste port** (o agente decide o que vale):
1. Conferir o `src/pc/memory_map.h` e os nomes do nosso port contra `memory-map.md` e `semantic-symbol-map.csv`
   (endereços e nomes certos de variáveis e funções do jogo).
2. Usar `rng.md`, `ai-structures.md` e `duel-*` como "oráculo" no teste de paridade (RAM por quadro, ver
   `claude/avaliacao-links.md` item 4): saber o que cada byte do estado do duelo significa.
3. Tradução: `text-control-bytecode.md`, `translation.md` e `card-catalog` ajudam a tradução para português.
4. Se um dia quiser trocar o runtime por código C do jogo (como o Mario usa o snesrev), antes pedir licença aos
   autores do memories-decomp.
