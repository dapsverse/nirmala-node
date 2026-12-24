// Sends the kiosk its settings over the same USB cable that flashed it (Web Serial), so nothing has to be typed on the kiosk.
// The kiosk's side and its checks: esp32-kiosk/src/provision.h. No page code here, so it also runs under `node --test`
// (test/provision.test.mjs). Nothing is stored or sent anywhere else.
import { Link, FlashError, LINK_BAUD, frame, parseFrame } from './avr-flash.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const size = (text) => new TextEncoder().encode(text).length;                       // the kiosk counts bytes, not characters
export const toHex = (text) => Array.from(new TextEncoder().encode(text), (byte) => byte.toString(16).padStart(2, '0')).join('');

const web = (protocols, message) => (value) => protocols.test(value) || message;

// What the Nirmala dashboard hands out when a set is created (1 kiosk = 1 set = 1 washer + 1 dryer, see the Machine API's "Autentikasi"):
// the outlet and the set code go into the X-Outlet-Id and X-Set-Code headers, and each machine has its own device secret, the key
// its requests are signed with (washer and dryer differ).
const SET_CODE = /^SET-[A-Z0-9]{2,11}$/;                                                   // like SET-7KQ2
const OUTLET = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;           // a UUID
const SECRET = /^[0-9a-f]{64}$/;                                                           // 32 bytes as hex
const tidy = (text) => text.replace(/\s+/g, '');                                           // copying often brings a space or a line break along
const asSetCode = (text) => tidy(text).toUpperCase();
const asLower = (text) => tidy(text).toLowerCase();
const secret = (v) => SECRET.test(v) || 'A device secret has 64 characters: only 0-9 and a-f. Copy it from the dashboard.';

// key: the name the kiosk stores it under. max: the same limits as prov::RULES. keep: spaces belong to the value.
// fix: tidies the value before it is checked and sent. The kiosk knows more settings than the page asks for (owner, API URL, screen...).
export const FIELDS = {
  ssid: { max: 32, keep: true },
  pass: { max: 64, keep: true, check: (v) => !v || size(v) >= 8 || 'A Wi-Fi password has at least 8 characters.' },
  mid: { max: 7 },                                                                         // not typed: collect() takes it from the set code
  setcode: { max: 15, fix: asSetCode, check: (v) => SET_CODE.test(v) || 'The Set Code looks like SET-AB12. Copy it from the dashboard.' },
  outlet: {
    max: 36,
    fix: asLower,
    check: (v) => OUTLET.test(v) || 'The Outlet ID has 36 characters, like 123e4567-e89b-12d3-a456-426614174000. Copy it from the dashboard.',
  },
  secw: { max: 64, fix: asLower, check: secret },                                          // the washer's device secret
  secd: { max: 64, fix: asLower, check: secret },                                          // the dryer's
  otaurl: { max: 159, check: web(/^https:\/\/\S+$/, 'Start with https://, without spaces.') },
  pin: { max: 6, check: (v) => /^\d{6}$/.test(v) || 'The PIN is exactly 6 digits.' },
  demo: { max: 1, check: (v) => /^[01]$/.test(v) || 'Choose on or off.' },
};

// The credentials, in the order the form shows them, and the bit each has in the kiosk's answer (credMask() in main.cpp).
export const CREDENTIALS = [['setcode', 2], ['outlet', 1], ['secw', 4], ['secd', 8]];

// The kiosk is named after its set: SET-7KQ2 -> "7KQ2" (shown as "Mesin 7KQ2", and nirmala-7kq2.local on the network).
// It fits the kiosk's machine ID, which the fleet dashboard also uses, so two kiosks with different sets never share one.
export const machineIdFor = (setcode) => setcode.slice(4, 11);

// Text copied from the dashboard's "set created" box -> the credentials that are in it, found by what they look like.
// The two secrets are told apart by the word before each (Cuci or Kering, washer or dryer); with no such words the first one is the washer's,
// as in the dashboard. A secret whose machine cannot be told is left out.
export function parseCredentials(text) {
  const found = {};
  const source = String(text ?? '');
  const code = /(?<![A-Za-z0-9-])SET-[A-Z0-9]{2,11}(?![A-Za-z0-9-])/i.exec(source);
  if (code) found.setcode = code[0].toUpperCase();
  const outlet = /(?<![0-9a-f-])[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}(?![0-9a-f-])/i.exec(source);
  if (outlet) found.outlet = outlet[0].toLowerCase();

  let before = 0;
  const secrets = [];
  for (const match of source.matchAll(/(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])/gi)) {
    const role = [...source.slice(before, match.index).matchAll(/\b(cuci|washer|wash|kering|pengering|dryer|dry)\b/gi)].pop();
    secrets.push({ value: match[0].toLowerCase(), machine: role ? (/^(cuci|wash)/i.test(role[0]) ? 'secw' : 'secd') : null });
    before = match.index + match[0].length;
  }
  if (secrets.length >= 2) {
    const [first, second] = secrets;
    const named = first.machine && second.machine && first.machine !== second.machine;
    found[named ? first.machine : 'secw'] = first.value;
    found[named ? second.machine : 'secd'] = second.value;
  } else if (secrets.length === 1 && secrets[0].machine) {
    found[secrets[0].machine] = secrets[0].value;
  }
  return found;
}

// Form values (strings) -> what to send. An empty field is left out, so the kiosk keeps what it has.
// The one exception: with a Wi-Fi name the password is always sent, empty for an open network.
export function collect(values) {
  const settings = [];
  const errors = {};
  const value = {};
  for (const [key, field] of Object.entries(FIELDS)) {
    const raw = String(values[key] ?? '');
    value[key] = field.keep ? raw : (field.fix ?? ((v) => v))(raw.trim());
  }
  if (!value.mid && SET_CODE.test(value.setcode)) value.mid = machineIdFor(value.setcode);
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
  if (value.secw && value.secw === value.secd) errors.secd = 'This is the same secret as the washer’s. Each machine has its own.';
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
  // Resolves with {fw, wifi: 'ok' | 'wait' | 'off', cred, ownPin}: cred is the kiosk's own list of the dashboard credentials it holds (bits as in
  // CREDENTIALS), ownPin whether it has a PIN of its own, both from its answer after saving (undefined if it gave none, or on older firmware).
  // Throws FlashError with a message for the user; needsPin is set on it when the cause is the kiosk's PIN.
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
      if (!reply.ok) {
        const why = REFUSED[reply.err] ?? `The kiosk answered “${reply.err}”.`;
        throw Object.assign(new FlashError(`${why}${message.k ? ` (${message.k})` : ''} Nothing was changed.`), { needsPin: reply.err === 'pin' });
      }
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
        throw Object.assign(new FlashError('This kiosk has its own admin PIN: enter it under “Current admin PIN” and press Send again. '
          + '(Forgotten? Install again with “Erase device” ticked.)'), { needsPin: true });
      }

      onStep('Sending the settings…');
      await must({ op: 'begin', ...(pin && { pin }) });
      for (const [k, v] of settings) await must({ op: 'set', k, x: toHex(v) });
      await must({ op: 'commit', n: settings.length });

      // Ask once more: what the kiosk says now is what the page can confirm (Wi-Fi, which credentials it holds, whether it has its own PIN).
      let wifi = hello.wifi;
      let after = null;
      if (settings.some(([k]) => k === 'ssid')) {
        onStep('Saved. Waiting for the kiosk to join the Wi-Fi…');
        wifi = 'wait';
        for (let i = 0; i < this.wifiTries && wifi !== 'ok'; i++) {
          await sleep(this.pause);
          after = (await ask({ op: 'hello' }, 1)) ?? after;
          wifi = after?.wifi ?? wifi;
        }
      } else {
        after = await ask({ op: 'hello' });
        wifi = after?.wifi ?? wifi;
      }
      return { fw: hello.fw, wifi, cred: after?.cred, ownPin: after ? Boolean(after.pin) : undefined };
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
