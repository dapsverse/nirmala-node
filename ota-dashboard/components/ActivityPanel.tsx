"use client";

import { useState } from "react";
import type { DeviceEvent, NodeInfo, NodeLog } from "@/lib/api";
import { useFormat, useLang } from "@/lib/i18n";
import { kindText, serverText } from "@/lib/serverText";

export function ActivityPanel({ events, activity, nodes }: { events: DeviceEvent[]; activity: NodeLog[]; nodes: NodeInfo[] }) {
  const { t, lang } = useLang();
  const f = useFormat();
  const name = (id: string) => { const n = nodes.find((x) => x.deviceId === id); return n ? n.label || (n.machineId ? `Mesin ${n.machineId}` : id) : id || t("unidentified", "tidak dikenal"); };
  const [kind, setKind] = useState<"all" | "manifest" | "firmware">("all");
  const rows = events.filter((e) => kind === "all" || e.kind === kind).slice(0, 60);

  return (
    <>
    <section className="card stack">
      <h2>{t("Node timeline", "Linimasa node")}</h2>
      {activity.length === 0 ? <p className="muted">{t("Nothing yet.", "Belum ada.")}</p> : (
        <ul className="timeline named">
          {activity.slice(0, 80).map((l) => (
            <li key={l.id}>
              <span className="muted small" title={f.abs(l.ts)}>{f.ago(l.ts)}</span>
              <strong>{l.name ?? name(l.device_id)}</strong>
              <span className={`badge ${l.kind === "crash" || l.kind === "download-failed" ? "bad" : l.kind === "assigned" || l.kind === "firmware" || l.kind === "download" ? "ok" : ""}`}>{kindText(l.kind, lang)}</span>
              <span>{serverText(l.detail, lang)}</span>
            </li>
          ))}
        </ul>
      )}
    </section>
    <section className="card stack">
      <div className="row between wrap">
        <h2>{t("Requests", "Permintaan")}</h2>
        <div className="seg" role="group" aria-label="Filter">
          {(["all", "manifest", "firmware"] as const).map((k) => (
            <button key={k} className={kind === k ? "on" : ""} onClick={() => setKind(k)}>
              {k === "all" ? t("All", "Semua") : k === "manifest" ? t("Checks", "Pengecekan") : t("Downloads", "Unduhan")}
            </button>
          ))}
        </div>
      </div>
      {rows.length === 0 ? (
        <p className="muted">{t("No requests yet.", "Belum ada permintaan.")}</p>
      ) : (
        <div className="scroll tall">
          <table>
            <thead>
              <tr><th>{t("When", "Waktu")}</th><th>Node</th><th>{t("Event", "Kejadian")}</th><th>{t("Kiosk runs", "Kios menjalankan")}</th><th>{t("Server offered", "Server menawarkan")}</th><th>{t("Result", "Hasil")}</th><th>{t("Source IP", "IP sumber")}</th></tr>
            </thead>
            <tbody>
              {rows.map((e) => (
                <tr key={e.id}>
                  <td title={f.abs(e.ts)}>{f.ago(e.ts)}</td>
                  <td>{name(e.device_id)}</td>
                  <td>{e.kind === "manifest" ? t("Update check", "Cek pembaruan") : t("Firmware download", "Unduh firmware")}</td>
                  <td className="mono">{e.device_version === "unknown" ? "?" : `v${e.device_version}`}</td>
                  <td className="mono">{e.served_version === "none" ? "–" : `v${e.served_version}`}</td>
                  <td>
                    {e.kind === "firmware" ? (
                      e.status !== 200 ? <span className="badge bad">HTTP {e.status}</span> : e.complete ? <span className="badge ok">{t("Complete", "Lengkap")}</span> : <span className="badge warn">{t("Interrupted", "Terputus")}</span>
                    ) : (
                      <span className="badge">HTTP {e.status}</span>
                    )}
                  </td>
                  <td className="mono">{e.ip}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </section>
    </>
  );
}
