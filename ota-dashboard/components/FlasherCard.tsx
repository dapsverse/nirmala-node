"use client";

import { useEffect, useState } from "react";
import { useLang } from "@/lib/i18n";

interface Build { kiosk: string; relay: string }

/* The USB block of the Device tab. Flashing has one home now: the site's flasher page (/flasher). It writes the kiosk and the relay
   controller, can put Wi-Fi, IDs and PIN on the kiosk in the same step, and has a relay tester. */
export function FlasherCard() {
  const { t } = useLang();
  const [build, setBuild] = useState<Build | "missing" | null>(null);

  useEffect(() => {
    let alive = true;
    fetch("/flasher/build.json", { cache: "no-store" })
      .then((res) => (res.ok ? (res.json() as Promise<Build>) : Promise.reject(new Error(String(res.status)))))
      .then((info) => alive && setBuild(info))
      .catch(() => alive && setBuild("missing"));
    return () => { alive = false; };
  }, []);

  return (
    <section className="card flash">
      <div className="flash-head">
        <h2>{t("Flash firmware over USB", "Pasang firmware lewat USB")}</h2>
        {build && build !== "missing" && <span className="pill">kiosk v{build.kiosk} · relay v{build.relay}</span>}
      </div>
      <p className="muted small">
        {t(
          <>The site&apos;s <strong>flasher &amp; tester</strong> page writes the kiosk (ESP32) and the relay controller (Pro Mini) from the browser: no PlatformIO, nothing to install. Use <strong>Chrome or Edge on a computer</strong> (Firefox, Safari and phones can&apos;t talk to USB serial ports).</>,
          <>Halaman <strong>flasher &amp; tester</strong> situs ini menulis kios (ESP32) dan pengendali relay (Pro Mini) dari browser: tanpa PlatformIO, tanpa instalasi. Pakai <strong>Chrome atau Edge di komputer</strong> (Firefox, Safari, dan ponsel tidak bisa bicara ke port serial USB).</>,
        )}
      </p>
      {build === "missing" && (
        <p className="alert error" role="alert">
          {t(
            <>The flasher&apos;s firmware files are missing from this site. Run <code>python3 tools/build_flasher.py</code>, commit <code>ota-dashboard/public/flasher/</code> and redeploy.</>,
            <>Berkas firmware flasher tidak ada di situs ini. Jalankan <code>python3 tools/build_flasher.py</code>, commit <code>ota-dashboard/public/flasher/</code>, lalu deploy ulang.</>,
          )}
        </p>
      )}
      <ol className="flash-steps">
        <li>{t(<>The <strong>kiosk</strong>: its firmware, and the Wi-Fi, machine ID, server, PIN and screen settings, sent over the same cable.</>, <><strong>Kios</strong>: firmware-nya, serta pengaturan Wi-Fi, ID mesin, server, PIN, dan layar, dikirim lewat kabel yang sama.</>)}</li>
        <li>{t(<>The <strong>relay controller</strong>: 8 MHz or 16 MHz Pro Mini, through a USB-serial adapter.</>, <><strong>Pengendali relay</strong>: Pro Mini 8 MHz atau 16 MHz, lewat adaptor USB-serial.</>)}</li>
        <li>{t(<>The <strong>relay tester</strong>: switch each relay on its own to check the wiring.</>, <><strong>Penguji relay</strong>: nyalakan tiap relay satu per satu untuk memeriksa kabelnya.</>)}</li>
      </ol>
      <div className="flash-go">
        <a className="btn primary" href="/flasher" target="_blank" rel="noopener">{t("Open the flasher & tester", "Buka flasher & tester")}</a>
      </div>
      <p className="muted small">{t("A kiosk that already runs this firmware is updated over the air from Releases. Use USB for a new board, or for one that cannot start.", "Kios yang sudah menjalankan firmware ini diperbarui lewat udara dari Rilis. Pakai USB untuk papan baru, atau papan yang tidak bisa menyala.")}</p>
    </section>
  );
}
