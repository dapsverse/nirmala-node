"use client";

import { useCallback, useEffect, useState } from "react";
import { isDemoToken, loadToken, resetDemo, saveToken } from "@/lib/api";

/** The admin session of this browser: `undefined` while it is being read, `null` when nobody is signed in. */
export function useSession() {
  const [token, setToken] = useState<string | null | undefined>(undefined);

  useEffect(() => setToken(loadToken()), []);

  const update = useCallback((t: string | null) => {
    if (!t || isDemoToken(t)) resetDemo();   // every visit to the demo starts from the same sample data
    saveToken(t);
    setToken(t);
  }, []);

  return { token, update };
}
