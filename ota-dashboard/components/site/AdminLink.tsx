"use client";

import { useEffect, useState } from "react";
import { loadToken } from "@/lib/token";

/** "Admin login", or "Dashboard" when this browser already has a session. */
export function AdminLink({ login, dashboard }: { login: string; dashboard: string }) {
  const [signedIn, setSignedIn] = useState(false);
  useEffect(() => setSignedIn(Boolean(loadToken())), []);
  return (
    <a className="pill-btn" href={signedIn ? "/dashboard" : "/login"}>
      {signedIn ? dashboard : login}
    </a>
  );
}
