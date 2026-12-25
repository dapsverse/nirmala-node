// Copies what the flasher page (public/flasher/) and the site need from node_modules, so none of it is committed or goes stale:
//   ESP Web Tools (the USB installer)  -> public/flasher/vendor/esp-web-tools/
//   Fredoka and Nunito (the fonts)     -> public/fonts/
// next.config.mjs runs this every time Next starts (dev, build, Vercel), so `next build` is enough; it can also be run by hand:
//   node scripts/prepare-flasher.mjs
// The versions are the ones pinned in package.json and package-lock.json (npm checks their checksums).
import { cpSync, existsSync, mkdirSync, readdirSync, rmSync, statSync, writeFileSync } from "node:fs";
// Next loads next.config.mjs in more than one process at the same time (`next dev` does), so this must be safe to run twice at once:
// it overwrites files in place and never empties a folder first.
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
const modules = join(root, "node_modules");

// [source in node_modules, destination in public/]; a trailing slash copies the files directly inside that folder
const COPIES = [
  ["esp-web-tools/dist/web/", "flasher/vendor/esp-web-tools/"],
  ["esp-web-tools/LICENSE", "flasher/vendor/esp-web-tools/LICENSE"],
  ["@fontsource-variable/fredoka/files/fredoka-latin-wght-normal.woff2", "fonts/fredoka.woff2"],
  ["@fontsource-variable/fredoka/LICENSE", "fonts/fredoka-LICENSE"],
  ["@fontsource-variable/nunito/files/nunito-latin-wght-normal.woff2", "fonts/nunito.woff2"],
  ["@fontsource-variable/nunito/LICENSE", "fonts/nunito-LICENSE"],
];

// What the flasher page fills in by itself: the update (OTA) address a freshly provisioned kiosk starts with.
// It is the flasher project's own static manifest (https://nirmala-node-flasher.vercel.app/fw/manifest.json, with firmware.bin next to it). Nothing is served there
// until a release is published on purpose (tools/build_ota.py --publish), so until then a kiosk simply gets "404" on its check and stays as it is.
// It must NOT end in /ota/manifest.json: the kiosk takes that for the fleet server and starts sending heartbeats to it.
// FLASHER_OTA_URL overrides it (an https address); FLASHER_OTA_URL=none leaves the field empty.
export const DEFAULT_OTA_URL = "https://nirmala-node-flasher.vercel.app/fw/manifest.json";

export function flasherDefaults(env = process.env) {
  const given = String(env.FLASHER_OTA_URL ?? "").trim();
  if (given.toLowerCase() === "none") return { otaurl: "" };
  const url = given || DEFAULT_OTA_URL;
  return { otaurl: /^https:\/\/[^\s/]+(\/\S*)?$/.test(url) && url.length <= 159 ? url : "" };
}

export function prepareFlasher() {
  writeFileSync(join(root, "public", "flasher", "defaults.json"), JSON.stringify(flasherDefaults()) + "\n");
  for (const [from, to] of COPIES) {
    const source = join(modules, from);
    if (!existsSync(source)) throw new Error(`${from} is missing from node_modules: run npm install`);
    const target = join(root, "public", to);
    if (from.endsWith("/")) {
      mkdirSync(target, { recursive: true });
      const names = readdirSync(source).filter((name) => statSync(join(source, name)).isFile());
      for (const name of names) cpSync(join(source, name), join(target, name));
      // after an upgrade, drop the files the new version no longer has (the chunk names carry a hash)
      for (const name of readdirSync(target)) {
        if (!names.includes(name)) rmSync(join(target, name), { recursive: true, force: true });
      }
    } else {
      mkdirSync(dirname(target), { recursive: true });
      cpSync(source, target);
    }
  }
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  prepareFlasher();
  console.log("Copied ESP Web Tools and the fonts into public/.");
}
