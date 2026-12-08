# AGENTS.md

Working notes for coding agents (and people) changing this repo. Keep this file current when the workflow changes.

## What this is

A fork of [vudh-dev/rePly](https://github.com/vudh-dev/rePly): you handwrite a question on a **reMarkable Paper Pro** (codename *ferrari*, OS **3.29.x**), tap the toolbar wand, and the answer is written back as ink.

- **Tablet plugin** (`tablet/`, C++17 / Qt 6 / QML, loaded by [xovi](https://github.com/asivery/xovi)). This is where the fork's work happens: Claude support, streaming ink, SVG pictures, per-notebook memory. It ships as a **local [vellum](https://github.com/vellum-dev/vellum) package** built by CI.
- **Desktop installer** (`app/`, Electron) from upstream. Its bundled `app/tablet-payload.tar.gz` still holds the *original* plugin; don't expect fork changes there.

## Layout

| Path | What |
| --- | --- |
| `tablet/src/diary.cpp` | Plugin entry points (`diary_start`, `diary_remember`, `diary_cancel`, ...) and the main flows: answer a page, build notebook memory (`rememberWork`). |
| `tablet/src/anthropic.h` | Translates the internal OpenAI-Responses-shaped payload to the Anthropic Messages API and back (web search, citations, effort, structured output). `TomClaudeStream` parses Messages SSE. |
| `tablet/src/api.h`, `stream.h`, `response.h` | HTTP requests, streaming, response validation (`responseText`). |
| `tablet/src/tutor.h` | Per-notebook memory: settings, recent exchanges, page notes. |
| `tablet/src/rmpage.h` | Reads `.rm` stroke files and renders pages for the memory reader. |
| `tablet/src/svgimage.h` | Allowlist SVG sanitiser + renderer for Claude pictures. |
| `tablet/reply.qmd`, `reply.xovi`, `reply.map`, `icons/` | UI injection, xovi hooks, toolbar icons. |
| `tablet/tests/` | Host tests (C++ against Qt 6, plus `config-model.py`, `append.cjs`). |
| `packaging/vellum/reply/` | The vellum package: `VELBUILD` (recipe, `pkgver`/`pkgrel`, checksums), `claude-tools.patch`, `reply-config`. |
| `packaging/vellum/README.md` | Package docs: version history (one row per `pkgrel`), local build, install, notebook memory, logs. |
| `packaging/vellum/install-reply.sh` | Runs **on the tablet**: downloads a release apk, `vellum add`, restarts the UI. |
| `.github/workflows/tablet-apk.yml` | Builds, signs and releases the tablet apk. |
| `app/`, `scripts/`, `tests/` | Desktop app, its packaging scripts and `npm test`. |

How the package is built: upstream rePly at the pinned `_commit` in `VELBUILD` (`4851e8d`) **plus** `claude-tools.patch` (= `git diff 4851e8d HEAD -- tablet/src tablet/tests tablet/reply.qmd tablet/reply.xovi tablet/reply.map tablet/icons`), compiled with reMarkable's public 3.28 ferrari SDK in vbuild's container. Package `depends` pins `remarkable-os>=3.29 <3.30`.

## Rules

- **Public repo.** Never commit private keys, API keys, passwords, tablet IP addresses, tablet `config.json`/`agents.json`/`session.json`, notebook content, built `.apk` files or the SDK. `packaging/vellum/.gitignore` enforces most of this; check `git status` anyway. The only key material allowed is the CI **public** key `packaging/vellum/reply-ci.rsa.pub`.
- **Don't widen the firmware range** (`depends`, allowlists) without testing on that firmware.
- **vellum upstream:** this package is local only. vellum's rules say PRs there must be opened by a person, so agents never open one.
- **OpenAI path:** a config without `provider` still means OpenAI (older configs hold OpenAI keys). Don't regress it when changing Claude code.
- Changes to ink hooks, cancellation, scrolling or page continuation need a test on the device.

## Branches, PRs and commits

`main` is protected (ruleset "Protect main"): no direct pushes, force pushes or deletion; linear history; **pull request required** (0 approvals, single maintainer); **squash merge only**; head branches are deleted on merge.

1. Branch from an up-to-date `main` (`feat/…`, `fix/…`, `ci/…`, `docs/…`).
2. The **PR title becomes the commit title and the PR description becomes the commit message**, so write both as you would a commit.
3. Required checks: `tablet-changes` and `tablet-apk`. A PR that doesn't touch `tablet/`, `packaging/vellum/` (except `*.md`) or the workflow skips the build and is mergeable at once. Otherwise the apk is built (throwaway key, nothing published) and must pass.
4. `gh pr merge <n> --squash` once checks pass.

## Releasing a tablet change

1. In the PR: change `tablet/`, **bump `pkgrel`** in `packaging/vellum/reply/VELBUILD`, and add a row to the version history in `packaging/vellum/README.md`. Without the bump, the run on `main` fails (that version is already released) and the tablet would not see an upgrade anyway.
2. You don't need to regenerate `claude-tools.patch` for CI: the workflow rebuilds it from the commit and fixes its checksum. Regenerate it (`packaging/vellum/update-patch.sh main`, defaults to `main`) when you want the committed copy current or build locally.
3. After the squash merge, the **Tablet apk** run on `main` signs the apk with the `reply-ci` key (secret `REPLY_CI_SIGNING_KEY`, environment `release`, `main` only; checked against the committed public key) and publishes release `reply-<pkgver>-r<pkgrel>` with `reply-aarch64.apk`, `install-reply.sh`, `reply-ci.rsa.pub` and `SHA256SUMS`. Takes about 3 minutes.

## Tests

- Tablet host tests (Linux with Qt 6, or any machine with Docker):
  ```bash
  docker run --rm -v "$PWD":/repo:ro ubuntu:24.04 sh -ec 'apt-get update -qq; DEBIAN_FRONTEND=noninteractive apt-get install -y -qq g++ pkg-config qt6-base-dev qt6-declarative-dev libqt6svg6-dev python3 nodejs; TMPDIR=/tmp sh /repo/packaging/vellum/run-host-tests.sh /repo'
  ```
  They do **not** compile `tablet/src/diary.cpp`; the `tablet-apk` build is the compile check for it.
- Desktop: `npm ci && npm test`.
- Workflow lint: `docker run --rm -v "$PWD":/repo:ro -w /repo rhysd/actionlint:latest -no-color .github/workflows/tablet-apk.yml`.
- Add focused tests in `tablet/tests/` for behaviour changes (payload translation, parsing, memory handling).

## On the tablet

Replace `<tablet-ip>` with the tablet's address; never write it into the repo. SSH is `root@<tablet-ip>` (Wi-Fi, or `10.11.99.1` over USB).

- **Trust the CI key once** (compare with `packaging/vellum/reply-ci.rsa.pub` first): `wget -qO /home/root/.vellum/etc/apk/keys/reply-ci.rsa.pub https://github.com/TheurgicDuke771/rePly/raw/main/packaging/vellum/reply-ci.rsa.pub`
- **Install or upgrade:** `wget -qO- https://github.com/TheurgicDuke771/rePly/releases/latest/download/install-reply.sh | sh`. It **restarts the reMarkable UI** (`/home/root/xovi/start`), so make sure nobody is writing on the tablet first; `-s -- --no-restart` defers it, `-s -- <tag>` picks a release.
- First install also needs `reply-config` (provider, API key, model, effort) and `/home/root/xovi/rebuild_hashtable`. After a reboot run `/home/root/xovi/start`; after an OS update run `vellum reenable`.
- **Logs:** `journalctl -u xochitl -f | grep '\[reply\]'` (drop the noisy `[xovi-content-inserter]` lines).
- **Files:** config `/home/root/.config/reply/config.json`; per-notebook memory notes `/home/root/.local/share/reply/notebooks/<notebook-id>/memories/page-NNNN_<pageid8>.md` (plain text, can be corrected in place without a rescan); answers `/home/root/.local/share/reply/answers/`; notebooks `/home/root/.local/share/remarkable/xochitl/<id>/<pageid>.rm` (read-only for us).
- The tablet has BusyBox only: no `python3`, `head -n N` (not `head -N`), `wget` (HTTPS works), no `curl`.

## Gotchas

- `git diff` pathspec excludes with `**` need glob magic: `':(exclude,glob)packaging/vellum/**/*.md'`. The plain `':!…/**/*.md'` form misses files directly in `packaging/vellum/`.
- In `VELBUILD`, `sha512sums` lists each hash on its own line with the file name on the next line, and `claude-tools.patch` also appears alone in `source=`.
- vbuild signs with `~/.config/vbuild/$VBUILD_KEY_NAME.rsa`; the tablet must have a public key file with the same name in `/home/root/.vellum/etc/apk/keys/`.
- zsh does not word-split `$VAR` path lists; run such commands in `bash`.
- Local builds (optional fallback, slow on Apple Silicon): see "Building locally" in `packaging/vellum/README.md` (needs Docker, vbuild 0.0.39, `VBUILD_PLATFORM=linux/amd64` on ARM). They sign with a different key than CI.

## Commits by agents

End commit messages with the agent's `Co-Authored-By:` trailer, as earlier commits do. Never add such trailers to commits in a vellum checkout.
