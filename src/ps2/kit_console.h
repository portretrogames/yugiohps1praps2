/* Cópia de ps2-port-kit/include/kit/console.h (kit 0.22.0, uso interno da Retrogames).
 * Este port ainda não usa o kit: quando migrar, trocar por #include "kit/console.h". */
/*
 * kit/console.h — qual PS2 está rodando o port (kit 0.22.0), para pôr no log da bancada e dos jogadores.
 *
 * Lê o rom0:ROMVER da BIOS (ex.: "0220EC20060905": versão 2.20, região E, C = console de loja, data
 * 2006-09-05). Motivo (pesquisa de 04/12/2026): os PS2 Slim a partir do SCPH-75000 trocaram o processador do IOP
 * (o R3000A do PS1) por um PowerPC que o imita ("Deckard"); som, CD e memory card podem ter tempo diferente
 * entre um PS2 e outro. Com o modelo no log, um erro que só aparece num console fica fácil de separar.
 *
 * O tipo de IOP sai da versão da BIOS e é só **provável**: a BIOS 2.20 em diante é a dos SCPH-75000 em diante (a
 * do SCPH-70000 é 2.00). Para ter certeza, o PS2Ident (ps2homebrew) lê a revisão do IOP.
 *
 * Só cabeçalho (nada a mudar no build). No EE: kit_console_ler(); a leitura do texto é separada para testar no PC.
 */
#ifndef KIT_CONSOLE_H
#define KIT_CONSOLE_H

#include <stdio.h>
#include <string.h>

typedef struct {
  int ok;           /* 1 = ROMVER lido e entendido */
  int versao;       /* 220 = BIOS 2.20 */
  char regiao;      /* 'J' Japão, 'A' EUA, 'E' Europa, 'H' Ásia, 'C' China... (como vem na BIOS) */
  char tipo;        /* 'C' console de loja, 'D' kit de desenvolvimento (TOOL) */
  char data[11];    /* "2006-09-05" */
  int iop_ppc;      /* 1 = provável IOP PowerPC (Deckard, SCPH-75000 em diante) */
  char romver[15];  /* o texto como veio (14 caracteres) */
} KitConsole;

/* Entende o texto do ROMVER (os 14 primeiros caracteres; txt termina em NUL ou tem 14+ bytes). 1 = ok. */
static inline int kit_console_le_romver(const char *txt, KitConsole *c)
{
  memset(c, 0, sizeof *c);
  if (!txt) return 0;
  for (int i = 0; i < 14; i++) {
    char ch = txt[i];
    int digito = ch >= '0' && ch <= '9';
    if (i == 4 || i == 5) {
      if (!(ch >= 'A' && ch <= 'Z')) return 0;
    } else if (!digito) {
      return 0;
    }
  }
  memcpy(c->romver, txt, 14);
  c->versao = (txt[0] - '0') * 1000 + (txt[1] - '0') * 100 + (txt[2] - '0') * 10 + (txt[3] - '0');
  c->regiao = txt[4];
  c->tipo = txt[5];
  snprintf(c->data, sizeof c->data, "%.4s-%.2s-%.2s", txt + 6, txt + 10, txt + 12);
  c->iop_ppc = c->versao >= 220;
  if (c->versao <= 0) {  /* "0000...": não é uma BIOS */
    memset(c, 0, sizeof *c);
    return 0;
  }
  c->ok = 1;
  return 1;
}

/* Tamanho que cabe o resumo inteiro (use este no buffer; o maior texto tem 104 caracteres). */
#define KIT_CONSOLE_RESUMO_TAM 128

/* Linha para o log: "PS2: BIOS 2.20 E C 2006-09-05 (ROMVER 0220EC20060905), IOP provavelmente PowerPC". */
static inline const char *kit_console_resumo(const KitConsole *c, char *buf, size_t n)
{
  if (!buf || n == 0) return "";
  if (!c || !c->ok) {
    snprintf(buf, n, "PS2: ROMVER nao lido");
  } else {
    snprintf(buf, n, "PS2: BIOS %d.%02d %c %c %s (ROMVER %s), IOP provavelmente %s", c->versao / 100,
             c->versao % 100, c->regiao, c->tipo, c->data, c->romver,
             c->iop_ppc ? "PowerPC (SCPH-75000+)" : "R3000A");
  }
  return buf;
}

#ifdef _EE
#include <fcntl.h>
#include <unistd.h>
/* Lê o rom0:ROMVER do console. 1 = ok. Chamar depois de iniciar o acesso a arquivos (fileXio ou fio). */
static inline int kit_console_ler(KitConsole *c)
{
  char txt[16] = {0};
  int fd = open("rom0:ROMVER", O_RDONLY);
  memset(c, 0, sizeof *c);
  if (fd < 0) return 0;
  int lidos = 0;
  while (lidos < 14) {  /* read() pode devolver menos que o pedido */
    int n = (int)read(fd, txt + lidos, (size_t)(14 - lidos));
    if (n <= 0) break;
    lidos += n;
  }
  close(fd);
  return lidos == 14 && kit_console_le_romver(txt, c);
}
#endif

#endif
