/* Conversor MPEG-2 (640x480, progressivo, quadros I e P) para o IPU do PS2, no mesmo formato que o
 * tools/ps2/abertura/LEIA-ME.md gera com o ffmpeg. Duas passadas: a primeira mede cada imagem, a segunda usa a
 * melhor qualidade que o ritmo de leitura do disco permite (a conta do tools/ps2/abertura/troca_abertura640.c). */
const Mpeg2 = (() => {
  const W = 640, H = 480, MW = 40, MH = 30, W2 = 320, H2 = 240, GRUPO = 30;
  const INTRA = [8,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83];
  const cod = (s) => s.split(" ").map((c) => [parseInt(c, 2), c.length]);
  /* Tabelas do MPEG: avanço de macrobloco, movimento, blocos codificados, tamanho do DC. */
  const AVANCO = cod("1 011 010 0011 0010 00011 00010 0000111 0000110 00001011 00001010 00001001 00001000 00000111 00000110 0000010111 0000010110 0000010101 0000010100 0000010011 0000010010 00000100011 00000100010 00000100001 00000100000 00000011111 00000011110 00000011101 00000011100 00000011011 00000011010 00000011001 00000011000");
  const MOV = cod("1 01 001 0001 000011 0000101 0000100 0000011 000001011 000001010 000001001 0000010001 0000010000 0000001111 0000001110 0000001101 0000001100");
  const DCY = cod("100 00 01 101 110 1110 11110 111110 1111110 11111110 111111110 111111111"), DCC = cod("00 01 10 110 1110 11110 111110 1111110 11111110 111111110 1111111110 1111111111");
  const CBP = []; {
    const ordem = [60,4,8,16,32,12,48,20,40,28,44,52,56,1,61,2,62,24,36,3,63,5,9,17,33,6,10,18,34,7,11,19,35,13,49,21,41,14,50,22,42,15,51,23,43,25,37,26,38,29,45,53,57,30,46,54,58,31,47,55,59,27,39,0];
    cod("111 1101 1100 1011 1010 10011 10010 10001 10000 01111 01110 01101 01100 01011 01010 01001 01000 001111 001110 001101 001100 0010111 0010110 0010101 0010100 0010011 0010010 0010001 0010000 00011111 00011110 00011101 00011100 00011011 00011010 00011001 00011000 00010111 00010110 00010101 00010100 00010011 00010010 00010001 00010000 00001111 00001110 00001101 00001100 00001011 00001010 00001001 00001000 00000111 00000110 00000101 00000100 000000111 000000110 000000101 000000100 000000011 000000010 000000001").forEach((c, i) => { CBP[ordem[i]] = c; });
  }
  const c8 = new Float32Array(64);
  for (let u = 0; u < 8; u++) for (let x = 0; x < 8; x++) c8[u * 8 + x] = (u ? 1 : Math.SQRT1_2) * Math.cos((2 * x + 1) * u * Math.PI / 16) / 2;
  const t8 = new Float32Array(64), [A, B, C, D, E, F, G] = [.5 * Math.SQRT1_2, c8[8], c8[16], c8[24], c8[40], c8[48], c8[56]];
  function dct(s, d) {
    for (let p = 0; p < 2; p++) {
      const e = p ? t8 : s, o = p ? d : t8;
      for (let i = 0; i < 8; i++) {
        const k = i * 8, s0 = e[k] + e[k + 7], s1 = e[k + 1] + e[k + 6], s2 = e[k + 2] + e[k + 5], s3 = e[k + 3] + e[k + 4];
        const d0 = e[k] - e[k + 7], d1 = e[k + 1] - e[k + 6], d2 = e[k + 2] - e[k + 5], d3 = e[k + 3] - e[k + 4];
        const a = s0 + s3, b = s1 + s2, c = s0 - s3, f = s1 - s2;
        o[i] = A * (a + b); o[i + 32] = A * (a - b); o[i + 16] = C * c + F * f; o[i + 48] = F * c - C * f;
        o[i + 8] = B * d0 + D * d1 + E * d2 + G * d3; o[i + 24] = D * d0 - G * d1 - B * d2 - E * d3;
        o[i + 40] = E * d0 - B * d1 + G * d2 + D * d3; o[i + 56] = G * d0 - E * d1 + D * d2 - B * d3;
      }
    }
  }
  function idct(s, d) {
    for (let p = 0; p < 2; p++) {
      const e = p ? t8 : s, o = p ? d : t8;
      for (let i = 0; i < 8; i++) {
        const k = i * 8, a = A * (e[k] + e[k + 4]), b = A * (e[k] - e[k + 4]), c = C * e[k + 2] + F * e[k + 6], f = F * e[k + 2] - C * e[k + 6];
        const q1 = e[k + 1], q3 = e[k + 3], q5 = e[k + 5], q7 = e[k + 7];
        const d0 = B * q1 + D * q3 + E * q5 + G * q7, d1 = D * q1 - G * q3 - B * q5 - E * q7, d2 = E * q1 - B * q3 + G * q5 + D * q7, d3 = G * q1 - E * q3 + D * q5 - B * q7;
        const s0 = a + c, s3 = a - c, s1 = b + f, s2 = b - f;
        o[i] = s0 + d0; o[i + 56] = s0 - d0; o[i + 8] = s1 + d1; o[i + 48] = s1 - d1;
        o[i + 16] = s2 + d2; o[i + 40] = s2 - d2; o[i + 24] = s3 + d3; o[i + 32] = s3 - d3;
      }
    }
  }

  /* RGBA 640x480 -> Y, Cb, Cr (BT.601, 16 a 235; a cor na posição do MPEG-2: à esquerda, entre as linhas) */
  function yuv(rgba) {
    const y = new Uint8Array(W * H), cb = new Uint8Array(W2 * H2), cr = new Uint8Array(W2 * H2);
    for (let i = 0, o = 0; i < W * H; i++, o += 4) y[i] = (16839 * rgba[o] + 33059 * rgba[o + 1] + 6420 * rgba[o + 2] + 1081344) >> 16;
    for (let j = 0; j < H2; j++) for (let i = 0; i < W2; i++) {
      const o = (j * 2 * W + i * 2) * 4, l = i ? -4 : 0, s = W * 4;
      const m = (k) => rgba[o + k + l] + 2 * rgba[o + k] + rgba[o + k + 4] + rgba[o + k + l + s] + 2 * rgba[o + k + s] + rgba[o + k + 4 + s];
      const r = m(0) / 8, g = m(1) / 8, b = m(2) / 8, p = j * W2 + i;
      cb[p] = -.148223 * r - .290993 * g + .439216 * b + 128.5; cr[p] = .439216 * r - .367788 * g - .071427 * b + 128.5;
    }
    return [y, cb, cr];
  }

  /* Código do nível: [código, bits] por (zeros antes, nível) da tabela B.14 */
  let ac = null, ZZ;
  function prepara(disco) {
    ZZ = disco.ZIGZAG; ac = { c: new Uint16Array(64 * 64), b: new Uint8Array(64 * 64).fill(24) };
    for (let i = 0; i < disco.AC.length; i += 4) { const k = disco.AC[i + 2] * 64 + disco.AC[i + 3]; ac.c[k] = disco.AC[i]; ac.b[k] = disco.AC[i + 1] + 1; }
  }

  class Saida {
    constructor() { this.b = new Uint8Array(1 << 21); /* mais que o pior caso: 24 bits por coeficiente */ this.n = 0; this.a = 0; this.r = 0; }
    p(v, n) { /* até 24 bits */
      this.a = (this.a << n) | v; this.r += n;
      while (this.r >= 8) { this.r -= 8; this.b[this.n++] = this.a >>> this.r; }
      this.a &= (1 << this.r) - 1;
    }
    c(par) { this.p(par[0], par[1]); }
    marca(x) { if (this.r) this.p(0, 8 - this.r); this.p(0, 16); this.p(1, 8); this.p(x, 8); }
  }

  /* Codifica uma imagem. ant: a imagem decodificada anterior (null: quadro I). q: passo (1 a 31). vet: vetores da
   * primeira passada. Devolve os bytes, a imagem decodificada e os vetores. */
  function imagem([sy, sb, sr], ant, q, n, vet) {
    const o = new Saida(), intra = !ant, rec = [new Uint8Array(W * H), new Uint8Array(W2 * H2), new Uint8Array(W2 * H2)];
    const ry = ant && ant[0], mvx = new Int16Array(MW * MH), mvy = new Int16Array(MW * MH), modo = new Uint8Array(MW * MH); /* 1: intra */
    const pred = [new Uint8Array(256), new Uint8Array(64), new Uint8Array(64)], tp = new Uint8Array(256);
    if (!intra) { /* procura de movimento: vizinhos, losango e meio ponto */
      const sad = (x, y, px, py, lim) => { let s = 0; for (let j = 0; j < 16; j++) { let a = (y + j) * W + x, b = (py + j) * W + px; for (let i = 0; i < 16; i++) { const d = sy[a++] - ry[b++]; s += d < 0 ? -d : d; } if (s >= lim) return s; } return s; };
      for (let my = 0; my < MH; my++) for (let mx = 0; mx < MW; mx++) {
        const m = my * MW + mx, x = mx * 16, y = my * 16; let bx = 0, by = 0, lx = 0, ly = 0;
        if (mx) { lx = mvx[m - 1]; ly = mvy[m - 1]; }
        const custo = (vx, vy) => (Math.abs(vx - lx) + Math.abs(vy - ly)) * q * .35 + (vx || vy ? q * 2 : 0);
        let best = sad(x, y, x, y, 1e9);
        const tenta = (vx, vy) => {
          if (x + vx < 0 || y + vy < 0 || x + vx > W - 16 || y + vy > H - 16 || vx < -60 || vx > 60 || vy < -60 || vy > 60) return false;
          const c = custo(vx * 2, vy * 2); if (c >= best) return false;
          const s = sad(x, y, x + vx, y + vy, best - c) + c; if (s < best) { best = s; bx = vx; by = vy; return true; } return false;
        };
        const cand = []; if (mx) cand.push(m - 1); if (my) { cand.push(m - MW); if (mx < MW - 1) cand.push(m - MW + 1); }
        for (const c of cand) tenta(mvx[c] >> 1, mvy[c] >> 1);
        if (vet) for (const c of [m, m + 1, m + MW]) if (c < MW * MH) tenta(vet.x[c] >> 1, vet.y[c] >> 1);
        for (let p = best > 1500 ? 8 : 2; p; p >>= 1) for (let k = 0; k < 12; k++) { const cx = bx, cy = by; if (!(tenta(cx + p, cy) | tenta(cx - p, cy) | tenta(cx, cy + p) | tenta(cx, cy - p))) break; }
        let hx = bx * 2, hy = by * 2; const cx = hx, cy = hy;
        for (let dy = -1; dy < 2; dy++) for (let dx = -1; dx < 2; dx++) if (dx || dy) {
          const vx = cx + dx, vy = cy + dy, px = x * 2 + vx, py = y * 2 + vy; if (px < 0 || py < 0 || px > (W - 16) * 2 || py > (H - 16) * 2) continue;
          const c = custo(vx, vy); if (c >= best) continue;
          comp(ry, W, px, py, tp, 16); let s = c; for (let j = 0; j < 16 && s < best; j++) { let a = (y + j) * W + x; for (let i = 0; i < 16; i++) { const d = sy[a++] - tp[j * 16 + i]; s += d < 0 ? -d : d; } }
          if (s < best) { best = s; hx = vx; hy = vy; }
        }
        let med = 0, va = 0; for (let j = 0; j < 16; j++) for (let i = 0; i < 16; i++) med += sy[(y + j) * W + x + i]; med >>= 8;
        for (let j = 0; j < 16; j++) for (let i = 0; i < 16; i++) { const d = sy[(y + j) * W + x + i] - med; va += d < 0 ? -d : d; }
        mvx[m] = hx; mvy[m] = hy; if (va + 60 * q < best) { modo[m] = 1; mvx[m] = mvy[m] = 0; }
      }
    }
    let maior = 0; for (let i = 0; i < MW * MH; i++) maior = Math.max(maior, Math.abs(mvx[i]), Math.abs(mvy[i]));
    let fc = 1; while ((16 << (fc - 1)) <= maior) fc++;

    if (intra) { /* sequência, extensão e grupo fechado */
      o.marca(0xb3); o.p(W, 12); o.p(H, 12); o.p(1, 4); o.p(5, 4); o.p(5125, 18); o.p(1, 1); o.p(49, 10); o.p(0, 3);
      o.marca(0xb5); o.p(1, 4); o.p(0x48, 8); o.p(1, 1); o.p(1, 2); o.p(0, 4); o.p(0, 12); o.p(1, 1); o.p(0, 8); o.p(0, 8);
      o.marca(0xb8); const s = n / 30 | 0; o.p(0, 12); o.p(1, 1); o.p(s, 6); o.p(n % 30, 6); o.p(1, 1); o.p(0, 1);
    }
    o.marca(0); o.p(n % GRUPO, 10); o.p(intra ? 1 : 2, 3); o.p(0xffff, 16); if (!intra) { o.p(0, 1); o.p(7, 3); } o.p(0, 1);
    o.marca(0xb5); o.p(8, 4); o.p(intra ? 0xff : fc * 16 + fc, 8); o.p(0xff, 8); o.p(0, 2); o.p(3, 2); o.p(0, 1); o.p(1, 1); o.p(0, 1); o.p(0, 1); o.p(0, 1); o.p(0, 1); o.p(0, 1); o.p(1, 1); o.p(1, 1); o.p(0, 1);

    const res = new Float32Array(64), co = new Float32Array(64), nv = Array.from({ length: 6 }, () => new Int16Array(64)), ult = new Int8Array(6), qe = q * 2;
    const movimento = (v, ant2) => { /* vetor: diferença para o anterior */
      const f = 1 << (fc - 1), faixa = 32 * f; let d = v - ant2; if (d < -16 * f) d += faixa; if (d >= 16 * f) d -= faixa;
      if (!d) return o.p(1, 1);
      const a = Math.abs(d) - 1, c = (a >> (fc - 1)) + 1; o.c(MOV[c]); o.p(d < 0 ? 1 : 0, 1); if (fc > 1) o.p(a & (f - 1), fc - 1);
    };
    for (let my = 0; my < MH; my++) {
      o.marca(my + 1); o.p(q, 5); o.p(0, 1);
      let pula = 0, px = 0, py = 0; const dc = [128, 128, 128];
      for (let mx = 0; mx < MW; mx++) {
        const m = my * MW + mx, in1 = intra || modo[m] === 1; let cbp = 0;
        if (!in1) { const x = mx * 32 + mvx[m], y = my * 32 + mvy[m], cx = mx * 16 + Math.trunc(mvx[m] / 2), cy = my * 16 + Math.trunc(mvy[m] / 2); comp(ry, W, x, y, pred[0], 16); comp(ant[1], W2, cx, cy, pred[1], 8); comp(ant[2], W2, cx, cy, pred[2], 8); }
        for (let b = 0; b < 6; b++) {
          const pl = b < 4 ? 0 : b - 3, src = pl ? (pl === 1 ? sb : sr) : sy, L = pl ? W2 : W, pos = pl ? my * 8 * L + mx * 8 : (my * 16 + (b >> 1) * 8) * L + mx * 16 + (b & 1) * 8;
          const pp = pl ? 0 : (b >> 1) * 128 + (b & 1) * 8, pL = pl ? 8 : 16, pr = pred[pl], z = nv[b], r = rec[pl];
          for (let j = 0; j < 8; j++) for (let i = 0; i < 8; i++) res[j * 8 + i] = src[pos + j * L + i] - (in1 ? 0 : pr[pp + j * pL + i]);
          dct(res, co); let u = -1, soma = 0;
          if (in1) { z[0] = Math.round(co[0] / 8); u = 0; }
          for (let k = in1 ? 1 : 0; k < 64; k++) {
            const p = ZZ[k], passo = in1 ? INTRA[p] * qe / 16 : qe, a = Math.abs(co[p]) / passo;
            let l = in1 ? (a + .36) | 0 : (a - .16) > 0 ? (a + .18 + (a < 1 ? 0 : .07)) | 0 : 0; if (l > 2047) l = 2047;
            if (l === 1 && k - u > 14 && a < .98) l = 0; /* um nível sozinho lá na frente custa caro */
            z[k] = co[p] < 0 ? -l : l; if (l) { u = k; soma += l; }
          }
          if (!in1 && u >= 0 && soma <= 1 && u > 2) u = -1;
          ult[b] = u; if (!in1 && u >= 0) cbp |= 32 >> b;
          /* decodifica como o IPU: multiplica, limita, acerta a paridade e volta */
          if (u < 0) { for (let j = 0; j < 8; j++) for (let i = 0; i < 8; i++) r[pos + j * L + i] = pr[pp + j * pL + i]; continue; }
          co.fill(0); let par = 0;
          for (let k = 0; k <= u; k++) { const v = z[k]; if (!v && !(in1 && !k)) continue; const p = ZZ[k];
            let c = in1 ? (k ? Math.trunc(v * INTRA[p] * qe / 16) : v * 8) : Math.trunc((2 * v + (v > 0 ? 1 : -1)) * 16 * qe / 32); c = c > 2047 ? 2047 : c < -2048 ? -2048 : c; co[p] = c; par ^= c & 1; }
          if (!par) co[63] += co[63] & 1 ? -1 : 1;
          idct(co, res);
          for (let j = 0; j < 8; j++) for (let i = 0; i < 8; i++) { const v = Math.round(res[j * 8 + i]) + (in1 ? 0 : pr[pp + j * pL + i]); r[pos + j * L + i] = v < 0 ? 0 : v > 255 ? 255 : v; }
        }
        const ponta = !mx || mx === MW - 1, vx = mvx[m], vy = mvy[m];
        if (!in1 && !cbp && !vx && !vy && !ponta) { pula++; px = py = 0; dc.fill(128); continue; }
        if (pula > 32) { o.p(8, 11); pula -= 33; } o.c(AVANCO[pula]); pula = 0;
        if (in1) { o.c(intra ? [1, 1] : [3, 5]); px = py = 0; }
        else {
          dc.fill(128);
          if (vx || vy || !cbp) { o.c(cbp ? [1, 1] : [1, 3]); movimento(vx, px); movimento(vy, py); px = vx; py = vy; } else { o.c([1, 2]); px = py = 0; }
          if (cbp) o.c(CBP[cbp]);
        }
        for (let b = 0; b < 6; b++) {
          if (!in1 && !(cbp & (32 >> b))) continue;
          const z = nv[b], u = ult[b]; let k = 0, zeros = 0;
          if (in1) { const pl = b < 4 ? 0 : b - 3, d = z[0] - dc[pl]; dc[pl] = z[0]; const a = Math.abs(d), t = a ? 32 - Math.clz32(a) : 0; o.c((pl ? DCC : DCY)[t]); if (t) o.p(d > 0 ? d : d + (1 << t) - 1, t); k = 1; }
          for (let prim = !in1; k <= u; k++) {
            const v = z[k]; if (!v) { zeros++; continue; } const a = v < 0 ? -v : v, s = v < 0 ? 1 : 0;
            if (prim && !zeros && a === 1) o.p(2 | s, 2);
            else if (a < 64 && zeros < 32 && ac.b[zeros * 64 + a] < 24) o.p(ac.c[zeros * 64 + a] << 1 | s, ac.b[zeros * 64 + a]);
            else { o.p(1, 6); o.p(zeros, 6); o.p(v & 4095, 12); }
            prim = false; zeros = 0;
          }
          o.p(2, 2);
        }
      }
    }
    if (o.r) o.p(0, 8 - o.r);
    return { bytes: o.b.slice(0, o.n), rec, vet: { x: mvx, y: mvy } };
  }
  /* Recorte com meio ponto (px, py em meios pontos) */
  function comp(r, L, px, py, d, t) {
    const x = px >> 1, y = py >> 1, hx = px & 1, hy = py & 1; let o = 0;
    for (let j = 0; j < t; j++) { let a = (y + j) * L + x;
      if (!hx && !hy) for (let i = 0; i < t; i++) d[o++] = r[a++];
      else if (hx && hy) for (let i = 0; i < t; i++, a++) d[o++] = (r[a] + r[a + 1] + r[a + L] + r[a + L + 1] + 2) >> 2;
      else { const k = hx ? 1 : L; for (let i = 0; i < t; i++, a++) d[o++] = (r[a] + r[a + k] + 1) >> 1; } }
  }

  /* imagens(n) -> Promise<[y, cb, cr]>; total: 693 ou 347 (a última repetida); quadros: os do disco. */
  async function converte(disco, aberturaDisco, imagens, total, avisa) {
    prepara(aberturaDisco);
    const { ADIANTE, MARGEM } = aberturaDisco, nq = disco.quadros.length, m = (total - 1) / nq, cabe = disco.quadros.map(aberturaDisco.cabe);
    const Q1 = 6, bits = new Float64Array(total), vets = []; let ant = null;
    const respira = () => new Promise((r) => { const c = new MessageChannel(); c.port1.onmessage = () => { c.port1.close(); r(); }; c.port2.postMessage(0); });
    for (let n = 0; n < total; n++) {
      const r = imagem(await imagens(n), n % GRUPO ? ant : null, Q1, n, vets[n - 1]); ant = r.rec; bits[n] = r.bytes.length; vets.push(r.vet);
      if (!(n % 8)) { avisa(n / total / 2); await respira(); }
    }
    /* O que chegou do disco até o fim do quadro i, se cada imagem gastar o que se prevê: dá para usar o passo x? */
    const preve = (n, x) => 1100 + Math.max(0, bits[n] - 1100) * (Q1 / (n % GRUPO ? x : Math.max(1, x * .8))) ** 1.05 * corr;
    let corr = 1, pos = 0, feito = 0, fim = 0; const fins = [], inicios = [], partes = [], passos = [];
    /* pos: fluxo já entregue pelo disco; fim: fluxo já gasto. Imagem n do quadro i = (n-1)/m, com a 0 junto da 1. */
    const serve = (n0, x) => {
      let p = pos, f = fim; let gasto = feito ? fins[feito * m] : 0, n = n0;
      for (let i = feito; i < nq; i++) {
        if (i > feito && p + cabe[i] >= gasto + ADIANTE) return true; /* o disco já entregou o máximo: poupar mais não adianta */
        p = Math.min(p + cabe[i], gasto + ADIANTE);
        for (; n <= (i + 1) * m; n++) f += preve(n, x);
        if (p < f + MARGEM + 1500) return false; gasto = f;
      }
      return true;
    };
    ant = null;
    for (let n = 0; n < total; n++) {
      let a = 2, b = 31; /* abaixo de 2 a imagem não melhora e pesa no IPU */ for (let k = 0; k < 12; k++) { const c = (a + b) / 2; if (serve(n, c)) b = c; else a = c; }
      const ent = await imagens(n), i = Math.max(0, Math.ceil(n / m) - 1), I = !(n % GRUPO);
      let q = Math.max(2, Math.min(31, Math.round(I ? b * .8 : b + (((n * 5) % 8) / 8 - .44)))), r;
      const limite = Math.min(pos + cabe[i], (i ? fins[i * m] : 0) + ADIANTE) - MARGEM - 600;
      for (;;) { r = imagem(ent, I ? null : ant, q, n, vets[n]); if (fim + r.bytes.length <= limite || q >= 31) break; q = Math.min(31, q + Math.max(1, q >> 3)); }
      if (fim + r.bytes.length > limite + 600) throw new Error(`a imagem ${n} não coube no disco`);
      const esp = 1100 + Math.max(0, bits[n] - 1100) * (Q1 / q) ** 1.05; if (!I) corr = Math.max(.5, Math.min(2, corr * .92 + .08 * r.bytes.length / esp));
      ant = r.rec; inicios.push(I ? fim : -1); fim += r.bytes.length; fins.push(fim); partes.push(r.bytes); passos.push(q);
      while (feito < nq && n >= (feito + 1) * m) { pos = Math.min(pos + cabe[feito], (feito ? fins[feito * m] : 0) + ADIANTE); feito++; }
      if (!(n % 8)) { avisa(.5 + n / total / 2); await respira(); }
    }
    const fluxo = new Uint8Array(fim); let o = 0; for (const p of partes) { fluxo.set(p, o); o += p.length; }
    return { fluxo, inicios, fins, m, passos };
  }
  return { converte, yuv };
})();
if (typeof module !== "undefined") module.exports = Mpeg2;
