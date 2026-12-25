"use client";

import { useEffect, useMemo, useState } from "react";
import { ApiError, api, type NodeDetail, type NodeInfo, type Release } from "@/lib/api";
import { errorText } from "@/lib/errors";
import { cmpVer, fmtBytes } from "@/lib/format";
import { useFormat, useLang } from "@/lib/i18n";
import { kindText, otaText, resetText, screenText, serverError, serverText } from "@/lib/serverText";

const nodeName = (n: NodeInfo) => n.label || (n.machineId ? `Mesin ${n.machineId}` : n.deviceId);

function StateBadge({ n }: { n: NodeInfo }) {
  const { t, lang } = useLang();
  const why = n.issues.map((i) => serverText(i, lang)).join("; ");
  if (!n.online) return <span className="badge" title={why}>Offline</span>;
  if (n.level === "bad") return <span className="badge bad" title={why}>{t("Problem", "Bermasalah")}</span>;
  if (n.level === "warn") return <span className="badge warn" title={why}>{t("Attention", "Perhatian")}</span>;
  return <span className="badge ok">{t("Healthy", "Sehat")}</span>;
}

function UpdateCell({ n }: { n: NodeInfo }) {
  const { t } = useLang();
  const f = useFormat();
  if (!n.target) return <span className="muted">–</span>;
  if (n.update === "done") return <span className="badge ok">{t(`v${n.target.version} installed`, `v${n.target.version} terpasang`)}</span>;
  return <span className="badge warn" title={t(`Assigned ${f.abs(n.target.setAt)}`, `Ditetapkan ${f.abs(n.target.setAt)}`)}>{t(`→ v${n.target.version} pending`, `→ v${n.target.version} tertunda`)}</span>;
}

export function NodesPanel(props: {
  token: string;
  nodes: NodeInfo[];
  releases: Release[];
  preselect: Release | null;
  onChanged: () => void;
  onUnauthorized: () => void;
}) {
  const { token, nodes, releases, preselect, onChanged, onUnauthorized } = props;
  const { t, lang } = useLang();
  const f = useFormat();
  const [selected, setSelected] = useState<Set<string>>(new Set());
  const [releaseId, setReleaseId] = useState<number | "">("");
  const [msg, setMsg] = useState<{ kind: "ok" | "error" | "warn"; text: string } | null>(null);
  const [detailId, setDetailId] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  useEffect(() => {
    if (preselect) setReleaseId(preselect.id);
  }, [preselect]);
  useEffect(() => {
    if (releaseId === "" && releases.length) setReleaseId(releases[0]!.id);
  }, [releases, releaseId]);

  const release = releases.find((r) => r.id === releaseId);
  const allIds = nodes.map((n) => n.deviceId);
  const eligible = (n: NodeInfo) => !release || !n.fwVersion || cmpVer(release.version, n.fwVersion) > 0;

  const versions = useMemo(() => {
    const m = new Map<string, number>();
    for (const n of nodes) m.set(n.fwVersion || "unknown", (m.get(n.fwVersion || "unknown") ?? 0) + 1);
    return [...m.entries()].sort((a, b) => cmpVer(b[0], a[0]));
  }, [nodes]);

  function toggle(id: string) {
    setSelected((s) => {
      const n = new Set(s);
      if (n.has(id)) n.delete(id);
      else n.add(id);
      return n;
    });
  }

  async function assign(rel: Release | null) {
    const ids = [...selected].filter((id) => allIds.includes(id));
    if (!ids.length) return;
    const names = ids.map((id) => nodeName(nodes.find((n) => n.deviceId === id)!)).join(", ");
    const q = rel
      ? t(`Send v${rel.version} to ${ids.length} selected node${ids.length > 1 ? "s" : ""} (${names}) only?\n\nEach node installs it by itself when idle (firmware older than 1.8.4 only between 01:00 and 05:00 WIB). Other nodes are not affected.`,
        `Kirim v${rel.version} hanya ke ${ids.length} node terpilih (${names})?\n\nSetiap node memasangnya sendiri saat menganggur (firmware di bawah 1.8.4 hanya pukul 01.00–05.00 WIB). Node lain tidak terpengaruh.`)
      : t(`Cancel the pending update on ${ids.length} node${ids.length > 1 ? "s" : ""} (${names})?`, `Batalkan pembaruan yang tertunda di ${ids.length} node (${names})?`);
    if (!window.confirm(q)) return;
    setBusy(true);
    setMsg(null);
    try {
      const r = await api<{ results: { deviceId: string; ok: boolean; error?: string }[] }>("/api/nodes/target", token, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ releaseId: rel ? rel.id : null, deviceIds: ids }),
      });
      const failed = r.results.filter((x) => !x.ok);
      if (failed.length) {
        const text = failed.map((f) => `${nodeName(nodes.find((n) => n.deviceId === f.deviceId) ?? ({ deviceId: f.deviceId, label: "", machineId: "" } as NodeInfo))}: ${serverError(f.error ?? "", lang)}`).join(" · ");
        setMsg({ kind: failed.length === r.results.length ? "error" : "warn", text: t(`${r.results.length - failed.length} assigned, ${failed.length} skipped — ${text}`, `${r.results.length - failed.length} ditetapkan, ${failed.length} dilewati — ${text}`) });
      } else {
        setMsg({ kind: "ok", text: rel ? t(`v${rel.version} assigned to ${ids.length} node${ids.length > 1 ? "s" : ""}. They pick it up on their next check.`, `v${rel.version} ditetapkan ke ${ids.length} node. Node akan mengambilnya pada pengecekan berikutnya.`) : t("Update cancelled.", "Pembaruan dibatalkan.") });
        setSelected(new Set());
      }
      onChanged();
    } catch (err) {
      if (err instanceof ApiError && err.status === 401) onUnauthorized();
      setMsg({ kind: "error", text: errorText(err, t) });
    } finally {
      setBusy(false);
    }
  }

  return (
    <section className="stack">
      <div className="card stack">
        <div className="row between wrap">
          <h2>{t("Nodes", "Node")}</h2>
          <span className="muted small">
            {versions.map(([v, c]) => (
              <span key={v} className="badge inline">{c}× {v === "unknown" ? t("unknown", "tidak diketahui") : `v${v}`}</span>
            ))}
          </span>
        </div>

        {nodes.length === 0 ? (
          <p className="muted">
            {t("No kiosk has reported in yet. A kiosk appears here after it contacts this server with its device ID, which needs firmware ≥ 1.3.0 (telemetry) and this server’s URL in its OTA setting.", "Belum ada kios yang melapor. Kios muncul di sini setelah menghubungi server ini dengan ID perangkatnya; itu butuh firmware ≥ 1.3.0 (telemetri) dan URL server ini di pengaturan OTA-nya.")}
          </p>
        ) : (
          <div className="scroll flat">
            <table className="cards">
              <thead>
                <tr>
                  <th><input type="checkbox" aria-label={t("Select all", "Pilih semua")} checked={selected.size === nodes.length} onChange={(e) => setSelected(e.target.checked ? new Set(allIds) : new Set())} /></th>
                  <th>Node</th><th>Status</th><th>Firmware</th><th>{t("Update", "Pembaruan")}</th><th>{t("Activity", "Aktivitas")}</th><th>Wi-Fi</th><th>{t("Up", "Aktif")}</th><th>{t("Last seen", "Terakhir terlihat")}</th>
                </tr>
              </thead>
              <tbody>
                {nodes.map((n) => (
                  <tr key={n.deviceId} className={detailId === n.deviceId ? "sel" : ""}>
                    <td className="sel"><input type="checkbox" aria-label={`${t("Select", "Pilih")} ${nodeName(n)}`} checked={selected.has(n.deviceId)} onChange={() => toggle(n.deviceId)} /></td>
                    <td className="node">
                      <button className="link" onClick={() => setDetailId(detailId === n.deviceId ? null : n.deviceId)}>{nodeName(n)}</button>
                      <div className="muted small mono">{n.deviceId}</div>
                    </td>
                    <td data-label="Status"><StateBadge n={n} /></td>
                    <td className="mono" data-label="Firmware">{n.fwVersion ? `v${n.fwVersion}` : "–"}</td>
                    <td data-label={t("Update", "Pembaruan")}><UpdateCell n={n} /></td>
                    <td data-label={t("Activity", "Aktivitas")}><div>{n.online && n.health ? <>{serverText(n.health.activity, lang)}<div className="muted small">{screenText(n.health.screen, lang)}</div></> : <span className="muted">–</span>}</div></td>
                    <td data-label="Wi-Fi">{n.online && n.health ? `${n.health.rssi} dBm` : "–"}</td>
                    <td data-label={t("Up", "Aktif")}>{n.online && n.health ? f.uptime(n.health.up) : "–"}</td>
                    <td data-label={t("Last seen", "Terakhir terlihat")} title={f.abs(n.lastSeen)}>{f.ago(n.lastBeat || n.lastSeen)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}

        {nodes.length > 0 && (
          <div className="assign">
            <div className="row wrap">
              <strong>{t(`${selected.size} selected`, `${selected.size} dipilih`)}</strong>
              <select value={releaseId} onChange={(e) => setReleaseId(e.target.value ? Number(e.target.value) : "")} aria-label={t("Release to send", "Rilis yang dikirim")}>
                {releases.length === 0 && <option value="">{t("No releases yet", "Belum ada rilis")}</option>}
                {releases.map((r) => <option key={r.id} value={r.id}>v{r.version} · {fmtBytes(r.size)}</option>)}
              </select>
              <button className="btn primary" disabled={busy || !release || selected.size === 0} onClick={() => release && assign(release)}>
                {t("Send to selected", "Kirim ke yang dipilih")}
              </button>
              <button className="btn" disabled={busy || selected.size === 0} onClick={() => assign(null)}>{t("Cancel pending update", "Batalkan pembaruan tertunda")}</button>
            </div>
            {release && selected.size > 0 && [...selected].some((id) => { const n = nodes.find((x) => x.deviceId === id); return n && !eligible(n); }) && (
              <p className="muted small">{t(`Nodes already on v${release.version} or newer will be skipped: kiosks never downgrade or reinstall.`, `Node yang sudah memakai v${release.version} atau lebih baru akan dilewati: kios tidak pernah menurunkan versi atau memasang ulang.`)}</p>
            )}
            <p className="muted small">{t("Nothing is ever sent to every kiosk at once: only the nodes ticked above get the release.", "Tidak pernah ada yang dikirim ke semua kios sekaligus: hanya node yang dicentang di atas yang menerima rilis.")}</p>
          </div>
        )}
        {msg && <p className={`alert ${msg.kind}`} role="status">{msg.text}</p>}
      </div>

      {detailId && nodes.some((n) => n.deviceId === detailId) && (
        <NodeDetailCard token={token} id={detailId} onClose={() => setDetailId(null)} onChanged={onChanged} onUnauthorized={onUnauthorized} />
      )}
    </section>
  );
}

function NodeDetailCard(props: { token: string; id: string; onClose: () => void; onChanged: () => void; onUnauthorized: () => void }) {
  const { token, id, onClose, onChanged, onUnauthorized } = props;
  const { t, lang } = useLang();
  const f = useFormat();
  const [d, setD] = useState<NodeDetail | null>(null);
  const [label, setLabel] = useState("");
  const [err, setErr] = useState<unknown>(null);      // kept as it came, so it is shown in the current language

  useEffect(() => {
    let alive = true;
    const load = async () => {
      try {
        const r = await api<NodeDetail>(`/api/nodes/${id}`, token);
        if (!alive) return;
        setD(r);
        setLabel((cur) => (cur === "" && !d ? r.node.label : cur));
      } catch (e) {
        if (e instanceof ApiError && e.status === 401) onUnauthorized();
        else if (alive) setErr(e ?? new Error());
      }
    };
    load();
    const t = setInterval(load, 10_000);
    return () => { alive = false; clearInterval(t); };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [id, token]);

  if (!d) return <section className="card"><p className="muted">{err ? errorText(err, t) : t("Loading…", "Memuat…")}</p></section>;
  const n = d.node;
  const h = n.health;

  async function saveLabel() {
    try {
      await api(`/api/nodes/${id}`, token, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ label }) });
      onChanged();
    } catch (e) {
      setErr(e ?? new Error());
    }
  }
  async function remove() {
    if (!window.confirm(t(`Forget ${nodeName(n)}? It registers itself again the next time it contacts the server.`, `Lupakan ${nodeName(n)}? Node ini mendaftar lagi sendiri saat berikutnya menghubungi server.`))) return;
    try {
      await api(`/api/nodes/${id}`, token, { method: "DELETE" });
      onClose();
      onChanged();
    } catch (e) {
      setErr(e ?? new Error());
    }
  }

  return (
    <section className="card stack">
      <div className="row between wrap">
        <h2>{nodeName(n)} <StateBadge n={n} /></h2>
        <button className="btn ghost small" onClick={onClose}>{t("Close", "Tutup")}</button>
      </div>
      {n.issues.length > 0 && <ul className="alert warn issues">{n.issues.map((i) => <li key={i}>{serverText(i, lang)}</li>)}</ul>}
      <div className="grid two">
        <dl className="kv">
          <dt>{t("Device ID", "ID perangkat")}</dt><dd className="mono">{n.deviceId}</dd>
          <dt>{t("Machine", "Mesin")}</dt><dd>{n.machineId || "–"}</dd>
          <dt>Firmware</dt><dd>{n.fwVersion ? `v${n.fwVersion}` : t("unknown", "tidak diketahui")}</dd>
          <dt>{t("Update", "Pembaruan")}</dt><dd><UpdateCell n={n} /></dd>
          <dt>{t("First seen", "Pertama terlihat")}</dt><dd>{f.abs(n.firstSeen)}</dd>
          <dt>{t("Last contact", "Kontak terakhir")}</dt><dd>{f.abs(n.lastSeen)} <span className="muted small">({n.lastIp})</span></dd>
          <dt>{t("Restarts seen", "Restart tercatat")}</dt><dd>{n.boots}</dd>
        </dl>
        <dl className="kv">
          <dt>{t("Screen", "Layar")}</dt><dd>{h ? screenText(h.screen, lang) : "–"}</dd>
          <dt>{t("Activity", "Aktivitas")}</dt><dd>{h ? serverText(h.activity, lang) : "–"}</dd>
          <dt>{t("Uptime", "Waktu aktif")}</dt><dd>{h ? f.uptime(h.up) : "–"}</dd>
          <dt>{t("Last reset", "Reset terakhir")}</dt><dd>{h ? resetText(h.resetReason, lang) : "–"}</dd>
          <dt>{t("Wi-Fi signal", "Sinyal Wi-Fi")}</dt><dd>{h ? `${h.rssi} dBm` : "–"}</dd>
          <dt>{t("Memory", "Memori")}</dt><dd>{h ? t(`${fmtBytes(h.heap)} free · largest block ${fmtBytes(h.maxblk)}`, `${fmtBytes(h.heap)} bebas · blok terbesar ${fmtBytes(h.maxblk)}`) : "–"}</dd>
          <dt>{t("Relay controller", "Pengendali relay")}</dt><dd>{h ? (h.relay ? t(`connected (fw ${h.relayfw || "?"}, last reset ${h.relayrst || "?"})`, `terhubung (fw ${h.relayfw || "?"}, reset terakhir ${h.relayrst || "?"})`) : t("not responding", "tidak menjawab")) : "–"}</dd>
          <dt>{t("OTA client", "Klien OTA")}</dt><dd>{h ? `${otaText(h.otaState, lang)}${h.latest ? t(`, newest seen v${h.latest}`, `, terbaru terlihat v${h.latest}`) : ""}` : "–"}</dd>
        </dl>
      </div>

      <div className="row wrap">
        <input type="text" value={label} maxLength={40} placeholder={t("Label (e.g. Warung Budi)", "Label (mis. Warung Budi)")} onChange={(e) => setLabel(e.target.value)} aria-label="Label" style={{ maxWidth: 280 }} />
        <button className="btn" onClick={saveLabel}>{t("Save label", "Simpan label")}</button>
        <button className="btn danger" onClick={remove}>{t("Forget node", "Lupakan node")}</button>
      </div>
      {err !== null && <p className="alert error">{errorText(err, t)}</p>}

      <h2>{t("Timeline", "Linimasa")}</h2>
      {d.log.length === 0 ? <p className="muted">{t("Nothing yet.", "Belum ada.")}</p> : (
        <ul className="timeline">
          {d.log.map((l) => (
            <li key={l.id}>
              <span className="muted small" title={f.abs(l.ts)}>{f.ago(l.ts)}</span>
              <span className={`badge ${l.kind === "crash" || l.kind === "download-failed" ? "bad" : l.kind === "assigned" || l.kind === "firmware" || l.kind === "download" ? "ok" : ""}`}>{kindText(l.kind, lang)}</span>
              <span>{serverText(l.detail, lang)}</span>
            </li>
          ))}
        </ul>
      )}
    </section>
  );
}
