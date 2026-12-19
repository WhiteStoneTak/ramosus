# Ramosus macOS end-to-end tests

Drive a real `Ramosus.app` (default: `ungoogled-chromium-mac/build/src/out/Default/Ramosus.app`, else `dist/Ramosus.app`,
or `$RAMOSUS_APP`). Page state via the DevTools port, browser chrome via the accessibility tree and System Events.

Requirements: the terminal needs **Accessibility** permission; the Mac must be unlocked with the display on; the app
window must be able to come to the front. Do not use the keyboard/mouse while a run is in progress. A run on a locked
screen or with the display asleep stops before the first test (exit 2); with `--wait-idle 600` it waits instead. A full
run takes about 50 minutes (31/31 in 50.7 min on 2026-12-17), longer than the 10-minute display sleep: a run someone
is attending can keep the display on with `caffeinate -d python3 mac/tests/e2e/run.py` (releases do this in
`ship_release.py`'s e2e stage). Never with `--wait-idle`: that run is unattended, and the Mac must lock as usual.

Safety: each test uses its own `--user-data-dir` under a run directory ($RAMOSUS_E2E_ROOT or the temp dir), a localhost fixture
server, and only signals processes it started. Downloads go to a run-local folder. The Arc importer is pointed at a synthetic file
with `--ramosus-import-arc-file`. Nothing reads or writes `~/Library/Application Support`.

IME note: the driver sends the Japanese 英数 key before typing so a Japanese input method does not compose the text.
Keyboard note: punctuation shortcuts depend on the layout; tests use toolbar buttons for Back/Forward.

```
mac/tests/e2e/run.py [-k substring ...] [--list]
mac/tests/e2e/visual.py [outdir]
```
