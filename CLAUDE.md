# CLAUDE.md — Yu-Gi-Oh! Forbidden Memories, port PS1 → PS2 (SLUS-01411), Retrogames

Este arquivo tem só o que é estável (arquitetura, regras, comandos, ciclo de trabalho).
O estado do projeto (versão atual, bugs abertos, o que foi testado onde) fica em
`../INSTRUÇÕES IA/LEIA-PRIMEIRO.md`; os erros já vistos e corrigidos, em
`../INSTRUÇÕES IA/erros/CATALOGO-DE-ERROS.md`. Regras do time (Copilot, revisores,
nunca apagar sem perguntar, bancada): `~/PROJETOS/CLAUDE.md`. Como o código funciona por
dentro e "coisas que parecem erradas mas não são": `ARQUITETURA.md` (seções 5, 8 e 9).
Checklists por subsistema: <PREENCHER: existe um CHECKLISTS.md para este port? Hoje não há>.

## Sobre o projeto
<!-- O revisar.sh manda esta seção (até o próximo "## ") aos revisores: mantenha curta. -->
- **Dono:** Guilherme (Retrogames Patos de Minas). Publicado como Retrogames (`portretrogames`).
- **Base:** decompilação em C *Yu-Gi-Oh! Forbidden Memories Recompiled* (Unchiga, MIT; este
  port parte do commit `36d499c`), em `src/game/`, `src/pc/`, `src/overlays/`; o código
  decompilado roda **nativo** (sem emular a CPU do PS1) com `-O0` de propósito. Camada PS2 nossa
  em `src/ps2/` e `ps2/` (`build_ps2.py`, `linkfile`), mais trechos entre `#ifdef MEMORIES_PS2`
  nos arquivos do projeto base (`grep -rn MEMORIES_PS2 src/`).
- **Memória do PS1:** os 2 MB do PS1 viram uma janela mapeada pela TLB (`0xC0000000`);
  chamada por ponteiro passa por `Memories_Icall` (`thunk.S`); o build reescreve literais
  `0x80xxxxxx` na cópia `tmp/ps2/src` (o fonte em `src/game/` não muda). GTE em C
  (`libgte.c`); só as coreografias de ataque dos monstros (código MIPS em `MODEL.MRG`) rodam
  no interpretador `src/pc/guest/mips.c`.
- **Partes do backend:** vídeo `gs_gpu.c` (GP0 do PS1 → GS), som por `audsrv` (22 kHz), disco
  `libds.c` + `pread` com thread leitora em `guest_ps2.c` (lê a imagem `.bin` do jogador),
  save no cartão (`mc0:/YFMPS2`) ou em `YFM-SAVE/`, tela AJUSTES (`ajustes.c`), abertura
  (`intro_ps2.c`), tradução PT-BR (`languages/pt-br.txt`), log/falhas (`platform_ps2.c`,
  `sampler_ps2.c`).
- **Pacote:** `release/YFM_PS2.ELF` (o jogo), `release/criar-port.html` (gera ISO ou aplicativo
  a partir do `.bin`/`.cue` do jogador, no navegador), `tools/ps2/iso/montar_iso.*`,
  tradução e `release/ART/` (capas do OPL). A imagem do jogo nunca vai junto.
- **Para os revisores, nesta ordem (só defeito real; sem estilo; categoria sem achado =
  "nenhum"):** layout do PS1 quebrado ou ponteiro cru (`0x80xxxxxx`) indo ao C sem passar
  pela janela/`Memories_Resolve`; DMA desalinhado ou `FlushCache(0)` faltando em `gs_gpu.c`;
  corrida entre a thread leitora do disco / áudio e o jogo; malloc ou pilha grande no laço
  do jogo; float/double novo em caminho quente; relocação de módulos (`relocate_ps2.c`,
  `Ps2_UnrelocateRange` sobre modelos 3D); guarda removida; espera de hardware sem saída.
  O que o PCSX2 aceita e o console não (desalinhado, fora da RAM, TLB, tempo real) pesa mais.

## Limites do PS2 (não extrapolar)
- EE R5900 a 294,912 MHz, FPU só precisão simples e não-IEEE; GS 4 MB; SPU2 2 MB.
- **TLB:** remapear as entradas 13–15 (espelho baixo de `0x80000`–`0x200000`) **trava o
  console real**; só a entrada 47 é usada (`ARQUITETURA.md` seção 5).
- RAM: <PREENCHER: tamanho do ELF e bss dentro dos 32 MB, e a folga do heap>.
- Pendrive: ~260 KB/s (leitura do disco do jogo); vídeos STR a 15 quadros/s (MOVIE.STR usa
  150 setores/s); não pôr mais leitura no pendrive durante vídeo.
- <PREENCHER: quadros/s alvo do jogo e do duelo; números medidos ficam no LEIA-PRIMEIRO>.
  Log em disco distorce o tempo (o `YFM-LOG.txt` passa a gravar em blocos de 16 KB depois
  dos 120 primeiros quadros).

## Regras
1. **Leia antes de mexer** no LEIA-PRIMEIRO e no catálogo de erros; ao corrigir um erro
   novo, acrescente uma linha no catálogo. Antes de começar, `git fetch` (o local já ficou
   17 commits atrás do GitHub).
2. **Nada do jogo no git nem no pacote:** `.bin`, `.cue` (ignorados pelo `.gitignore` e
   **nunca podem entrar**), `*.iso`, `*.img`, `ROM/`, `ELF OU ISO TESTE/` (a ISO de teste
   tem o jogo dentro), `YFM-SAVE/`, `YFM-LOG.txt`, `tmp/`, `revisoes/`, `Tradução ptbr/`.
   Dentro de `Codigo/`, o `.bin`/`.cue` são só atalhos para `../ROM`. `git status` antes de
   cada commit.
3. **Release no git:** <PREENCHER: o ELF no git (`release/YFM_PS2.ELF`) é de propósito?>.
   `release/criar-port.html` não entra (gerado, tem o ELF dentro).
4. **Licença:** MIT (herdada do projeto base, `LICENSE`/`CREDITOS.md`); projeto gratuito,
   de fãs. <PREENCHER: arquivos nossos levam cabeçalho SPDX?>.
5. **Português** nas respostas, nos comentários e nas mensagens de commit.
6. **Tipos no EE:** `long` e ponteiros têm 64 bits no EE; no PS1 são 32. Em structs que
   espelham dados do jogo original use `int32_t`/`uint32_t`. Endereços da janela são
   negativos como `int32` (como `0x80xxxxxx`): não "consertar" testes de sinal.
7. **O PCSX2 perdoa o que o console não perdoa:** acesso desalinhado, endereço fora da RAM,
   RAM não zerada, IRX desalinhado, arredondamento de UV, TLB. A tela AJUSTES, o 16:9 e a
   suavização foram testados só no PCSX2 até o fim do LEIA-PRIMEIRO; o que for de
   hardware se confirma no PS2 (OPL/pendrive).
8. **DMA/GS:** buffers de DMA `aligned(64)` e `FlushCache(0)` antes do envio (`flush()` e
   `upload()` em `gs_gpu.c`).
9. **Layout do PS1 é lei** nas structs e nos endereços que o código decompilado lê. Os
   módulos carregados do disco nos bancos fixos (`0x8013A000`, `0x80146000`, `0x80168000`,
   `0x8017A000`, `0x80180000`) têm ponteiros reescritos; modelos 3D vêm por cima deles e
   precisam de `Ps2_UnrelocateRange` antes de interpretar.
10. **Projeto base intocado onde der:** o que é do PS2 vai em `src/ps2/`, `ps2/` ou entre
    `#ifdef MEMORIES_PS2`. Os arquivos de `src/game/` seguem em `-O0`; não trocar flag
    para calar aviso. Não mexer nos `config/slus_01411/*` sem conferir os endereços.
11. **Diga onde testou:** PCSX2 (`host:`), ISO, ou PS2 real pelo OPL/pendrive.
12. **Não invente API:** confira em `$PS2SDK/ee/include` e nos headers do gsKit.
13. **Arquivo enviado ao PC do Guilherme:** confira o `sha256sum` lá antes de dar por feito.
    O ELF guarda o caminho de compilação: mudar a pasta muda o SHA-256.
14. **Emulador:** parar com `pkill -x pcsx2-qt` (nunca `pkill -f`, mata o próprio shell).
15. **Pasta `../Codigo - teste resolucao dobrada/`:** cópia separada de experimento, com git
    próprio. **Não misturar** com este `Codigo/` (nem copiar arquivos, commits ou ELF entre os
    dois sem pedido do Guilherme).
16. **Flags de diagnóstico** nunca no pacote: <PREENCHER: quais são (ex.: `MEMORIES_MODE_AT`,
    `YFM-VISUAL.txt`, `env.txt`) e se há script que as zere>.

## Comandos (dentro de `Codigo/`)
- **Ambiente (uma vez por shell):** `export PS2DEV=~/ps2dev/ps2dev PS2SDK=~/ps2dev/ps2dev/ps2sdk
  PATH=$PATH:$PS2DEV/bin:$PS2DEV/ee/bin`.
- **Build:** `JOBS=8 sh build.sh` → `release/YFM_PS2.ELF` e `release/criar-port.html`
  (intermediários em `tmp/ps2/`; o ELF sai de `ps2/build_ps2.py`). Versão mostrada na
  abertura: arquivo `VERSAO`.
- **Verificação rápida:** <PREENCHER: não existe `check.sh` neste port; qual é o comando de
  conferência (build + `git status`)?>. Testes em `tests/ps2/` (`sha256_teste.c`,
  `trapacas_teste.c`): <PREENCHER: como são rodados?>.
- **PCSX2 (`host:`):** copiar o ELF para dentro de `Codigo/` e
  `pcsx2 -batch -nogui -fastboot -elf "$PWD/YFM_TESTE.ELF"`; o jogo é lido pelos atalhos
  `.bin`/`.cue`. Script: `../INSTRUÇÕES IA/ferramentas-de-teste/pcsx2run.sh`. Entrada e fotos
  por arquivo (`cmd.txt`, `shot.bin` → `tools/ps2_shot2png.py`); detalhes no LEIA-PRIMEIRO.
  Sem `YFM-VISUAL.txt` ao lado do ELF a tela AJUSTES espera botão: para teste automático crie
  um temporário e apague depois.
- **ISO de teste (tem o jogo dentro, fica fora do git):**
  `cc -O2 -o /tmp/montar_iso tools/ps2/iso/montar_iso.c`, depois `montar_iso` como no
  LEIA-PRIMEIRO (seção Compilar).
- **Comparar com o original:** `tools/compara/` (Mednafen; ver `tools/compara/LEIA-ME.md`).
- **Pacote/release:** os ZIPs ficam em `../Github/`; a release sai pelo workflow
  `.github/workflows/release.yml`, que confere `VERSAO` contra a tag. <PREENCHER: existe
  script de pacote local?>.
- **Bancada (PS2 real, PS2LINK):** `../INSTRUÇÕES IA/ferramentas-de-teste/bancada_yfm.sh
  <pasta_do_codigo> <saida> "passos"`. Antes de rodar, confira se há trava de bancada em
  uso (`/tmp/ps2_bancada.lock`, se existir); ao terminar, `ps2ctl off`. Falha de CPU:
  `mips64r5900el-ps2-elf-addr2line -f -e tmp/ps2/YFM_PS2.ELF <pc>` (só vale para o mesmo build).
- **Revisão:** `~/PROJETOS/revisar.sh HEAD~1` → `revisoes/<data>-completa.md`.

## Ciclo de cada tarefa
1. Ler os arquivos envolvidos, o `ARQUITETURA.md` e o catálogo de erros.
2. Plano curto (até 5 itens), os 2 maiores riscos e o que está sendo assumido.
3. Mudança pequena e no lugar certo (`src/ps2/`, `ps2/`, `tools/ps2/`).
4. Compilar com `build.sh` sem warnings novos; o que for de hardware, também no PS2.
5. Commit (português, com as linhas de coautoria), `revisar.sh HEAD~1`, conferir cada
   achado (descartados com o motivo), pacote em `../Github/` quando for versão nova.
6. Atualizar o LEIA-PRIMEIRO (e o catálogo, se foi erro) e reportar: o que mudou, onde foi
   testado (PCSX2 ou console) e como conferir no console.
