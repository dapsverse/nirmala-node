// Sends the kiosk its settings over the same USB cable that flashed it (Web Serial), so nothing has to be typed on the kiosk.
// The kiosk's side and its checks: esp32-kiosk/src/provision.h. No page code here, so it also runs under `node --test`
// (test/provision.test.mjs). Nothing is stored or sent anywhere else.
import { Link, FlashError, LINK_BAUD, frame, parseFrame } from './avr-flash.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const size = (text) => new TextEncoder().encode(text).length;                       // the kiosk counts bytes, not characters
export const toHex = (text) => Array.from(new TextEncoder().encode(text), (byte) => byte.toString(16).padStart(2, '0')).join('');

const web = (protocols, message) => (value) => protocols.test(value) || message;

// key: the name the kiosk stores it under. max: the same limits as prov::RULES. keep: spaces belong to the value.
export const FIELDS = {
  ssid: { max: 32, keep: true },
  pass: { max: 64, keep: true, check: (v) => !v || size(v) >= 8 || 'A Wi-Fi password has at least 8 characters.' },
  mid: { max: 7 },
  owner: { max: 31 },
  ownerid: { max: 31 },
  apiurl: { max: 95, check: web(/^https?:\/\/\S+$/, 'Start with http:// or https://, without spaces.') },
  apikey: { max: 63 },
  otaurl: { max: 159, check: web(/^https:\/\/\S+$/, 'Start with https://, without spaces.') },
  pin: { max: 6, check: (v) => /^\d{6}$/.test(v) || 'The PIN is exactly 6 digits.' },
  lang: { max: 1, check: (v) => /^[01]$/.test(v) || 'Choose a language.' },
  theme: { max: 1, check: (v) => /^[01]$/.test(v) || 'Choose a theme.' },
  bright: { max: 3, check: (v) => (/^\d+$/.test(v) && v >= 20 && v <= 100) || 'From 20 to 100.' },
  demo: { max: 1, check: (v) => /^[01]$/.test(v) || 'Choose on or off.' },
};

// Form values (strings) -> what to send. An empty field is left out, so the kiosk keeps what it has.
// The one exception: with a Wi-Fi name the password is always sent, empty for an open network.
export function collect(values) {
  const settings = [];
  const errors = {};
  const value = {};
  for (const [key, field] of Object.entries(FIELDS)) {
    const raw = String(values[key] ?? '');
    value[key] = field.keep ? raw : raw.trim();
  }
  for (const [key, field] of Object.entries(FIELDS)) {
    const v = value[key];
    if (!v && !(key === 'pass' && value.ssid)) continue;
    let problem = null;
    if (/[\u0000-\u001f\u007f]/.test(v)) problem = 'No line breaks or control characters.';
    else if (size(v) > field.max) problem = `Too long: at most ${field.max} characters.`;
    else if (field.check && field.check(v) !== true) problem = field.check(v);
    if (problem) errors[key] = problem;
    else settings.push([key, v]);
  }
  if (value.pass && !value.ssid) errors.ssid = 'Enter the Wi-Fi name that goes with the password.';
  return { settings, errors };
}

const NO_ANSWER = 'The kiosk does not answer. Check that it was installed from this page (older firmware cannot take settings), '
  + 'that the relay driver’s wire is off IO3 and that no other program uses the port.';
const REFUSED = {
  pin: 'The current admin PIN is wrong.',
  locked: 'Too many wrong PINs. Wait a minute, then try again.',
  value: 'The kiosk refused a value.',
  long: 'The kiosk refused a value that is too long.',
  key: 'The kiosk does not know one of these settings. Install the firmware from this page first.',
  save: 'The kiosk could not save the settings. Try again.',
};

export class KioskSetup {
  constructor({ replyMs = 900, tries = 4, bootTries = 45, pause = 1000, wifiTries = 25, openTries = 12 } = {}) {
    Object.assign(this, { replyMs, tries, bootTries, pause, wifiTries, openTries });
  }

  // settings: [[key, value]] from collect(). pin: the PIN the kiosk has now, needed only if it is not the factory one.
  // Resolves with {fw, wifi: 'ok' | 'wait' | 'off'}; throws FlashError with a message for the user.
  async send(port, settings, { pin = '', onStep = () => {} } = {}) {
    const link = await this.open(port);
    let lastId = Math.floor(Math.random() * 100000);

    // one question, one answer; the same id is sent again if the answer gets lost
    const ask = async (message, tries = this.tries) => {
      const id = ++lastId;
      const bytes = new TextEncoder().encode(frame(JSON.stringify({ v: 1, t: 'cfg', id, ...message })));
      for (let attempt = 0; attempt < tries; attempt++) {
        await link.write(bytes);
        const until = performance.now() + this.replyMs;
        let line;
        while ((line = await link.readLine(until - performance.now())) !== null) {
          const reply = parseFrame(line);
          if (reply?.t === 'cfgr' && reply.id === id) return reply;
        }
      }
      return null;
    };
    const must = async (message) => {
      const reply = await ask(message);
      if (!reply) throw new FlashError(NO_ANSWER);
      if (!reply.ok) throw new FlashError(`${REFUSED[reply.err] ?? `The kiosk answered “${reply.err}”.`}${message.k ? ` (${message.k})` : ''} Nothing was changed.`);
      return reply;
    };

    try {
      onStep('Waiting for the kiosk to start…');
      let hello = await ask({ op: 'hello' }, this.tries);        // running, or restarted by opening the port: give it a few seconds
      if (!hello) {
        await this.restart(port);                                // one that is not (still in the installer's bootloader) gets a restart
        hello = await ask({ op: 'hello' }, this.bootTries);      // the first start after an erase takes a while
      }
      if (!hello) throw new FlashError(NO_ANSWER);
      if (hello.pin && !pin) {
        throw new FlashError('This kiosk has its own admin PIN: enter it under “Current admin PIN” and press Send again. '
          + '(Forgotten? Install again with “Erase device” ticked.)');
      }

      onStep('Sending the settings…');
      await must({ op: 'begin', ...(pin && { pin }) });
      for (const [k, v] of settings) await must({ op: 'set', k, x: toHex(v) });
      await must({ op: 'commit', n: settings.length });

      let wifi = hello.wifi;
      if (settings.some(([k]) => k === 'ssid')) {
        onStep('Saved. Waiting for the kiosk to join the Wi-Fi…');
        wifi = 'wait';
        for (let i = 0; i < this.wifiTries && wifi !== 'ok'; i++) {
          await sleep(this.pause);
          wifi = (await ask({ op: 'hello' }, 1))?.wifi ?? wifi;
        }
      }
      return { fw: hello.fw, wifi };
    } finally {
      await link.close().catch(() => {});
    }
  }

  // The installer may still be closing the port when its window goes away, so try for a few seconds.
  async open(port) {
    for (let attempt = 1; ; attempt++) {
      try {
        return await Link.open(port, LINK_BAUD);
      } catch (error) {
        if (attempt >= this.openTries) throw new FlashError(`Could not open the port. Close other programs that use it and try again. (${error.message})`);
        await sleep(300);
      }
    }
  }

  // RTS pulls the ESP32's EN low through the board's auto-reset circuit; with DTR off it starts the firmware, not the bootloader.
  async restart(port) {
    await port.setSignals({ dataTerminalReady: false, requestToSend: true });
    await sleep(100);
    await port.setSignals({ dataTerminalReady: false, requestToSend: false });
  }
}
