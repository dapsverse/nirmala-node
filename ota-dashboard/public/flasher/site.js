// What this static page shares with the rest of the site (components/site/SiteNav.tsx): the language and the top bar.
// The language is kept under the same localStorage key as the other pages (lib/lang.ts), and Indonesian is the default.
const LANG_KEY = 'nirmala-lang';
const TOKEN_KEY = 'washable-ota-token';              // the admin session: the top bar then links to the dashboard
const listeners = [];

export const getLang = () => (document.documentElement.lang === 'en' ? 'en' : 'id');
export const t = (en, id) => (getLang() === 'id' ? id : en);          // the text of the current language: t('Sign out', 'Keluar')
export const locale = () => (getLang() === 'id' ? 'id-ID' : 'en-GB');
export const onLang = (listener) => listeners.push(listener);        // called after every language change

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
  document.querySelector('#admin-link').href = localStorage.getItem(TOKEN_KEY) ? '/dashboard' : '/login';
  for (const listener of listeners) listener(lang);
}

export function setLang(lang) {
  try { localStorage.setItem(LANG_KEY, lang); } catch { /* private mode: not remembered */ }
  document.documentElement.lang = lang;
  paint();
}

for (const button of document.querySelectorAll('.nv-lang [data-lang]')) button.addEventListener('click', () => setLang(button.dataset.lang));
window.addEventListener('storage', (event) => {                      // the language was changed in another tab
  if (event.key !== LANG_KEY) return;
  document.documentElement.lang = event.newValue === 'en' ? 'en' : 'id';
  paint();
});
paint();
