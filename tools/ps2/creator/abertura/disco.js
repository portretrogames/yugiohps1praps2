/* A abertura do disco (DATA/MOVIE.STR): leitura do vídeo original (STR v2, MDEC) e gravação do vídeo novo nos
 * mesmos setores. É o tools/ps2/abertura/troca_abertura640.c em JavaScript; o formato está em src/ps2/video640.h. */
const AberturaDisco = (() => {
  const SETOR = 2352, INICIO = 202734, POR_COPIA = 3460, COPIAS = 5, QUADROS = 346, CAB = 40, MAGICA = 0x30343659;
  const ADIANTE = 140 * 1024, MARGEM = 4608;
  /* Tabela B.14 do MPEG: código, bits, zeros antes, nível (sem o bit de sinal). */
  const AC = [3,2,0,1,3,3,1,1,4,4,0,2,5,4,2,1,5,5,0,3,7,5,3,1,6,5,4,1,6,6,1,2,7,6,5,1,5,6,6,1,4,6,7,1,6,7,0,4,4,7,2,2,7,7,8,1,5,7,9,1,38,8,0,5,33,8,0,6,37,8,1,3,36,8,3,2,39,8,10,1,35,8,11,1,34,8,12,1,32,8,13,1,10,10,0,7,12,10,1,4,11,10,2,3,15,10,4,2,9,10,5,2,14,10,14,1,13,10,15,1,8,10,16,1,29,12,0,8,24,12,0,9,19,12,0,10,16,12,0,11,27,12,1,5,20,12,2,4,28,12,3,3,18,12,4,3,30,12,6,2,21,12,7,2,17,12,8,2,31,12,17,1,26,12,18,1,25,12,19,1,23,12,20,1,22,12,21,1,26,13,0,12,25,13,0,13,24,13,0,14,23,13,0,15,22,13,1,6,21,13,1,7,20,13,2,5,19,13,3,4,18,13,5,3,17,13,9,2,16,13,10,2,31,13,22,1,30,13,23,1,29,13,24,1,28,13,25,1,27,13,26,1,31,14,0,16,30,14,0,17,29,14,0,18,28,14,0,19,27,14,0,20,26,14,0,21,25,14,0,22,24,14,0,23,23,14,0,24,22,14,0,25,21,14,0,26,20,14,0,27,19,14,0,28,18,14,0,29,17,14,0,30,16,14,0,31,24,15,0,32,23,15,0,33,22,15,0,34,21,15,0,35,20,15,0,36,19,15,0,37,18,15,0,38,17,15,0,39,16,15,0,40,31,15,1,8,30,15,1,9,29,15,1,10,28,15,1,11,27,15,1,12,26,15,1,13,25,15,1,14,19,16,1,15,18,16,1,16,17,16,1,17,16,16,1,18,20,16,6,3,26,16,11,2,25,16,12,2,24,16,13,2,23,16,14,2,22,16,15,2,21,16,16,2,31,16,27,1,30,16,28,1,29,16,29,1,28,16,30,1,27,16,31,1];
  const ZIGZAG = [0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63];
  const QUANT = [2,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83];

  /* EDC e ECC do CD-ROM XA modo 2 forma 1 (ECMA-130). */
  const eccF = new Uint8Array(256), eccB = new Uint8Array(256), edcT = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    const j = (i << 1) ^ (i & 0x80 ? 0x11d : 0); let e = i;
    eccF[i] = j; eccB[i ^ (j & 255)] = i;
    for (let k = 0; k < 8; k++) e = (e >>> 1) ^ (e & 1 ? 0xd8018001 : 0);
    edcT[i] = e;
  }
  function ecc(s, base, maior, menor, mult, inc, dest) {
    const tam = maior * menor;
    for (let m = 0; m < maior; m++) {
      let i = (m >> 1) * mult + (m & 1), a = 0, b = 0;
      for (let k = 0; k < menor; k++) {
        const t = s[base + i]; i += inc; if (i >= tam) i -= tam;
        a ^= t; b ^= t; a = eccF[a];
      }
      a = eccB[eccF[a] ^ b]; s[dest + m] = a; s[dest + m + maior] = a ^ b;
    }
  }
  function fechaSetor(s) {
    let e = 0;
    for (let i = 16; i < 2072; i++) e = (e >>> 8) ^ edcT[(e ^ s[i]) & 255];
    for (let i = 0; i < 4; i++) s[2072 + i] = e >>> (8 * i);
    const cab = s.slice(12, 16); s.fill(0, 12, 16);
    ecc(s, 12, 86, 24, 2, 86, 2076); ecc(s, 12, 52, 43, 86, 88, 2248);
    s.set(cab, 12);
  }

  /* Lê as 5 cópias do vídeo e confere que é o disco original. */
  async function abre(bin) {
    const TAM = POR_COPIA * SETOR;
    if (bin.size < (INICIO + POR_COPIA * COPIAS) * SETOR) throw new Error("o disco é menor do que o esperado");
    const todas = new Uint8Array(await bin.slice(INICIO * SETOR, INICIO * SETOR + TAM * COPIAS).arrayBuffer());
    const copia = todas.subarray(0, TAM);
    for (let c = 1; c < COPIAS; c++)
      for (let i = 0; i < POR_COPIA; i++)
        for (let k = i * SETOR + 24, f = k + 2048; k < f; k++)
          if (copia[k] !== todas[c * TAM + k]) throw new Error("o vídeo deste disco não é o da versão americana original");
    const t = todas.slice(4 * TAM, 4 * TAM + SETOR); fechaSetor(t);
    for (let i = 0; i < SETOR; i++) if (t[i] !== todas[4 * TAM + i]) throw new Error("os setores do vídeo têm um formato inesperado");
    const v = new DataView(todas.buffer, todas.byteOffset), quadros = []; let setor = 0;
    for (let q = 1; q <= QUADROS; q++) {
      const lista = []; let total = 0;
      while (setor < POR_COPIA && lista.length < (total || 40)) {
        const s = setor * SETOR;
        if (!(copia[s + 18] & 4)) {
          if (v.getUint16(s + 24, true) !== 0x160 || v.getUint16(s + 32, true) !== q || v.getUint16(s + 28, true) !== lista.length) throw new Error("setor de vídeo inesperado");
          total = v.getUint16(s + 30, true); lista.push(setor);
          if (total < 1 || total > 32) throw new Error("quadro de vídeo inesperado");
        }
        setor++;
      }
      if (!total || lista.length !== total) throw new Error("vídeo incompleto no disco");
      const dados = new Uint8Array(total * 2016);
      lista.forEach((s, i) => dados.set(copia.subarray(s * SETOR + 56, s * SETOR + 56 + 2016), i * 2016));
      if (v.getUint32(lista[0] * SETOR + 56 + 12, true) === MAGICA) throw new Error("este disco já tem a abertura trocada");
      quadros.push({ lista, dados });
    }
    return { todas, quadros };
  }

  let lut = null;
  const cos = new Float32Array(64);
  for (let u = 0; u < 8; u++) for (let x = 0; x < 8; x++) cos[u * 8 + x] = (u ? 1 : Math.SQRT1_2) * Math.cos((2 * x + 1) * u * Math.PI / 16) / 2;
  /* Um quadro do STR v2 em RGBA 320x240. As cores têm metade da resolução: são suavizadas, como no conversor do jogo. */
  function decodifica(dados) {
    const W = 320, H = 240;
    if (!lut) {
      lut = new Uint8Array(65536);
      for (let i = 0; i < AC.length; i += 4) {
        const n = 16 - AC[i + 1], p = AC[i] << n;
        for (let k = 0; k < 1 << n; k++) lut[p + k] = i / 4 + 1;
      }
    }
    const v = new DataView(dados.buffer, dados.byteOffset, dados.length), qs = v.getUint16(4, true);
    if (v.getUint16(2, true) !== 0x3800 || v.getUint16(6, true) !== 2) throw new Error("formato de vídeo inesperado");
    const nw = dados.length / 2, pal = (i) => (i < nw ? v.getUint16(i * 2, true) : 0); let at = 64;
    const olha = (n) => { const w = at >> 4, o = at & 15; return ((pal(w) * 65536 + pal(w + 1)) * 65536 + pal(w + 2)) / 2 ** (48 - o - n) % 2 ** n | 0; };
    const Y = new Float32Array(W * H), C = [new Float32Array(W * H / 4), new Float32Array(W * H / 4)], co = new Float32Array(64), li = new Float32Array(64);
    const bloco = (dest, pos, passo) => {
      co.fill(0);
      let dc = olha(10); at += 10; if (dc & 512) dc -= 1024; co[0] = dc * 2;
      for (let idx = 0; ;) {
        const j = olha(17); let run, niv;
        if (j >> 15 === 2) { at += 2; break; }
        if (j >> 11 === 1) { at += 6; const c = olha(16); at += 16; run = c >> 10; niv = c & 1023; if (niv & 512) niv -= 1024; }
        else {
          const e = lut[j >> 1] * 4 - 4; if (e < 0) throw new Error("vídeo estragado no disco");
          const b = AC[e + 1]; run = AC[e + 2]; niv = (j >> (16 - b)) & 1 ? -AC[e + 3] : AC[e + 3]; at += b + 1;
        }
        idx += run + 1; if (idx > 63) throw new Error("vídeo estragado no disco");
        co[ZIGZAG[idx]] = Math.max(-1024, Math.min(1023, qs ? Math.trunc((niv * QUANT[ZIGZAG[idx]] * qs + 4) / 8) : niv * 2));
      }
      for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) { let s = 0; for (let u = 0; u < 8; u++) s += cos[u * 8 + x] * co[y * 8 + u]; li[y * 8 + x] = s; }
      for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) { let s = 0; for (let u = 0; u < 8; u++) s += cos[u * 8 + y] * li[u * 8 + x]; dest[pos + y * passo + x] = s; }
    };
    for (let mx = 0; mx < W; mx += 16) for (let my = 0; my < H; my += 16) {
      const c = (my / 2) * (W / 2) + mx / 2; bloco(C[0], c, W / 2); bloco(C[1], c, W / 2); /* Cr, Cb */
      for (let b = 0; b < 4; b++) bloco(Y, (my + (b >> 1) * 8) * W + mx + (b & 1) * 8, W);
    }
    const rgba = new Uint8ClampedArray(W * H * 4), w2 = W / 2, h2 = H / 2;
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
      const fx = (x - .5) / 2, fy = (y - .5) / 2, x0 = Math.max(0, Math.floor(fx)), y0 = Math.max(0, Math.floor(fy)), x1 = Math.min(w2 - 1, Math.floor(fx) + 1), y1 = Math.min(h2 - 1, Math.floor(fy) + 1);
      const a = fx - Math.floor(fx), b = fy - Math.floor(fy), m = (p) => (p[y0 * w2 + x0] * (1 - a) + p[y0 * w2 + x1] * a) * (1 - b) + (p[y1 * w2 + x0] * (1 - a) + p[y1 * w2 + x1] * a) * b;
      const l = Y[y * W + x] + 128, cr = m(C[0]), cb = m(C[1]), o = (y * W + x) * 4;
      rgba[o] = l + 1.402 * cr; rgba[o + 1] = l - .3437 * cb - .7143 * cr; rgba[o + 2] = l + 1.772 * cb; rgba[o + 3] = 255;
    }
    return rgba;
  }

  const cabe = (q) => q.lista.length * 2016 - CAB;

  /* Põe o MPEG-2 nos setores do vídeo e devolve o disco novo (um Blob que aponta para o arquivo do jogador).
   * inicios: por imagem, onde começa o grupo que ela abre (ou -1); fins: onde cada imagem acaba. m: imagens por quadro. */
  function grava(bin, disco, fluxo, inicios, fins, m) {
    const { todas, quadros } = disco, TAM = POR_COPIA * SETOR, tam = fluxo.length + 4 + MARGEM * 2;
    const f = new Uint8Array(tam); f.set(fluxo); f.set([0, 0, 1, 0xb7], fluxo.length);
    let pos = 0, g = 0, folga = Infinity;
    const novo = todas.slice();
    quadros.forEach(({ lista }, i) => {
      const q = i + 1, total = lista.length, precisa = fins[q * m] + MARGEM, gasto = i ? fins[i * m] : 0;
      let usado = Math.min(tam - pos, cabe(quadros[i])), gop = 0xffff;
      if (pos + usado > gasto + ADIANTE) usado = Math.max(0, gasto + ADIANTE - pos);
      if (pos + usado < precisa) throw new Error(`o quadro ${q} do vídeo novo não chega a tempo`);
      folga = Math.min(folga, pos + usado - precisa);
      while (g < inicios.length && (inicios[g] < 0 || inicios[g] < pos)) g++;
      if (g < inicios.length && inicios[g] < pos + usado) gop = (inicios[g] - pos) + (g + 1) * 65536;
      const d = new Uint8Array(total * 2016), v = new DataView(d.buffer);
      v.setUint16(0, 32, true); v.setUint16(2, 0x3800, true); v.setUint16(4, 1, true); v.setUint16(6, 2, true); v.setUint16(8, 0x7fc0, true);
      [MAGICA, q, pos, usado, precisa, gop, m].forEach((x, k) => v.setUint32(12 + k * 4, x, true));
      d.set(f.subarray(pos, pos + usado), CAB); pos += usado;
      for (let c = 0; c < COPIAS; c++) lista.forEach((n, k) => {
        const s = novo.subarray(c * TAM + n * SETOR, c * TAM + (n + 1) * SETOR);
        new DataView(s.buffer, s.byteOffset).setUint32(36, total * 2016, true);
        s.set(d.subarray(0, 8), 44); s.set(d.subarray(k * 2016, (k + 1) * 2016), 56); fechaSetor(s);
      });
    });
    const a = INICIO * SETOR;
    return { bin: new Blob([bin.slice(0, a), novo, bin.slice(a + novo.length)], { type: "application/octet-stream" }), folga };
  }
  return { abre, decodifica, grava, cabe, QUADROS, ADIANTE, MARGEM, AC, ZIGZAG };
})();
if (typeof module !== "undefined") module.exports = AberturaDisco;
