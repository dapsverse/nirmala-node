# Prompt to start the next session

Paste the block below into a new Claude Code session opened in `/home/nvidia/Project/washable-node`.

---

You are continuing work another Claude session left half done in this repo (washable-node: ESP32 laundry kiosk firmware + a self-hosted OTA server and admin dashboard). Read `docs/handoff/HANDOFF.md` and `docs/handoff/qa-findings.md` first and follow them; they describe what exists, what is running on this machine, what the user already decided, and what is left. Do not re-do finished work and do not re-ask decisions listed there.

Your task, in order:
1. Fix the five open UI/seed items in `docs/handoff/qa-findings.md` (small changes in `ota-dashboard/` and `tools/dashboard-shots/`). Run `cd ota-dashboard && npx tsc --noEmit` and `cd ota-server && npm test`.
2. Regenerate the screenshots with `tools/dashboard-shots/run.sh` (set `CHROME_PATH` to the Playwright Chromium under `~/.cache/ms-playwright/chromium-*/`; ports 8099 and 3300 must be free; run it in the background and watch the log, it takes about 20 minutes). Check phone shots are exactly 780 px wide.
3. Review the new set cheaply as described under "How to review cheaply" (the groups marked not reviewed first). Be careful with token use: the previous account hit its 5-hour limit twice with large subagent reviews. Prefer looking at a handful of images yourself over many subagents.
4. Replace `docs/img/dashboard/` with the result and check the image links in `ota-dashboard/README.md` and `docs/img/dashboard/README.md`.
5. Tell the user, in plain words, about the real merchant QRIS in `esp32-kiosk/src/main.cpp` (lines 76-80, also in `docs/img/screens/pay*.png`) and ask (AskUserQuestion) whether to replace it with the fake payload used in the preview and regenerate those screenshots.
6. Summarise git state and ask (AskUserQuestion) whether to commit, and whether to push so Vercel redeploys the dashboard (the live dashboard is older than the server API). Do not commit or push without asking. Remind the user to rotate the admin password in `ota-server/.env` (it was shown in a chat).

Rules: ask the user any decision through the AskUserQuestion tool; never touch processes you did not start (other projects run on this machine, e.g. port 8765); only one Chromium or build at a time (about 1.5 GB RAM free); keep real hostnames, paths and the real QR out of any published image; report outcomes honestly, including anything you could not verify.
