import { LOCALE, type Lang } from "./lang";

export function fmtBytes(n: number): string {
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1024 / 1024).toFixed(2)} MB`;
}

export function fmtAbs(iso: string, locale: string = LOCALE.id): string {
  const d = new Date(iso);
  return isNaN(d.getTime()) ? iso : d.toLocaleString(locale, { dateStyle: "medium", timeStyle: "short" });
}

export function fmtAgo(iso: string, lang: Lang = "id", now = Date.now()): string {
  const s = Math.round((now - new Date(iso).getTime()) / 1000);
  if (isNaN(s)) return iso;
  if (s < 45) return lang === "id" ? "baru saja" : "just now";
  const rtf = new Intl.RelativeTimeFormat(LOCALE[lang], { numeric: "auto" });
  if (s < 3600) return rtf.format(-Math.round(s / 60), "minute");
  if (s < 86400) return rtf.format(-Math.round(s / 3600), "hour");
  return rtf.format(-Math.round(s / 86400), "day");
}

export function cmpVer(a: string, b: string): number {
  const x = a.split(".").map(Number);
  const y = b.split(".").map(Number);
  for (let i = 0; i < 3; i++) {
    const d = (x[i] ?? 0) - (y[i] ?? 0);
    if (d) return d;
  }
  return 0;
}

export function fmtUptime(sec: number, lang: Lang = "id"): string {
  if (sec < 90) return `${sec}${lang === "id" ? " dtk" : "s"}`;
  if (sec < 5400) return `${Math.round(sec / 60)} ${lang === "id" ? "mnt" : "min"}`;
  if (sec < 172800) return `${(sec / 3600).toFixed(1)} ${lang === "id" ? "jam" : "h"}`;
  return `${(sec / 86400).toFixed(1)} ${lang === "id" ? "hari" : "d"}`;
}
