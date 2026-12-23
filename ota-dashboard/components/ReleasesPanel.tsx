"use client";

import type { Release } from "@/lib/api";
import { fmtBytes } from "@/lib/format";
import { useFormat, useLang } from "@/lib/i18n";

export function ReleasesPanel(props: {
  releases: Release[];
  onDeploy: (r: Release) => void;
  onDownload: (r: Release) => void;
  onDelete: (r: Release) => void;
}) {
  const { releases, onDeploy, onDownload, onDelete } = props;
  const { t } = useLang();
  const f = useFormat();
  return (
    <section className="card stack">
      <h2>{t("Releases", "Rilis")}</h2>
      {releases.length === 0 ? (
        <p className="muted">{t("No firmware yet. Upload a .bin below, or build one in the Device tab.", "Belum ada firmware. Unggah berkas .bin di bawah, atau buat satu di tab Perangkat.")}</p>
      ) : (
        <div className="scroll flat">
          <table className="cards">
            <thead>
              <tr><th>{t("Version", "Versi")}</th><th>{t("Assigned to", "Ditetapkan ke")}</th><th className="num">{t("Size", "Ukuran")}</th><th>SHA-256</th><th>Min.</th><th>{t("Added", "Ditambahkan")}</th><th /></tr>
            </thead>
            <tbody>
              {releases.map((r) => (
                <tr key={r.id}>
                  <td className="head wrap">
                    <span className="mono strong">v{r.version}</span>
                    {r.notes && <div className="muted small">{r.notes}</div>}
                  </td>
                  <td data-label={t("Assigned to", "Ditetapkan ke")}>{r.nodes ? <span className="badge warn">{r.nodes} node</span> : <span className="badge">{t("nobody", "belum ada")}</span>}</td>
                  <td className="num" data-label={t("Size", "Ukuran")}>{fmtBytes(r.size)}</td>
                  <td className="mono" data-label="SHA-256" title={r.sha256}>{r.sha256.slice(0, 10)}…</td>
                  <td data-label={t("Min. version", "Versi min.")}>{r.min_version || "–"}</td>
                  <td data-label={t("Added", "Ditambahkan")}>{f.abs(r.created_at)}</td>
                  <td className="act">
                    <div className="actions">
                      <button className="btn small primary" onClick={() => onDeploy(r)}>{t("Send to nodes…", "Kirim ke node…")}</button>
                      <button className="btn small" onClick={() => onDownload(r)}>{t("Download", "Unduh")}</button>
                      <button className="btn small danger" disabled={r.nodes > 0} title={r.nodes ? t("Unassign it from the nodes first", "Batalkan penetapannya dari node dulu") : ""} onClick={() => onDelete(r)}>{t("Delete", "Hapus")}</button>
                    </div>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
      <p className="muted small">
        {t(<>A release only reaches the nodes you pick on the Nodes tab. Kiosks install a version <b>newer</b> than the one they run, so to roll back a bad release, build the previous code with a <b>higher</b> version number.</>, <>Rilis hanya sampai ke node yang Anda pilih di tab Node. Kios memasang versi yang <b>lebih baru</b> dari yang dijalankannya, jadi untuk membatalkan rilis yang buruk, bangun kode sebelumnya dengan nomor versi yang <b>lebih tinggi</b>.</>)}
      </p>
    </section>
  );
}
