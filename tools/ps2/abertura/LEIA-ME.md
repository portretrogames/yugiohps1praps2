# Trocar o vídeo de abertura numa cópia do disco

Duas ferramentas; as duas mudam só os setores de imagem do `MOVIE.STR` numa **cópia** do `.bin` (o som, a leitura e o
ritmo ficam iguais):

- `troca_abertura.c`: 320x240, no formato do PS1. Funciona em qualquer versão do port.
- `troca_abertura640.c`: 640x480 em MPEG-2, decodificado pelo IPU (`src/ps2/video640.c`). Precisa de um ELF com esse
  arquivo; num ELF anterior a ele a abertura toca sem a imagem.

Gerar o MPEG-2 (346 quadros a 15 q/s, marcados como 30 porque o MPEG-2 não tem 15; o último repetido):

```
for p in 1 2; do ffmpeg -y -r 30 -i novo.mp4 -vf "setpts=N/30/TB,scale=640:480:flags=lanczos,tpad=stop=1:stop_mode=clone,format=yuv420p" \
  -an -r 30 -c:v mpeg2video -b:v 4300k -maxrate 4300k -bufsize 800k -rc_init_occupancy 720k -g 30 -bf 0 -flags +cgop \
  -sc_threshold 1000000000 -mbd rd -trellis 2 -cmp rd -subcmp rd -qmin 1 -color_range tv -pass $p -f mpeg2video novo.m2v; done
cc -O2 -o /tmp/troca_abertura640 tools/ps2/abertura/troca_abertura640.c
/tmp/troca_abertura640 copia.bin novo.m2v
```

"baixe a taxa": um trecho não chega a tempo pelo ritmo de leitura do disco; diminua `-b:v`/`-maxrate` ou `-bufsize`.
Nada é gravado quando a ferramenta recusa o vídeo.
