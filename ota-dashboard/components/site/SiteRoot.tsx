import type { ReactNode } from "react";
import type { Lang } from "./copy";
import "./site.css";

/** <html> and <body> of the public pages. One root layout per language, so the page is served with the right lang attribute. */
export function SiteRoot({ lang, children }: { lang: Lang; children: ReactNode }) {
  return (
    <html lang={lang} className="site-html">
      <body className="site">{children}</body>
    </html>
  );
}
