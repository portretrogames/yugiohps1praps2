#!/usr/bin/env python3
"""Confere que o ELF sem depuração carrega na memória exatamente o mesmo que o completo, e que não sobrou caminho
do PC de quem compilou.   confere_strip.py completo.ELF entregue.ELF"""
import re
import struct
import sys


def carregado(nome):
    b = open(nome, "rb").read()
    assert b[:4] == b"\x7fELF", nome + " não é ELF"
    entrada, tabela = struct.unpack_from("<II", b, 24)
    segmentos = [struct.unpack_from("<8I", b, tabela + 32 * i) for i in range(struct.unpack_from("<H", b, 44)[0])]
    # endereço, tamanho na memória, permissão, alinhamento e bytes (a posição no arquivo pode mudar)
    return b, entrada, [(s[0], s[2], s[3], s[5], s[6], s[7], b[s[1]:s[1] + s[4]]) for s in segmentos]


antes, e1, s1 = carregado(sys.argv[1])
depois, e2, s2 = carregado(sys.argv[2])
if e1 != e2 or s1 != s2:
    sys.exit("ERRO: o ELF sem depuração não carrega o mesmo que o completo")
caminhos = sorted(set(re.findall(rb"/(?:home|Users|root|mnt)/[ -~]{0,80}", depois)))
if caminhos:
    sys.exit("ERRO: caminho do PC dentro do ELF entregue: " + caminhos[0].decode())
print(f"sem depuração: {len(antes)} -> {len(depois)} bytes; {sum(len(s[-1]) for s in s2)} bytes carregados, iguais")
