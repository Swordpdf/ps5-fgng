// Puts FGNG's log relay online, on the Cloudflare account of whoever runs it: set-up.cmd starts this.
//
// It waits until the Discord webhook is in the clipboard, checks it, and hands it to Cloudflare as a secret. It is never
// shown, and written to no file: set-up.log only has what is said here. Doing it again is fine: that is also how another
// webhook is put in.
//
// SPDX-License-Identifier: GPL-3.0-or-later
import { spawnSync } from 'node:child_process';
import { appendFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { crc32 } from 'node:zlib';

const CHANNEL = '1581332853642371112'; // ps5-fgng-logs, where the reports go
const RELAY = 'https://fgng-logs.ps5sx2.workers.dev/v1/reports'; // loader/send.h has it too
const WEBHOOK = /^https:\/\/(?:ptb\.|canary\.)?discord(?:app)?\.com\/api\/(?:v\d+\/)?webhooks\/\d+\/[A-Za-z0-9_-]+$/;
const HOW = 'In Discord: Edit Channel (the cog beside the channel for the logs), Integrations, Webhooks, New Webhook, Copy Webhook URL.';
const WAITING = 'Leave this window open: it goes on by itself once that is copied.';
const PATIENCE = 300; // looks at the clipboard, two seconds apart

// the webhook of that channel, once it has been copied; null when it never is
async function findWebhook({ clipboard, web, say, wait }) {
  let last = null;
  for (let i = 0; i < PATIENCE; i++, await wait(2)) {
    const hook = (clipboard() || '').trim();
    if (hook === last) continue;
    const first = last === null;
    last = hook;
    if (!WEBHOOK.test(hook)) {
      if (/^https:\/\/\S*discord\S*\/channels\//.test(hook)) say("What is copied is the channel's link, not a webhook.\n" + HOW + '\n' + WAITING);
      else if (first) say('Nothing is copied that is a Discord webhook.\n' + HOW + '\n' + WAITING);
      continue;
    }
    say('A webhook is copied. Asking Discord whose it is...');
    let about;
    try {
      const answer = await web(hook);
      if (!answer.ok) {
        say('Discord does not know this webhook (' + answer.status + '). Make a new one.\n' + HOW + '\n' + WAITING);
        continue;
      }
      about = await answer.json();
    } catch {
      return say('Discord could not be reached. Check the connection, then start this again.'), null; // the reason would have the address in it
    }
    if (String(about.channel_id) === CHANNEL) return hook;
    say('This webhook belongs to the channel ' + String(about.channel_id).replace(/\D/g, '') + ', and the logs go to ' + CHANNEL + '.\nCopy one of that channel. If the other one is right after all, tell Claude.\n' + WAITING);
  }
  say('Nothing was copied for ten minutes. Start this again when you have the webhook.');
  return null;
}

// one file, stored, as a zip
export function zipOf(name, text) {
  const n = Buffer.from(name), d = Buffer.from(text), sum = crc32(d);
  const head = Buffer.alloc(30), dir = Buffer.alloc(46), end = Buffer.alloc(22);
  head.writeUInt32LE(0x04034b50, 0), head.writeUInt16LE(20, 4), head.writeUInt16LE(0x21, 12);
  head.writeUInt32LE(sum, 14), head.writeUInt32LE(d.length, 18), head.writeUInt32LE(d.length, 22), head.writeUInt16LE(n.length, 26);
  dir.writeUInt32LE(0x02014b50, 0), dir.writeUInt16LE(20, 4), dir.writeUInt16LE(20, 6), dir.writeUInt16LE(0x21, 14);
  dir.writeUInt32LE(sum, 16), dir.writeUInt32LE(d.length, 20), dir.writeUInt32LE(d.length, 24), dir.writeUInt16LE(n.length, 28);
  const at = head.length + n.length + d.length;
  end.writeUInt32LE(0x06054b50, 0), end.writeUInt16LE(1, 8), end.writeUInt16LE(1, 10), end.writeUInt32LE(dir.length + n.length, 12), end.writeUInt32LE(at, 16);
  return Buffer.concat([head, n, d, dir, n, end]);
}

// [web] is fetch, [wrangler] runs Cloudflare's program with these words and an input: { status, text }
export async function setUp({ clipboard, web, wrangler, say, wait }) {
  say('[1/4] Looking for the webhook...');
  const hook = await findWebhook({ clipboard, web, say, wait });
  if (!hook) return false;

  say("[2/4] Asking Cloudflare's program who is signed in. It is fetched or updated first, which can take two minutes...");
  const who = wrangler(['whoami'], { quiet: true });
  if (who.status || /not authenticated|not logged in/i.test(who.text)) {
    say('Nobody is. A browser window opens now: sign in and click Allow, within two minutes. If none opens, use the link below.');
    if (wrangler(['login']).status) return say('Not signed in. Start this again to have another go.'), false;
  }
  say('[3/4] Putting the relay online...');
  if (wrangler(['deploy']).status) return say('That failed: the reason is above.'), false;
  say('[4/4] Giving it the webhook...');
  if (wrangler(['secret', 'put', 'DISCORD_WEBHOOK_URL'], { input: hook }).status) return say('That failed: the reason is above.'), false;

  // a first report, the way a console sends one: a zip with report.txt in it
  const body = zipOf('report.txt', 'This is a test by tools/log-relay/set-up.cmd: the relay works.\n');
  let last = '';
  for (let i = 0; i < 6; i++) {
    await wait(5);
    try {
      const answer = await web(RELAY, { method: 'POST', body, headers: { 'content-type': 'application/zip', 'x-fgng-console': '0'.repeat(16), 'x-fgng-build': 'a test of the relay', 'x-fgng-kind': 'asked' } });
      last = answer.status + ' ' + (await answer.text()).slice(0, 200);
      if (answer.ok) return say('Done: a test report is in your channel now.'), true;
    } catch {
      last = 'no answer';
    }
  }
  say('The relay is online, but the test did not get through (' + last + ').\nIf the address in step 3 is not ' + new URL(RELAY).host + ', tell Claude which one it is.');
  return false;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const windows = process.platform === 'win32', here = dirname(fileURLToPath(import.meta.url)), log = join(here, 'set-up.log');
  const note = (words) => {
    try {
      appendFileSync(log, new Date().toISOString() + ' ' + words.replace(/webhooks\/\S+/g, 'webhooks/...') + '\n');
    } catch {} // it is only for looking at later
  };
  try {
    writeFileSync(log, '');
  } catch {}
  const good = await setUp({
    clipboard: () => spawnSync(...(windows ? ['powershell', ['-NoProfile', '-Command', 'Get-Clipboard -Raw']] : process.platform === 'darwin' ? ['pbpaste', []] : ['xclip', ['-selection', 'clipboard', '-o']]), { encoding: 'utf8' }).stdout,
    web: fetch,
    wrangler: (words, { input, quiet } = {}) => {
      // the words are all from above: none needs quotes
      const done = spawnSync('npx --yes wrangler@4 ' + words.join(' '), { shell: true, cwd: here, encoding: 'utf8', input, stdio: [input === undefined ? 'inherit' : 'pipe', quiet ? 'pipe' : 'inherit', quiet ? 'pipe' : 'inherit'] });
      note('wrangler ' + words.join(' ') + ': ended with ' + (done.status ?? done.error?.code));
      return { status: done.status ?? 1, text: (done.stdout || '') + (done.stderr || '') };
    },
    say: (words) => {
      console.log('\n' + words);
      note(words);
    },
    wait: (seconds) => new Promise((go) => setTimeout(go, seconds * 1000)),
  });
  if (!good) console.log('\nWhat happened is in ' + log + ' too, without the webhook: tell Claude to read it.');
  process.exitCode = good ? 0 : 1;
}
