"use client";

import { createContext, useCallback, useContext, useEffect, useMemo, useSyncExternalStore, type ReactNode } from "react";
import { DEFAULT_LANG, LANG_EVENT, LOCALE, loadLang, saveLang, type Lang } from "./lang";
import { fmtAbs, fmtAgo, fmtUptime } from "./format";

/** Picks the text of the current language: `t("Sign out", "Keluar")`, or markup: `t(<>…</>, <>…</>)`. Both versions sit next to each other, so none can be forgotten. */
export type T = <A extends ReactNode>(en: A, id: A) => A;

interface Value {
  lang: Lang;
  /** True on the landing pages, where the language is part of the address (/ and /en) and the switch is a pair of links. */
  fixed: boolean;
  setLang: (lang: Lang) => void;
  t: T;
}

const Context = createContext<Value>({ lang: DEFAULT_LANG, fixed: false, setLang: () => {}, t: (_en, id) => id });

function subscribe(onChange: () => void) {
  window.addEventListener(LANG_EVENT, onChange);
  window.addEventListener("storage", onChange);      // another tab
  return () => {
    window.removeEventListener(LANG_EVENT, onChange);
    window.removeEventListener("storage", onChange);
  };
}

/** The language for everything below: from the address on the landing pages (`fixed`), else the remembered one. */
export function LangProvider({ fixed, children }: { fixed?: Lang; children: ReactNode }) {
  const stored = useSyncExternalStore(subscribe, loadLang, () => DEFAULT_LANG);     // the server and the first client render say "id", then it catches up
  const lang = fixed ?? stored;
  const t = useCallback<T>((en, id) => (lang === "id" ? id : en), [lang]);
  const value = useMemo<Value>(() => ({ lang, fixed: Boolean(fixed), setLang: saveLang, t }), [lang, fixed, t]);
  useEffect(() => { document.documentElement.lang = lang; }, [lang]);
  return <Context.Provider value={value}>{children}</Context.Provider>;
}

export const useLang = () => useContext(Context);

/** Dates, "5 minutes ago" and uptimes in the current language. */
export function useFormat() {
  const { lang } = useLang();
  return useMemo(() => ({
    abs: (iso: string) => fmtAbs(iso, LOCALE[lang]),
    ago: (iso: string) => fmtAgo(iso, lang),
    uptime: (seconds: number) => fmtUptime(seconds, lang),
  }), [lang]);
}
