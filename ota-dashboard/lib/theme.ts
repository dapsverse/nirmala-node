// The site's colour theme, light or dark. Until someone presses the button in the top bar, every page follows the device's setting (no data-theme on <html>).
// After that the choice is kept in localStorage and put on the page as <html data-theme="light|dark"> before the first paint (THEME_SCRIPT, run from the <head>).
// Plain TypeScript with no imports and no "use client" on purpose (like lang.ts): the static flasher page (public/flasher/site.js) keeps its own copy of this logic under the same storage key.

export type Theme = "light" | "dark";
export const THEME_KEY = "nirmala-theme";                       // the theme chosen with the button, kept in localStorage; nothing stored = follow the device
export const THEME_EVENT = "nirmala-theme";                     // fired on window when it changes in this tab
export const THEME_COLOR: Record<Theme, string> = { light: "#f4f9fa", dark: "#071f2a" };       // the page's --bg: the colour of the browser's own bar on phones

/** Runs in the <head> before the page is painted, so a page of someone who chose a theme never flashes the other one. public/flasher/index.html has the same line. */
export const THEME_SCRIPT = `try{var t=localStorage.getItem("${THEME_KEY}");if(t==="light"||t==="dark")document.documentElement.dataset.theme=t}catch(e){}`;

/** The theme someone chose, or null while the page follows the device. */
export function loadTheme(): Theme | null {
  try {
    const value = window.localStorage.getItem(THEME_KEY);
    return value === "light" || value === "dark" ? value : null;
  } catch {
    return null;
  }
}

/** The theme on screen now: the chosen one, else the device's. */
export function shownTheme(): Theme {
  const chosen = document.documentElement.dataset.theme;
  if (chosen === "light" || chosen === "dark") return chosen;
  return window.matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light";
}

/** Puts a theme on the page; null goes back to following the device. */
export function applyTheme(theme: Theme | null): void {
  const root = document.documentElement;
  if (theme) root.dataset.theme = theme;
  else delete root.dataset.theme;
  for (const meta of document.querySelectorAll<HTMLMetaElement>('meta[name="theme-color"]')) {
    meta.content = THEME_COLOR[theme ?? (meta.media.includes("dark") ? "dark" : "light")];      // a chosen theme colours both versions (the light-device one and the dark-device one)
  }
}

/** What the button does: remember the theme, show it, and tell the other parts of the page. */
export function chooseTheme(theme: Theme): void {
  try {
    window.localStorage.setItem(THEME_KEY, theme);
  } catch {
    /* private mode: the choice just isn't remembered */
  }
  applyTheme(theme);
  window.dispatchEvent(new Event(THEME_EVENT));
}
