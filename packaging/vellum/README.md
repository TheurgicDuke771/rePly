# rePly as a local vellum package

Packaging for the reMarkable Paper Pro, using [vellum](https://github.com/vellum-dev/vellum). This is a **local** package: it is not in the vellum index, and nothing here should be submitted upstream by an agent (vellum's rules say PRs must be opened by a person).

The Claude source changes live in `tablet/` (originally on `claude-tools-vellum`, now merged into `main`); `reply/claude-tools.patch` is generated from them.

> **Secrets stay out of this repo.** Never commit signing keys (`*.rsa`; public keys too, except the CI key's public half `reply-ci.rsa.pub`), API keys, passwords, tablet addresses, `config.json`, `agents.json`, `session.json`, built `.apk` files or the downloaded SDK. `.gitignore` here blocks the common names, but check `git status` before every commit.

## What is here

| Path | What it is |
| --- | --- |
| `reply/VELBUILD` | The package recipe. Builds `reply.so` from source in `ghcr.io/toltec-dev/base:v4.0` with reMarkable's public 3.28 ferrari SDK, applies `claude-tools.patch`, and installs under `/home/root/xovi`, `/home/root/.config/reply` and `/home/root/.vellum/bin`. |
| `reply/claude-tools.patch` | The tablet-side changes (`tablet/src`, `tablet/tests`, `reply.qmd`, `reply.xovi`, `reply.map`) against upstream commit `4851e8d`. |
| `reply/reply-config` | The on-device config tool (provider, key, model, effort, timezone). |
| `update-patch.sh` | Regenerates `claude-tools.patch` from a branch (default `main`). CI regenerates it on every build, so this is only needed for local builds. |
| `install-reply.sh` | Runs on the tablet: downloads the latest (or a given) release apk from GitHub, installs it with vellum and restarts the UI. |
| `reply-ci.rsa.pub` | Public half of the CI signing key. The tablet trusts it; CI checks its signing secret against it. |
| `run-host-tests.sh` | Compiles and runs all tablet tests on a Linux host with Qt 6: the 17 C++ tests in `tablet/tests`, `config-model.py` and `append.cjs` (19 checks, all passing on `main`). |
| `vbuild-apple-silicon.patch` | Two small changes to vbuild 0.0.39 so it runs containers as `linux/amd64` on Apple Silicon. Only needed on an Apple Silicon Mac. |

Package facts: it depends on `remarkable-os>=3.29 <3.30`, `xovi`, `qt-resource-rebuilder`, `xovi-message-broker` 19.x, `framebuffer-spy` 19.x and `rm-shot>=1.2.0`, and conflicts with `rm1 rm2 rmppm rmppure`. Tested on a Paper Pro with OS 3.29.1.0.

## Version history

| pkgrel | Change |
| --- | --- |
| r3 | First build. Claude web search, streaming ink, effort, SVG pictures. |
| r4 | **Fix:** Claude rejected every request with HTTP 400 because the answer schema used `minimum`/`maximum`. Those keywords are now stripped for Claude. SDK unpacks in the container (`/tmp/rm-sdk`) so macOS bind mounts do not break `tar`. |
| r5 | Page-changed check compares ink positions, not exact colour (colour e-ink settles after drawing). Dotted template grids no longer push the answer to the bottom of the page. |
| r6 | Long table titles render as body text. Prompt guidance so chart requests become pictures. Chart label spacing. Replayed notebook history capped at 40 messages. |
| r7 | Pen speed is configurable in `config.json`: `ink_step_px` (1-8, default 2), `ink_step_us` (0-5000, default 1000), `ink_stroke_us` (0-20000, default 8000). On a Paper Pro, 6 / 300 / 1500 wrote cleanly and about 35-55% faster than the defaults; the gain levels off because xochitl's own handling dominates. |
| r8 | Prompt: re-derive facts instead of copying earlier answers, no notes about earlier versions inside answers, table ranges must not overlap. |
| r9 | **Auto-send removed:** no pen monitor, zigzag detector or auto-send toolbar button; answers start only from the wand. Failed requests are logged (`[reply] Request failed: ...`). The patch now also covers `reply.qmd`, `reply.xovi` and `reply.map`. |
| r10 | Web-search answers give only what was asked (no side notes about items outside the question's criteria). |
| r11-r12 | **Per-notebook memory** (folder per notebook, scope stated to the model, legacy `agents.json` adopted once) and the **book** toolbar button that reads pages and writes page notes. Optional debug console (`"debug": true`). |
| r13-r14 (superseded by r16) | The reader goes backward only: the current page and the `memory_pages - 1` pages before it. Page stepping waits for the page to change. r14: a page is skipped as blank only if it has almost no ink (dark samples < 12); the count is logged per page (`[reply] Page N: ... dark samples`). |
| r16 | **Pages are read from the notebook's stroke files** (`.rm`, drawn in full by `rmpage.h`), not from screenshots: no zoom, scrolling or page turning, writing outside the screen is included, and the notebook view is never touched. Pages taller than 1900 px are sent as overlapping parts. Not drawn: typed text, PDF backgrounds, templates. |
| r17 | One page per model request (a page's parts could produce a second "Blank page." entry that replaced the real note). |
| r18 | **Fix:** notes from a one-page request always belong to the page sent. Before, the model's own page number was used: notes with an out-of-range number were dropped (placeholders for pages with writing, 9 of 25 on device), and a second note for a page replaced the first. Several notes for one page are now joined. Skipped notes and replies with no usable note are logged (`[reply] Note skipped ...`, `[reply] No usable note ...`). On device: 25 of 25 pages noted on the first pass. |
| r19 | **First CI build** (`.github/workflows/tablet-apk.yml`): same code as r18, built on GitHub and signed with the `reply-ci` key; installed with `install-reply.sh` from the GitHub release. |

## CI builds and releases (recommended)

[`.github/workflows/tablet-apk.yml`](../../.github/workflows/tablet-apk.yml) builds the apk on GitHub's x86_64 runners (no emulation, no Mac needed) whenever `tablet/` or `packaging/vellum/` changes on `main`, and on manual runs (**Actions → Tablet apk → Run workflow**).

- The patch is regenerated from the commit being built, so you never run `update-patch.sh` for CI. The checksums of the downloaded sources (upstream rePly, xovi, the reMarkable SDK) are verified as committed in `VELBUILD`.
- On `main`, the apk is signed with the `reply-ci` key (secret `REPLY_CI_SIGNING_KEY` in the `release` environment, usable from `main` only) and published as release `reply-<pkgver>-r<pkgrel>` with `reply-aarch64.apk`, `install-reply.sh`, `reply-ci.rsa.pub` and `SHA256SUMS`. Every build is also kept as a workflow artifact.
- `main` is protected: changes arrive by pull request and are **squash-merged** (one PR = one commit on `main`). Every PR runs two required checks: `tablet-changes` decides whether `tablet/` or `packaging/vellum/` (not `*.md`) changed; if so, `tablet-apk` builds the apk with a throwaway key (nothing published) and must pass, otherwise it is skipped and the PR can merge at once.
- **Bump `pkgrel` for every change you want on the tablet.** If a version is already released and `tablet/` or the recipe changed since, the run fails and asks for the bump (vellum only upgrades to a higher version).

Release flow from any machine: on a branch, change `tablet/`, bump `pkgrel` in `reply/VELBUILD` and add a line to the version history; open a PR, wait for `tablet-apk` to pass, squash-merge it; the run on `main` publishes the release; then install from the tablet (below).

### Rotating the CI key

Generate a new key, put its public half in `reply-ci.rsa.pub`, set the secret (`gh secret set REPLY_CI_SIGNING_KEY --env release < new.rsa`), delete the private file, and replace `/home/root/.vellum/etc/apk/keys/reply-ci.rsa.pub` on the tablet. Never keep the private key on disk or in this repo.

## Building locally (optional)


You need Docker (or Podman), `openssl`, and [vbuild](https://github.com/Eeems/vbuild) 0.0.39. The build downloads the ~500 MB SDK and pinned rePly and xovi sources.

### 1. Get a vellum checkout and put the package in it

```bash
git clone https://github.com/vellum-dev/vellum.git
cp -r packaging/vellum/reply vellum/packages/
```

### 2. Signing key (keep it outside this repo)

`vellum/scripts/build-package.sh` uses `vellum/keys/vellum-dev.rsa` if present and otherwise generates one. The tablet must trust the matching public key, and it must be the *same* key for every rebuild, or the tablet will refuse upgrades. Keep one copy somewhere private and copy it into the vellum checkout's `keys/` folder (that folder is in the vellum checkout, not in rePly):

```bash
mkdir -p vellum/keys
openssl genrsa -out vellum/keys/vellum-dev.rsa 4096
openssl rsa -in vellum/keys/vellum-dev.rsa -pubout -out vellum/keys/vellum-dev.rsa.pub
chmod 600 vellum/keys/vellum-dev.rsa
```

Note that `build-package.sh` also copies the key into `~/.config/vbuild/`.

### 3. Refresh checksums, then build

```bash
cd vellum
./scripts/update-checksums.sh reply     # whenever the patch or any source changed
./scripts/build-package.sh reply aarch64
# result: dist/aarch64/reply-<version>.apk
```

Bump `pkgrel` in `reply/VELBUILD` for every build you will install, so vellum treats it as an upgrade.

### Linux (x86_64)

Install the vbuild release binary (`vbuild-x86_64-glibc` from the 0.0.39 release) into your `PATH` and run the commands above. Nothing else is needed.

### macOS on Apple Silicon

The vbuild release binary is x86_64 Linux and the reMarkable SDK is an x86_64 toolchain, so on an Apple Silicon Mac you need extra steps. This is what worked:

```bash
brew install bash                    # vbuild parses VELBUILD via `declare -p`; macOS bash 3.2 breaks it
git clone --branch 0.0.39 https://github.com/Eeems/vbuild.git
git -C vbuild apply /path/to/rePly/packaging/vellum/vbuild-apple-silicon.patch
python3 -m venv venv && ./venv/bin/pip install ./vbuild   # installs the dependencies
cat > vbuild-wrapper <<'EOF'
#!/bin/sh
PATH=/opt/homebrew/bin:$PATH PYTHONPATH=/path/to/vbuild exec /path/to/venv/bin/python -m vbuild "$@"
EOF
chmod +x vbuild-wrapper && ln -s "$PWD/vbuild-wrapper" /somewhere/on/PATH/vbuild
export VBUILD_PLATFORM=linux/amd64   # amd64 containers under emulation; slower
```

Run vbuild from source with `PYTHONPATH` (the pip install does not include its `cli` package). Start Docker Desktop first. Expect a build to take roughly 15 to 20 minutes, mostly the SDK download, the SDK install and the emulated compile.

## Updating the Claude code

1. Change the source under `tablet/` and commit it. Run the tests with `packaging/vellum/run-host-tests.sh /path/to/rePly` on Linux with Qt 6 (Debian/Ubuntu: `g++ pkg-config qt6-base-dev qt6-declarative-dev libqt6svg6-dev python3 nodejs`). On macOS without Qt, run it in a Linux container:
   ```bash
   docker run --rm -v "$PWD":/repo:ro ubuntu:24.04 sh -ec 'apt-get update -qq; DEBIAN_FRONTEND=noninteractive apt-get install -y -qq g++ pkg-config qt6-base-dev qt6-declarative-dev libqt6svg6-dev python3 nodejs; TMPDIR=/tmp sh /repo/packaging/vellum/run-host-tests.sh /repo'
   ```
2. Bump `pkgrel` in `reply/VELBUILD` and add a version-history line.
3. **With CI:** push to `main`; the **Tablet apk** workflow regenerates the patch, builds, signs and publishes the release.
   **Locally:** `packaging/vellum/update-patch.sh main` (from a checkout with the change committed), run `update-checksums.sh reply` and build, then commit the new patch and `VELBUILD`.

## Installing on the tablet

### From a GitHub release (recommended)

Once per tablet, trust the CI key (compare it with `reply-ci.rsa.pub` in this repo first):

```bash
ssh root@<tablet-ip> 'wget -qO /home/root/.vellum/etc/apk/keys/reply-ci.rsa.pub https://github.com/TheurgicDuke771/rePly/raw/main/packaging/vellum/reply-ci.rsa.pub'
```

Then install or upgrade to the latest release (this restarts the UI):

```bash
ssh root@<tablet-ip> 'wget -qO- https://github.com/TheurgicDuke771/rePly/releases/latest/download/install-reply.sh | sh'
```

Add `-s -- reply-<pkgver>-r<pkgrel>` after `sh` for a specific release, or `-s -- --no-restart` to restart later. vellum checks the apk's signature against the trusted keys before installing. On a first install, also run `reply-config` and `/home/root/xovi/rebuild_hashtable` as below.

### From a local build

Prerequisites: developer mode, SSH, vellum installed, notebooks backed up, an Anthropic **API key from the Console** (a subscription login is not accepted for third-party tools). Use your own tablet address in place of `<tablet-ip>` and do not write it into this repo.

```bash
scp vellum/keys/vellum-dev.rsa.pub vellum/dist/aarch64/reply-*.apk root@<tablet-ip>:/home/root/
ssh root@<tablet-ip>
# on the tablet:
mv /home/root/vellum-dev.rsa.pub /home/root/.vellum/etc/apk/keys/     # first time only
vellum update
vellum add /home/root/reply-<version>.apk
reply-config                               # interactive; or see below
/home/root/xovi/rebuild_hashtable          # first install only
/home/root/xovi/start                      # restarts the UI with xovi
```

Upgrades only need `vellum add <new apk>` and `/home/root/xovi/start`. After a reboot run `/home/root/xovi/start`; after an OS update run `vellum reenable`.

Set the API key without putting it in shell history or a command line, from a key file kept outside the repo (permissions `600`):

```bash
ssh root@<tablet-ip> 'reply-config --provider anthropic --key-stdin' < /path/to/private/key-file
```

Defaults are provider Claude, `claude-haiku-5-5` and effort `medium`. Run `reply-config --model claude-sonnet-5-5` for a stronger (and roughly 20x pricier) model. `reply-config --effort low` is noticeably faster (about 1.5 to 2 s less on a question, and pictures take roughly half as long) at some cost on hard maths. Other options: `--show` (the key is masked), `--model`, `--timezone`, `--remove`.

### Pen speed (optional)

Ink is written by replaying pen events. Three optional keys in `/home/root/.config/reply/config.json` tune the speed (no restart; delete them for the defaults):

| Key | Range | Default | Meaning |
| --- | --- | --- | --- |
| `ink_step_px` | 1-8 | 2 | Maximum pixels between pen reports |
| `ink_step_us` | 0-5000 | 1000 | Pause after each report (microseconds) |
| `ink_stroke_us` | 0-20000 | 8000 | Pause after each stroke (microseconds) |

On a Paper Pro, `6 / 300 / 1500` wrote cleanly and was 35-55% faster. If strokes look ragged, go back one step.

## Using it

Write a question, then tap the **wand** button in the toolbar. rePly reads the latest unanswered question on the page and writes the answer below it. Tap the wand again while it is working to cancel. There is no zigzag or auto-send (removed in r9). A failed request shows a `!` on the wand.

## Notebook memory (per notebook)

Every notebook that you ask a question in gets its own folder; nothing needs mapping.

```
/home/root/.config/reply/notebooks/<notebook-id>/agent.json   settings
/home/root/.config/reply/notebooks/<notebook-id>/context.md   optional background / persona
/home/root/.local/share/reply/notebooks/<notebook-id>/recent/    earlier questions and answers (text only)
/home/root/.local/share/reply/notebooks/<notebook-id>/memories/  page-NNNN_<pageid>.md notes
```

`agent.json` keys: `memory` (false turns memory off for this notebook), `recent_exchanges` (default 20, 1-100) and `memory_pages` (default 25, 1-100).

**What the model remembers**, and is told in every request: the newest `recent_exchanges` question and answer pairs, plus the page notes for at most the last `memory_pages` pages. It is told that anything else is not remembered and that the notes may be out of date. A non-empty `context.md` also switches on the personal-assistant behaviour.

**Page notes:** tap the **book** button (left of the wand). rePly reads the current page and the pages before it (backward only, up to `memory_pages`) from the notebook's stroke files, draws each page in full, sends one page at a time to Claude, and writes the notes. Your view never moves. It takes about two minutes for 25 pages and costs a few cents at Haiku prices; keep the tablet awake while it runs. Old notes for the notebook are replaced. Wait for "Notebook memory updated" before writing.

Older setups with `agents.json` (notebook id mapped to a name) are adopted once into the new layout. These files hold personal text and stay on the tablet.

### Debug console (optional)

With `"debug": true` in `config.json`, commands written to `/home/root/.config/reply/probe` (`list|get|set|call|wait|shot`) are run against the notebook view and answered in `/tmp/reply-probe.out`. Leave it off normally.

## Logs and diagnostics

- `journalctl -u xochitl -f | grep '\[reply\]'`: capture, answer ready, page check, writing, finished. Failed requests log `[reply] Request failed: <reason>` (r9 and later).
- A failure shows as a `!` on the wand and, from r9, its reason is in the log. Before r9 nothing was logged; reproduce against the API from your computer to see the HTTP error text.
- Memory reader: `[reply] Pages captured ...`, `[reply] Page N: ... dark samples`, `[reply] Notebook memory built ...`, `[reply] Remember failed: ...`.
- `/tmp/reply-question-before.png` and `-after.png` on the tablet are saved when the page changed during an answer.

## Known limits

- Pictures are drawn by Claude as black-and-white SVG and inserted as an **image**, not as handwriting. Size and style come from the SVG.
- Tables and code are 34 px, body text 60 px, headings up to 80 px.
- Answers are placed below the last ink on the page. Very long answers auto-scroll the page.
- Paper Pro only, OS 3.29.x only.
- Not published to the vellum index.
