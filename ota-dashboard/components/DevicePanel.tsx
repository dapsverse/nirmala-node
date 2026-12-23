"use client";

import { useState, type KeyboardEvent, type ReactNode } from "react";
import type { Release } from "@/lib/api";
import { useLang, type T } from "@/lib/i18n";
import { FlasherCard } from "./FlasherCard";
import { PreviewPanel } from "./PreviewPanel";
import { StudioPanel } from "./StudioPanel";

/* "Device" tab: one place for everything about the hardware, drawn like a Node-RED flow.
   Click a block (or a chip below the drawing) to see what it is, its pins, what it says to its neighbours, and, for the display,
   a live kiosk preview, and for the USB link, the browser flasher. The code editor and the PlatformIO build sit under "Advanced".
   Every text is a pair [English, Indonesian]; a text that is the same in both is written once with same(). */

type Id = "display" | "esp32" | "link" | "ctrl" | "wash" | "dry" | "cloud" | "ota" | "usb";
type Tone = "ui" | "mcu" | "io" | "net" | "tool";
type L = [en: string, id: string];
const same = (text: string): L => [text, text];

interface NodeDef { id: Id; x: number; y: number; w: number; h: number; tone: Tone; title: L; lines: L[]; planned?: boolean }
const NODES: NodeDef[] = [
  { id: "display", x: 16, y: 148, w: 150, h: 88, tone: "ui", title: ["Touch display", "Layar sentuh"], lines: [same("3.5″ · 320 × 480"), ["ST7796 + touch", "ST7796 + sentuh"]] },
  { id: "esp32", x: 250, y: 112, w: 190, h: 160, tone: "mcu", title: ["ESP32 kiosk", "Kios ESP32"], lines: [same("ESP32-3248S035"), ["screens · QRIS · timers", "layar · QRIS · timer"], ["decides what runs", "pengambil keputusan"]] },
  { id: "ctrl", x: 620, y: 112, w: 190, h: 160, tone: "mcu", title: ["Relay controller", "Pengendali relay"], lines: [same("Arduino Pro Mini"), ["8 or 16 MHz", "8 atau 16 MHz"], ["switches the relays", "menyalakan relay"], ["enforces safety", "menjaga keamanan"]] },
  { id: "wash", x: 890, y: 52, w: 154, h: 96, tone: "io", title: ["Wash relays", "Relay cuci"], lines: [["relays 1 – 2", "relay 1 – 2"], same("A0 · A1")] },
  { id: "dry", x: 890, y: 236, w: 154, h: 96, tone: "io", title: ["Dry relays", "Relay pengering"], lines: [["relays 3 – 4", "relay 3 – 4"], same("D7 · D6")] },
  { id: "cloud", x: 190, y: 8, w: 170, h: 62, tone: "net", title: same("Backend API"), lines: [["Machine API · planned", "Machine API · rencana"]], planned: true },
  { id: "ota", x: 380, y: 8, w: 170, h: 62, tone: "net", title: ["OTA server", "Server OTA"], lines: [["firmware updates", "pembaruan firmware"]] },
  { id: "usb", x: 260, y: 318, w: 170, h: 54, tone: "tool", title: ["This computer", "Komputer ini"], lines: [["USB flash", "pasang via USB"]] },
];
const BY_ID = Object.fromEntries(NODES.map((n) => [n.id, n])) as Record<Id, NodeDef>;

const TONE: Record<Tone, string> = { ui: "#3b82f6", mcu: "#8b5cf6", io: "#10b981", net: "#f59e0b", tool: "#64748b" };

interface Wire { d: string; id?: Id; labels?: { x: number; y: number; t: L; a?: "start" | "end" }[]; dashed?: boolean }
const port = (n: NodeDef, side: "l" | "r" | "t" | "b", off = 0) =>
  side === "l" ? [n.x, n.y + n.h / 2 + off] : side === "r" ? [n.x + n.w, n.y + n.h / 2 + off] : side === "t" ? [n.x + n.w / 2 + off, n.y] : [n.x + n.w / 2 + off, n.y + n.h];
const curve = (a: number[], b: number[], vertical = false) => {
  if (vertical) { const my = (a[1] + b[1]) / 2; return `M${a[0]},${a[1]} C${a[0]},${my} ${b[0]},${my} ${b[0]},${b[1]}`; }
  const mx = (a[0] + b[0]) / 2;
  return `M${a[0]},${a[1]} C${mx},${a[1]} ${mx},${b[1]} ${b[0]},${b[1]}`;
};
const WIRES: Wire[] = [
  { d: curve(port(BY_ID.display, "r"), port(BY_ID.esp32, "l")), labels: [{ x: 208, y: 180, t: ["SPI + touch", "SPI + sentuh"] }] },
  { d: curve(port(BY_ID.esp32, "r"), port(BY_ID.ctrl, "l")), id: "link", labels: [{ x: 530, y: 174, t: same("UART 57600") }, { x: 530, y: 212, t: same("JSON + CRC") }] },
  { d: curve(port(BY_ID.ctrl, "r"), port(BY_ID.wash, "l")) },
  { d: curve(port(BY_ID.ctrl, "r"), port(BY_ID.dry, "l")) },
  { d: curve(port(BY_ID.esp32, "t", -30), port(BY_ID.cloud, "b"), true), dashed: true, labels: [{ x: 288, y: 98, t: same("Wi-Fi"), a: "end" }] },
  { d: curve(port(BY_ID.esp32, "t", 30), port(BY_ID.ota, "b"), true), labels: [{ x: 438, y: 98, t: same("Wi-Fi · https"), a: "start" }] },
  { d: curve(port(BY_ID.usb, "t"), port(BY_ID.esp32, "b"), true), id: "usb", labels: [{ x: 356, y: 298, t: same("USB serial"), a: "start" }] },
];

const CHIPS: { id: Id; label: L }[] = [
  { id: "esp32", label: same("ESP32") }, { id: "display", label: ["Display", "Layar"] }, { id: "link", label: ["UART link", "Jalur UART"] }, { id: "ctrl", label: ["Relay controller", "Pengendali relay"] },
  { id: "wash", label: ["Wash relays", "Relay cuci"] }, { id: "dry", label: ["Dry relays", "Relay pengering"] }, { id: "ota", label: ["OTA server", "Server OTA"] }, { id: "cloud", label: same("Backend API") }, { id: "usb", label: ["Flash (USB)", "Pasang (USB)"] },
];

function Facts({ rows }: { rows: [string, ReactNode][] }) {
  return <dl className="dv-facts">{rows.map(([k, v]) => <div key={k} style={{ display: "contents" }}><dt>{k}</dt><dd>{v}</dd></div>)}</dl>;
}
function Table({ head, rows }: { head: string[]; rows: ReactNode[][] }) {
  return (
    <div className="dv-table"><table>
      <thead><tr>{head.map((h) => <th key={h}>{h}</th>)}</tr></thead>
      <tbody>{rows.map((r, i) => <tr key={i}>{r.map((c, j) => <td key={j}>{c}</td>)}</tr>)}</tbody>
    </table></div>
  );
}

const relayRows = (t: T, from: number, pins: string[], role: string): ReactNode[][] => pins.map((p, i) => [`Relay ${from + i}`, <code key="p">{p}</code>, `${t("relay board", "papan relay")} IN${from + i}`, role]);

export function DevicePanel({ token, releases, onReleased, onUnauthorized, onOpenTab }: {
  token: string; releases: Release[]; onReleased: () => void; onUnauthorized: () => void; onOpenTab: (t: "backend" | "releases") => void;
}) {
  const { t, lang } = useLang();
  const [sel, setSel] = useState<Id>("esp32");
  const [advSeen, setAdvSeen] = useState(false);

  const x = (l: L) => (lang === "id" ? l[1] : l[0]);
  const keyPick = (id: Id) => (e: KeyboardEvent) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); setSel(id); } };

  let detail: ReactNode;
  switch (sel) {
    case "display":
      detail = (
        <>
          <section className="card stack">
            <h2>{t("Touch display", "Layar sentuh")}</h2>
            <p className="muted small">{t("What the customer sees: a 3.5″ portrait screen with a resistive touch layer, driven by the ESP32 over SPI. Below is the real kiosk UI running in your browser, click it like the touch panel.", "Yang dilihat pelanggan: layar potret 3,5″ dengan lapisan sentuh resistif, digerakkan ESP32 lewat SPI. Di bawah ini UI kios asli yang berjalan di browser Anda; klik seperti panel sentuh.")}</p>
            <Facts rows={[
              ["Panel", t("ST7796, 320 × 480, 16-bit colour", "ST7796, 320 × 480, warna 16-bit")],
              [t("SPI pins", "Pin SPI"), <><code>MOSI 13</code> <code>SCLK 14</code> <code>CS 15</code> <code>DC 2</code></>],
              [t("Backlight", "Lampu latar"), <code key="b">GPIO 27</code>],
              [t("Touch", "Sentuh"), t("resistive controller on its own pins (GPIO 21, 25, 32, 33 are taken)", "pengontrol resistif di pin sendiri (GPIO 21, 25, 32, 33 terpakai)")],
              ["UI", t("LVGL 8.3, Indonesian and English, light and dark theme", "LVGL 8.3, bahasa Indonesia dan Inggris, tema terang dan gelap")],
            ]} />
          </section>
          <PreviewPanel token={token} onUnauthorized={onUnauthorized} onStudioChanged={() => {}} />
        </>
      );
      break;
    case "esp32":
      detail = (
        <section className="card stack">
          <h2>{t("ESP32 kiosk", "Kios ESP32")}</h2>
          <p className="muted small">{t("The brain of the front panel. It shows the screens, runs the payment and cycle timers, and tells the relay controller which relays to switch. It never switches mains power itself.", "Otak panel depan. Menampilkan layar, menjalankan timer pembayaran dan siklus, dan memberi tahu pengendali relay relay mana yang dinyalakan. ESP32 tidak pernah menyalakan listrik utama sendiri.")}</p>
          <Facts rows={[
            [t("Board", "Papan"), t("ESP32-3248S035 (4 MB flash, 3.5″ display board)", "ESP32-3248S035 (flash 4 MB, papan layar 3,5″)")],
            [t("Flash layout", "Tata letak flash"), t("two OTA slots (min_spiffs), so a failed update falls back to the old firmware", "dua slot OTA (min_spiffs), jadi pembaruan yang gagal kembali ke firmware lama")],
            [t("Talks to the controller", "Bicara ke pengendali"), <><code>GPIO1 (TX)</code> → <code>D0</code> · <code>GPIO3 (RX)</code> ← <code>D1</code></>],
            [t("Status LED", "LED status"), <><code>GPIO 4 / 16 / 17</code> (RGB)</>],
            ["Wi-Fi", t("set on the device (Settings → Wi-Fi); used for OTA updates and, later, the backend", "diatur di perangkat (Pengaturan → Wi-Fi); dipakai untuk pembaruan OTA dan, nanti, backend")],
            [t("Settings kept", "Pengaturan yang disimpan"), t("Wi-Fi, admin PIN, machine id and language survive a firmware update", "Wi-Fi, PIN admin, id mesin dan bahasa tetap ada setelah pembaruan firmware")],
          ]} />
          <div className="row wrap"><button className="btn" onClick={() => setSel("usb")}>{t("Flash this firmware over USB", "Pasang firmware ini lewat USB")}</button><button className="btn ghost" onClick={() => setSel("link")}>{t("How it talks to the controller", "Cara bicara ke pengendali")}</button></div>
        </section>
      );
      break;
    case "link":
      detail = (
        <section className="card stack">
          <h2>{t("ESP32 ⇄ relay controller link", "Jalur ESP32 ⇄ pengendali relay")}</h2>
          <p className="muted small">{t("A 3-wire serial line (TX, RX, GND) carrying one small JSON message per line, each ending in a checksum, so a noisy wire can never switch a relay by accident.", "Jalur serial 3 kabel (TX, RX, GND) yang membawa satu pesan JSON kecil per baris, masing-masing diakhiri checksum, sehingga kabel yang berisik tidak pernah bisa menyalakan relay secara tidak sengaja.")}</p>
          <Facts rows={[
            [t("Wires", "Kabel"), <><code>GPIO1</code> → <code>D0 (RXI)</code>, <code>GPIO3</code> ← <code>D1 (TXO)</code>, GND ↔ GND</>],
            [t("Speed", "Kecepatan"), t("57600 baud, 8N1 (an 8 MHz Pro Mini cannot make 115200 accurately); a 5 V Pro Mini needs a divider on D1", "57600 baud, 8N1 (Pro Mini 8 MHz tidak bisa membuat 115200 dengan akurat); Pro Mini 5 V butuh pembagi tegangan di D1")],
            [t("Message", "Pesan"), t(<>one JSON object per line + <code>*CRC16</code>; bad checksums are ignored</>, <>satu objek JSON per baris + <code>*CRC16</code>; checksum yang salah diabaikan</>)],
            [t("Shared with USB", "Berbagi dengan USB"), t("GPIO1/3 are also the ESP32's USB console: unplug the Pro Mini TX wire (D1) while flashing the ESP32 over USB, and the ESP32 TX wire while uploading to the Pro Mini", "GPIO1/3 juga konsol USB ESP32: lepas kabel TX Pro Mini (D1) saat memasang firmware ESP32 lewat USB, dan lepas kabel TX ESP32 saat mengunggah ke Pro Mini")],
          ]} />
          <Table head={[t("Who → who", "Siapa → siapa"), t("Message", "Pesan"), t("What it does", "Fungsinya")]} rows={[
            [t("ESP32 → controller", "ESP32 → pengendali"), <code key="1">hello</code>, t("handshake at start, repeated every 2 s until answered", "jabat tangan saat mulai, diulang tiap 2 dtk sampai dijawab")],
            [t("ESP32 → controller", "ESP32 → pengendali"), <code key="2">hb</code>, t("heartbeat every 1 s; the controller answers with its relay state", "heartbeat tiap 1 dtk; pengendali menjawab dengan status relay-nya")],
            [t("ESP32 → controller", "ESP32 → pengendali"), <code key="3">relay on [1,2] ttl 10</code>, t("switch channels on with a time limit; a retry is harmless", "menyalakan kanal dengan batas waktu; mengulang tidak berbahaya")],
            [t("ESP32 → controller", "ESP32 → pengendali"), <code key="4">alloff</code>, t("switch everything off", "matikan semuanya")],
            [t("controller → ESP32", "pengendali → ESP32"), <code key="5">ack / nack</code>, t("command done, or refused with a reason", "perintah selesai, atau ditolak disertai alasan")],
            [t("controller → ESP32", "pengendali → ESP32"), <code key="6">evt</code>, t("a relay timed out by itself, or fail-safe fired", "relay mati sendiri karena batas waktu, atau fail-safe aktif")],
            [t("both", "keduanya"), <code key="7">ping / pong</code>, t("health check in both directions (Settings → Kesehatan relay)", "cek kesehatan dua arah (Pengaturan → Kesehatan relay)")],
          ]} />
        </section>
      );
      break;
    case "ctrl":
      detail = (
        <section className="card stack">
          <h2>{t("Relay controller · Arduino Pro Mini", "Pengendali relay · Arduino Pro Mini")}</h2>
          <p className="muted small">{t("A small, separate board that switches the 4 relays safely and reads the two power meters. It obeys the ESP32 but refuses anything unsafe, and switches everything off if the ESP32 stops talking.", "Papan kecil terpisah yang menyalakan 4 relay dengan aman dan membaca dua meter daya. Ia menuruti ESP32 tetapi menolak apa pun yang tidak aman, dan mematikan semuanya jika ESP32 berhenti bicara.")}</p>
          <Facts rows={[
            [t("Board", "Papan"), t("Arduino Pro Mini, 3.3 V / 8 MHz or 5 V / 16 MHz (ATmega328P, 32 KB flash, 2 KB RAM)", "Arduino Pro Mini, 3,3 V / 8 MHz atau 5 V / 16 MHz (ATmega328P, flash 32 KB, RAM 2 KB)")],
            ["Relay", t("4 outputs: 1–2 wash machine, 3–4 dryer", "4 keluaran: 1–2 mesin cuci, 3–4 pengering")],
            [t("Power meters", "Meter daya"), t(<>two PZEM-014/016 over RS485: <code>D8</code> RX, <code>D9</code> TX</>, <>dua PZEM-014/016 lewat RS485: <code>D8</code> RX, <code>D9</code> TX</>)],
            ["Serial", t(<><code>D1</code> TX, <code>D0</code> RX (hardware UART)</>, <><code>D1</code> TX, <code>D0</code> RX (UART perangkat keras)</>)],
            [t("Programming", "Pemrograman"), t("USB-serial adapter on the 6-pin header, at the board's voltage; the board has no USB port", "adaptor USB-serial di header 6 pin, sesuai tegangan papan; papan ini tidak punya port USB")],
          ]} />
          <h3 className="dv-h3">{t("Safety rules it enforces", "Aturan keselamatan yang dijaga")}</h3>
          <ol className="dv-list">
            <li>{t(<>Every relay is <b>off</b> at power-up and after any reset, watchdog included.</>, <>Setiap relay <b>mati</b> saat daya menyala dan setelah reset apa pun, termasuk watchdog.</>)}</li>
            <li>{t(<>No valid message for <b>3 s</b> → all relays off (fail-safe).</>, <>Tidak ada pesan valid selama <b>3 dtk</b> → semua relay mati (fail-safe).</>)}</li>
            <li>{t(<>Every <q>on</q> has a time limit: the relay switches itself off unless refreshed.</>, <>Setiap <q>nyala</q> punya batas waktu: relay mati sendiri kecuali diperbarui.</>)}</li>
            <li>{t("It only speaks when asked (or just after hearing the ESP32), so it stays quiet while the ESP32 is flashed.", "Ia hanya bicara saat ditanya (atau tepat setelah mendengar ESP32), jadi ia diam saat ESP32 dipasangi firmware.")}</li>
          </ol>
          <p className="muted small">{t("The real emergency stop must be a hardware switch that does not depend on any software.", "Tombol darurat yang sebenarnya harus berupa saklar perangkat keras yang tidak bergantung pada perangkat lunak apa pun.")}</p>
        </section>
      );
      break;
    case "wash":
      detail = (
        <section className="card stack">
          <h2>{t("Wash relays · 1 and 2", "Relay cuci · 1 dan 2")}</h2>
          <p className="muted small">{t("The Pro Mini pins that drive the relay board inputs for the washing machine. When each relay closes is decided by the ESP32 firmware, so the controller itself stays generic.", "Pin Pro Mini yang menggerakkan input papan relay untuk mesin cuci. Kapan setiap relay menutup diputuskan firmware ESP32, jadi pengendalinya sendiri tetap generik.")}</p>
          <Table head={["Relay", t("Pro Mini pin", "Pin Pro Mini"), t("Goes to", "Menuju"), t("Group", "Grup")]} rows={relayRows(t, 1, ["A0", "A1"], t("wash", "cuci"))} />
          <p className="muted small">{t("A HIGH pin closes the relay. Test each one from the kiosk, with the loads disconnected first: Settings → Tes relay.", "Pin HIGH menutup relay. Uji satu per satu dari kios, dengan beban dilepas lebih dulu: Pengaturan → Tes relay.")}</p>
        </section>
      );
      break;
    case "dry":
      detail = (
        <section className="card stack">
          <h2>{t("Dry relays · 3 and 4", "Relay pengering · 3 dan 4")}</h2>
          <p className="muted small">{t("The same controller also runs the dryer, on its own relays. Wash and dry are independent, so a customer can start a dry cycle while the wash is still running.", "Pengendali yang sama juga menjalankan pengering, lewat relay tersendiri. Cuci dan pengering berdiri sendiri, jadi pelanggan bisa memulai siklus pengeringan saat cuci masih berjalan.")}</p>
          <Table head={["Relay", t("Pro Mini pin", "Pin Pro Mini"), t("Goes to", "Menuju"), t("Group", "Grup")]} rows={relayRows(t, 3, ["D7", "D6"], t("dry", "pengering"))} />
          <p className="muted small">{t("Use an opto-isolated relay board and fuses on the mains side.", "Pakai papan relay dengan opto-isolator dan sekring di sisi listrik utama.")}</p>
        </section>
      );
      break;
    case "ota":
      detail = (
        <section className="card stack">
          <h2>{t("OTA server", "Server OTA")}</h2>
          <p className="muted small">{t("This dashboard's server. Kiosks check it over https, download a newer firmware, verify it and restart into it. Firmware you send to a node is installed only on that node.", "Server dashboard ini. Kios mengeceknya lewat https, mengunduh firmware yang lebih baru, memeriksanya, lalu restart ke firmware itu. Firmware yang Anda kirim ke sebuah node hanya dipasang di node itu.")}</p>
          <Facts rows={[
            [t("Releases stored", "Rilis tersimpan"), String(releases.length)],
            [t("Checked by the kiosk", "Dicek oleh kios"), t("Settings → Info → Update (the kiosk OTA URL is shown on the Overview tab)", "Pengaturan → Info → Update (URL OTA kios ada di tab Ringkasan)")],
            [t("Safety", "Keamanan"), t("https only, SHA-256 checked, no downgrade, old slot stays as fallback", "hanya https, SHA-256 diperiksa, tanpa penurunan versi, slot lama tetap sebagai cadangan")],
          ]} />
          <div className="row wrap"><button className="btn" onClick={() => onOpenTab("releases")}>{t("Open Releases", "Buka Rilis")}</button></div>
        </section>
      );
      break;
    case "cloud":
      detail = (
        <section className="card stack">
          <h2>{t("Backend API · planned", "Backend API · direncanakan")}</h2>
          <p className="muted small">{t(<>The cloud service that will supply programs and prices, accept QRIS payments and send commands to the kiosk. The kiosk has a field for its address, but the firmware does <b>not</b> call it yet: today the programs are built in.</>, <>Layanan cloud yang akan menyediakan program dan harga, menerima pembayaran QRIS, dan mengirim perintah ke kios. Kios punya kolom untuk alamatnya, tetapi firmware <b>belum</b> memanggilnya: saat ini program sudah tertanam.</>)}</p>
          <Facts rows={[
            [t("Will provide", "Akan menyediakan"), t("programs (name, price, minutes), payment status, remote commands, heartbeat", "program (nama, harga, menit), status pembayaran, perintah jarak jauh, heartbeat")],
            [t("Security", "Keamanan"), t("every request signed with a per-machine secret", "setiap permintaan ditandatangani dengan rahasia per mesin")],
          ]} />
          <div className="row wrap"><button className="btn" onClick={() => onOpenTab("backend")}>{t("Try it in the Backend tester", "Coba di Uji backend")}</button></div>
        </section>
      );
      break;
    case "usb":
      detail = <FlasherCard />;
      break;
  }

  return (
    <div className="stack dv">
      <section className="card dv-card">
        <div className="row between wrap">
          <h2>{t("How the kiosk is built", "Cara kios dibuat")}</h2>
          <span className="muted small">{t("Click a block to see its details", "Klik sebuah blok untuk melihat detailnya")}</span>
        </div>
        <div className="dv-scroll">
          <svg className="dv-svg" viewBox="0 0 1060 384" role="group" aria-label={t("Block diagram of the kiosk hardware", "Diagram blok perangkat keras kios")}>
            <defs>
              <marker id="dv-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0,1 L9,5 L0,9 z" fill="currentColor" /></marker>
            </defs>
            {WIRES.map((w, i) => (
              <g key={i} className={`dv-wire ${w.dashed ? "dashed" : ""} ${w.id && sel === w.id ? "on" : ""}`}>
                <path d={w.d} className="dv-wire-bg" />
                <path d={w.d} className="dv-wire-line" markerEnd="url(#dv-arrow)" />
                {w.id && (
                  <path d={w.d} className="dv-wire-hit" role="button" tabIndex={0} aria-label={w.id === "link" ? t("UART link details", "Detail jalur UART") : t("USB flashing", "Pemasangan lewat USB")} onClick={() => setSel(w.id!)} onKeyDown={keyPick(w.id)} />
                )}
                {w.labels?.map((l) => <text key={l.t[0]} x={l.x} y={l.y} textAnchor={l.a ?? "middle"} className="dv-wire-label">{x(l.t)}</text>)}
              </g>
            ))}
            {NODES.map((n) => (
              <g key={n.id} className={`dv-node ${sel === n.id ? "on" : ""} ${n.planned ? "planned" : ""}`} style={{ ["--c" as string]: TONE[n.tone] }}
                 role="button" tabIndex={0} aria-pressed={sel === n.id} aria-label={`${x(n.title)}: ${n.lines.map(x).join(", ")}`} onClick={() => setSel(n.id)} onKeyDown={keyPick(n.id)}>
                <rect x={n.x} y={n.y} width={n.w} height={n.h} rx="10" className="dv-box" />
                <path d={`M${n.x},${n.y + 10} a10,10 0 0 1 10,-10 h4 v${n.h} h-4 a10,10 0 0 1 -10,-10 z`} className="dv-stripe" />
                <text x={n.x + 22} y={n.y + 24} className="dv-title">{x(n.title)}</text>
                {n.lines.map((l, i) => <text key={l[0]} x={n.x + 22} y={n.y + 46 + i * 20} className="dv-sub">{x(l)}</text>)}
                <circle cx={n.x} cy={n.y + n.h / 2} r="4.5" className="dv-port" />
                <circle cx={n.x + n.w} cy={n.y + n.h / 2} r="4.5" className="dv-port" />
              </g>
            ))}
          </svg>
        </div>
        <div className="dv-chips" role="tablist" aria-label={t("Device blocks", "Blok perangkat")}>
          {CHIPS.map((c) => <button key={c.id} role="tab" aria-selected={sel === c.id} className={`dv-chip ${sel === c.id ? "on" : ""}`} onClick={() => setSel(c.id)}>{x(c.label)}</button>)}
        </div>
      </section>

      {detail}

      <details className="card dv-adv" onToggle={(e) => e.currentTarget.open && setAdvSeen(true)}>
        <summary><strong>{t("Advanced: edit the code and build", "Lanjutan: ubah kode dan build")}</strong> <span className="muted small">{t("for developers: Monaco editor, diff, PlatformIO build, add the result to Releases", "untuk pengembang: editor Monaco, diff, build PlatformIO, tambahkan hasilnya ke Rilis")}</span></summary>
        {advSeen && <div className="dv-adv-body"><StudioPanel token={token} releases={releases} onReleased={onReleased} onUnauthorized={onUnauthorized} onStudioChanged={() => {}} /></div>}
      </details>
    </div>
  );
}
