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

// What the flasher page fills in by itself: the update (OTA) address of THIS site's own server, so a kiosk flashed here already knows where
// to look for updates. It comes from NEXT_PUBLIC_API_URL (the same setting the dashboard uses), so it is not written in the repository.
// Empty when that setting is missing or is not an https address: the field then stays empty, as before.
export function flasherDefaults(env = process.env) {
  const base = String(env.NEXT_PUBLIC_API_URL ?? "").trim().replace(/\/+$/, "");
  const otaurl = /^https:\/\/[^\s/]+(\/\S*)?$/.test(base) ? `${base}/ota/manifest.json` : "";
  return { otaurl: otaurl.length <= 159 ? otaurl : "" };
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
