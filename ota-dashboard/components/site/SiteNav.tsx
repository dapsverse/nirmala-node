"use client";

import { usePathname } from "next/navigation";
import { useEffect, useState } from "react";
import { HOME, saveLang, type Lang } from "@/lib/lang";
import { useLang } from "@/lib/i18n";
import { loadToken } from "@/lib/token";
import { ADMIN_ENABLED } from "@/lib/features";
import { ThemeToggle } from "./ThemeToggle";

/* The top bar of every page: the logo (it is the link home), Flasher, Admin, the light / dark button and the ID | EN switch.
   public/flasher/index.html has the same markup (it is a static page), styled by public/brand/nirmala.css. */

type Page = "home" | "flasher" | "admin" | "";
const pageOf = (path: string): Page => (path === "/" || path === "/en" ? "home" : path.startsWith("/flasher") ? "flasher" : path === "/login" || path === "/dashboard" ? "admin" : "");

export function SiteNav() {
  const { lang, fixed, setLang, t } = useLang();
  const path = usePathname();
  const page = pageOf(path);
  const [signedIn, setSignedIn] = useState(false);
  useEffect(() => setSignedIn(Boolean(loadToken())), [path]);
  const current = (name: Page) => (page === name ? ("page" as const) : undefined);   // the logo is marked on the landing page: it is the home link

  const choice = (code: Lang, label: string) => {
    const props = { lang: code, "aria-current": lang === code ? ("true" as const) : undefined };
    return fixed
      ? <a {...props} href={HOME[code]} hrefLang={code} onClick={() => saveLang(code)}>{label}</a>      // the landing page is /  and /en: a real link
      : <button {...props} type="button" onClick={() => setLang(code)}>{label}</button>;
  };

  return (
    <>
      <a className="skip" href="#main">{t("Skip to the content", "Lewati ke konten")}</a>
      <header className="nv">
        <div className="nv-in">
          <a className="nv-brand" href={HOME[lang]} aria-current={current("home")} aria-label={t("Nirmala node, home", "Nirmala node, beranda")}>
            <img className="on-light" src="/brand/nirmala-logo-light.svg" width={143} height={30} alt="Nirmala" />
            <img className="on-dark" src="/brand/nirmala-logo-dark.svg" width={143} height={30} alt="Nirmala" />
            <span>node</span>
          </a>
          <nav className="nv-links" aria-label={t("Main menu", "Menu utama")}>
            <a href="/flasher" aria-current={current("flasher")}>Flasher</a>
            {ADMIN_ENABLED && <a href={signedIn ? "/dashboard" : "/login"} aria-current={current("admin")}>Admin</a>}
          </nav>
          <div className="nv-tools">
            <ThemeToggle />
            <div className="nv-lang" role="group" aria-label={t("Language", "Bahasa")}>
              {choice("id", "ID")}
              {choice("en", "EN")}
            </div>
          </div>
        </div>
      </header>
    </>
  );
}
