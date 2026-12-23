/** What every page's <head> loads: the shared stylesheet (public/brand/nirmala.css) and its two fonts, so the text does not jump when they arrive. */
export function HeadLinks() {
  return (
    <>
      <link rel="stylesheet" href="/brand/nirmala.css" />
      <link rel="preload" href="/fonts/nunito.woff2" as="font" type="font/woff2" crossOrigin="anonymous" />
      <link rel="preload" href="/fonts/fredoka.woff2" as="font" type="font/woff2" crossOrigin="anonymous" />
    </>
  );
}
