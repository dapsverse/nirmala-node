"use client";

import { useEffect } from "react";
import { useRouter } from "next/navigation";
import { API_URL, DEMO_TOKEN } from "@/lib/api";
import { useSession } from "@/lib/session";
import { LoginForm } from "@/components/LoginForm";

export default function LoginPage() {
  const router = useRouter();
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

  if (token === undefined || token) return <main className="center"><p className="muted">Loading…</p></main>;

  if (!API_URL) {
    return (
      <main className="center">
        <div className="card narrow">
          <h1>Not configured</h1>
          <p>
            Set <code>NEXT_PUBLIC_API_URL</code> to the public https URL of the OTA backend (the Cloudflare tunnel) and redeploy.
          </p>
          <button className="btn" onClick={() => { update(DEMO_TOKEN); router.replace("/dashboard"); }}>Open the demo instead</button>
        </div>
      </main>
    );
  }

  return <LoginForm onLogin={(t) => { update(t); router.replace("/dashboard"); }} />;
}
