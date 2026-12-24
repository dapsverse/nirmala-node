# Screenshot review findings

Two independent review rounds were run on the screenshots (subagents reading the PNGs; the second round stopped early at the usage limit).

## Fixed already (verified in a dev run, included in the current set)

Phone horizontal overflow (grid/stack min-content, long URLs and hashes), stepped row divider in the Releases table (flex `<td>`), tables turned into cards on phones, aligned timelines, scroll shadows, active tab scrolled into view with a fade, diff editor without the overview strip, "changed from repo" state always shown (version bump is done by `capture.mjs prepare`), seed inconsistency (Ruko Sentosa uptime), absolute paths removed from job logs, real merchant QR replaced by a fake one, flaky download test.

## Still open (confirmed by me or reported once, not yet fixed)

1. **Phone Overview, "Kiosk OTA URL" box** (medium, both themes): the URL is cut off inside its grey box (`.copybox code` is `nowrap` + scrolls, no cue); `manifest.json` is not visible. Fix idea: below 760 px let the URL wrap (`white-space: normal; overflow-wrap: anywhere`) and put the Copy button on its own row. File: `ota-dashboard/app/globals.css` (`.copybox`), `components/OverviewPanel.tsx`.
2. **Overview "Fleet" badges** (low): show raw keys `bad`/`warn`/`offline`; the Nodes tab says Problem/Attention/Offline. Use the same labels (`components/OverviewPanel.tsx`, mirror `StateBadge` in `NodesPanel.tsx`).
3. **Dark-theme placeholder contrast** (low): placeholders and the disabled Version field are about 2:1. Raise `::placeholder`/disabled colour in dark mode (`globals.css`).
4. **Seed realism** (low): the three releases all say "Added today, same minute". Backdate seeded releases in `tools/dashboard-shots/seed.mjs` (update `releases.created_at` via the DB: v1.1.0 weeks ago, v1.2.0 a few days ago, v1.3.0 stays "now").
5. **Fixture determinism** (low): the picked demo `.bin` files get random content per run, so the SHA-256 differs between light/dark/phone shots. Seed the generator in `tools/dashboard-shots/lib.mjs` (`fakeImage`) deterministically (e.g. a fixed PRNG) and write the files once per run, not once per pass.

## Review coverage

| Round 2 group | Result |
|---|---|
| A (03 overview, 04 nodes) | reviewed: findings 1 and 2 above |
| C (07, 08, 09 assignment flow) | reviewed, clean |
| D (10, 11, 12 releases) | reviewed: findings 3, 4, 5 (all low) |
| B (05, 06 node detail), E (13-16 code/build/diff), F (17-19 preview), G (01, 02, 20, 21), H (22, 23 activity), kiosk id-dark/id-light/en-dark/en-light | **not reviewed** (usage limit). Round 1 had reviewed most of these pages on an older set; its findings are the "fixed already" list. |

Kiosk pages (32 per variant x 4): contact sheets looked right to me (all pages render, English has no stray Indonesian, light theme is light). The payment QR check passed (32 frames, 4 variants, all fake).

## How to review cheaply

One reviewer per group of pages, tell it not to read source code, to crop only when needed and to report at most 8 issues; skip skeptics for low severity. A full-size review costs several million tokens: do not run it on every iteration. Cheaper still: measure automatically (PNG width of phone shots must be exactly 780 px; `capture.mjs` already fails on leaks) and look at 3-4 images yourself.
