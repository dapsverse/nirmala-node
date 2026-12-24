// The messages that avr-flash.js, relay-tester.js, provision.js and app.js raise are written in English, and the tests check those words.
// This file gives each of them an Indonesian version for the page. A message with no rule here is shown as it is, in English.
// No page code here, so it also runs under `node --test` (web-flasher/test/messages.test.mjs).

const WHY = {                                                   // the reason at the end of "Bad firmware file, line N: ..."
  'not a HEX record': 'bukan rekaman HEX',
  'wrong length': 'panjang salah',
  'checksum mismatch': 'checksum tidak cocok',
  'the firmware does not fit this board': 'firmware tidak muat di board ini',
};

const same = (text) => (match) => text.replace(/\$(\d)/g, (_, i) => match[i]);   // an Indonesian sentence that reuses the numbers found in the English one

const RULES = [
  // from avr-flash.js
  [/^Bad firmware file, line (\d+): (.+)\.$/, (m) => `Berkas firmware rusak, baris ${m[1]}: ${WHY[m[2]] ?? m[2].replace(/^unknown record type (\d+)$/, 'jenis rekaman tidak dikenal $1')}.`],
  [/^Bad firmware file: it is empty or cut off\.$/, () => 'Berkas firmware rusak: kosong atau terpotong.'],
  [/^The bootloader stopped answering\. Check the cable and flash again\.$/, () => 'Bootloader berhenti menjawab. Periksa kabel, lalu pasang firmware lagi.'],
  [/^Lost sync with the bootloader\. Flash again\.$/, () => 'Sinkronisasi dengan bootloader hilang. Pasang firmware lagi.'],
  [/^No bootloader answered\. Check that TXO and RXI are crossed, GND is connected and the kiosk wire is off RXI\. Then unplug the adapter for a few seconds and try again\.$/,
    () => 'Tidak ada bootloader yang menjawab. Periksa bahwa TXO dan RXI disilang, GND terhubung, dan kabel kios sudah dilepas dari RXI. Lalu cabut adaptor beberapa detik dan coba lagi.'],
  [/^This chip is not an ATmega328P \(signature (.+)\)\. Nothing was written\.$/, same('Chip ini bukan ATmega328P (signature $1). Tidak ada yang ditulis.')],
  [/^Verification failed at address (0x[0-9a-f]+)\. Flash again\.$/i, same('Verifikasi gagal di alamat $1. Pasang firmware lagi.')],
  // what flashAvr() reports while it works
  [/^No answer yet\. If your adapter has no DTR wire, press the reset button on the Pro Mini now\.$/, () => 'Belum ada jawaban. Jika adaptor Anda tidak punya kabel DTR, tekan tombol reset di Pro Mini sekarang.'],
  [/^Bootloader found at (\d+) baud\.$/, same('Bootloader ditemukan pada $1 baud.')],
  [/^ATmega328P \(signature (.+)\)\. Writing (\d+) bytes\.$/, same('ATmega328P (signature $1). Menulis $2 byte.')],
  [/^Reading it back\.$/, () => 'Membaca kembali.'],
  // from relay-tester.js
  [/^The relay driver does not answer\. Check that TXO and RXI are crossed, GND is connected, the kiosk wire is off RXI and the board was flashed for its own frequency\.$/,
    () => 'Pengendali relay tidak menjawab. Periksa bahwa TXO dan RXI disilang, GND terhubung, kabel kios sudah dilepas dari RXI, dan board sudah dipasangi firmware untuk frekuensinya.'],
  // from provision.js: the kiosk's settings
  [/^A Wi-Fi password has at least 8 characters\.$/, () => 'Kata sandi Wi-Fi minimal 8 karakter.'],
  [/^Start with https:\/\/, without spaces\.$/, () => 'Mulai dengan https://, tanpa spasi.'],
  [/^The PIN is exactly 6 digits\.$/, () => 'PIN harus tepat 6 digit.'],
  [/^Choose on or off\.$/, () => 'Pilih nyala atau mati.'],
  [/^The Set Code looks like SET-AB12\. Copy it from the dashboard\.$/, () => 'Set Code berbentuk SET-AB12. Salin dari dashboard.'],
  [/^The Outlet ID has 36 characters, like (.+)\. Copy it from the dashboard\.$/, same('Outlet ID terdiri dari 36 karakter, seperti $1. Salin dari dashboard.')],
  [/^A device secret has 64 characters: only 0-9 and a-f\. Copy it from the dashboard\.$/, () => 'Device secret terdiri dari 64 karakter: hanya 0-9 dan a-f. Salin dari dashboard.'],
  [/^This is the same secret as the washer’s\. Each machine has its own\.$/, () => 'Sama dengan secret mesin cuci. Tiap mesin punya secret sendiri.'],
  [/^No line breaks or control characters\.$/, () => 'Tanpa baris baru atau karakter kontrol.'],
  [/^Too long: at most (\d+) characters\.$/, same('Terlalu panjang: paling banyak $1 karakter.')],
  [/^Enter the Wi-Fi name that goes with the password\.$/, () => 'Isi nama Wi-Fi untuk kata sandi ini.'],
  [/^The kiosk does not answer\. Check that it was installed from this page \(older firmware cannot take settings\), that the relay driver’s wire is off IO3 and that no other program uses the port\.$/,
    () => 'Kios tidak menjawab. Periksa bahwa kios dipasang dari halaman ini (firmware lama tidak bisa menerima pengaturan), kabel pengendali relay sudah dilepas dari IO3, dan tidak ada program lain yang memakai port.'],
  [/^This kiosk has its own admin PIN: enter it under “Current admin PIN” and press Send again\. \(Forgotten\? Install again with “Erase device” ticked\.\)$/,
    () => 'Kios ini punya PIN admin sendiri: isi di kolom “PIN admin saat ini”, lalu tekan Kirim lagi. (Lupa? Pasang ulang dengan “Erase device” dicentang.)'],
  [/^Could not open the port\. Close other programs that use it and try again\. \((.*)\)$/s, same('Tidak bisa membuka port. Tutup program lain yang memakai port itu, lalu coba lagi. ($1)')],
  // what the kiosk refuses: "<reason> (<setting>) Nothing was changed."
  [/^(.+?)( \([^)]*\))? Nothing was changed\.$/s, (m) => `${translateMessage(m[1])}${m[2] ?? ''} Tidak ada yang diubah.`],
  [/^The current admin PIN is wrong\.$/, () => 'PIN admin saat ini salah.'],
  [/^Too many wrong PINs\. Wait a minute, then try again\.$/, () => 'Terlalu banyak PIN salah. Tunggu semenit, lalu coba lagi.'],
  [/^The kiosk refused a value\.$/, () => 'Kios menolak sebuah nilai.'],
  [/^The kiosk refused a value that is too long\.$/, () => 'Kios menolak nilai yang terlalu panjang.'],
  [/^The kiosk does not know one of these settings\. Install the firmware from this page first\.$/, () => 'Kios tidak mengenal salah satu pengaturan ini. Pasang firmware dari halaman ini lebih dulu.'],
  [/^The kiosk could not save the settings\. Try again\.$/, () => 'Kios tidak bisa menyimpan pengaturan. Coba lagi.'],
  [/^The kiosk answered “(.*)”\.$/s, same('Kios menjawab “$1”.')],
  // from provision.js: the steps it reports
  [/^Waiting for the kiosk to start…$/, () => 'Menunggu kios menyala…'],
  [/^Sending the settings…$/, () => 'Mengirim pengaturan…'],
  [/^Saved\. Waiting for the kiosk to join the Wi-Fi…$/, () => 'Tersimpan. Menunggu kios tersambung ke Wi-Fi…'],
  // from app.js
  [/^Could not load the firmware file \(HTTP (\d+)\)\.$/, same('Tidak bisa memuat berkas firmware (HTTP $1).')],
  [/^This driver runs firmware (.+) with (\d+) relays\. Flash it first\.$/, same('Pengendali ini memakai firmware $1 dengan $2 relay. Pasang firmware lebih dulu.')],
];

/** The Indonesian version of a message, or the message itself when there is no rule for it. */
export function translateMessage(message) {
  for (const [pattern, make] of RULES) {
    const match = pattern.exec(message);
    if (match) return make(match);
  }
  return message;
}
