// Retakes the screenshots the landing page shows: the flasher page and the dashboard's Nodes tab on the demo's sample data,
// in both languages and both colour schemes (the landing page picks the pair that matches the visitor):
//   ota-dashboard/public/site/shot-flasher-{id,en}-{light,dark}.webp     (1280 x 900)
//   ota-dashboard/public/site/shot-dashboard-{id,en}-{light,dark}.webp   (1280 x 800)
// Run it against a running copy of the site, after a change to either page:
//   cd ota-dashboard && npm run dev                      (or: npm run build && npm start)
//   node tools/dashboard-shots/site-shots.mjs [http://localhost:3000]
// Needs Playwright's Chromium (see README.md) and Python 3 with Pillow (Playwright cannot write WebP).
import { chromium } from "playwright-core";
import { execFileSync } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { findChrome } from "./lib.mjs";

const BASE = (process.argv[2] ?? "http://localhost:3000").replace(/\/$/, "");
const OUT = path.join(path.dirname(fileURLToPath(import.meta.url)), "..", "..", "ota-dashboard", "public", "site");
const tmp = mkdtempSync(path.join(os.tmpdir(), "site-shots-"));

const LANGS = ["id", "en"];
const SCHEMES = ["light", "dark"];
const PAGES = [
  {
    name: "flasher", width: 1280, height: 900,
    open: async (page) => { await page.goto(`${BASE}/flasher`, { waitUntil: "networkidle" }); },
  },
  {
    name: "dashboard", width: 1280, height: 800,
    open: async (page) => {
      await page.goto(`${BASE}/login?demo=1`, { waitUntil: "networkidle" });     // the demo: sample data, no server
      await page.waitForSelector("nav.tabs", { timeout: 30000 });
      await page.locator("nav.tabs button").nth(1).click();                      // the Nodes tab ("Node" in Indonesian)
      await page.waitForSelector("table");
    },
  },
];

const files = [];
const browser = await chromium.launch({ executablePath: findChrome(), args: ["--no-sandbox"] });
try {
  for (const lang of LANGS) {
    for (const scheme of SCHEMES) {
      for (const shot of PAGES) {
        const context = await browser.newContext({ viewport: { width: shot.width, height: shot.height }, colorScheme: scheme });
        await context.addInitScript((l) => { try { localStorage.setItem("nirmala-lang", l); } catch { /* no storage: the default (Indonesian) is used */ } }, lang);
        const page = await context.newPage();
        await shot.open(page);
        await page.waitForTimeout(1200);      // fonts and the table settle
        const name = `shot-${shot.name}-${lang}-${scheme}`;
        await page.screenshot({ path: path.join(tmp, `${name}.png`) });
        await context.close();
        files.push(name);
        console.log(`[site-shots] ${name}`);
      }
    }
  }
} finally {
  await browser.close();
}

try {
  execFileSync("python3", ["-c", `
import sys
from PIL import Image
src, dst, *names = sys.argv[1:]
for name in names:
    Image.open(f"{src}/{name}.png").convert("RGB").save(f"{dst}/{name}.webp", "WEBP", quality=82, method=6)
`, tmp, OUT, ...files], { stdio: "inherit" });
  console.log(`[site-shots] ${files.length} files written to ${OUT}`);
} finally {
  rmSync(tmp, { recursive: true, force: true });
}
