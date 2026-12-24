import type { ReactNode } from "react";
import { LangProvider } from "@/lib/i18n";
import type { Lang } from "@/lib/lang";
import { HeadLinks } from "./HeadLinks";
import { SiteNav } from "./SiteNav";
import "./site.css";

/** <html> and <body> of the landing pages. One root layout per language, so each page is served with the right lang attribute.
 *  suppressHydrationWarning: THEME_SCRIPT (in HeadLinks) puts data-theme on <html> before React starts. */
export function SiteRoot({ lang, children }: { lang: Lang; children: ReactNode }) {
  return (
    <html lang={lang} suppressHydrationWarning>
      <head><HeadLinks /></head>
      <body>
        <LangProvider fixed={lang}>
          <SiteNav />
          {children}
        </LangProvider>
      </body>
    </html>
  );
}
