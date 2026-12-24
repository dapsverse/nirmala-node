"use client";

import { useSyncExternalStore } from "react";
import { THEME_EVENT, THEME_KEY, applyTheme, loadTheme, shownTheme, type Theme } from "./theme";

function subscribe(onChange: () => void) {
  const device = window.matchMedia("(prefers-color-scheme: dark)");
  const onStorage = (event: StorageEvent) => {
    if (event.key !== null && event.key !== THEME_KEY) return;
    applyTheme(loadTheme());                                  // another tab chose a theme
    onChange();
  };
  window.addEventListener(THEME_EVENT, onChange);
  window.addEventListener("storage", onStorage);
  device.addEventListener("change", onChange);                // the device switched while the page follows it
  return () => {
    window.removeEventListener(THEME_EVENT, onChange);
    window.removeEventListener("storage", onStorage);
    device.removeEventListener("change", onChange);
  };
}

/** The theme on screen, and a re-render when it changes. "light" on the server and in the first client render, then it catches up. */
export function useTheme(): Theme {
  return useSyncExternalStore(subscribe, shownTheme, () => "light");
}
