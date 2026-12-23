// The site's two languages. Indonesian is the default; English is the other choice (the landing page is /en, and every other page follows the switch).
// No imports and no "use client" on purpose: server components read these constants, and the static flasher page (public/flasher) uses the same storage key.

export type Lang = "id" | "en";
export const DEFAULT_LANG: Lang = "id";
export const LANG_KEY = "nirmala-lang";                       // the language last shown or chosen, kept in localStorage
export const LANG_EVENT = "nirmala-lang";                     // fired on window when it changes in this tab
export const HOME: Record<Lang, string> = { id: "/", en: "/en" };
export const LOCALE: Record<Lang, string> = { id: "id-ID", en: "en-GB" };

/** The remembered language; Indonesian until someone picks English. */
export function loadLang(): Lang {
  try {
    return window.localStorage.getItem(LANG_KEY) === "en" ? "en" : DEFAULT_LANG;
  } catch {
    return DEFAULT_LANG;
  }
}

export function saveLang(lang: Lang): void {
  try {
    window.localStorage.setItem(LANG_KEY, lang);
  } catch {
    /* private mode: the choice just isn't remembered */
  }
  window.dispatchEvent(new Event(LANG_EVENT));
}
