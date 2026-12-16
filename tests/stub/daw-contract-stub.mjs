#!/usr/bin/env node
// daw-contract-stub.mjs - teeth check for daw-contract-test.mjs.
// Serves a fake /api/v1/daw whose /status renames non_turbo_available to
// nonTurboAvailable. The contract test must FAIL against it.
//   node server/scripts/daw-contract-stub.mjs [--port 3911]
//   node server/scripts/daw-contract-test.mjs --base http://127.0.0.1:3911 --quick
// --ok serves a well-formed /status instead (used by the HOT-STEP LINK heartbeat test),
// plus a fake job flow for the HOT-STEP LINK job client:
//   POST /generate (JSON or multipart "request" + "src_audio") -> 202 queued.
//   Validates mode and takes (400 bad_request / unsupported_mode, like the facade).
//   GET /jobs/:id walks queued -> running -> done over 3 polls. Caption "hold"
//   stays running until cancelled; caption "partial" ends partial with half the takes.
//   GET /jobs/:id/audio?take=n serves a 0.25 s 48 kHz stereo float32 WAV.
//   POST /understand (multipart "audio") -> 202, then GET /understand/:id is done.
//
// LINK-repo copy (tests/stub): the HOT-Step-CPP copy has only hold and partial. This copy adds the other
// caption modes the HSLINK tests use (see docs/DEVELOPING.md, "Caption modes"):
//   single: no takes_done in the job body.   badid: generate returns a path-traversal id.
//   slowsubmit: the generate answer comes after 5 s.   slow: audio streams 4 KB per 500 ms.
//   trunc: take 1 (the second) is sent with a Content-Length longer than the body, then the socket closes.

import http from 'http';

const i = process.argv.indexOf('--port');
const port = i >= 0 ? Number(process.argv[i + 1]) : 3911;
const ok = process.argv.includes('--ok');
const send = (res, code, body) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(body)); };

// --stems (with --ok): the status reply lists capabilities.stems and mode "stems" is accepted. A stems job
// returns one take per kept stem, each take tagged takes[n].stem; op "remove" returns one take per stem that was
// NOT named, in list order (the real server's shape, no mix). The caption "mixremove" answers one take named "mix"
// instead (a shape the real server does not use; kept to prove LINK copes). HSLINK_TEETH=STEMS_STUB_MIX makes
// "mix" the default again (the stub before the split-default card), for the test's teeth run.
const mixDefault = process.env.HSLINK_TEETH === 'STEMS_STUB_MIX';
const withStems = process.argv.includes('--stems');
const STEMS = ['vocals', 'drums', 'bass', 'other'];
const MODES = withStems ? ['lego', 'repaint', 'text2music', 'stems'] : ['lego', 'repaint', 'text2music'];
const jobs = new Map();
const unders = new Map();
let nextId = 1;
const err = (res, code, c, message) => send(res, code, { api: 1, error: { code: c, message } });

function wav() {
  const frames = 12000, ch = 2, data = frames * ch * 4;
  const b = Buffer.alloc(44 + data);
  b.write('RIFF', 0); b.writeUInt32LE(36 + data, 4); b.write('WAVE', 8);
  b.write('fmt ', 12); b.writeUInt32LE(16, 16); b.writeUInt16LE(3, 20); b.writeUInt16LE(ch, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(48000 * ch * 4, 28); b.writeUInt16LE(ch * 4, 32); b.writeUInt16LE(32, 34);
  b.write('data', 36); b.writeUInt32LE(data, 40);
  for (let i = 0; i < frames; i++) for (let c = 0; c < ch; c++) b.writeFloatLE(0.25 * Math.sin(2 * Math.PI * 440 * i / 48000), 44 + (i * ch + c) * 4);
  return b;
}

function readBody(req) {
  return new Promise((resolve) => { const parts = []; req.on('data', (d) => parts.push(d)); req.on('end', () => resolve(Buffer.concat(parts).toString('latin1'))); });
}

// The stems a stems job returns, one per take. keep: the named stems; remove: the rest, one each (or "mix").
function stemTakes(r, caption) {
  const names = (r.stems && Array.isArray(r.stems.names) ? r.stems.names : []).map(String);
  if (r.stems && r.stems.op === 'remove') {
    return caption === 'mixremove' || (mixDefault && caption !== 'splitremove') ? ['mix'] : STEMS.filter((s) => !names.includes(s));
  }
  return names;
}

// Caption "readyfalse" (stems job): like the real server's sequential runner, a running job already lists the
// stems it has finished, each with ready:false and counted in takes_done; the job is done after 5 polls and only
// then are the takes ready:true. The stub serves /audio for a listed take either way and counts the requests per
// job (GET /__stub/hits?job=<id>), so a client that downloads early is caught.
function jobView(j) {
  const early = j.caption === 'readyfalse' && j.stems && ['queued', 'running'].includes(j.state);
  const n = early ? Math.min(j.takes - 1, j.polls) : j.state === 'done' ? j.takes : j.state === 'partial' ? Math.floor(j.takes / 2) : 0;
  const takes = Array.from({ length: n }, (_, i) => ({ n: i, seed: i, duration_s: 0.25, ready: !early, ...(j.stems ? { stem: j.stems[i] } : {}) }));
  return { api: 1, id: j.id, state: j.state, stage: null, progress: j.state === 'done' ? 1 : j.polls / 4,
    take_count: j.takes, ...(j.caption === 'single' ? {} : { takes_done: n }), takes, eta_s: ['queued', 'running'].includes(j.state) ? 3 - j.polls : 0,
    error: j.state === 'partial' ? 'stub: take 3 failed' : null };
}

async function handleOk(req, res, url) {
  const path = url.split('?')[0];
  if (req.method === 'POST' && path === '/api/v1/daw/generate') {
    const body = await readBody(req);
    let r;
    try {
      if ((req.headers['content-type'] || '').startsWith('multipart/')) {
        const m = /name="request"\r\n(?:[^\r\n]*\r\n)*?\r\n([\s\S]*?)\r\n--/.exec(body);
        if (!m) return err(res, 400, 'bad_request', 'multipart field "request" is required');
        if (!/name="src_audio"/.test(body)) return err(res, 400, 'bad_request', 'stub: multipart without src_audio');
        r = JSON.parse(m[1]);
        r.__src = true;
      } else r = JSON.parse(body);
    } catch { return err(res, 400, 'bad_request', 'request is not valid JSON'); }
    if (!MODES.includes(r.mode)) return err(res, 400, 'unsupported_mode', `mode must be one of ${MODES.join(', ')}`);
    let takes = r.takes === undefined ? 1 : Number(r.takes);
    if (!Number.isInteger(takes) || takes < 1 || takes > 8) return err(res, 400, 'bad_request', 'takes must be an integer 1..8');
    let stems = null;
    if (r.mode === 'stems') {
      if (!r.__src) return err(res, 400, 'bad_request', 'stems needs a source clip (src_audio)');
      if (!r.stems || !['keep', 'remove'].includes(r.stems.op) || !Array.isArray(r.stems.names) || r.stems.names.length === 0)
        return err(res, 400, 'bad_request', 'stems: op keep|remove and at least one name are required');
      stems = stemTakes(r, String(r.caption || ''));
      if (stems.length === 0) return err(res, 400, 'bad_request', 'stems: nothing left to return');
      takes = stems.length; // one result file per stem: the take count is decided by the stems, not by "takes"
    }
    const id = String(r.caption || '') === 'badid' ? '../../evil' : `stub-${nextId++}`;
    if (String(r.caption || '') === 'slowsubmit') await new Promise((ok2) => setTimeout(ok2, 5000));
    jobs.set(id, { id, state: 'queued', polls: 0, takes, stems, caption: String(r.caption || ''), req: r });
    return send(res, 202, { api: 1, id, state: 'queued', eta_s: 3 });
  }
  if (path === '/__stub/hits') {
    const hj = jobs.get(new URL(url, 'http://x').searchParams.get('job'));
    return send(res, 200, { hits: hj ? hj.audioHits || 0 : -1, early: hj ? hj.earlyHits || 0 : -1 });
  }
  let m = /^\/api\/v1\/daw\/jobs\/([^/]+)(\/audio|\/cancel|\/request)?$/.exec(path);
  if (m) {
    const j = jobs.get(m[1]);
    if (!j) return err(res, 404, 'not_found', `unknown job ${m[1]}`);
    if (m[2] === '/cancel') { if (['queued', 'running'].includes(j.state)) j.state = 'cancelled'; return send(res, 200, { api: 1, id: j.id, state: j.state }); }
    if (m[2] === '/request') return send(res, 200, { api: 1, request: j.req });
    if (m[2] === '/audio') {
      const n = Number(new URL(url, 'http://x').searchParams.get('take') ?? 0);
      j.audioHits = (j.audioHits || 0) + 1;
      if (['queued', 'running'].includes(j.state)) j.earlyHits = (j.earlyHits || 0) + 1; // asked for while the job was not done
      if (n >= jobView(j).takes.length) return err(res, 409, 'not_ready', `take ${n} not ready`);
      const b = wav();
      if (j.caption === 'trunc' && n === 1) {
        res.writeHead(200, { 'Content-Type': 'audio/wav', 'Content-Length': b.length + 4096 });
        res.write(b.subarray(0, Math.floor(b.length / 2)));
        return setTimeout(() => res.destroy(), 200);
      }
      res.writeHead(200, { 'Content-Type': 'audio/wav', 'Content-Length': b.length });
      if (j.caption === 'slow') {
        let off = 0;
        const t = setInterval(() => {
          if (res.destroyed || res.writableEnded) return clearInterval(t);
          res.write(b.subarray(off, off + 4096)); off += 4096;
          if (off >= b.length) { clearInterval(t); res.end(); }
        }, 500);
        res.on('close', () => clearInterval(t));
        return;
      }
      return res.end(b);
    }
    if (['queued', 'running'].includes(j.state)) {
      j.polls++;
      if (j.caption === 'hold') j.state = 'running';
      else if (j.polls >= (j.caption === 'readyfalse' ? 5 : 3)) j.state = j.caption === 'partial' ? 'partial' : 'done';
      else if (j.polls >= 1) j.state = 'running';
    }
    return send(res, 200, jobView(j));
  }
  if (req.method === 'POST' && path === '/api/v1/daw/understand') {
    const body = await readBody(req);
    if (!/name="audio"/.test(body)) return err(res, 400, 'bad_request', 'multipart field "audio" is required');
    const id = `an-${nextId++}`;
    unders.set(id, 0);
    return send(res, 202, { api: 1, analysis_id: id, state: 'running' });
  }
  m = /^\/api\/v1\/daw\/understand\/([^/]+)$/.exec(path);
  if (m) {
    if (!unders.has(m[1])) return err(res, 404, 'not_found', 'unknown analysis');
    const n = unders.get(m[1]) + 1;
    unders.set(m[1], n);
    if (n < 2) return send(res, 200, { api: 1, id: m[1], state: 'running' });
    return send(res, 200, { api: 1, id: m[1], state: 'done', bpm: 128, key: 'A minor', timesig: '4/4', tags: ['stub'] });
  }
  return null;
}

http.createServer(async (req, res) => {
  const url = req.url || '';
  if (ok && url !== '/api/v1/daw/status' && (await handleOk(req, res, url)) !== null) return;
  if (res.writableEnded) return;
  if (url === '/api/v1/daw/status' && ok) {
    const e = { base_s: 5, per_take_s: 2, per_audio_s: 0.1, cold_load_s: 10, source: 'default' };
    return send(res, 200, {
      api: 1, ace_server_alive: true, ready: true, boot_status: 'stub', version: 'stub',
      loaded_model: 'stub-model', dit_models: [], non_turbo_available: true, base_available: true,
      capabilities: withStems ? { up: true, backend: 'ace', core: {}, stems: STEMS } : null,
      eta_by_backend: { ace_turbo: e, ace_base: e, sa3: e, yue2: e },
    });
  }
  if (url === '/api/v1/daw/status') {
    return send(res, 200, {
      api: 1, ace_server_alive: true, ready: false, boot_status: 'stub', version: 'stub',
      loaded_model: null, dit_models: [], nonTurboAvailable: false, capabilities: null,
    });
  }
  if (url === '/api/v1/daw/generate') return send(res, 400, { api: 1, error: { code: 'unsupported_mode', message: 'stub' } });
  return send(res, 404, { api: 1, error: { code: 'not_found', message: 'stub' } });
}).listen(port, '127.0.0.1', () => console.log(`stub on http://127.0.0.1:${port}`));
