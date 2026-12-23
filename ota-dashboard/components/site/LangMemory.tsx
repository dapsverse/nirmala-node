"use client";

import { useEffect } from "react";
import { loadLang, saveLang, type Lang } from "@/lib/lang";

/** Remembers the language of the landing page being shown, so /flasher, /login and /dashboard follow it.
 *  On the Indonesian page only: someone who chose English before is taken to /en. */
export function LangMemory({ lang }: { lang: Lang }) {
  useEffect(() => {
    if (lang === "id" && loadLang() === "en") window.location.replace("/en");
    else saveLang(lang);
  }, [lang]);
  return null;
}
