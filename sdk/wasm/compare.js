// Runs the same inputs through a game's native verifier and its wasm one: outputs must be
// byte-identical, and the wasm must import nothing.
// usage: node compare.js out/NAME-verifier.wasm out/NAME-verify-native vectors.json
const fs = require('fs'), { execFileSync } = require('child_process');
const [wasmPath, nativePath, vecPath] = process.argv.slice(2);
const wasm = new WebAssembly.Module(fs.readFileSync(wasmPath));
if (WebAssembly.Module.imports(wasm).length) { console.error('FAIL: the verifier has imports', WebAssembly.Module.imports(wasm)); process.exit(1); }
function runWasm(input) {
  const inst = new WebAssembly.Instance(wasm, {});
  if (inst.exports._initialize) inst.exports._initialize();
  const bytes = Buffer.from(input);
  const p = inst.exports.alloc(bytes.length);
  new Uint8Array(inst.exports.memory.buffer, p, bytes.length).set(bytes);
  const t = Date.now();
  const r = inst.exports.verify(p, bytes.length);
  const ms = Date.now() - t;
  return [Buffer.from(inst.exports.memory.buffer, Number(r >> 32n), Number(r & 0xffffffffn)).toString(), ms];
}
const runNative = (input) => execFileSync(nativePath, { input }).toString().trim();
const cases = [];
for (const v of JSON.parse(fs.readFileSync(vecPath))) {
  const base = { seed: v.seed, params: v.params, record: v.record };
  cases.push([(v.won ? 'won ' : 'lost ') + v.hash, base, v]);
  const flip = (h, at) => h.slice(0, at) + ((parseInt(h[at], 16) ^ 1).toString(16)) + h.slice(at + 1);
  cases.push(['tampered byte', { ...base, record: flip(base.record, Math.floor(base.record.length / 2)) }]);
  cases.push(['other seed', { ...base, seed: 'ab' + base.seed.slice(2) }]);
  cases.push(['truncated', { ...base, record: base.record.slice(0, base.record.length - 8) }]);
}
cases.push(['junk', { seed: 'x', record: 'zz' }]);
let bad = 0;
for (const [name, input, v] of cases) {
  const s = JSON.stringify(input);
  const [w, ms] = runWasm(s), n = runNative(s);
  const same = w === n;
  const out = JSON.parse(w);
  let note = `ok=${out.ok} ${out.reason || ''}`.trim();
  if (v && v.won && !out.ok) { bad++; note += ' <- a won game refused'; }
  if (v && out.hash !== undefined && out.hash !== v.hash && v.won) { bad++; note += ' <- hash differs'; }
  if (!same) {
    bad++;
    // Where do they part ways? Trace both, tick by tick (the first entry is the state before tick 0:
    // a difference there is in how the game is made from the seed).
    const t = JSON.stringify({ ...input, trace: 1 });
    const tw = JSON.parse(runWasm(t)[0]).trace || [], tn = JSON.parse(runNative(t)).trace || [];
    let at = -1;
    for (let i = 0; i < Math.max(tw.length, tn.length); i++) if (JSON.stringify(tw[i]) !== JSON.stringify(tn[i])) { at = i; break; }
    note += at < 0 ? ' (traces agree: the difference is in the output)' : ` <- first differs at tick ${(tw[at] || tn[at])[0]}${at === 0 ? ' (the game made from the seed already differs)' : ''}: wasm ${JSON.stringify(tw[at])} native ${JSON.stringify(tn[at])}`;
  }
  console.log(`${same ? 'same' : 'DIFF'} ${ms}ms ${name}: ${note}`);
}
console.log(bad ? `FAIL (${bad})` : `ok: ${cases.length} cases agree, no imports`);
process.exit(bad ? 1 : 0);
