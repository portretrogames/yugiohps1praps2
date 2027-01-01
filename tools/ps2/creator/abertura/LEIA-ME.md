# A abertura em 640x480, feita no navegador do jogador

O `criar-port.html` lê o vídeo de abertura do disco do próprio jogador, melhora e grava na cópia que vai no port. Nada do
jogo sai do computador dele nem entra no GitHub.

- `disco.js`: lê o vídeo original (STR v2) e grava o novo nos mesmos setores (o `tools/ps2/abertura/troca_abertura640.c`
  em JavaScript).
- `rede.js`: roda as redes de `modelos/` na placa de vídeo, por WebGPU, sem biblioteca: uma dobra a resolução, a outra cria
  o quadro do meio (15 para 30 quadros por segundo).
- `mpeg2.js`: converte para MPEG-2, em duas passadas, no limite do que o disco entrega a cada quadro.
- `abertura.js`: junta tudo. Sem placa de vídeo no navegador, com erro ou com "Pular", o port sai com a abertura original.

Medido em 01/01/2027 (RTX 3060 Ti, Chrome 159): 54 s. Conferido contra o Video2X com as mesmas redes: 67 dB na imagem e
58 dB nos quadros do meio. PS2 real (`host:`, 480p): 599 imagens com 2 VBlanks, 1 com 3, nenhuma perdida.

Corrigido em 01/01/2027 (0.3.6): o `disco.js` usava a tabela de quantização pela ordem de leitura, e ela é por posição na
imagem. Contra o ffmpeg, em 4 quadros do vídeo, a diferença média caiu de até 5,3 para até 0,75 níveis. Teste, sem o jogo:
`node tools/ps2/creator/test_abertura.cjs`.

Teste automático do Chrome: numa tela virtual (`xvfb-run`, sem `WAYLAND_DISPLAY`). Aberto na área de trabalho por um
script, já derrubou o GNOME.
