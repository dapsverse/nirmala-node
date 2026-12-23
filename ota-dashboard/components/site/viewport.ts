import type { Viewport } from "next";

/** The same for every page: the browser's own bar takes the colour of the page, light or dark. */
export const siteViewport: Viewport = {
  width: "device-width",
  initialScale: 1,
  colorScheme: "light dark",
  themeColor: [
    { media: "(prefers-color-scheme: light)", color: "#f4f9fa" },
    { media: "(prefers-color-scheme: dark)", color: "#071f2a" },
  ],
};
