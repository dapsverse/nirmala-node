"use client";

import { useCallback, useEffect, useState } from "react";
import { ApiError, api, downloadFile, isDemoToken, type DeviceEvent, type NodeInfo, type NodeLog, type Release, type Status } from "@/lib/api";
import { errorText } from "@/lib/errors";
import { useLang } from "@/lib/i18n";
import { OverviewPanel } from "./OverviewPanel";
import { NodesPanel } from "./NodesPanel";
import { UploadPanel } from "./UploadPanel";
import { ReleasesPanel } from "./ReleasesPanel";
import { ActivityPanel } from "./ActivityPanel";
import { DevicePanel } from "./DevicePanel";
import { BackendTesterPanel } from "./BackendTesterPanel";

type Tab = "overview" | "nodes" | "releases" | "device" | "backend" | "activity";
const TAB_IDS: Tab[] = ["overview", "nodes", "releases", "device", "backend", "activity"];
const TAB_KEY = "washable-ota-tab";

export function Dashboard({ token, onLogout }: { token: string; onLogout: () => void }) {
  const { t } = useLang();
  const tabLabel: Record<Tab, string> = {
    overview: t("Overview", "Ringkasan"),
    nodes: t("Nodes", "Node"),
    releases: t("Releases", "Rilis"),
    device: t("Device", "Perangkat"),
    backend: t("Backend tester", "Uji backend"),
    activity: t("Activity", "Aktivitas"),
  };
  const [tab, setTabState] = useState<Tab>("overview");
  const [status, setStatus] = useState<Status | null>(null);
  const [releases, setReleases] = useState<Release[]>([]);
  const [nodes, setNodes] = useState<NodeInfo[]>([]);
  const [events, setEvents] = useState<DeviceEvent[]>([]);
  const [activity, setActivity] = useState<NodeLog[]>([]);
  const [deploy, setDeploy] = useState<Release | null>(null);
  const [loadError, setLoadError] = useState<unknown>(null);      // kept as it came, so it is shown in the current language
  const [testerSeen, setTesterSeen] = useState(false);   // the tester stays mounted after the first visit, so its secrets, loops and console survive tab changes

  const setTab = useCallback((id: Tab) => {
    setTabState(id);
    if (id === "backend") setTesterSeen(true);
    try { window.localStorage.setItem(TAB_KEY, id); } catch { /* ignore */ }
  }, []);
  useEffect(() => {
    try {
      let id = window.localStorage.getItem(TAB_KEY) as string | null;
      if (id === "code" || id === "preview" || id === "flash") id = "device";   // these three tabs became one
      if (id && TAB_IDS.includes(id as Tab)) { setTabState(id as Tab); if (id === "backend") setTesterSeen(true); }
    } catch { /* ignore */ }
  }, []);

  useEffect(() => {
    // on a phone the tab strip scrolls sideways: bring the active tab into view (also after a reload)
    document.querySelector("nav.tabs button.on")?.scrollIntoView({ inline: "center", block: "nearest" });
  }, [tab, status !== null]);

  const refresh = useCallback(async () => {
    try {
      const [s, r, n, e, a] = await Promise.all([
        api<Status>("/api/status", token),
        api<Release[]>("/api/releases", token),
        api<NodeInfo[]>("/api/nodes", token),
        api<DeviceEvent[]>("/api/events?limit=200", token),
        api<NodeLog[]>("/api/activity?limit=100", token),
      ]);
      setStatus(s);
      setReleases(r);
      setNodes(n);
      setEvents(e);
      setActivity(a);
      setLoadError(null);
    } catch (err) {
      if (err instanceof ApiError && err.status === 401) onLogout();
      else setLoadError(err ?? new Error());
    }
  }, [token, onLogout]);

  useEffect(() => {
    refresh();
    const t = setInterval(refresh, 15_000);
    return () => clearInterval(t);
  }, [refresh]);

  async function act(path: string, init: RequestInit = { method: "POST" }) {
    try {
      await api(path, token, init);
      await refresh();
    } catch (err) {
      if (err instanceof ApiError && err.status === 401) onLogout();
      else window.alert(errorText(err, t));
    }
  }

  const attention = status?.nodes.attention ?? 0;
  const demo = isDemoToken(token);
  const error = loadError === null ? null : errorText(loadError, t, t("Could not load the data.", "Gagal memuat data."));

  return (
    <>
      {demo && (
        <p className="demo-banner" role="note">
          <strong>{t("Demo mode", "Mode demo")}</strong> — {t(
            "sample data, nothing is sent to a server. A reload resets everything.",
            "data contoh, tidak ada yang dikirim ke server. Memuat ulang mengembalikan semuanya.",
          )}
        </p>
      )}
      <div className="dash-head">
        <div>
          <h1>{t("OTA dashboard", "Dashboard OTA")}</h1>
          <p className="muted small">{status ? `Server v${status.serverVersion}` : "\u00a0"}</p>
        </div>
        <button className="btn" onClick={onLogout}>{demo ? t("Exit demo", "Keluar dari demo") : t("Sign out", "Keluar")}</button>
      </div>
      <nav className="tabs" aria-label={t("Sections", "Bagian")}>
        {TAB_IDS.map((id) => (
          <button key={id} className={tab === id ? "on" : ""} aria-current={tab === id ? "page" : undefined} onClick={() => setTab(id)}>
            {tabLabel[id]}
            {id === "nodes" && status && status.nodes.total > 0 && <span className={`pill ${attention ? "warn" : ""}`}>{status.nodes.online}/{status.nodes.total}</span>}
          </button>
        ))}
      </nav>
      <main className="page" id="main">
        {error && tab !== "backend" && <p className="alert error" role="alert">{error}</p>}
        {testerSeen && <div hidden={tab !== "backend"}><BackendTesterPanel /></div>}
        {tab === "backend" ? null : tab === "device" ? <DevicePanel token={token} releases={releases} onReleased={refresh} onUnauthorized={onLogout} onOpenTab={setTab} /> : !status ? (
          <p className="muted">{t("Loading…", "Memuat…")}</p>
        ) : (
          <>
            {tab === "overview" && <OverviewPanel status={status} nodes={nodes} onOpenNodes={() => setTab("nodes")} />}
            {tab === "nodes" && <NodesPanel token={token} nodes={nodes} releases={releases} preselect={deploy} onChanged={refresh} onUnauthorized={onLogout} />}
            {tab === "releases" && (
              <>
                <ReleasesPanel
                  releases={releases}
                  onDeploy={(r) => { setDeploy(r); setTab("nodes"); }}
                  onDownload={(r) => downloadFile(token, `/api/releases/${r.id}/firmware.bin`, `firmware-${r.version}.bin`).catch((e) => window.alert(errorText(e, t, t("The download failed.", "Unduhan gagal."))))}
                  onDelete={(r) => window.confirm(t(`Delete v${r.version}? The file is removed from the server.`, `Hapus v${r.version}? Berkasnya dihapus dari server.`)) && act(`/api/releases/${r.id}`, { method: "DELETE" })}
                />
                <UploadPanel token={token} status={status} releases={releases} onDone={refresh} onUnauthorized={onLogout} />
              </>
            )}
            {tab === "activity" && <ActivityPanel events={events} activity={activity} nodes={nodes} />}
          </>
        )}
      </main>
    </>
  );
}
