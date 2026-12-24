"use client";

import { useEffect } from "react";
import { useLang } from "@/lib/i18n";
import { applyTheme, chooseTheme, loadTheme } from "@/lib/theme";
import { useTheme } from "@/lib/useTheme";

/** The light / dark button of the top bar (public/flasher/index.html has the same markup). It shows the icon of the theme it switches to.
 *  The icon is picked by CSS (public/brand/nirmala.css), so it is right before any script has run. */
export function ThemeToggle() {
  const { t } = useLang();
  const theme = useTheme();
  useEffect(() => {
    const chosen = loadTheme();
    if (chosen) applyTheme(chosen);                          // the colour of the phone's own bar (the page itself was set by THEME_SCRIPT)
  }, []);
  const next = theme === "dark" ? "light" : "dark";
  const label = next === "dark" ? t("Switch to dark mode", "Ganti ke mode gelap") : t("Switch to light mode", "Ganti ke mode terang");
  return (
    <button className="nv-theme" type="button" aria-label={label} title={label} onClick={() => chooseTheme(next)}>
      <svg className="on-light" viewBox="0 0 24 24" aria-hidden="true" focusable="false"><path d="M20.5 14.2A8.5 8.5 0 0 1 9.8 3.5a8.5 8.5 0 1 0 10.7 10.7z" /></svg>
      <svg className="on-dark" viewBox="0 0 24 24" aria-hidden="true" focusable="false"><circle cx="12" cy="12" r="4" /><path d="M12 2.5v2.2M12 19.3v2.2M4.9 4.9l1.6 1.6M17.5 17.5l1.6 1.6M2.5 12h2.2M19.3 12h2.2M4.9 19.1l1.6-1.6M17.5 6.5l1.6-1.6" /></svg>
    </button>
  );
}
