/* Roda na placa de vídeo (WebGPU) as redes no formato do ncnn que a abertura usa: realesr-animevideov3 (melhora a
 * imagem; BSD-3, Xintao Wang) e RIFE 4.6 (cria o quadro do meio; MIT, hzwer e nihui). Só as operações delas.
 * Cada valor é um vetor de vec4: [y][x][canal / 4]. */
const Rede = (() => {
  async function placa() {
    if (!navigator.gpu) return null;
    const a = await navigator.gpu.requestAdapter({ powerPreference: "high-performance" }); if (!a) return null;
    const i = a.info || {}; if (a.isFallbackAdapter || i.isFallbackAdapter || /swiftshader|llvmpipe|basic render/i.test(`${i.architecture} ${i.description}`)) return null; /* só o processador: levaria horas */
    const f16 = a.features.has("shader-f16"), dev = await a.requestDevice({ requiredFeatures: f16 ? ["shader-f16"] : [] });
    dev.f16 = f16; dev.nome = `${i.vendor || ""} ${i.architecture || ""}`.trim(); dev.falha = null;
    dev.onuncapturederror = (e) => { dev.falha ??= e.error.message; }; dev.lost.then((l) => { if (l.reason !== "destroyed") dev.falha ??= "a placa de vídeo parou: " + l.message; });
    return dev;
  }
  const meio = (h) => { const s = h >> 15 ? -1 : 1, e = (h >> 10) & 31, m = h & 1023; return e ? s * 2 ** (e - 15) * (1 + m / 1024) : s * 2 ** -14 * m / 1024; };

  /* param, bin: a rede; formas: { entrada: [largura, altura, canais] }; f16: conta com meia precisão */
  function monta(dev, param, bin, formas, f16) {
    f16 &&= dev.f16;
    const U = GPUBufferUsage, tipo = f16 ? "f16" : "f32", V = `vec4<${tipo}>`, MT = `mat4x4<${tipo}>`, TB = f16 ? 8 : 16;
    const dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength); let pos = 0;
    const pesos = (n) => {
      const o = new Float32Array(n), m = dv.getUint32(pos, true); pos += 4;
      if (m === 0x01306b47) { for (let i = 0; i < n; i++, pos += 2) o[i] = meio(dv.getUint16(pos, true)); pos = (pos + 3) & ~3; }
      else if (m === 0) for (let i = 0; i < n; i++, pos += 4) o[i] = dv.getFloat32(pos, true); else throw new Error("pesos em formato desconhecido");
      return o;
    };
    const soltos = (n) => { const o = new Float32Array(n); for (let i = 0; i < n; i++, pos += 4) o[i] = dv.getFloat32(pos, true); return o; };
    const manda = (a) => {
      let d = a; if (f16) { d = new Uint16Array(a.length); for (let i = 0; i < a.length; i++) d[i] = para16(a[i]); }
      const b = dev.createBuffer({ size: (d.byteLength + 3) & ~3, usage: U.STORAGE, mappedAtCreation: true }); new d.constructor(b.getMappedRange()).set(d); b.unmap(); return b;
    };
    const nos = param.trim().split("\n").slice(2).map((l) => {
      const [op, nome, ne, ns, ...r] = l.trim().split(/\s+/); const p = {};
      for (const x of r.slice(+ne + +ns)) { const [k, v] = x.split("="); const n = v.split(",").map(Number); +k <= -23300 ? (p[-k - 23300] = n.slice(1)) : (p[k] = n[0]); }
      return { op, nome, e: r.slice(0, +ne), s: r.slice(+ne, +ne + +ns), p };
    });
    /* Quem usa cada valor por último, para reaproveitar a memória da placa. */
    const raiz = {}, acha = (x) => (raiz[x] ? acha(raiz[x]) : x);
    for (const n of nos) if (n.op === "Split") for (const s of n.s) raiz[s] = n.e[0];
    const ops = nos.filter((n) => n.op !== "Split" && n.op !== "Input"); for (const n of ops) n.e = n.e.map(acha);
    const ultimo = {}; ops.forEach((n, i) => n.e.forEach((x) => { ultimo[x] = i; }));
    const val = {}, livres = [], passos = [], feitos = {}, todos = [];
    const novo = (w, h, c) => {
      const t = w * h * Math.ceil(c / 4) * TB; let k = livres.findIndex((b) => b.size >= t && b.size < t * 2), b;
      if (k >= 0) b = livres.splice(k, 1)[0]; else { b = dev.createBuffer({ size: t, usage: U.STORAGE | U.COPY_DST | U.COPY_SRC }); todos.push(b); }
      return { b, w, h, c };
    };
    for (const k in formas) val[k] = novo(...formas[k]), val[k].fixo = true;
    const roda = (codigo, ent, sai, extra = []) => {
      const cab = `${f16 ? "enable f16;\n" : ""}` + ent.map((e, i) => `@group(0) @binding(${i}) var<storage,read> e${i}:array<${V}>;`).join("") +
        `@group(0) @binding(${ent.length}) var<storage,read_write> s:array<${V}>;` + extra.map(([, t], i) => `@group(0) @binding(${ent.length + 1 + i}) var<storage,read> x${i}:array<${t}>;`).join("") + "\n";
      const txt = cab + codigo, pl = (feitos[txt] ??= dev.createComputePipeline({ layout: "auto", compute: { module: dev.createShaderModule({ code: txt }), entryPoint: "main" } }));
      const g = dev.createBindGroup({ layout: pl.getBindGroupLayout(0), entries: [...ent.map((e) => e.b), sai.b, ...extra.map((x) => x[0])].map((buffer, binding) => ({ binding, resource: { buffer } })) });
      passos.push([pl, g, Math.ceil(sai.w / 8), Math.ceil(sai.h / 8), Math.ceil(sai.c / 4)]);
    };
    const INI = "@compute @workgroup_size(8,8,1) fn main(@builtin(global_invocation_id) g:vec3u){ let x=i32(g.x); let y=i32(g.y); let o=i32(g.z);";
    const lim = (s) => `if(x>=${s.w}||y>=${s.h}){return;}`, grava = (s, v) => `s[(y*${s.w}+x)*${Math.ceil(s.c / 4)}+o]=${v}; }`;
    const um = (i, e, c, q) => `e${i}[(${q})*${Math.ceil(e.c / 4)}+(${c})/4][(${c})%4]`; /* um canal */
    ops.forEach((n, i) => {
      const e = n.e.map((x) => val[x]), a = e[0], p = n.p; let s;
      const C4 = (v) => Math.ceil(v.c / 4), igual = () => (s = novo(a.w, a.h, a.c));
      if (n.op === "Convolution") {
        const st = p[3] || 1, out = p[0], ci = C4(a), co = Math.ceil(out / 4); if (p[1] !== 3 || p[4] !== 1) throw new Error("convolução inesperada");
        const w = pesos(p[6]), b = p[5] ? soltos(out) : new Float32Array(out), W = new Float32Array(co * 9 * ci * 16);
        for (let q = 0, k = 0; q < out; q++) for (let c = 0; c < a.c; c++) for (let j = 0; j < 9; j++) W[(((q >> 2) * 9 + j) * ci + (c >> 2)) * 16 + (c & 3) * 4 + (q & 3)] = w[k++];
        s = novo(Math.ceil(a.w / st), Math.ceil(a.h / st), out);
        roda(`${INI}${lim(s)} var a=x1[o]; for(var k=0;k<9;k++){ let u=x*${st}+k%3-1; let v=y*${st}+k/3-1; if(u<0||v<0||u>=${a.w}||v>=${a.h}){continue;}
          let q=(v*${a.w}+u)*${ci}; let r=(o*9+k)*${ci}; for(var i=0;i<${ci};i++){ a+=x0[r+i]*e0[q+i]; } }
          ${p[9] === 2 ? `a=select(a,a*${tipo}(${p[10][0]}),a<${V}(0));` : ""} ${grava(s, "a")}`, [a], s, [[manda(W), MT], [manda(b), V]]);
      } else if (n.op === "Deconvolution") {
        const out = p[0], ci = C4(a), co = Math.ceil(out / 4); if (p[1] !== 4 || p[3] !== 2 || p[4] !== 1) throw new Error("deconvolução inesperada");
        const w = pesos(p[6]), b = soltos(out), W = new Float32Array(co * 16 * ci * 16);
        for (let q = 0, k = 0; q < out; q++) for (let c = 0; c < a.c; c++) for (let j = 0; j < 16; j++) W[(((q >> 2) * 16 + j) * ci + (c >> 2)) * 16 + (c & 3) * 4 + (q & 3)] = w[k++];
        s = novo(a.w * 2, a.h * 2, out);
        roda(`${INI}${lim(s)} var a=x1[o]; for(var k=0;k<16;k++){ let p=x+1-k%4; let t=y+1-k/4; if(p<0||t<0||(p&1)==1||(t&1)==1){continue;} let u=p/2; let v=t/2; if(u>=${a.w}||v>=${a.h}){continue;}
          let q=(v*${a.w}+u)*${ci}; let r=(o*16+k)*${ci}; for(var i=0;i<${ci};i++){ a+=x0[r+i]*e0[q+i]; } } ${grava(s, "a")}`, [a], s, [[manda(W), MT], [manda(b), V]]);
      } else if (n.op === "PReLU") { const b = soltos(p[0]); igual(); roda(`${INI}${lim(s)} let v=e0[(y*${s.w}+x)*${C4(s)}+o]; ${grava(s, `select(v,v*x0[o],v<${V}(0))`)}`, [a], s, [[manda(b), V]]);
      } else if (n.op === "ReLU" || n.op === "Sigmoid") { igual(); roda(`${INI}${lim(s)} let v=e0[(y*${s.w}+x)*${C4(s)}+o]; ${grava(s, n.op === "ReLU" ? `select(v,v*${tipo}(${p[0]}),v<${V}(0))` : `1/(1+exp(-v))`)}`, [a], s);
      } else if (n.op === "BinaryOp" || n.op === "Eltwise") {
        const k = Math.max(...e.map((v) => v.c)), q = `(y*${a.w}+x)`; s = novo(a.w, a.h, k); const pega = (j) => (e[j].c === 1 && k > 1 ? `${V}(e${j}[${q}].x)` : `e${j}[${q}*${C4(e[j])}+o]`);
        const A = pega(0), B = e[1] ? pega(1) : `${V}(${p[2]})`, [c0, c1] = p[1] && n.op === "Eltwise" ? p[1] : [1, 1];
        const f = n.op === "Eltwise" ? `A*${tipo}(${c0})+B*${tipo}(${c1})` : { 0: "A+B", 1: "A-B", 2: "A*B", 3: "A/B", 7: "B-A" }[p[0] || 0]; if (!f) throw new Error("conta inesperada");
        roda(`${INI}${lim(s)} let A=${A}; let B=${B}; ${grava(s, f)}`, e, s);
      } else if (n.op === "Crop") {
        const c0 = p[9][0], c1 = Math.min(p[10][0], a.c), c = c1 - c0; s = novo(a.w, a.h, c); const q = `y*${a.w}+x`;
        roda(`${INI}${lim(s)} var v=${V}(0); for(var i=0;i<4;i++){ let c=o*4+i; if(c<${c}){ v[i]=${um(0, a, `(c+${c0})`, q)}; } } ${grava(s, "v")}`, [a], s);
      } else if (n.op === "Concat") {
        s = novo(a.w, a.h, e.reduce((t, v) => t + v.c, 0)); let t = 0; const q = `y*${a.w}+x`;
        roda(`${INI}${lim(s)} var v=${V}(0); for(var i=0;i<4;i++){ let c=o*4+i; ${e.map((v, j) => { const r = `if(c>=${t}&&c<${t + v.c}){ v[i]=${um(j, v, `(c-${t})`, q)}; }`; t += v.c; return r; }).join(" ")} } ${grava(s, "v")}`, e, s);
      } else if (n.op === "PixelShuffle") {
        const r = p[0]; s = novo(a.w * r, a.h * r, a.c / r / r);
        roda(`${INI}${lim(s)} var v=${V}(0); let q=(y/${r})*${a.w}+x/${r}; for(var i=0;i<4;i++){ let c=o*4+i; if(c<${s.c}){ let d=c*${r * r}+(y%${r})*${r}+x%${r}; v[i]=${um(0, a, "d", "q")}; } } ${grava(s, "v")}`, [a], s);
      } else if (n.op === "Interp") {
        const fx = p[2], fy = p[1]; s = novo(a.w * fx, a.h * fy, a.c); const c = C4(a), L = (u, v) => `e0[(clamp(${v},0,${a.h - 1})*${a.w}+clamp(${u},0,${a.w - 1}))*${c}+o]`;
        const pos = `let px=(f32(x)+.5)/${fx}.0*1.0-.5; let py=(f32(y)+.5)/${fy}.0-.5;`.replace(/\/([\d.]+?)\.0/g, (_, z) => `/f32(${z})`);
        if (p[0] === 1) roda(`${INI}${lim(s)} ${grava(s, L(`i32(f32(x)/f32(${fx}))`, `i32(f32(y)/f32(${fy}))`))}`, [a], s);
        else if (p[0] === 2) roda(`${INI}${lim(s)} ${pos} let u=i32(floor(px)); let v=i32(floor(py)); let tx=${tipo}(px-floor(px)); let ty=${tipo}(py-floor(py));
          ${grava(s, `mix(mix(${L("u", "v")},${L("u+1", "v")},tx),mix(${L("u", "v+1")},${L("u+1", "v+1")},tx),ty)`)}`, [a], s);
        else roda(`fn k(t:f32)->vec4f{ let a=-.75; let d=vec4f(t+1,t,1-t,2-t); return vec4f(((a*d.x-5*a)*d.x+8*a)*d.x-4*a,((a+2)*d.y-(a+3))*d.y*d.y+1,((a+2)*d.z-(a+3))*d.z*d.z+1,((a*d.w-5*a)*d.w+8*a)*d.w-4*a); }
          ${INI}${lim(s)} ${pos} let u=i32(floor(px)); let v=i32(floor(py)); let kx=k(px-floor(px)); let ky=k(py-floor(py)); var t=${V}(0);
          for(var j=0;j<4;j++){ for(var i=0;i<4;i++){ t+=${L("u+i-1", "v+j-1")}*${tipo}(kx[i]*ky[j]); } } ${grava(s, "t")}`, [a], s);
      } else if (n.op === "rife.Warp") {
        igual(); const c = C4(a), L = (u, v) => `e0[(clamp(${v},0,${a.h - 1})*${a.w}+clamp(${u},0,${a.w - 1}))*${c}+o]`;
        roda(`${INI}${lim(s)} let f=e1[y*${a.w}+x]; let px=f32(x)+f32(f.x); let py=f32(y)+f32(f.y); let u=i32(floor(px)); let v=i32(floor(py)); let tx=${tipo}(px-floor(px)); let ty=${tipo}(py-floor(py));
          ${grava(s, `mix(mix(${L("u", "v")},${L("u+1", "v")},tx),mix(${L("u", "v+1")},${L("u+1", "v+1")},tx),ty)`)}`, e, s);
      } else throw new Error("operação desconhecida: " + n.op);
      val[n.s[0]] = s;
      for (const x of new Set(n.e)) if (ultimo[x] === i && !val[x].fixo) livres.push(val[x].b);
    });
    if (pos !== bin.byteLength) throw new Error(`sobraram pesos: ${pos} de ${bin.byteLength}`);
    const ent = Object.fromEntries(Object.keys(formas).map((k) => [k, val[k]]));
    return { ent, sai: s_(ops, val), f16, tipo, roda: (ps) => { for (const [pl, g, x, y, z] of passos) { ps.setPipeline(pl); ps.setBindGroup(0, g); ps.dispatchWorkgroups(x, y, z); } }, fim: () => todos.forEach((b) => b.destroy()) };
  }
  const s_ = (ops, val) => val[ops[ops.length - 1].s[0]];
  const f1 = new Float32Array(1), u1 = new Uint32Array(f1.buffer);
  function para16(v) { f1[0] = v; const x = u1[0], s = (x >>> 16) & 0x8000, e = ((x >>> 23) & 255) - 112, m = x & 0x7fffff; if (e <= 0) return e < -10 ? s : s | (((m | 0x800000) >> (1 - e)) + 0x1000) >> 13; if (e > 30) return s | 0x7bff; return s + ((e << 10) | (m >> 13)) + ((m >> 12) & 1); }

  /* Passa de RGBA (u32) para os valores da rede e de volta. */
  function troca(dev, rede, de, para, w, h, entra) {
    const f = rede.f16, V = `vec4<${rede.tipo}>`, code = `${f ? "enable f16;\n" : ""}@group(0) @binding(0) var<storage,read> e:array<${entra ? "u32" : V}>; @group(0) @binding(1) var<storage,read_write> s:array<${entra ? V : "u32"}>;
      @compute @workgroup_size(64) fn main(@builtin(global_invocation_id) g:vec3u){ let i=g.y*${w}u+g.x; if(g.x>=${w}u||g.y>=${h}u){return;} ${entra ? `s[i]=${V}(vec4f(unpack4x8unorm(e[i]).xyz,0));` : `s[i]=pack4x8unorm(vec4f(vec3f(e[i].xyz),1));`} }`;
    const pl = dev.createComputePipeline({ layout: "auto", compute: { module: dev.createShaderModule({ code }), entryPoint: "main" } });
    const g = dev.createBindGroup({ layout: pl.getBindGroupLayout(0), entries: [de, para].map((buffer, binding) => ({ binding, resource: { buffer } })) });
    return (ps) => { ps.setPipeline(pl); ps.setBindGroup(0, g); ps.dispatchWorkgroups(Math.ceil(w / 64), h); };
  }

  /* Uma função que leva imagens RGBA (w x h) à rede e traz o RGBA da saída. Várias no ar ao mesmo tempo. */
  function passador(dev, rede, nomes, w, h) {
    const U = GPUBufferUsage, ent = nomes.map(() => dev.createBuffer({ size: w * h * 4, usage: U.STORAGE | U.COPY_DST })), { w: W, h: H } = rede.sai, t = W * H * 4;
    const sai = dev.createBuffer({ size: t, usage: U.STORAGE | U.COPY_SRC }), ins = nomes.map((n, i) => troca(dev, rede, ent[i], rede.ent[n].b, w, h, true)), out = troca(dev, rede, rede.sai.b, sai, W, H, false), livres = [];
    const f = async (...imgs) => {
      imgs.forEach((m, i) => dev.queue.writeBuffer(ent[i], 0, m.buffer, m.byteOffset, m.byteLength));
      const ler = livres.pop() || dev.createBuffer({ size: t, usage: U.COPY_DST | U.MAP_READ }), c = dev.createCommandEncoder(), ps = c.beginComputePass();
      ins.forEach((x) => x(ps)); rede.roda(ps); out(ps); ps.end(); c.copyBufferToBuffer(sai, 0, ler, 0, t); dev.queue.submit([c.finish()]);
      await ler.mapAsync(GPUMapMode.READ); const r = new Uint8Array(ler.getMappedRange()).slice(); ler.unmap(); livres.push(ler);
      if (dev.falha) throw new Error(dev.falha); return r;
    };
    f.fim = () => { [...ent, sai, ...livres].forEach((b) => b.destroy()); rede.fim(); };
    return f;
  }
  return { placa, monta, passador };
})();
