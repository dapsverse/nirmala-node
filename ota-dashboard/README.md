# ota-dashboard: the Nirmala node website

One Next.js 15 app, deployed to Vercel as is: the landing page of Nirmala node, the USB firmware flasher and relay tester, the admin login, and the admin UI for [`ota-server`](../ota-server/README.md). The pages are static and the dashboard runs in the browser. The folder keeps its old name so Vercel's *Root Directory* setting stays valid.

| Address | Page | Where it is |
|---|---|---|
| `/` and `/en` | Landing page: Bahasa Indonesia at `/` (the default), English at `/en`. `/id`, the old address of the Indonesian page, redirects to `/` | `app/(site)`, `app/(site-en)`, `components/site/` |
| `/flasher` | Firmware **flasher and relay tester** for the kiosk and the relay controller. No login. | `public/flasher/` (a static page), [how it works](../web-flasher/README.md) |
| `/login` | Admin login. `/login?demo=1` opens the dashboard on sample data | `app/(admin)/login`, `components/LoginForm.tsx` |
| `/dashboard` | The OTA dashboard (tabs below). Signed out, it goes to `/login` | `app/(admin)/dashboard`, `components/Dashboard.tsx` |

`/login` and `/dashboard` are marked `noindex`; the landing page and the flasher can be indexed.

The landing page text is in `components/site/copy.ts`, English and Indonesian in one file: `COPY` is typed `Record<Lang, Copy>`, so the build fails if a sentence exists in only one language.
The logo is drawn from the kiosk's own geometry: `python3 tools/brand/gen_svg.py` rewrites `components/site/brand-paths.ts` and the logo files in `public/brand/`: `nirmala-logo.svg` (its colours follow the device's light or dark setting: for READMEs and anywhere the file is just shown) and `nirmala-logo-light.svg` / `nirmala-logo-dark.svg` (fixed colours: the top bar shows the one that fits the page's own theme, because an `<img>` cannot see the page's light / dark button).
Its pictures are in `public/site/`: the kiosk screens are copies of `docs/img/screens-en/` and `docs/img/screens/`; the screenshots of the flasher and the dashboard (one for each language and colour scheme) are retaken with [`tools/dashboard-shots/site-shots.mjs`](../tools/dashboard-shots/README.md#landing-page-screenshots).

### One look, one top bar, two languages

- **The look.** [`public/brand/nirmala.css`](public/brand/nirmala.css) is what every page shares: the colours (light and dark: the device's setting, or what someone chose with the theme button), the two fonts, the top bar, buttons, fields, cards and notes. Each page adds only a small stylesheet of its own: `components/site/site.css` (landing), `app/globals.css` (login and dashboard), `public/flasher/flasher.css`. A new page links the shared file first and uses its colour variables (`var(--surface)`, `var(--accent)`, ...), so it follows both themes by itself.
- **The top bar** is the same on every page: the logo (it is the link home), Flasher, Admin (the current page is marked), the light / dark button and the ID / EN switch. Nothing in it is squeezed: on a narrow phone the buttons get tighter and, under 421 px, only the drop of the logo is shown (`nirmala.css`). React pages use `components/site/SiteNav.tsx`; the flasher is a static page and has the same markup in `public/flasher/index.html`, driven by `public/flasher/site.js`. Change one, change the other.
- **The theme.** Until someone presses the light / dark button, every page follows the device's setting. The button keeps its choice in the browser (`localStorage`, key `nirmala-theme`) and puts `data-theme="light|dark"` on `<html>`; `nirmala.css` has the dark colours under `:root[data-theme="dark"]` and, for a dark device with no choice, under the media query (the same list twice). A small script in the `<head>` (`THEME_SCRIPT` in `lib/theme.ts`, rendered by `components/site/HeadLinks.tsx`; the flasher page has the same line) sets it before the first paint, so nothing flashes. Anything that has to differ by theme either uses the colour variables, or comes in two versions with the classes `on-light` / `on-dark` (the logo, the icons of the button, the page pictures of the landing page), or asks `useTheme()` (`lib/useTheme.ts`; the code editor does). A picture file cannot follow the page's theme by itself (`prefers-color-scheme` inside an `<img>` is the device's), so use the two-versions way for those.
- **The language.** Bahasa Indonesia is the default. The choice is kept in the browser (`localStorage`, key `nirmala-lang`) and every page follows it. On the landing page the language is part of the address (`/` and `/en`) and the switch is a pair of links; elsewhere it is a pair of buttons. In React, `const { t } = useLang()` and write both texts together: `t("Sign out", "Keluar")` (`lib/i18n.tsx`); dates and "5 minutes ago" go through `useFormat()`. The flasher page marks both texts in the HTML (`<span lang="id">`, `<span lang="en">`) and translates the messages of its USB modules in `public/flasher/messages.js` (tested by `web-flasher/test/messages.test.mjs`). What the server writes (node health lines, log lines, error messages) is translated by the rules in `lib/serverText.ts`; a line with no rule is shown as the server wrote it, in English.

The dashboard's tabs:

| Tab | What it does |
|---|---|
| Overview | fleet counts (online, need attention, updates pending), problems at a glance, the kiosk OTA URL |
| Nodes | every kiosk that reported in: status, firmware, activity, Wi-Fi, uptime, last seen; click one for health details and its timeline; tick nodes and **send a release to only those** (there is no "all kiosks" button) |
| Releases | stored firmware images, download/delete, manual `.bin` upload |
| Device | the whole kiosk hardware as a Node-RED style block diagram (display, ESP32, UART link, Arduino Pro Mini, relays, OTA, backend) with pins and safety rules per block; the display block opens the live **kiosk preview** (the real UI compiled to WebAssembly), the USB block links to the browser **flasher** (`/flasher`), and a collapsed **Advanced** section holds the code editor (Monaco, diff, PlatformIO build, add to Releases) |
| Activity | fleet timeline (reboots, crashes, firmware changes, downloads) and raw requests |

The browser talks **directly** to the backend (through the Cloudflare tunnel), so firmware uploads never pass through a Vercel function
(Vercel limits request bodies to 4.5 MB). Login is the backend's admin password; the session token is kept in `localStorage`.

## Vercel

Import the repo, set **Root Directory** to `ota-dashboard`, framework Next.js (auto-detected), and add one environment variable:

| Name | Value |
|---|---|
| `NEXT_PUBLIC_API_URL` | public https URL of the Cloudflare tunnel, no trailing slash, e.g. `https://ota.example.com` |

Then add the Vercel URL to `ALLOWED_ORIGINS` in `ota-server/.env` and restart the backend (`systemctl --user restart washable-ota`).
`NEXT_PUBLIC_*` variables are inlined at build time: redeploy after changing it.
The landing page's canonical and share links use the production domain that Vercel passes in `VERCEL_PROJECT_PRODUCTION_URL`; nothing to set.

What the build needs: `next build` copies ESP Web Tools and the two fonts from `node_modules` into `public/` (`scripts/prepare-flasher.mjs`, not committed), and the firmware the flasher writes is **committed** in `public/flasher/` (`esp32/`, `promini/`, `build.json`), because Vercel has no PlatformIO. After a firmware change run `python3 tools/build_flasher.py` and commit the result; CI fails if it is stale ([details](../web-flasher/README.md#where-it-is-published)).

The site's address is `nirmala-node.vercel.app` (it was `washable-node.vercel.app`, which no longer works). If the address changes again, put the new one in `ALLOWED_ORIGINS` (see above) and in the links of the READMEs and of `.github/pages-redirect/`.

## Local development

```bash
cd ota-dashboard
npm install
NEXT_PUBLIC_API_URL=http://localhost:8787 npm run dev      # http://localhost:3000, allowed by the backend's default ALLOWED_ORIGINS
```

Then open `/` (landing), `/flasher`, `/login` and `/dashboard`. `npm run build` type-checks everything.

## Demo mode

The landing page's **Try the demo** button (`/login?demo=1`) and the login page's **Try the demo (sample data)** button open it. It opens the dashboard on made-up data with no server at all (so it also works on the public Vercel site): eight nodes with health and timelines, three-release history, assigning updates, the Code tab on the real firmware sources, a simulated build, uploads, and the interactive kiosk preview. Everything lives in memory and resets on reload.

How it works: `lib/demo.ts` answers the same API calls as the real server when the session token is `demo`. The files it serves are in `public/demo/` (the compiled kiosk preview `sim.js` and copies of the firmware sources). After changing the kiosk firmware or rebuilding the preview, refresh them with `node scripts/sync-demo.mjs` and commit the result. Do not run it after putting a real merchant QRIS into `main.cpp`: the compiled preview would carry it.

## Screenshots

Every page in four setups (desktop and phone, light and dark theme), plus every kiosk page rendered through the Kiosk preview, is in [`docs/img/dashboard`](../docs/img/dashboard/README.md) (all data is made up). A few of them:

<table>
<tr>
<td><a href="../docs/img/dashboard/desktop-light/03-overview.png"><img src="../docs/img/dashboard/desktop-light/03-overview.png" width="440"></a><br><sub>Overview</sub></td>
<td><a href="../docs/img/dashboard/desktop-light/04-nodes.png"><img src="../docs/img/dashboard/desktop-light/04-nodes.png" width="440"></a><br><sub>Nodes: status, firmware, activity, Wi-Fi; tick nodes to send a release</sub></td>
</tr>
<tr>
<td><a href="../docs/img/dashboard/desktop-light/06-node-problem.png"><img src="../docs/img/dashboard/desktop-light/06-node-problem.png" width="440"></a><br><sub>One node: issues, health, timeline</sub></td>
<td><a href="../docs/img/dashboard/desktop-light/15-code-built.png"><img src="../docs/img/dashboard/desktop-light/15-code-built.png" width="440"></a><br><sub>Code &amp; build: editor, PlatformIO build, add to releases</sub></td>
</tr>
<tr>
<td><a href="../docs/img/dashboard/desktop-dark/18-preview-idle.png"><img src="../docs/img/dashboard/desktop-dark/18-preview-idle.png" width="440"></a><br><sub>Kiosk preview (dark theme)</sub></td>
<td><a href="../docs/img/dashboard/mobile-light/04-nodes.png"><img src="../docs/img/dashboard/mobile-light/04-nodes.png" width="220"></a> <a href="../docs/img/dashboard/mobile-dark/03-overview.png"><img src="../docs/img/dashboard/mobile-dark/03-overview.png" width="220"></a><br><sub>On a phone</sub></td>
</tr>
</table>

They are regenerated with [`tools/dashboard-shots/run.sh`](../tools/dashboard-shots/README.md) (a throwaway server with demo data and a real browser), so they can be refreshed after any UI change.

## Uploading a release

Either build it in the **Device** tab under *Advanced* (set `FW_VERSION` in `version.h`, **Build firmware**, **Add to releases**), or upload a file in **Releases**:
`python3 tools/release.py 1.3.0` (or `pio run -d esp32-kiosk`) writes `dist/firmware.bin`; the browser checks it (size, ESP32 header, checksum, embedded OTA client and version) and the server checks again.
Then open **Nodes**, tick the kiosks that should get it, pick the release and **Send to selected**. Each of them installs it on its own when idle (kiosks on 1.8.4 or newer at any hour, older ones only 01:00-05:00 WIB), and the node row turns to "installed" when its heartbeat reports the new version.

Nodes need firmware **1.3.0 or newer** (device ID + heartbeat). Flash it once over USB; older kiosks are not listed and cannot be targeted.

## Flash (Device tab, USB block)

The **USB** block of the **Device** tab is a card (`components/FlasherCard.tsx`) that shows the kiosk and relay firmware versions (from `/flasher/build.json`) and opens the site's [flasher and relay tester](../web-flasher/README.md) in a new tab. Flashing has one home: `/flasher` writes the kiosk and the relay controller, can put Wi-Fi, IDs and PIN on the kiosk in the same step, and tests the relays.

## Backend tester (tab)

The **Backend tester** tab signs and sends kiosk Machine API requests (`/machine/v1`, spec 2026-11-21) with the outlet id, set code and device secrets you type in, and shows every request and response in a live console. It works before the ESP32 firmware has a client for that API, and also in demo mode (it does not use the admin API).

- It uses a kiosk-styled "screen" with tabs: Link (identity, signing self-test, heartbeat), Menu (`GET /config`), Pay (`POST /payments`, QR, status poll), Commands (long-poll, ack), Events, PIN / FW.
- The API sends no CORS headers, so the browser calls `/api/machine/v1/*` on this site and `next.config.mjs` rewrites it to `https://backend-nirmalah.web.id`. Change the destination there to test another backend.
- Requests are signed in the browser (`lib/machine.ts`, HMAC-SHA256). Secrets live in the tab's memory only: not stored, not logged, gone on sign-out or reload. The relay only forwards what the browser sends, and the backend rejects anything unsigned.
- Use a **test outlet**: "Create QRIS payment" creates a real payment request.
- Signing check against the guide's two test vectors: `node scripts/check-signing.mjs` (the tab's "Self-test signing" button runs the same check).
