// Retakes the two screenshots the landing page shows: the flasher page and the dashboard's Nodes tab on the demo's sample data.
//   ota-dashboard/public/site/shot-flasher.webp   (1280 x 900)
//   ota-dashboard/public/site/shot-dashboard.webp (1280 x 800)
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

const SHOTS = [
  {
    name: "shot-flasher", width: 1280, height: 900,
    open: async (page) => { await page.goto(`${BASE}/flasher`, { waitUntil: "networkidle" }); },
  },
  {
    name: "shot-dashboard", width: 1280, height: 800,
    open: async (page) => {
      await page.goto(`${BASE}/login?demo=1`, { waitUntil: "networkidle" });     // the demo: sample data, no server
      await page.waitForSelector("nav.tabs", { timeout: 30000 });
      await page.locator("nav.tabs button", { hasText: "Nodes" }).click();
    },
  },
];

const browser = await chromium.launch({ executablePath: findChrome(), args: ["--no-sandbox"] });
try {
  for (const shot of SHOTS) {
    const context = await browser.newContext({ viewport: { width: shot.width, height: shot.height }, colorScheme: "dark" });
    const page = await context.newPage();
    await shot.open(page);
    await page.waitForTimeout(1200);      // fonts, bubbles and the table settle
    await page.screenshot({ path: path.join(tmp, `${shot.name}.png`) });
    await context.close();
    console.log(`[site-shots] ${shot.name}`);
  }
} finally {
  await browser.close();
}

try {
  execFileSync("python3", ["-c", `
import sys
from PIL import Image
src, dst = sys.argv[1:3]
for name in ("shot-flasher", "shot-dashboard"):
    Image.open(f"{src}/{name}.png").convert("RGB").save(f"{dst}/{name}.webp", "WEBP", quality=82, method=6)
`, tmp, OUT], { stdio: "inherit" });
  console.log(`[site-shots] written to ${OUT}`);
} finally {
  rmSync(tmp, { recursive: true, force: true });
}
