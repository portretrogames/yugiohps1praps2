<!-- Texto para colar na página da release. O zip é anexado sozinho pela Action (.github/workflows/release.yml). -->
Port **nativo** de Yu-Gi-Oh! Forbidden Memories (PS1, SLUS-01411) para PlayStation 2. O criador do port agora faz a **abertura em alta resolução** a partir do seu próprio disco.

## Novidades da 0.3.6 beta
- **Abertura em alta resolução mais fiel:** o `criar-port.html` da 0.3.5 errava uma conta ao ler o vídeo do seu disco, e a imagem saía com um pouco de ruído e contornos mais duros que os do original. Corrigido.
- A diferença na tela é pequena. Para ter a abertura corrigida, crie o port de novo com o `criar-port.html` desta versão, a partir da imagem original do seu disco.
- O jogo em si é o mesmo da 0.3.4.

## Novidades da 0.3.5 beta
- **Abertura em 640x480 a 30 quadros por segundo:** ao criar o port pelo `criar-port.html`, marque "Abertura em alta resolução". A página melhora o vídeo de abertura do **seu disco**, no seu computador: nada é enviado e nenhum vídeo vem no pacote. Conferido num PS2 de verdade, sem perder quadros.
- Precisa de um navegador com acesso à placa de vídeo (testado no Chrome do Linux com uma RTX 3060 Ti: cerca de 1 minuto; placas mais fracas demoram mais). Sem isso, ou em "Pular", o port sai com a abertura original.
- O `criar-port.html` passou de 4 para 18 MB, porque leva as duas redes que melhoram o vídeo (Real-ESRGAN e RIFE, de uso livre).
- O jogo em si é o mesmo da 0.3.4.

## Novidades da 0.3.4 beta
- **Vídeos sem rasgos:** a imagem do vídeo de abertura trocava no meio da tela em boa parte dos quadros. Agora cada quadro entra inteiro. Conferido num PS2 de verdade: nenhum rasgo, a 15 quadros por segundo, que é o ritmo do vídeo original.
- **CARREGAR JOGO não trava mais pela ISO:** com um slot vazio, o jogo aberto pela ISO no OPL ficava preso ao abrir a tela.
- **Abertura em alta resolução (opcional, para quem quiser montar a sua):** o port sabe tocar o vídeo de abertura em **640x480 a 30 quadros por segundo**, se a sua cópia do disco tiver um vídeo assim. O pacote não traz vídeo nenhum, porque ele é do jogo; com o seu disco a abertura é a original. As ferramentas e o passo a passo estão em [tools/ps2/abertura](https://github.com/portretrogames/yugiohps1praps2/blob/main/tools/ps2/abertura/LEIA-ME.md).
- **Desenho novo:** a parte que desenha o jogo agora é a mesma dos outros ports de PS1 da Retrogames e gasta menos memória.
- O ELF ficou menor.

## Novidades da 0.3.3 beta
- **Telas com o visual do Yu-Gi-Oh:** a tela AJUSTES, as trapaças, o "A imagem apareceu?", o carregando, o título e a tela de apoio agora usam a **fonte do jogo** (com os acentos do português desenhados no mesmo estilo), **caixas com a pedra de hieróglifos** e o azul das janelas do jogo, uma **carta girando** ao lado da opção marcada e uma **transição em círculo** ao entrar e sair dos ajustes. Tudo é lido do seu disco na hora: nada do jogo vem no pacote.
- As telas ficaram mais leves para desenhar (9,5 ms por quadro no PS2, dentro dos 60 quadros por segundo).
- O `YFM-LOG.txt` diz qual PS2 está rodando (versão da BIOS e se é dos modelos SCPH-75000 em diante), para ajudar a achar erros que só aparecem em alguns consoles.
- Testado num PS2 Slim de verdade em 480p 4:3, 480p 16:9, 240p e 480i.
- Créditos da decompilação (Unchiga e memories-decomp) também no LEIA-ME do pacote; endereços atualizados para github.com/portretrogames.

## Novidades da 0.3.2 beta
- **Som dos vídeos sem cortes:** o áudio do PS2 só guarda 53 ms de som por vez e o port tentava guardar 100 ms; ficava sempre cheio e cortava. Agora o port mede esse espaço e mantém o som em 2/3 dele, corrigindo aos poucos a diferença de relógio. Conferido num PS2 Slim de verdade: nenhum corte durante o vídeo de abertura.
- **Leitura do disco mais segura:** uma leitura incompleta do pendrive podia fazer o jogo achar que o disco tinha acabado no meio (vídeo terminando cedo, som sumindo). Agora a leitura é completada.
- Se o contador de áudio do PS2 parar de responder, o som continua tocando pelo relógio em vez de ficar mudo.
- **Ícone do memory card:** o Enigma do Milênio em 3D, girando, na pasta YFMPS2.
- **Capas do OPL** com a arte da caixa original, faixa de PS2 e telas do port em português.
- A abertura mostra a versão certa (antes dizia 0.2 beta).
- Correções de revisões de código (Qwen e auditoria): hash dos módulos sem cópia na memória e com limite de endereço.

## Novidades da 0.3.1 beta
- **Adaptador HDMI**: a tela AJUSTES agora aparece em 480i, que toda TV mostra (pelo AV e pelo HDMI). Antes ela era em 240p, que muitos adaptadores HDMI não passam: a tela ficava preta e não dava para escolher o 480p. Com o HDMI, aperte um botão antes dos 5 s, escolha **480p** em Vídeo e confirme. Conferido num PS2 de verdade.
- Ícone do memory card: a versão antiga é apagada antes de gravar a nova, e o `YFM-LOG.txt` diz se a gravação deu certo.

## Novidades da 0.3.0 beta
- **Tela AJUSTES** ao ligar (como no port de Super Mario World), com fundo feito das artes das cartas lidas do seu disco: vídeo, tela, idioma, posição e trapaças. Com tudo salvo, começa sozinha em 5 s.
- **Vídeo 240p ou 480p** (o 480p para cabo componente ou adaptador HDMI). Um modo novo pergunta se a imagem apareceu e volta sozinho se não.
- **16:9** de verdade: o cenário 3D mostra mais dos lados. No jogo, **L2+R2+X** troca 4:3 e 16:9.
- **Posição na TV**: centraliza a imagem quando a TV corta ou desloca (comum pelo AV), sem perder nitidez. No jogo, **L2+R2 + setas**.
- **Trapaças**: todas as cartas, todos os duelistas do Duelo Livre, 999999 StarChips, compras de graça, ver a mão do CPU, duelos com 9999 PV, StarChips e PV infinitos. E seus próprios códigos GameShark num `TRAPACAS.TXT`.
- **criar-port.html**: abre no navegador do PC e monta a ISO ou a pasta do aplicativo a partir do `.bin/.cue` do seu disco, sem instalar nada.
- **Ícone 3D do memory card** (moeda com o Olho de Rá) na pasta `YFMPS2`.
- Corrigido: 480i que ocupava só a metade de cima da TV (o 480i saiu, ficam 240p e 480p); a lista "Build Deck: which deck?" do port de PC que saía da caixa na loja (montar o deck abre direto, como no PS1); saves e configuração indo para cartões diferentes com dois memory cards.

## Como jogar
**Mais fácil:** abra o `criar-port.html` no navegador, escolha a imagem do seu disco e siga os passos.

**Pelo ELF:** extraia a pasta `YFM` no pendrive, coloque a imagem do seu disco como `YFM.bin` e abra o `YFM_PS2.ELF` pelo OPL (como app) ou wLaunchELF.

**Pela ISO:** coloque a imagem `.bin` do seu disco na pasta `YFM`, dê dois cliques no `montar_iso.exe`, ponha a ISO na pasta `CD` do pendrive e a pasta `ART` na raiz.

**A imagem do jogo não vem no pacote**, e a ISO que você montar tem o seu jogo dentro: não compartilhe.

## Problemas conhecidos
- Na batalha 3D, o golpe de alguns monstros mostra um losango colorido por cima da cena. Já acontecia antes desta versão.
- O nome escrito no topo da arte da carta e as imagens com texto (menu principal, game over) continuam em inglês.

Achou um bug? Abra uma issue com o `YFM-LOG.txt` (ao lado do ELF; pela ISO, na pasta `YFMPS2` do memory card) e uma foto da tela.

## Apoie
Projeto gratuito e sem fins lucrativos. Se quiser apoiar os próximos ports: Pix e Ko-fi na seção [Apoie o projeto](https://github.com/portretrogames/yugiohps1praps2#apoie-o-projeto).

Créditos em [CREDITOS.md](https://github.com/portretrogames/yugiohps1praps2/blob/main/CREDITOS.md). Yu-Gi-Oh! é marca de Konami / Kazuki Takahashi; projeto de fã sem ligação com a Konami.
