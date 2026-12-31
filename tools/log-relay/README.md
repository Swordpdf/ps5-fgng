# The log relay

The loader sends each `report.zip` over HTTPS to this small Cloudflare Worker, and the Worker posts it to the Discord
channel for the reports. The channel's webhook address is a secret of the Worker: it is in no file here and in no
release, so nobody can take it out of the ELF and post with it.

## Putting it online

1. In Discord, on the channel `ps5-fgng-logs`: Edit Channel, Integrations, Webhooks, New Webhook, Copy Webhook URL.
2. Start `set-up.cmd` (Node.js is needed). It reads the webhook from the clipboard and checks that it is that channel's,
   signs in to Cloudflare when nobody is, puts the Worker online, gives it the webhook and sends one test report.

Doing it again is fine: that is also how another webhook is put in. Another channel: `CHANNEL` in `set-up.mjs`. The
loader's address for it is `NG_SEND_HOST` in `loader/send.h`.

## What it does

- It takes a POST to `/v1/reports`: a zip of at most 8 MB whose first file is `report.txt`. All else is refused.
- It posts the file with one line: ok, problem or asked for, the build, the console's model and firmware, the game's
  version, the first six digits of the console's random number, the report's number, and why for a problem.
- At most 20 reports a minute from one console and 30 from one address. Neither is kept.
- Without the webhook, or when Discord does not know it any more, it answers 503: the consoles keep their reports and
  send them later.

`node test.mjs` tests all of it with a made-up Discord and Cloudflare; it needs no network.
