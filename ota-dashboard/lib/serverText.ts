import type { Lang } from "./lang";

/* The OTA server (ota-server/src/nodes.ts, app.ts) and the demo (lib/demo.ts) write node health and log lines in English. This turns the
   known ones into Indonesian for the dashboard. A line with no rule here is shown as the server wrote it. */

const RESET: Record<string, string> = {
  unknown: "tidak diketahui", "power-on": "dinyalakan", "external reset": "reset eksternal", "software restart": "restart perangkat lunak",
  "crash (panic)": "crash (panic)", "interrupt watchdog": "watchdog interupsi", "task watchdog": "watchdog tugas", watchdog: "watchdog",
  "deep sleep": "deep sleep", brownout: "brownout", SDIO: "SDIO",
};
// member, phone, check, otp and "member home" are pages that only kiosk firmware before 1.5.0 has; kiosks in the field may still report them.
const SCREEN: Record<string, string> = {
  idle: "siaga", service: "layanan", cycle: "siklus", pay: "bayar", success: "berhasil", running: "berjalan", done: "selesai", pin: "PIN", settings: "pengaturan",
  wifi: "Wi-Fi", edit: "ubah", ota: "OTA", member: "member", phone: "telepon", check: "cek", otp: "OTP", "member home": "beranda member", "relay test": "uji relay",
  info: "info", web: "web", health: "kesehatan", about: "tentang",
};
const OTA_STATE: Record<string, string> = {
  disabled: "nonaktif", idle: "siaga", checking: "memeriksa", "update available": "ada pembaruan", downloading: "mengunduh", verifying: "memverifikasi", error: "galat",
};
const ACTIVITY: Record<string, string> = {
  "machines idle": "mesin menganggur", "wash cycle running": "siklus cuci berjalan", "dry cycle running": "siklus pengeringan berjalan",
  "wash and dry cycles running": "siklus cuci dan pengeringan berjalan",
};
const KIND: Record<string, string> = {
  registered: "terdaftar", firmware: "firmware", crash: "crash", reboot: "restart", boot: "boot", online: "online", relay: "relay", activity: "aktivitas",
  download: "unduh", "download-failed": "unduh gagal", assigned: "ditetapkan", unassigned: "dibatalkan",
};

const reset = (name: string) => RESET[name] ?? name.replace(/^code (\d+)$/, "kode $1");

const RULES: [RegExp, (m: RegExpExecArray) => string][] = [
  [/^no heartbeat for more than (\d+) minutes$/, (m) => `tidak ada heartbeat selama lebih dari ${m[1]} menit`],
  [/^no heartbeat yet \(firmware without telemetry\?\)$/, () => "belum ada heartbeat (firmware tanpa telemetri?)"],
  [/^relay controller not responding$/, () => "pengendali relay tidak menjawab"],
  [/^weak Wi-Fi \((-?\d+) dBm\)$/, (m) => `Wi-Fi lemah (${m[1]} dBm)`],
  [/^low memory \(largest free block (\d+) KB\)$/, (m) => `memori rendah (blok bebas terbesar ${m[1]} KB)`],
  [/^restarted after (.+)$/, (m) => `restart setelah ${reset(m[1]!)}`],
  [/^last OTA check or install failed$/, () => "pengecekan atau pemasangan OTA terakhir gagal"],
  [/^restarted \((.+)\)$/, (m) => `restart (${reset(m[1]!)})`],
  [/^up (\d+)s, last reset: (.+)$/, (m) => `aktif ${m[1]} dtk, reset terakhir: ${reset(m[2]!)}`],
  [/^back after (\d+) min offline$/, (m) => `kembali setelah ${m[1]} mnt offline`],
  [/^controller link restored$/, () => "koneksi ke pengendali pulih"],
  [/^controller link lost$/, () => "koneksi ke pengendali terputus"],
  [/^release (.+)$/, (m) => `rilis ${m[1]}`],
  [/^update cancelled$/, () => "pembaruan dibatalkan"],
  [/^machine (.+?)(?:, firmware (.+))?$/, (m) => `mesin ${m[1]}${m[2] ? `, firmware ${m[2]}` : ""}`],
  [/^(.+): (\d+) of (\d+) bytes$/, (m) => `${m[1]}: ${m[2]} dari ${m[3]} byte`],
];

/** A health or log line from the server, in the given language. */
export function serverText(text: string, lang: Lang): string {
  if (lang === "en") return text;
  if (ACTIVITY[text]) return ACTIVITY[text];
  for (const [pattern, make] of RULES) {
    const match = pattern.exec(text);
    if (match) return make(match);
  }
  return text;
}

export const resetText = (name: string, lang: Lang) => (lang === "id" ? reset(name) : name);
export const screenText = (name: string, lang: Lang) => (lang === "id" ? SCREEN[name] ?? name.replace(/^screen (\d+)$/, "layar $1") : name);
export const otaText = (name: string, lang: Lang) => (lang === "id" ? OTA_STATE[name] ?? name : name);
export const kindText = (kind: string, lang: Lang) => (lang === "id" ? KIND[kind] ?? kind : kind);

/* Error messages: what the OTA server (ota-server/src/app.ts, image.ts, studio.ts), the demo and the browser helpers say when a request is refused. */
const THING: Record<string, string> = { release: "Rilis", node: "Node", file: "Berkas", job: "Pekerjaan" };
const ERRORS: [RegExp, (m: RegExpExecArray) => string][] = [
  [/^No such (release|node|file|job)$/, (m) => `${THING[m[1]!]} tidak ditemukan`],
  [/^Wrong password$/, () => "Kata sandi salah."],
  [/^File is larger than the (\d+) byte OTA slot\.$/, (m) => `Berkas lebih besar dari slot OTA (${m[1]} byte).`],
  [/^Attach the firmware as the multipart field "file"\.$/, () => 'Lampirkan firmware sebagai kolom multipart "file".'],
  [/^(\d+) nodes? (?:is|are) assigned this release\. Unassign (?:it|them) first\.$/, (m) => `${m[1]} node memakai rilis ini. Batalkan penetapannya dulu.`],
  [/^Select between 1 and 200 nodes\.$/, () => "Pilih 1 sampai 200 node."],
  [/^A build is running; wait for it to finish first\.$/, () => "Sebuah build sedang berjalan; tunggu sampai selesai."],
  [/^A (\w+) build is already running$/, (m) => `Build ${m[1]} sudah berjalan`],
  [/^PlatformIO is not installed \(expected (.+)\)\.$/, (m) => `PlatformIO belum terpasang (diharapkan ${m[1]}).`],
  [/^Emscripten is not installed \(expected (.+)\)\.$/, (m) => `Emscripten belum terpasang (diharapkan ${m[1]}).`],
  [/^PlatformIO is needed once to fetch the LVGL library\.$/, () => "PlatformIO dibutuhkan sekali untuk mengambil pustaka LVGL."],
  [/^That job is not running$/, () => "Pekerjaan itu tidak sedang berjalan"],
  [/^No successful firmware build with that id$/, () => "Tidak ada build firmware yang berhasil dengan id itu"],
  [/^The build artifact is gone$/, () => "Hasil build sudah hilang"],
  [/^No artifact$/, () => "Tidak ada artefak"],
  [/^The preview has not been built yet$/, () => "Pratinjau belum dibuat"],
  [/^Internal error$/, () => "Kesalahan internal server"],
  [/^File is (\d+) bytes; a kiosk firmware is at least (\d+) bytes\.$/, (m) => `Berkas berukuran ${m[1]} byte; firmware kios minimal ${m[2]} byte.`],
  [/^File is (\d+) bytes; the OTA slot only holds (\d+) bytes\.$/, (m) => `Berkas berukuran ${m[1]} byte; slot OTA hanya muat ${m[2]} byte.`],
  [/^Not an ESP32 app image \(first byte is not 0xE9\)\. Upload (.+), not the \.elf or a merged flash image\.$/, (m) => `Bukan image aplikasi ESP32 (byte pertama bukan 0xE9). Unggah ${m[1]}, bukan .elf atau image flash gabungan.`],
  [/^Corrupt ESP32 image header \(bad segment count\)\.$/, () => "Header image ESP32 rusak (jumlah segmen salah)."],
  [/^Image targets chip id (0x[0-9a-f]+), but the kiosk is a classic ESP32 \(0x0\)\.$/, (m) => `Image ditujukan untuk chip id ${m[1]}, padahal kios memakai ESP32 klasik (0x0).`],
  [/^The image's own SHA-256 does not match its content: the file is truncated or corrupted\.$/, () => "SHA-256 milik image tidak cocok dengan isinya: berkas terpotong atau rusak."],
  [/^No "washable-ota\/<version>" marker found\./, () => 'Penanda "washable-ota/<versi>" tidak ditemukan. Build ini tidak punya klien OTA (atau tidak dibangun dari esp32-kiosk), sehingga kios tidak akan pernah bisa diperbarui lagi setelah memasangnya.'],
  [/^Several firmware versions are embedded \((.+)\); do a clean build\.$/, (m) => `Beberapa versi firmware tertanam (${m[1]}); lakukan build bersih.`],
  [/^Embedded version is not x\.y\.z\.$/, () => "Versi yang tertanam bukan x.y.z."],
  [/^min_version must look like 1\.2\.0\.$/, () => "min_version harus berbentuk 1.2.0."],
  [/^min_version cannot be newer than the release itself\.$/, () => "min_version tidak boleh lebih baru dari rilisnya sendiri."],
  [/^Version must look like 1\.2\.0 \(no leading v\)\.$/, () => "Versi harus berbentuk 1.2.0 (tanpa v di depan)."],
  [/^Version mismatch: you typed (.+) but this binary reports (.+)\. Kiosks would reinstall it forever\. Rebuild with FW_VERSION (.+) \((.+)\)\.$/, (m) => `Versi tidak cocok: Anda mengetik ${m[1]} tetapi biner ini melaporkan ${m[2]}. Kios akan memasangnya ulang terus-menerus. Build ulang dengan FW_VERSION ${m[3]} (${m[4]}).`],
  [/^unknown node$/, () => "node tidak dikenal"],
  [/^runs (.+); kiosks refuse to downgrade or reinstall$/, (m) => `menjalankan ${m[1]}; kios menolak menurunkan versi atau memasang ulang`],
  [/^needs (.+) or newer first \(release min_version\)$/, (m) => `butuh ${m[1]} atau lebih baru dulu (min_version rilis)`],
  [/^This release is assigned to nodes: cancel those first$/, () => "Rilis ini ditetapkan ke node: batalkan penetapannya dulu"],
  [/^This build cannot be released$/, () => "Build ini tidak bisa dirilis"],
  [/^Release v(.+) already exists$/, (m) => `Rilis v${m[1]} sudah ada`],
  [/^The image does not contain a version \(washable-ota\/x\.y\.z\)$/, () => "Image tidak berisi versi (washable-ota/x.y.z)"],
  [/^Not available in the demo: (.+)$/, (m) => `Tidak tersedia di demo: ${m[1]}`],
  [/^Upload failed \(HTTP (\d+)\)$/, (m) => `Unggah gagal (HTTP ${m[1]})`],
  [/^device secret must be hex \(an even number of 0-9a-f\)$/, () => "rahasia perangkat harus hex (jumlah karakter genap dari 0-9a-f)"],
];

/** An error message from the server (or the demo), in the given language; one with no rule is shown as it came. */
export function serverError(message: string, lang: Lang): string {
  if (lang === "en") return message;
  for (const [pattern, make] of ERRORS) {
    const match = pattern.exec(message);
    if (match) return make(match);
  }
  return message;
}
