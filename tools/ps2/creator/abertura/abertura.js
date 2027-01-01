/* A abertura em 640x480 a 30 quadros por segundo, feita no navegador a partir do disco do próprio jogador: lê o
 * vídeo (disco.js), melhora e cria os quadros do meio na placa de vídeo (rede.js), converte para o formato do PS2
 * (mpeg2.js) e devolve o disco novo. Nada é gravado no arquivo do jogador. */
const Abertura = (() => {
  /* modelos(nome) -> Promise<{ param: texto, bin: Uint8Array }>; avisa(fração, texto); para.agora: o jogador desistiu */
  async function melhora(bin, modelos, avisa, para = {}) {
    const checa = () => { if (para.agora) { const e = new Error("cancelado"); e.cancelado = true; throw e; } };
    avisa(0, "Lendo a abertura do disco…");
    const disco = await AberturaDisco.abre(bin), nq = disco.quadros.length, total = nq * 2 + 1, B = 640 * 480, soltar = [];
    const dev = await Rede.placa(); if (!dev) throw new Error("este navegador não usa a placa de vídeo");
    try {
      const im = await modelos("imagem"), me = await modelos("meio");
      const img = Rede.passador(dev, Rede.monta(dev, im.param, im.bin, { data: [320, 240, 3] }, true), ["data"], 320, 240); soltar.push(img);
      const rm = Rede.monta(dev, me.param, me.bin, { in0: [640, 480, 3], in1: [640, 480, 3], in2: [640, 480, 1] }, false);
      dev.queue.writeBuffer(rm.ent.in2.b, 0, new Float32Array(B * 4).fill(.5)); /* no meio dos dois quadros */
      const meio = Rede.passador(dev, rm, ["in0", "in1"], 640, 480); soltar.push(meio);
      /* As imagens são feitas na ordem, um pouco antes de o conversor pedir; ficam em Blobs, que o navegador pode
       * pôr em disco, para a segunda passada. */
      const prontas = [], nova = async (q) => { checa(); return img(AberturaDisco.decodifica(disco.quadros[q].dados)); };
      const guarda = (rgba) => { const [y, b, r] = Mpeg2.yuv(rgba), t = new Uint8Array(B * 3 / 2); t.set(y); t.set(b, B); t.set(r, B * 5 / 4); return new Blob([t]); };
      let atual = nova(0);
      for (let q = 0; q < nq; q++) {
        const a = atual, s = q + 1 < nq ? a.then(() => nova(q + 1)) : a; atual = s;
        prontas.push(a.then(guarda)); prontas.push(q + 1 < nq ? Promise.all([a, s]).then(([x, y]) => meio(x, y)).then(guarda) : prontas[prontas.length - 1]);
      }
      prontas.push(prontas[prontas.length - 1]); prontas.forEach((p) => p.catch(() => {})); /* o erro sai em quem espera */
      const le = async (n) => { checa(); const t = new Uint8Array(await (await prontas[n]).arrayBuffer()); return [t.subarray(0, B), t.subarray(B, B * 5 / 4), t.subarray(B * 5 / 4)]; };
      const t0 = Date.now();
      const r = await Mpeg2.converte(disco, AberturaDisco, le, total, (p) => {
        const s = (Date.now() - t0) / 1000, falta = p > .03 ? s / p * (1 - p) : 0;
        avisa(p, `Melhorando a abertura… ${Math.round(p * 100)}%${falta ? ` · falta${falta < 90 ? `m uns ${Math.max(5, Math.ceil(falta / 5) * 5)} segundos` : `m uns ${Math.ceil(falta / 60)} minutos`}` : ""}`);
      });
      checa();
      return { bin: AberturaDisco.grava(bin, disco, r.fluxo, r.inicios, r.fins, r.m).bin, segundos: (Date.now() - t0) / 1000, placa: dev.nome };
    } finally { para.agora = true; soltar.forEach((f) => f.fim()); dev.destroy(); }
  }
  const pode = async () => { try { const d = await Rede.placa(); if (!d) return false; d.destroy(); return true; } catch { return false; } };
  return { melhora, pode };
})();
