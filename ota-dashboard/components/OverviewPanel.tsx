"use client";

import { useState } from "react";
import type { NodeInfo, Status } from "@/lib/api";
import { useFormat, useLang } from "@/lib/i18n";
import { serverText } from "@/lib/serverText";

export function OverviewPanel({ status, nodes, onOpenNodes }: { status: Status; nodes: NodeInfo[]; onOpenNodes: () => void }) {
  const { t, lang } = useLang();
  const f = useFormat();
  const [copied, setCopied] = useState(false);
  const n = status.nodes;
  const needAttention = nodes.filter((x) => x.online && (x.level === "warn" || x.level === "bad"));

  async function copy() {
    try {
      await navigator.clipboard.writeText(status.manifestUrl);
      setCopied(true);
      setTimeout(() => setCopied(false), 1500);
    } catch {
      window.prompt(t("Copy this URL", "Salin URL ini"), status.manifestUrl);
    }
  }

  return (
    <section className="stack">
      <div className="grid four">
        <div className="card stat"><span className="muted small">{t("Nodes", "Node")}</span><span className="big">{n.total}</span></div>
        <div className="card stat"><span className="muted small">Online</span><span className="big ok-text">{n.online}</span></div>
        <div className="card stat"><span className="muted small">{t("Need attention", "Perlu perhatian")}</span><span className={`big ${n.attention ? "warn-text" : ""}`}>{n.attention}</span></div>
        <div className="card stat"><span className="muted small">{t("Updates pending", "Pembaruan tertunda")}</span><span className="big">{n.pendingUpdates}</span></div>
      </div>

      <div className="grid two">
        <div className="card stack">
          <div className="row between">
            <h2>{t("Fleet", "Armada")}</h2>
            <button className="btn small" onClick={onOpenNodes}>{t("Open nodes", "Buka node")}</button>
          </div>
          {nodes.length === 0 ? (
            <p className="muted">{t("No kiosk has reported in yet. Flash firmware ≥ 1.3.0 once and set the OTA URL on the right.", "Belum ada kios yang melapor. Pasang firmware ≥ 1.3.0 sekali, lalu isi URL OTA di sebelah kanan.")}</p>
          ) : needAttention.length === 0 && n.offline === 0 ? (
            <p className="alert ok">{t(`All ${n.total} node${n.total > 1 ? "s are" : " is"} online and healthy.`, `Semua ${n.total} node online dan sehat.`)}</p>
          ) : (
            <ul className="issuelist">
              {nodes.filter((x) => !x.online || x.level !== "ok").map((x) => (
                <li key={x.deviceId}>
                  <div className="row">
                    <strong>{x.label || (x.machineId ? `Mesin ${x.machineId}` : x.deviceId)}</strong>
                    <span className={`badge ${!x.online ? "" : x.level === "bad" ? "bad" : "warn"}`}>{!x.online ? "Offline" : x.level === "bad" ? t("Problem", "Bermasalah") : t("Attention", "Perhatian")}</span>
                  </div>
                  <span className="muted small">{x.issues.map((i) => serverText(i, lang)).join("; ")}{!x.online ? ` (${t("last seen", "terakhir terlihat")} ${f.ago(x.lastBeat || x.lastSeen)})` : ""}</span>
                </li>
              ))}
            </ul>
          )}
        </div>

        <div className="card stack">
          <h2>{t("Kiosk OTA URL", "URL OTA kios")}</h2>
          <p className="muted small">{t("Enter this in each kiosk (touch Settings or the PC web form, field “URL manifest OTA”). It never changes between releases.", "Isi ini di setiap kios (sentuh Pengaturan atau formulir web PC, kolom “URL manifest OTA”). URL ini tidak berubah antar rilis.")}</p>
          <div className="copybox">
            <code className="mono">{status.manifestUrl}</code>
            <button className="btn" onClick={copy}>{copied ? t("Copied", "Tersalin") : t("Copy", "Salin")}</button>
          </div>
          {!status.manifestUrl.startsWith("https://") && (
            <p className="alert warn">{t(<>Kiosks only accept <b>https://</b>. Open the dashboard through the tunnel URL, or set PUBLIC_URL on the server.</>, <>Kios hanya menerima <b>https://</b>. Buka dashboard lewat URL tunnel, atau isi PUBLIC_URL di server.</>)}</p>
          )}
          <p className="muted small">
            {t("Kiosks send a heartbeat every 5 minutes and check for updates about 2 minutes after boot and every 6 hours. An update is installed only on the nodes you assign it to, when idle (firmware older than 1.8.4 only between 01:00 and 05:00 WIB).", "Kios mengirim heartbeat setiap 5 menit dan mengecek pembaruan sekitar 2 menit setelah menyala dan setiap 6 jam. Pembaruan hanya dipasang di node yang Anda tetapkan, saat menganggur (firmware di bawah 1.8.4 hanya pukul 01.00–05.00 WIB).")}
          </p>
        </div>
      </div>
    </section>
  );
}
