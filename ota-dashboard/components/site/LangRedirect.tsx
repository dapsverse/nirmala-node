"use client";

import { useEffect } from "react";
import { LANG_KEY } from "./copy";

/** On the English page only: a visitor who chose Indonesian before, or whose browser is set to Indonesian and who never chose, goes to /id. */
export function LangRedirect() {
  useEffect(() => {
    let choice: string | null = null;
    try {
      choice = window.localStorage.getItem(LANG_KEY);
    } catch {
      /* ignore */
    }
    if (!choice) choice = (navigator.languages?.[0] ?? navigator.language ?? "").toLowerCase().startsWith("id") ? "id" : "en";
    if (choice === "id") window.location.replace("/id");
  }, []);
  return null;
}
