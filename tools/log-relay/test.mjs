// The relay with a made-up Discord: node tools/log-relay/test.mjs
import relay from './src/index.js';
import { setUp, zipOf } from './set-up.mjs';

let failed = 0;
const check = (good, what) => {
  if (!good) failed++;
  console.log((good ? 'ok      ' : 'FAILED  ') + what);
};

const HOOK = 'https://discord.invalid/api/webhooks/1/secret';
const REPORT = zipOf('report.txt', 'ps5-fg-ng report\n');
let posted = [], answer = 200, allowed = true;
globalThis.fetch = async (url, options) => {
  if (answer === 'broken') throw new Error('no way to ' + url);
  posted.push({ url: String(url), words: JSON.parse(options.body.get('payload_json')), file: options.body.get('files[0]') });
  return new Response('', { status: answer });
};
const limiter = { limit: async () => ({ success: allowed }) };

async function send({ body = REPORT, path = '/v1/reports', method = 'POST', env = { DISCORD_WEBHOOK_URL: HOOK }, ...headers } = {}) {
  posted = [];
  const all = { 'content-type': 'application/zip', 'content-length': String(body.length), 'x-fgng-console': '0123456789abcdef', 'x-fgng-build': '1.0.1, release build', 'x-fgng-kind': 'ok',
    'x-fgng-model': 'PS5 Pro', 'x-fgng-firmware': '13.00', 'x-fgng-game': 'GTA6 01.003.001', 'x-fgng-number': '12', ...headers };
  const r = await relay.fetch(new Request('https://relay.invalid' + path, { method, headers: all, body: method === 'POST' ? body : undefined }), env);
  return { status: r.status, text: await r.text() };
}

let r = await send();
check(r.status === 201 && posted.length === 1 && posted[0].url === HOOK, 'a report goes to the channel');
check(/^ok · `1\.0\.1, release build` · `PS5 Pro 13\.00` · `GTA6 01\.003\.001` · console 012345 report 12 · \d{4}-\d\d-\d\d \d\d:\d\d UTC$/.test(posted[0].words.content), 'its line: ' + posted[0].words.content);
check(posted[0].words.allowed_mentions.parse.length === 0 && Buffer.from(await posted[0].file.arrayBuffer()).equals(REPORT) && /^FGNG-1\.0\.1__release_build-012345-12-[\d_-]+-ok\.zip$/.test(posted[0].file.name), 'whole, as ' + posted[0].file.name);
r = await send({ 'x-fgng-kind': 'problem', 'x-fgng-why': '@everyone `x` **y** the game ended', 'x-fgng-game': '', 'x-fgng-model': '' });
check(posted[0].words.content.startsWith('**problem** · `1.0.1, release build` · `13.00` · console 012345') && posted[0].words.content.endsWith("UTC\n`@everyone 'x' **y** the game ended`"), 'a problem, and why: ' + posted[0].words.content.replace('\n', ' / '));
r = await send({ 'x-fgng-why': 'only for a problem' });
check(!posted[0].words.content.includes('only'), 'no reason with a good one');
r = await send({ 'x-fgng-kind': '**x**`', 'x-fgng-build': '../../a b', 'x-fgng-number': '../7' });
check(posted[0].words.content.startsWith('unknown · ') && !/[\/ ]/.test(posted[0].file.name), 'nothing odd in the name: ' + posted[0].file.name);

const none = async (what, options, status) => {
  const r = await send(options);
  check(r.status === status && (posted.length === 0 || status >= 500 || status === 429), what + ': ' + r.status + ' ' + r.text);
  check(!r.text.includes('secret'), 'and without the address');
};
await none('no webhook yet', { env: {} }, 503);
await none('another path', { path: '/' }, 404);
await none('not a POST', { method: 'GET' }, 405);
await none('no console', { 'x-fgng-console': 'me' }, 400);
await none('not a zip by its type', { 'content-type': 'application/json' }, 415);
await none('too much', { 'content-length': String(9 << 20) }, 413);
await none('more than it says', { body: Buffer.concat([REPORT, Buffer.alloc(8 << 20)]), 'content-length': '100' }, 413);
await none('no size', { 'content-length': '' }, 413);
await none('nothing', { body: Buffer.alloc(0), 'content-length': '5' }, 413);
await none('no zip', { body: Buffer.from('PS5SX2 session report\nx') }, 400);
await none('another zip', { body: zipOf('photo.jpg', 'x') }, 400);
await none('a cut one', { body: REPORT.subarray(0, 20) }, 400);
allowed = false;
await none('too often', { env: { DISCORD_WEBHOOK_URL: HOOK, CONSOLE_LIMITER: limiter } }, 429);
allowed = true;
for (const [says, status] of [[429, 429], [404, 503], [401, 503], [500, 502], [400, 502], ['broken', 500]]) {
  answer = says;
  await none('Discord: ' + says, {}, status);
}

// putting it online, with a made-up Discord, Cloudflare and clipboard
const MINE = 'https://discord.com/api/webhooks/123/aBc-_9', OTHER = 'https://discord.com/api/webhooks/124/xYz-_8', GONE = 'https://canary.discord.com/api/webhooks/125/qQq';
async function settingUp({ clip = MINE + '\r\n', whoami = 0, discord = { status: 200, channel: '1581332853642371112' }, signedIn = true, fails = '', relayAnswers = [503, 201] } = {}) {
  const said = [], ran = [];
  const answers = [...relayAnswers], clips = [clip].flat();
  const good = await setUp({
    clipboard: () => (clips.length > 1 ? clips.shift() : clips[0]),
    web: async (url, options) => {
      if (url === MINE) {
        if (discord === 'broken') throw new Error('no way to ' + url);
        return new Response(JSON.stringify({ channel_id: discord.channel }), { status: discord.status });
      }
      if (url === OTHER) return new Response(JSON.stringify({ channel_id: '42' }));
      if (url === GONE) return new Response('{}', { status: 404 });
      return new Response('{}', { status: answers.length > 1 ? answers.shift() : answers[0] });
    },
    wrangler: (words, { input } = {}) => {
      ran.push(words[0] + (input === undefined ? '' : input === MINE ? ' <webhook' : ' <?'));
      return { status: words[0] === fails ? 1 : words[0] === 'whoami' ? whoami : 0, text: words[0] === 'whoami' && !signedIn ? 'You are not authenticated. Please run `wrangler login`.' : '' };
    },
    say: (words) => said.push(words),
    wait: async () => {},
  });
  check(!/aBc-_9|xYz-_8|qQq/.test(said.join()), 'the webhook is not shown');
  return { good, said: said.join('\n'), ran: ran.join(', ') };
}
let s = await settingUp();
check(s.good && s.ran === 'whoami, deploy, secret <webhook', 'set up: ' + s.ran);
s = await settingUp({ signedIn: false });
check(s.good && s.ran === 'whoami, login, deploy, secret <webhook', 'and signed in first: ' + s.ran);
s = await settingUp({ whoami: 1 });
check(s.good && s.ran === 'whoami, login, deploy, secret <webhook', 'also when it only fails to say who: ' + s.ran);
s = await settingUp({ clip: ['', '', 'words', 'https://discord.com/channels/1/2', GONE, OTHER, OTHER, MINE] });
check(s.good && s.ran === 'whoami, deploy, secret <webhook', 'it waits until the right one is copied');
check(["Nothing is copied", "the channel's link", 'does not know this webhook (404)', 'belongs to the channel 42, and the logs go to 1581332853642371112'].every((each) => s.said.split(each).length === 2), 'and says each time what is wrong, once');
for (const [what, options, ran] of [
  ['nothing copied', { clip: '' }, ''],
  ['something else copied', { clip: 'https://discord.com/channels/1/2' }, ''],
  ["another channel's webhook", { discord: { status: 200, channel: '42' } }, ''],
  ['a webhook that is gone', { discord: { status: 404 } }, ''],
  ['no Discord', { discord: 'broken' }, ''],
  ['not signed in', { signedIn: false, fails: 'login' }, 'whoami, login'],
  ['not online', { fails: 'deploy' }, 'whoami, deploy'],
  ['no secret', { fails: 'secret' }, 'whoami, deploy, secret <webhook'],
  ['no test report', { relayAnswers: [503] }, 'whoami, deploy, secret <webhook'],
]) {
  s = await settingUp(options);
  check(!s.good && s.ran === ran, what + ': ' + s.said.split('\n').slice(-2).join(' '));
}
console.log(failed + ' failed');
process.exit(failed ? 1 : 0);
