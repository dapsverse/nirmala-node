import { COPY, type Lang } from "./copy";
import { LangRedirect } from "./LangRedirect";
import { Mark } from "./NirmalaLogo";
import { SiteHeader } from "./SiteHeader";

const CARD_CLASS = ["kiosk", "driver", "cloud"] as const;
const REPO = "https://github.com/dviviantoro/nirmala-node";

/** The landing page. The words are in copy.ts; this file is the layout. Server-rendered, with three small client pieces (see the header). */
export function Landing({ lang }: { lang: Lang }) {
  const t = COPY[lang];
  const shots = `/site/kiosk-${lang}`;
  const screen = (name: string, alt: string, eager = false) => (
    <img src={`${shots}/${name}.png`} width={320} height={480} alt={alt} loading={eager ? "eager" : "lazy"} decoding="async" />
  );

  return (
    <>
      {lang === "en" && <LangRedirect />}
      <a className="skip" href="#main">{t.nav.skip}</a>
      <div className="bubbles" aria-hidden="true"><i /><i /><i /><i /><i /><i /><i /></div>
      <SiteHeader lang={lang} nav={t.nav} />

      <main id="main">
        <section className="wrap hero">
          <div className="hero-text">
            <p className="eyebrow">{t.hero.eyebrow}</p>
            <h1 className="title">{t.hero.title}<em>{t.hero.accent}</em></h1>
            <p className="lead">{t.hero.lead}</p>
            <div className="cta">
              <a className="btn main" href="/flasher">{t.hero.flash}</a>
              <a className="btn line" href="/login">{t.hero.login}</a>
              <a className="btn line" href="/login?demo=1">{t.hero.demo}</a>
            </div>
            <p className="note">{t.hero.note}</p>
          </div>
          <div className="phones">
            <div className="phone l">{screen("service", "")}</div>
            <div className="phone c">{screen("idle", t.hero.alt, true)}</div>
            <div className="phone r">{screen("pay", "")}</div>
          </div>
        </section>

        <section className="wrap block" aria-labelledby="parts-title">
          <div className="head">
            <h2 className="sec" id="parts-title">{t.parts.title}</h2>
            <p>{t.parts.lead}</p>
          </div>
          <div className="cards">
            {t.parts.cards.map((card, i) => (
              <article className={`card ${CARD_CLASS[i]}`} key={card.name}>
                <p className="tag">{card.tag}</p>
                <h3>{card.name}</h3>
                <p>{card.text}</p>
                <ul>{card.points.map((point) => <li key={point}>{point}</li>)}</ul>
              </article>
            ))}
          </div>
        </section>

        <section className="wrap block" aria-labelledby="flow-title">
          <div className="head">
            <h2 className="sec" id="flow-title">{t.flow.title}</h2>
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

        <section className="wrap block" aria-labelledby="install-title">
          <div className="panel">
            <div>
              <p className="eyebrow">{t.install.eyebrow}</p>
              <h2 className="sec" id="install-title">{t.install.title}</h2>
              <p className="lead">{t.install.lead}</p>
              <ul className="ticks">{t.install.points.map((point) => <li key={point}>{point}</li>)}</ul>
              <div className="cta"><a className="btn main" href="/flasher">{t.install.cta}</a></div>
              <p className="note">{t.install.hint}</p>
            </div>
            <figure className="shot">
              <div className="chrome" aria-hidden="true"><i /><i /><i /></div>
              <img src="/site/shot-flasher.webp" width={1280} height={900} alt={t.install.alt} loading="lazy" decoding="async" />
            </figure>
          </div>
        </section>

        <section className="wrap block" aria-labelledby="admin-title">
          <div className="panel flip">
            <div>
              <p className="eyebrow">{t.admin.eyebrow}</p>
              <h2 className="sec" id="admin-title">{t.admin.title}</h2>
              <p className="lead">{t.admin.lead}</p>
              <ul className="ticks">{t.admin.points.map((point) => <li key={point}>{point}</li>)}</ul>
              <div className="cta">
                <a className="btn main" href="/login">{t.admin.login}</a>
                <a className="btn line" href="/login?demo=1">{t.admin.demo}</a>
              </div>
            </div>
            <figure className="shot">
              <div className="chrome" aria-hidden="true"><i /><i /><i /></div>
              <img src="/site/shot-dashboard.webp" width={1280} height={800} alt={t.admin.alt} loading="lazy" decoding="async" />
            </figure>
          </div>
        </section>
      </main>

      <footer className="wrap foot">
        <p className="brandline"><Mark className="mark" />{t.footer.line}</p>
        <nav>
          <a href="/flasher">{t.nav.flasher}</a>
          <a href="/login">{t.nav.login}</a>
          <a href={REPO} rel="noopener">{t.footer.source}</a>
        </nav>
      </footer>
    </>
  );
}
