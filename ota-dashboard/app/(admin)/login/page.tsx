"use client";

import { useEffect } from "react";
import { useRouter } from "next/navigation";
import { API_URL, DEMO_TOKEN } from "@/lib/api";
import { useLang } from "@/lib/i18n";
import { useSession } from "@/lib/session";
import { LoginForm } from "@/components/LoginForm";

export default function LoginPage() {
  const router = useRouter();
  const { t } = useLang();
  const { token, update } = useSession();

  useEffect(() => {
    if (token === undefined) return;
    if (token) {
      router.replace("/dashboard");     // already signed in
      return;
    }
    if (new URLSearchParams(window.location.search).has("demo")) {   // "Try the demo" on the landing page
      update(DEMO_TOKEN);
      router.replace("/dashboard");
    }
  }, [token, update, router]);

  if (token === undefined || token) return <main className="center" id="main"><p className="muted">{t("Loading…", "Memuat…")}</p></main>;

  if (!API_URL) {
    return (
      <main className="center" id="main">
        <div className="card narrow stack">
          <h1>{t("Not configured", "Belum dikonfigurasi")}</h1>
          <p>
            {t("Set", "Isi")} <code>NEXT_PUBLIC_API_URL</code> {t("to the public https URL of the OTA backend (the Cloudflare tunnel) and redeploy.", "dengan URL https publik backend OTA (tunnel Cloudflare), lalu deploy ulang.")}
          </p>
          <button className="btn" onClick={() => { update(DEMO_TOKEN); router.replace("/dashboard"); }}>{t("Open the demo instead", "Buka demo saja")}</button>
        </div>
      </main>
    );
  }

  return <LoginForm onLogin={(t) => { update(t); router.replace("/dashboard"); }} />;
}
