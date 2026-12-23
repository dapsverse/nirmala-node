"use client";

import { useState } from "react";
import { API_URL, ApiError, DEMO_TOKEN, api } from "@/lib/api";
import { errorText } from "@/lib/errors";
import { useLang } from "@/lib/i18n";

export function LoginForm({ onLogin }: { onLogin: (token: string) => void }) {
  const { t } = useLang();
  const [password, setPassword] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<unknown>(null);      // kept as it came, so it is shown in the language chosen at the time of reading

  async function submit(e: React.FormEvent) {
    e.preventDefault();
    setBusy(true);
    setError(null);
    try {
      const r = await api<{ token: string }>("/api/login", null, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ password }),
      });
      onLogin(r.token);
    } catch (err) {
      setError(err ?? new Error());
    } finally {
      setBusy(false);
    }
  }

  const message = error === null ? null : error instanceof ApiError && error.status === 401
    ? t("Wrong password.", "Kata sandi salah.")
    : errorText(error, t, t("Could not sign in.", "Gagal masuk."));

  return (
    <main className="center" id="main">
      <form className="card narrow stack" onSubmit={submit}>
        <div>
          <h1>{t("Admin login", "Masuk admin")}</h1>
          <p className="muted">{t("Firmware releases and fleet health for the laundry kiosks.", "Rilis firmware dan kesehatan armada untuk kios laundry.")}</p>
        </div>
        <label className="field">
          <span>{t("Admin password", "Kata sandi admin")}</span>
          <input type="password" autoFocus autoComplete="current-password" value={password} onChange={(e) => setPassword(e.target.value)} />
        </label>
        {message && <p className="alert error" role="alert">{message}</p>}
        <button className="btn primary block" disabled={busy || !password}>{busy ? t("Signing in…", "Sedang masuk…") : t("Sign in", "Masuk")}</button>
        <div className="demo-cta stack tight">
          <button type="button" className="btn block" onClick={() => onLogin(DEMO_TOKEN)}>{t("Try the demo (sample data)", "Coba demo (data contoh)")}</button>
          <p className="muted small">{t("Explore every tab with made-up nodes, releases, a code editor and the interactive kiosk. Nothing is sent to a server.", "Jelajahi semua tab dengan node dan rilis contoh, editor kode, dan kios interaktif. Tidak ada yang dikirim ke server.")}</p>
        </div>
        <p className="muted small">Server: {new URL(API_URL).host}</p>
      </form>
    </main>
  );
}
