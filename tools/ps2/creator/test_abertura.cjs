/* Teste da leitura do vídeo original da abertura, sem o jogo: node tools/ps2/creator/test_abertura.cjs
 * Um quadro de 320x240 (STR v2, passo 1) só com um coeficiente no primeiro bloco de brilho. A tabela de quantização
 * do MDEC é por posição na imagem, não pela ordem de leitura: trocar as duas estragava a abertura da 0.3.5. */
'use strict';
const assert = require('assert'), D = require('./abertura/disco.js');
const z = (x, k) => x.toString(2).padStart(k, '0'), vazio = z(0, 10) + '10', MB = 20 * 15;
/* escape: 1 zero antes, nível 40, ou seja, a 2ª posição do zigue-zague (1ª coluna, 2ª linha; peso 16) */
const bits = vazio + vazio + z(0, 10) + '000001' + z(1, 6) + z(40, 10) + '10' + vazio.repeat(3) + vazio.repeat(6 * (MB - 1));
const d = new Uint8Array(8 + Math.ceil(bits.length / 16) * 2 + 8), v = new DataView(d.buffer);
[32, 0x3800, 1, 2].forEach((x, i) => v.setUint16(i * 2, x, true));
for (let i = 0; i < bits.length; i += 16) v.setUint16(8 + i / 8, parseInt(bits.slice(i, i + 16).padEnd(16, '0'), 2), true);
const im = D.decodifica(d);
for (let y = 0; y < 8; y++) {
  const certo = 128 + 80 * Math.SQRT1_2 / 2 * Math.cos((2 * y + 1) * Math.PI / 16) / 2;
  assert(Math.abs(im[y * 320 * 4] - certo) <= 1, `linha ${y}: ${im[y * 320 * 4]}, certo ${certo.toFixed(1)}`);
}
assert.strictEqual(im[100 * 4], 128);
console.log('abertura: teste OK');
