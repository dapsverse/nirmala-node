// What this static page shares with the rest of the site (components/site/SiteNav.tsx): the language, the light / dark theme and the top bar.
// The language and the theme are kept under the same localStorage keys as the other pages (lib/lang.ts, lib/theme.ts). Indonesian is the default;
// with no theme chosen the page follows the device's setting.
const LANG_KEY = 'nirmala-lang';
const THEME_KEY = 'nirmala-theme';
const THEME_COLOR = { light: '#f4f9fa', dark: '#071f2a' };         // the colour of the browser's own bar on phones (= --bg in nirmala.css)
const TOKEN_KEY = 'washable-ota-token';              // the admin session: the top bar then links to the dashboard
const listeners = [];
const deviceDark = window.matchMedia('(prefers-color-scheme: dark)');

export const getLang = () => (document.documentElement.lang === 'en' ? 'en' : 'id');
export const t = (en, id) => (getLang() === 'id' ? id : en);          // the text of the current language: t('Sign out', 'Keluar')
export const locale = () => (getLang() === 'id' ? 'id-ID' : 'en-GB');
export const onLang = (listener) => listeners.push(listener);        // called after every language change

// The theme on screen: the chosen one (data-theme on <html>, set from the <head> before the first paint), else the device's.
export function getTheme() {
  const chosen = document.documentElement.dataset.theme;
  return chosen === 'light' || chosen === 'dark' ? chosen : deviceDark.matches ? 'dark' : 'light';
}

// Puts a theme on the page; null goes back to following the device.
function applyTheme(theme) {
  if (theme) document.documentElement.dataset.theme = theme;
  else delete document.documentElement.dataset.theme;
  for (const meta of document.querySelectorAll('meta[name="theme-color"]')) meta.content = THEME_COLOR[theme ?? (meta.media.includes('dark') ? 'dark' : 'light')];
}

// Text that cannot hold markup (options, placeholders, labels for screen readers) carries both languages in data attributes.
function paint() {
  const lang = getLang();
  const cap = lang === 'en' ? 'En' : 'Id';
  for (const el of document.querySelectorAll('[data-en][data-id]')) el.textContent = el.dataset[lang];
  for (const el of document.querySelectorAll('[data-ph-en]')) el.placeholder = el.dataset[`ph${cap}`];
  for (const el of document.querySelectorAll('[data-aria-en]')) el.setAttribute('aria-label', el.dataset[`aria${cap}`]);
  for (const el of document.querySelectorAll('[data-home]')) el.href = lang === 'en' ? '/en' : '/';
  for (const button of document.querySelectorAll('.nv-lang [data-lang]')) {
    if (button.dataset.lang === lang) button.setAttribute('aria-current', 'true');
    else button.removeAttribute('aria-current');
  }
  const label = getTheme() === 'dark' ? t('Switch to light mode', 'Ganti ke mode terang') : t('Switch to dark mode', 'Ganti ke mode gelap');   // the button says what it will do
  for (const button of document.querySelectorAll('.nv-theme')) { button.setAttribute('aria-label', label); button.title = label; }
  const adminLink = document.querySelector('#admin-link');
  if (adminLink) adminLink.href = localStorage.getItem(TOKEN_KEY) ? '/dashboard' : '/login';
  for (const listener of listeners) listener(lang);
}

export function setLang(lang) {
  try { localStorage.setItem(LANG_KEY, lang); } catch { /* private mode: not remembered */ }
  document.documentElement.lang = lang;
  paint();
}

export function setTheme(theme) {
  try { localStorage.setItem(THEME_KEY, theme); } catch { /* private mode: not remembered */ }
  applyTheme(theme);
  paint();
}

for (const button of document.querySelectorAll('.nv-lang [data-lang]')) button.addEventListener('click', () => setLang(button.dataset.lang));
for (const button of document.querySelectorAll('.nv-theme')) button.addEventListener('click', () => setTheme(getTheme() === 'dark' ? 'light' : 'dark'));
deviceDark.addEventListener('change', paint);                         // the device switched while the page follows it
window.addEventListener('storage', (event) => {                      // the language or the theme was changed in another tab
  if (event.key === LANG_KEY) {
    document.documentElement.lang = event.newValue === 'en' ? 'en' : 'id';
    paint();
  } else if (event.key === THEME_KEY || event.key === null) {
    const chosen = localStorage.getItem(THEME_KEY);
    applyTheme(chosen === 'light' || chosen === 'dark' ? chosen : null);
    paint();
  }
});
let chosenTheme = null;
try { chosenTheme = localStorage.getItem(THEME_KEY); } catch { /* private mode */ }
if (chosenTheme === 'light' || chosenTheme === 'dark') applyTheme(chosenTheme);       // the page itself was set from the <head>; this is the colour of the phone's own bar
paint();
