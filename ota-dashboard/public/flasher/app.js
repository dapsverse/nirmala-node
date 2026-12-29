// Page logic: build info, the kiosk's settings (the installer itself is ESP Web Tools' button) and the relay driver card.
// Text for the page is chosen with t(english, indonesian); the messages of the USB modules go through translateMessage (messages.js).
import { parseHex, flashAvr, checkClock, FlashError } from './avr-flash.js';
import { RelayTester } from './relay-tester.js';
import { SerialConsole } from './serial-console.js';
import { KioskSetup, collect, parseCredentials, CREDENTIALS } from './provision.js';
import { t, getLang, locale, onLang } from './site.js';
import { translateMessage } from './messages.js';

const $ = (selector) => document.querySelector(selector);
const button = $('#flash-driver');
const setup = $('#setup');                         // the board's frequency and voltage, chosen before flashing
const connectButton = $('#test-connect');
const offButton = $('#test-off');
const relayButtons = [...document.querySelectorAll('[data-relay]')];
const supported = 'serial' in navigator;
let build = {};
let busy = false;                                  // flashing
let connecting = false;                            // the tester is connecting or disconnecting
let driverFw = '';

const explain = (message) => (getLang() === 'id' ? translateMessage(message) : message);

// The three status lines keep the last thing said as a function, so a change of language can say it again in the new language.
const said = { progress: null, test: null, setup: null };
const run = (text) => (typeof text === 'function' ? text() : text);

function show(state, text, fraction) {
  said.progress = { state, text, fraction };
  paintProgress();
}

function paintProgress() {
  if (!said.progress) return;
  const { state, text, fraction } = said.progress;
  $('#progress').dataset.state = state;
  $('#status').textContent = run(text);
  if (fraction === undefined) return;
  const percent = Math.round(fraction * 100);
  $('#water').style.transform = `translateY(${112 - fraction * 108}px)`;
  $('#percent').textContent = { idle: '', done: '✓', warn: '!', error: '✕' }[state] ?? `${percent}%`;
  $('.porthole').setAttribute('aria-valuenow', percent);
}

function log(line) {
  const box = $('#log');
  box.textContent += `${line}\n`;
  box.scrollTop = box.scrollHeight;
}

const portProblem = (error) => (error instanceof FlashError
  ? explain(error.message)
  : t(`Could not use the port. Close other programs that use it and try again. (${error.message})`,
    `Tidak bisa memakai port. Tutup program lain yang memakai port itu, lalu coba lagi. (${error.message})`));

const chosen = (name) => Number($(`input[name=${name}]:checked`)?.value ?? 0);     // 0: not chosen yet

// The frequency picks the firmware. The voltage changes only what to connect.
function describeBoard() {
  const mhz = chosen('mhz');
  const volt = chosen('volt');
  $('#adapter-volt').textContent = volt ? t(`set to ${volt} V`, `diatur ke ${volt} V`) : t("at your board's voltage", 'sesuai tegangan board Anda');
  $('#adapter-pin').textContent = { 3.3: '3V3', 5: '5V' }[volt] ?? t('3V3 or 5V', '3V3 atau 5V');
  $('#note-fast').hidden = !(volt === 3.3 && mhz === 16);
  $('#note-5v').hidden = volt !== 5;
}

// Flashing and testing share the adapter, so only one of them can run.
function enable() {
  const testing = connecting || tester.connected;
  const mhz = chosen('mhz');
  const ready = Boolean(mhz && chosen('volt'));
  setup.disabled = busy;
  button.disabled = busy || !supported || testing || !ready;
  const label = t('Flash relay driver', 'Pasang firmware pengendali relay');
  button.textContent = ready ? `${label} · ${mhz} MHz` : label;
  const why = testing ? t('Disconnect the tester below to flash.', 'Putuskan penguji di bawah untuk memasang firmware.')
    : supported && !ready ? t("Choose your board's frequency and voltage first.", 'Pilih frekuensi dan tegangan board Anda lebih dulu.') : '';
  $('#flash-blocked').textContent = why;
  $('#flash-blocked').hidden = !why;
  connectButton.disabled = busy || connecting || !supported;
  connectButton.textContent = tester.connected ? t('Disconnect tester', 'Putuskan penguji') : t('Connect tester', 'Hubungkan penguji');
}

async function flash() {
  if (busy) return;
  const mhz = chosen('mhz');
  let port;
  try { port = await navigator.serial.requestPort(); } catch { return; }      // the port dialog was closed

  busy = true;
  enable();
  $('#log').textContent = '';
  let done = 0;
  try {
    show('busy', () => t('Connecting to the bootloader…', 'Menghubungkan ke bootloader…'), 0);
    const response = await fetch(`/flasher/promini/relay-${mhz}mhz.hex`, { cache: 'no-store' });
    if (!response.ok) throw new FlashError(`Could not load the firmware file (HTTP ${response.status}).`);
    const image = parseHex(await response.text());
    log(`Relay driver ${build.relay ?? ''}, ${mhz} MHz build.`);
    await flashAvr(port, image, {
      log: (message) => { log(message); show('busy', () => explain(message)); },
      progress: (phase, at, total) => {
        done = (phase === 'write' ? 0 : 0.5) + (0.5 * at) / total;
        show('busy', phase === 'write' ? () => t('Writing…', 'Menulis…') : () => t('Verifying…', 'Memverifikasi…'), done);
      },
    });
    show('busy', () => t('Written and verified. Waiting for the driver to start…', 'Selesai ditulis dan diverifikasi. Menunggu pengendali menyala…'), 1);
    const check = await checkClock(port, mhz);
    if (!check.answer) {
      show('warn', () => t('Written and verified, but the driver does not answer. Unplug the adapter, plug it in again and flash once more.',
        'Selesai ditulis dan diverifikasi, tetapi pengendali tidak menjawab. Cabut adaptor, pasang lagi, lalu pasang firmware sekali lagi.'), 1);
    } else if (check.mhz === mhz) {
      show('done', () => t(`Done. The driver answers: firmware ${check.answer.fw}, ${check.answer.relays} relays.`,
        `Selesai. Pengendali menjawab: firmware ${check.answer.fw}, ${check.answer.relays} relay.`), 1);
    } else {
      $(`input[name=mhz][value="${check.mhz}"]`).checked = true;
      describeBoard();
      show('warn', () => t(`This board runs at ${check.mhz} MHz, not ${mhz} MHz. The setting above is now ${check.mhz} MHz: press Flash again.`,
        `Board ini berjalan di ${check.mhz} MHz, bukan ${mhz} MHz. Pilihan di atas sekarang ${check.mhz} MHz: tekan Pasang firmware lagi.`), 1);
    }
  } catch (error) {
    show('error', () => portProblem(error), done);
  } finally {
    log($('#status').textContent);
    busy = false;
    enable();
  }
}

// ---- relay test ----------------------------------------------------------------------------------------------------
const tester = new RelayTester({
  onChange: paintTester,
  onLost: () => {
    say(() => t('The adapter went away. The driver opens all relays by itself within 3 seconds.', 'Adaptor terlepas. Pengendali membuka semua relay sendiri dalam 3 detik.'), 'error');
    paintTester();
    enable();
  },
});

function say(text, state = '') {
  said.test = { text, state };
  paintSay();
}

function paintSay() {
  if (!said.test) return;
  const status = $('#test-status');
  const text = run(said.test.text);
  if (status.textContent !== text) status.textContent = text;   // a screen reader reads changes only
  status.dataset.state = said.test.state;
}

function paintTester() {
  const live = tester.connected && tester.answering;
  for (const relay of relayButtons) {
    const on = live && Boolean(tester.mask & (1 << (relay.dataset.relay - 1)));
    relay.disabled = !live;
    relay.setAttribute('aria-pressed', on);
    relay.querySelector('em').textContent = live ? (on ? 'ON' : 'off') : '–';
  }
  offButton.disabled = !live;
  if (!tester.connected || connecting) return;
  if (!tester.answering) say(() => t('The driver stopped answering. Check the wiring.', 'Pengendali berhenti menjawab. Periksa kabelnya.'), 'error');
  else if (tester.refused) {
    const why = tester.refused;
    say(() => t(`The driver refused: ${why}.`, `Pengendali menolak: ${why}.`), 'error');
  } else {
    const ttl = tester.ttl;
    say(() => t(`Connected, firmware ${driverFw}. Press a relay to switch it; it opens by itself after ${ttl} s.`,
      `Terhubung, firmware ${driverFw}. Tekan relay untuk menyalakannya; relay terbuka sendiri setelah ${ttl} dtk.`), 'done');
  }
}

async function toggleTester() {
  if (busy || connecting) return;
  let port;
  if (!tester.connected) {
    try { port = await navigator.serial.requestPort(); } catch { return; }    // the port dialog was closed
  }
  connecting = true;
  enable();
  try {
    if (tester.connected) {
      await tester.disconnect();
      say(() => t('Disconnected. All relays are open.', 'Terputus. Semua relay terbuka.'));
    } else {
      say(() => t('Connecting… the board restarts, this takes a few seconds.', 'Menghubungkan… board dimulai ulang, butuh beberapa detik.'));
      const hello = await tester.connect(port);
      driverFw = hello.fw;
      if (hello.relays !== relayButtons.length) {
        await tester.disconnect();
        throw new FlashError(`This driver runs firmware ${hello.fw} with ${hello.relays} relays. Flash it first.`);
      }
    }
  } catch (error) {
    say(() => portProblem(error), 'error');
  } finally {
    connecting = false;
    enable();
    paintTester();
  }
}

connectButton.addEventListener('click', toggleTester);
offButton.addEventListener('click', () => tester.allOff());
relayButtons.forEach((relay) => relay.addEventListener('click', () => {
  tester.set(Number(relay.dataset.relay), relay.getAttribute('aria-pressed') !== 'true');
}));

// ---- which kiosk firmware: production, or demo ----------------------------------------------------------------------
// Two bundles are committed next to each other (tools/build_flasher.py). The installer reads its manifest when the button is pressed.
const MANIFESTS = { production: '/flasher/esp32/manifest.json', demo: '/flasher/esp32-demo/manifest.json' };
const kioskCard = $('.board.kiosk');
const variant = () => (document.querySelector('input[name="variant"]:checked')?.value === 'demo' ? 'demo' : 'production');

function paintVersions() {
  for (const el of document.querySelectorAll('[data-version]')) {
    const version = build[el.dataset.version];
    if (version) el.textContent = `firmware ${version}${el.dataset.version === 'kiosk' && variant() === 'demo' ? ' · demo' : ''}`;
  }
}

function paintVariant() {
  const choice = variant();                                   // a reload can bring a remembered choice back: the page always follows what is ticked
  kioskCard.dataset.variant = choice;
  $('esp-web-install-button').setAttribute('manifest', MANIFESTS[choice]);
  paintVersions();
}
document.querySelectorAll('input[name="variant"]').forEach((radio) => radio.addEventListener('change', paintVariant));

// ---- kiosk settings --------------------------------------------------------------------------------------------------
const form = $('#kiosk-setup');
const sendButton = $('#send-settings');
const installButton = $('esp-web-install-button button');
let sending = false;

function status(text, state = '') {
  said.setup = { text, state };
  paintStatus();
}

function paintStatus() {
  if (!said.setup) return;
  const line = $('#setup-status');
  line.textContent = run(said.setup.text);
  line.dataset.state = said.setup.state;
}

// What the form asks to send; problems are written under their fields, and nothing is installed or sent while there is one.
function readForm() {
  const values = Object.fromEntries(new FormData(form));
  const { settings, errors } = collect(values);
  if (values.oldpin && !/^\d{6}$/.test(values.oldpin)) errors.oldpin = 'The PIN is exactly 6 digits.';
  form.querySelectorAll('.problem').forEach((el) => el.remove());
  for (const field of form.elements) {
    if (!field.name) continue;
    field.toggleAttribute('aria-invalid', field.name in errors);
    if (!(field.name in errors)) continue;
    field.setAttribute('aria-invalid', 'true');
    const problem = document.createElement('span');
    problem.className = 'problem';
    problem.textContent = explain(errors[field.name]);
    field.parentElement.append(problem);
  }
  if ('otaurl' in errors) $('#more').open = true;                                    // a problem must not hide in a closed section
  const ok = Object.keys(errors).length === 0;
  installButton.disabled = sending || !ok;
  sendButton.disabled = sending || !supported || !ok || settings.length === 0;
  return { settings, pin: values.oldpin ?? '', ok };
}

// The credentials by name, for "the kiosk still lacks ...".
const CREDENTIAL_NAMES = {
  setcode: { en: 'Set Code', id: 'Set Code' },
  outlet: { en: 'Outlet ID', id: 'Outlet ID' },
  secw: { en: 'the washer secret', id: 'secret Cuci' },
  secd: { en: 'the dryer secret', id: 'secret Kering' },
};

// What the page tells the user once the settings are saved: sentences in both languages, and whether anything still needs attention.
// The kiosk's own answer (after saving) is the proof: it says which credentials it holds, but never what they are.
function followUp(settings, result) {
  const sent = settings.map(([key]) => key);
  const notes = [{ en: 'Settings saved on the kiosk.', id: 'Pengaturan tersimpan di kios.' }];
  if (sent.includes('ssid')) {
    notes.push(result.wifi === 'ok'
      ? { en: 'It is connected to the Wi-Fi.', id: 'Kios tersambung ke Wi-Fi.' }
      : {
        en: 'It has not joined the Wi-Fi yet. Check the network name and password, and that it is a 2.4 GHz network.',
        id: 'Kios belum tersambung ke Wi-Fi. Periksa nama jaringan dan kata sandinya, dan pastikan jaringannya 2,4 GHz.',
        warn: true,
      });
  }
  if (CREDENTIALS.some(([key]) => sent.includes(key)) && result.cred !== undefined) {
    const lacking = CREDENTIALS.filter(([, bit]) => !(result.cred & bit)).map(([key]) => CREDENTIAL_NAMES[key]);
    notes.push(lacking.length === 0
      ? { en: 'All four dashboard credentials are on the kiosk.', id: 'Keempat kredensial dari dashboard sudah ada di kios.' }
      : {
        en: `The kiosk still lacks ${lacking.map((name) => name.en).join(', ')}. Fill in and send again.`,
        id: `Kios masih belum punya ${lacking.map((name) => name.id).join(', ')}. Isi lalu kirim lagi.`,
        warn: true,
      });
  }
  if (result.ownPin === false) {
    notes.push({ en: 'The kiosk still has the factory PIN (123456). Enter a new PIN and send again.', id: 'Kios masih memakai PIN bawaan (123456). Isi PIN baru, lalu kirim lagi.', warn: true });
  }
  if (!notes.some((note) => note.warn)) notes.push({ en: 'Plug the IO3 wire back in.', id: 'Pasang kembali kabel IO3.' });
  return notes;
}

async function sendSettings(port) {
  const { settings, pin, ok } = readForm();
  if (sending || !ok || !settings.length) return;
  sending = true;
  readForm();
  for (const field of form.elements) field.disabled = true;
  let result = null;
  let failure = null;
  try {
    result = await new KioskSetup().send(port, settings, { pin, onStep: (text) => status(() => explain(text)) });
  } catch (error) {
    failure = error;
  } finally {
    for (const field of form.elements) field.disabled = false;
    sending = false;
    readForm();
  }
  if (failure) {
    if (failure.needsPin) {                                        // the one field that is not shown until it is needed
      $('#oldpin-row').hidden = false;
      form.elements.oldpin.focus();
    }
    return status(() => portProblem(failure), 'error');
  }
  const notes = followUp(settings, result);
  status(() => notes.map((note) => t(note.en, note.id)).join(' '), notes.some((note) => note.warn) ? 'warn' : 'done');
}

// The installer is a window of its own that holds the port. Send the settings when it closes after a successful install.
new MutationObserver((changes) => {
  for (const dialog of changes.flatMap((change) => [...change.addedNodes])) {
    if (dialog.nodeName !== 'EWT-INSTALL-DIALOG') continue;
    let installed = false;
    const watch = setInterval(() => { installed ||= dialog._installState?.state === 'finished'; }, 200);
    status('');
    dialog.addEventListener('closed', () => {
      clearInterval(watch);
      installed ||= dialog._installState?.state === 'finished';
      const { settings, ok } = readForm();
      if (!ok || !settings.length) return;
      if (installed) sendSettings(dialog.port);
      else status(() => t('The settings were not sent, because no install finished. To send them to a kiosk that already has this firmware, press “Send settings only”.',
        'Pengaturan tidak dikirim, karena tidak ada pemasangan yang selesai. Untuk mengirimnya ke kios yang sudah memakai firmware ini, tekan “Kirim pengaturan saja”.'), 'warn');
    }, { once: true });
  }
}).observe(document.body, { childList: true });

sendButton.addEventListener('click', async () => {
  let port;
  try { port = await navigator.serial.requestPort(); } catch { return; }      // the port dialog was closed
  await sendSettings(port);
});
form.addEventListener('submit', (event) => event.preventDefault());
form.addEventListener('input', () => {
  if (pasted) { pasted = null; paintPasteNote(); }
  readForm();
});

// The dashboard's credentials box copied whole and pasted into any of its four fields fills all four. One value is an ordinary paste.
let pasted = null;                                                 // the fields the last paste filled, so the note can be said again in the other language
function paintPasteNote() {
  const note = $('#paste-note');
  note.hidden = !pasted;
  if (!pasted) return;
  note.textContent = t(`Filled in from what you pasted: ${pasted.map((key) => CREDENTIAL_NAMES[key].en).join(', ')}.`,
    `Terisi dari yang Anda tempel: ${pasted.map((key) => CREDENTIAL_NAMES[key].id).join(', ')}.`);
}
for (const [name] of CREDENTIALS) {
  form.elements[name].addEventListener('paste', (event) => {
    const found = parseCredentials(event.clipboardData?.getData('text'));
    const keys = CREDENTIALS.map(([key]) => key).filter((key) => key in found);
    if (keys.length < 2) return;
    event.preventDefault();
    for (const key of keys) form.elements[key].value = found[key];
    pasted = keys;
    paintPasteNote();
    readForm();
  });
}
$('#reveal').addEventListener('change', (event) => {
  form.querySelectorAll('[data-secret]').forEach((field) => { field.type = event.target.checked ? 'text' : 'password'; });
});

button.addEventListener('click', flash);
setup.addEventListener('change', () => { describeBoard(); enable(); });
window.addEventListener('beforeunload', (event) => { if (busy || sending) event.preventDefault(); });

// ---- the build, and the first paint ----------------------------------------------------------------------------------
function paintBuild() {
  if (!build.built) return;
  const date = new Date(build.built).toLocaleDateString(locale(), { day: 'numeric', month: 'short', year: 'numeric' });
  $('#build').textContent = `build ${build.sources.slice(0, 7)} · ${date}`;    // the checksum of the firmware sources it was built from
}

let installerMissing = false;
function paintHint() {
  if (installerMissing) $('#kiosk-hint').textContent = t('The installer did not load. Reload the page.', 'Pemasang tidak termuat. Muat ulang halaman.');
}

if (!supported) {
  $('#unsupported').hidden = false;
  show('idle', () => t('This browser cannot flash. Use Chrome or Edge on a computer.', 'Browser ini tidak bisa memasang firmware. Pakai Chrome atau Edge di komputer.'));
  say(() => t('This browser cannot reach the adapter.', 'Browser ini tidak bisa menjangkau adaptor.'));
} else {
  show('idle', () => t('Ready. Connect the adapter, then press Flash.', 'Siap. Sambungkan adaptor, lalu tekan Pasang firmware.'));
  say(() => t('Not connected.', 'Belum terhubung.'));
}
describeBoard();                                   // a reload can keep the choices
enable();
paintVariant();
readForm();

// The update address of this site's own server (defaults.json is written at build time). It is only put in an empty field.
fetch('/flasher/defaults.json', { cache: 'no-store' })
  .then((response) => (response.ok ? response.json() : {}))
  .then(({ otaurl }) => {
    const field = form.elements.otaurl;
    if (typeof otaurl !== 'string' || !otaurl || field.value) return;
    field.value = otaurl;
    $('#ota-default').hidden = false;
    readForm();
  })
  .catch(() => {});                                                  // no defaults: the field stays empty

// The language was switched (top bar): say everything again in the new one.
onLang(() => {
  describeBoard();
  enable();
  readForm();
  paintProgress();
  paintSay();
  paintStatus();
  paintPasteNote();
  paintBuild();
  paintHint();
  paintVersions();
});

fetch('/flasher/build.json', { cache: 'no-store' })
  .then((response) => response.json())
  .then((info) => {
    build = info;
    paintVersions();
    paintBuild();
    $('#build').hidden = false;
    if (info.repo) {
      $('#repo').href = `https://github.com/${info.repo}`;
      $('#repo').hidden = false;
    }
  })
  .catch(() => {});

// A blocked or missing installer script would leave a button that does nothing: say so instead.
setTimeout(() => {
  if (!customElements.get('esp-web-install-button')) {
    installerMissing = true;
    paintHint();
  }
}, 8000);

// ---- Serial log panel: opens the kiosk's console at its own speed (57600), see serial-console.js
const logView = $('#log-view');
const logConnect = $('#log-connect');
const logReset = $('#log-reset');
let logSaid = null;
const logStatus = (text, state = '') => { logSaid = text; const el = $('#log-status'); el.textContent = text ? run(text) : ''; el.dataset.state = state; };
const serialLog = new SerialConsole({
  onText(text) {
    const stick = logView.scrollTop + logView.clientHeight >= logView.scrollHeight - 24;
    logView.textContent = text;
    if (stick) logView.scrollTop = logView.scrollHeight;
  },
  onState(open) {
    logConnect.querySelector('[lang=id]').textContent = open ? 'Putuskan' : 'Hubungkan';
    logConnect.querySelector('[lang=en]').textContent = open ? 'Disconnect' : 'Connect';
    logReset.disabled = !open;
    $('#log-baud').disabled = open;
    if (open) logStatus(() => t('Connected. Press the screen or reset the kiosk to see its log.', 'Terhubung. Sentuh layar atau reset kios untuk melihat lognya.'), 'done');
    else logStatus(() => t('Disconnected.', 'Terputus.'));
  },
});
if (!supported) logConnect.disabled = true;
logConnect.addEventListener('click', async () => {
  if (serialLog.open) { await serialLog.disconnect(); return; }
  try { await serialLog.connect(Number($('#log-baud').value)); }
  catch (error) {
    if (error?.name === 'NotFoundError') return;                        // the port dialog was closed
    logStatus(() => t('Could not open the port. Close the installer, relay tester and other serial programs, then try again.', 'Port tidak bisa dibuka. Tutup pemasang, tester relay, dan program serial lain, lalu coba lagi.'), 'error');
  }
});
logReset.addEventListener('click', () => serialLog.reset().catch(() => logStatus(() => t('This board did not accept the reset signal. Press its reset button.', 'Board ini tidak menerima sinyal reset. Tekan tombol reset-nya.'), 'warn')));
$('#log-clear').addEventListener('click', () => serialLog.clear());
$('#log-download').addEventListener('click', () => {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(new Blob([serialLog.text], { type: 'text/plain' }));
  link.download = `nirmala-kiosk-log-${new Date().toISOString().replace(/[:.]/g, '-')}.txt`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
});
onLang(() => { if (logSaid) logStatus(logSaid); });
