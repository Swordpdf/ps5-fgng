// FGNG's log relay: a Cloudflare Worker between the loader (loader/send.c) and the channel for the reports on Discord.
//
// The loader POSTs a report.zip (at most 8 MB) to /v1/reports once the game has closed. This checks it and posts it to
// the channel as a file, with a line that sums it up. The channel's webhook address is a secret of this Worker
// (DISCORD_WEBHOOK_URL): it is in no file and in no release, and can be changed without a new one. Without it the answer
// is 503, and the console keeps its reports for later.
//
// After PS5SX1's relay, Copyright (C) 2026 swordpdf. SPDX-License-Identifier: GPL-3.0-or-later

const MAX_BYTES = 8 * 1024 * 1024;
const FIRST = 'report.txt'; // the first file of every report.zip (loader/report.c)

function json(obj, status) {
  return new Response(JSON.stringify(obj), { status, headers: { 'content-type': 'application/json' } });
}

// Printable ASCII only, cut to n characters.
function clean(s, n) {
  return (s || '').replace(/[^\x20-\x7e]/g, '?').trim().slice(0, n);
}

// What a console wrote goes into a code span: Discord shows it as it is, with no formatting, links or mentions.
function code(s) {
  return '`' + s.replace(/`/g, "'") + '`';
}

// a zip whose first file is report.txt
function isReport(body) {
  if (body.byteLength < 30 + FIRST.length) return false;
  const b = new DataView(body);
  return b.getUint32(0, true) === 0x04034b50 && b.getUint16(26, true) === FIRST.length && new TextDecoder().decode(body.slice(30, 30 + FIRST.length)) === FIRST;
}

async function handle(request, env) {
  if (!env.DISCORD_WEBHOOK_URL) return json({ error: 'relay not configured' }, 503);

  const h = (name) => request.headers.get('x-fgng-' + name) || '';
  const consoleId = h('console').trim();
  if (!/^[0-9a-f]{16}$/.test(consoleId)) return json({ error: 'bad console id' }, 400);
  if (!(request.headers.get('content-type') || '').toLowerCase().startsWith('application/zip')) return json({ error: 'application/zip only' }, 415);
  const declared = Number(request.headers.get('content-length'));
  if (!declared || declared > MAX_BYTES) return json({ error: 'size' }, 413);

  // Two limits: per console (a number the client chose) and per address (which it did not). Neither is kept.
  for (const [limiter, key] of [[env.CONSOLE_LIMITER, consoleId], [env.ADDRESS_LIMITER, request.headers.get('cf-connecting-ip') || 'unknown']])
    if (limiter && !(await limiter.limit({ key })).success) return json({ error: 'too many reports, try later' }, 429);

  const body = await request.arrayBuffer();
  if (body.byteLength === 0 || body.byteLength > MAX_BYTES) return json({ error: 'size' }, 413);
  if (!isReport(body)) return json({ error: 'not an FGNG report' }, 400);

  const build = clean(h('build'), 60) || 'unknown';
  const kind = ['ok', 'problem', 'asked'].includes(h('kind')) ? h('kind') : 'unknown';
  const why = kind === 'problem' ? clean(h('why'), 160) : '';
  const model = clean(h('model'), 20), firmware = clean(h('firmware'), 8), game = clean(h('game'), 60);
  const number = clean(h('number'), 10).replace(/\D/g, '');
  const when = new Date().toISOString().slice(0, 16).replace('T', ' ');
  const line = [
    kind === 'problem' ? '**problem**' : kind,
    code(build),
    model || firmware ? code([model, firmware].filter(Boolean).join(' ')) : '',
    game ? code(game) : '',
    'console ' + consoleId.slice(0, 6) + (number ? ' report ' + number : ''),
    when + ' UTC',
  ].filter(Boolean).join(' · ') + (why ? '\n' + code(why) : '');
  const name = ('FGNG-' + build + '-' + consoleId.slice(0, 6) + (number ? '-' + number : '') + '-' + when.replace(' ', '_').replace(':', '') + '-' + kind + '.zip').replace(/[^A-Za-z0-9._+-]/g, '_');

  const form = new FormData();
  form.append('payload_json', JSON.stringify({ content: line, allowed_mentions: { parse: [] } }));
  form.append('files[0]', new Blob([body], { type: 'application/zip' }), name);
  const r = await fetch(env.DISCORD_WEBHOOK_URL, { method: 'POST', body: form });
  // Discord wants a pause, or no longer knows the webhook: the console keeps the report and tries again later
  if (r.status === 429) return json({ error: 'discord is busy' }, 429);
  if (r.status === 401 || r.status === 404) return json({ error: 'the webhook is gone' }, 503);
  if (!r.ok) return json({ error: 'discord answered ' + r.status }, 502);
  return json({ ok: true }, 201);
}

export default {
  async fetch(request, env) {
    if (new URL(request.url).pathname !== '/v1/reports') return json({ error: 'not found' }, 404);
    if (request.method !== 'POST') return json({ error: 'POST only' }, 405);
    try {
      return await handle(request, env);
    } catch {
      return json({ error: 'relay error' }, 500); // its text could have the webhook's address in it
    }
  },
};
