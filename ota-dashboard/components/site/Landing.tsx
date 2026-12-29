import { COPY } from "./copy";
import { LangMemory } from "./LangMemory";
import { Mark } from "./NirmalaLogo";
import type { Lang } from "@/lib/lang";
import { ADMIN_ENABLED } from "@/lib/features";

const PART = ["kiosk", "driver", "cloud"] as const;
const REPO = "https://github.com/dviviantoro/nirmala-node";

/** Pictures of a page of this site: one for each theme and each language (made by tools/dashboard-shots/site-shots.mjs).
 *  Both themes are in the page and CSS (on-light / on-dark, public/brand/nirmala.css) shows the one that fits the shown theme, so the light / dark button changes them at once.
 *  The one that is hidden is never downloaded (loading="lazy"). */
function Shot({ name, lang, alt, width, height }: { name: string; lang: Lang; alt: string; width: number; height: number }) {
  const picture = (theme: "light" | "dark") => (
    <img className={`on-${theme}`} src={`/site/shot-${name}-${lang}-${theme}.webp`} width={width} height={height} alt={alt} loading="lazy" decoding="async" />
  );
  return (
    <figure className="shot">
      <div className="chrome" aria-hidden="true"><i /><i /><i /></div>
      {picture("light")}
      {picture("dark")}
    </figure>
  );
}

/** The landing page. The words are in copy.ts; this file is the layout. The top bar comes from SiteRoot. */
export function Landing({ lang }: { lang: Lang }) {
  const t = COPY[lang];
  const shots = `/site/kiosk-${lang}`;
  const screen = (name: string, alt: string, eager = false) => (
    <img src={`${shots}/${name}.png`} width={320} height={480} alt={alt} loading={eager ? "eager" : "lazy"} decoding="async" />
  );

  return (
    <>
      <LangMemory lang={lang} />
      <main id="main">
        <div className="hero-bg">
          <section className="shell hero">
            <div>
              <p className="eyebrow">{t.hero.eyebrow}</p>
              <h1 className="title">{t.hero.title}<em>{t.hero.accent}</em></h1>
              <p className="lead">{t.hero.lead}</p>
              <div className="cta">
                <a className="btn primary lg" href="/flasher">{t.hero.flash}</a>
                {ADMIN_ENABLED && <a className="btn lg" href="/login">{t.hero.login}</a>}
                {ADMIN_ENABLED && <a className="more" href="/login?demo=1">{t.hero.demo}<span aria-hidden="true"> →</span></a>}
              </div>
              <p className="note">{t.hero.note}</p>
            </div>
            <div className="phones">
              <div className="phone l">{screen("service", "")}</div>
              <div className="phone c">{screen("idle", t.hero.alt, true)}</div>
              <div className="phone r">{screen("pay", "")}</div>
            </div>
          </section>
        </div>

        <section className="shell block" aria-labelledby="parts-title">
          <div className="head">
            <h2 id="parts-title">{t.parts.title}</h2>
            <p>{t.parts.lead}</p>
          </div>
          <div className="parts">
            {t.parts.cards.map((card, i) => (
              <article className={`card part ${PART[i]}`} key={card.name}>
                <p className="tag">{card.tag}</p>
                <h3>{card.name}</h3>
                <p>{card.text}</p>
                <ul>{card.points.map((point) => <li key={point}>{point}</li>)}</ul>
              </article>
            ))}
          </div>
        </section>

        <section className="shell block" aria-labelledby="flow-title">
          <div className="head">
            <h2 id="flow-title">{t.flow.title}</h2>
            <p>{t.flow.lead}</p>
          </div>
          <ol className="steps">
            {t.flow.steps.map((step) => (
              <li key={step.image}>
                <div className="phone">{screen(step.image, step.title)}</div>
                <b>{step.title}</b>
                <span>{step.text}</span>
              </li>
            ))}
          </ol>
        </section>

        <section className="shell block feature" aria-labelledby="install-title">
          <div>
            <p className="eyebrow">{t.install.eyebrow}</p>
            <h2 id="install-title">{t.install.title}</h2>
            <p className="lead">{t.install.lead}</p>
            <ul className="ticks">{t.install.points.map((point) => <li key={point}>{point}</li>)}</ul>
            <div className="cta"><a className="btn primary" href="/flasher">{t.install.cta}</a></div>
            <p className="note">{t.install.hint}</p>
          </div>
          <Shot name="flasher" lang={lang} alt={t.install.alt} width={1280} height={900} />
        </section>

        {ADMIN_ENABLED && <section className="shell block feature flip" aria-labelledby="admin-title">
          <div>
            <p className="eyebrow">{t.admin.eyebrow}</p>
            <h2 id="admin-title">{t.admin.title}</h2>
            <p className="lead">{t.admin.lead}</p>
            <ul className="ticks">{t.admin.points.map((point) => <li key={point}>{point}</li>)}</ul>
            <div className="cta">
              <a className="btn primary" href="/login">{t.admin.login}</a>
              <a className="btn" href="/login?demo=1">{t.admin.demo}</a>
            </div>
          </div>
          <Shot name="dashboard" lang={lang} alt={t.admin.alt} width={1280} height={800} />
        </section>}
      </main>

      <footer className="shell foot">
        <p className="brandline"><Mark className="mark" />{t.footer.line}</p>
        <nav>
          <a href="/flasher">{t.footer.flasher}</a>
          {ADMIN_ENABLED && <a href="/login">{t.footer.admin}</a>}
          <a href={REPO} rel="noopener">{t.footer.source}</a>
        </nav>
      </footer>
    </>
  );
}
