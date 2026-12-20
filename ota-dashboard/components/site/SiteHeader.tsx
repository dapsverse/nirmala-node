import type { Copy, Lang } from "./copy";
import { AdminLink } from "./AdminLink";
import { LangSwitch } from "./LangSwitch";
import { Mark, Wordmark } from "./NirmalaLogo";

export function SiteHeader({ lang, nav }: { lang: Lang; nav: Copy["nav"] }) {
  return (
    <header className="bar">
      <div className="wrap">
        <a className="logo" href={lang === "id" ? "/id" : "/"} aria-label={nav.home}>
          <Mark className="mark" />
          <Wordmark className="word" />
          <span className="node">node</span>
        </a>
        <nav className="nav">
          <a className="link" href="/flasher">{nav.flasher}</a>
          <AdminLink login={nav.login} dashboard={nav.dashboard} />
          <LangSwitch lang={lang} label={nav.language} />
        </nav>
      </div>
    </header>
  );
}
