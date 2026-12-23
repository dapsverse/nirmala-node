"use client";

import { usePathname } from "next/navigation";
import { useEffect, useState } from "react";
import { HOME, saveLang, type Lang } from "@/lib/lang";
import { useLang } from "@/lib/i18n";
import { loadToken } from "@/lib/token";

/* The top bar of every page. public/flasher/index.html has the same markup (it is a static page), styled by public/brand/nirmala.css. */

type Page = "home" | "flasher" | "admin" | "";
const pageOf = (path: string): Page => (path === "/" || path === "/en" ? "home" : path.startsWith("/flasher") ? "flasher" : path === "/login" || path === "/dashboard" ? "admin" : "");

export function SiteNav() {
  const { lang, fixed, setLang, t } = useLang();
  const path = usePathname();
  const page = pageOf(path);
  const [signedIn, setSignedIn] = useState(false);
  useEffect(() => setSignedIn(Boolean(loadToken())), [path]);
  const current = (name: Page) => (page === name ? ("page" as const) : undefined);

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
          <a className="nv-brand" href={HOME[lang]} aria-label={t("Nirmala node, home", "Nirmala node, beranda")}>
            <img src="/brand/nirmala-logo.svg" width={143} height={30} alt="Nirmala" />
            <span>node</span>
          </a>
          <nav className="nv-links" aria-label={t("Main menu", "Menu utama")}>
            <a className="nv-home" href={HOME[lang]} aria-current={current("home")}>{t("Home", "Beranda")}</a>
            <a href="/flasher" aria-current={current("flasher")}>Flasher</a>
            <a href={signedIn ? "/dashboard" : "/login"} aria-current={current("admin")}>Admin</a>
          </nav>
          <div className="nv-lang" role="group" aria-label={t("Language", "Bahasa")}>
            {choice("id", "ID")}
            {choice("en", "EN")}
          </div>
        </div>
      </header>
    </>
  );
}
