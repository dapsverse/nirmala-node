"use client";

import { useCallback, useEffect } from "react";
import { useRouter } from "next/navigation";
import { API_URL, isDemoToken } from "@/lib/api";
import { useLang } from "@/lib/i18n";
import { useSession } from "@/lib/session";
import { Dashboard } from "@/components/Dashboard";

export default function DashboardPage() {
  const router = useRouter();
  const { t } = useLang();
  const { token, update } = useSession();
  const logout = useCallback(() => update(null), [update]);

  // Signed out, or no backend configured and not the demo: go to the sign-in page.
  const leave = token === null || (token !== undefined && !API_URL && !isDemoToken(token));
  useEffect(() => {
    if (leave) router.replace("/login");
  }, [leave, router]);

  if (!token || leave) return <main className="center" id="main"><p className="muted">{t("Loading…", "Memuat…")}</p></main>;
  return <Dashboard token={token} onLogout={logout} />;
}
