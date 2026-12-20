"use client";

import { LANG_KEY, type Lang } from "./copy";

/** EN / ID: two plain links (the Indonesian page is /id), and the choice is remembered for the next visit. */
export function LangSwitch({ lang, label }: { lang: Lang; label: string }) {
  const remember = (choice: Lang) => {
    try {
      window.localStorage.setItem(LANG_KEY, choice);
    } catch {
      /* private mode: the choice is just not remembered */
    }
  };
  return (
    <div className="lang" role="group" aria-label={label}>
      <a href="/" lang="en" hrefLang="en" aria-current={lang === "en" ? "true" : undefined} onClick={() => remember("en")}>EN</a>
      <a href="/id" lang="id" hrefLang="id" aria-current={lang === "id" ? "true" : undefined} onClick={() => remember("id")}>ID</a>
    </div>
  );
}
