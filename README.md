# rePly

**A notebook that writes back.** Handwrite a question on reMarkable Paper Pro, tap the toolbar wand, and watch the answer appear as editable black ink.

![rePly: handwritten question, handwritten answer](docs/reply.png)

rePly connects your paper tablet directly to OpenAI or Claude. The desktop app handles USB installation and API settings. Once set up, your tablet uses Wi-Fi; your computer can disconnect.

## What it does

- Answers handwritten questions and solves problems with worked steps.
- Draws answers live using medium Fineliner ink, with readable spacing.
- Renders tables and supported diagrams; continues long answers by scrolling and adding pages.
- Sends when you tap the toolbar wand (there is no zigzag or auto-send).
- Keeps simple answers short and gives explanations when needed.
- Answers web questions with sources (Claude web search) and draws charts and pictures as black-and-white line art.
- Optionally remembers a notebook: background text plus earlier questions and answers (see [notebook context](packaging/vellum/README.md#notebook-context-optional)).
- No gesture animation in this public edition.

## Download and install

Download the ZIP for your computer from [**Releases**](https://github.com/vudh-dev/rePly/releases), extract it, and launch **rePly**. No Python, Node or command-line setup is required for the packaged app.

| Computer | Package |
| --- | --- |
| Mac with Apple silicon | `darwin-arm64.zip` |
| Mac with Intel processor | `darwin-x64.zip` |
| Windows 64-bit | `win32-x64.zip` |
| Linux Intel/AMD 64-bit | `linux-x64.zip` |
| Linux ARM64 | `linux-arm64.zip` |

This is an **unsigned beta**. macOS builds are ad-hoc signed, not notarized; Windows builds are not code-signed. Your OS may require explicit approval to open an app from an unidentified developer. Do not disable system security globally. Linux desktop dependencies vary by distribution.

1. **Back up your notebooks.** Enabling developer mode factory-resets the tablet and removes local data. Confirm your backup is usable first.
2. Follow the [official developer-mode instructions](https://developer.remarkable.com/documentation/developer-mode): Settings → General → Paper Tablet → Software → Advanced → Developer Mode.
3. Connect the tablet directly to your computer with a data-capable USB cable. Keep it awake and connected to Wi-Fi.
4. Find the SSH password in Settings → General → Help → About → Copyrights and Licenses → General Information.
5. Open rePly. Connect with that password and confirm the USB tablet's SSH fingerprint.
6. Select OpenAI or Claude, enter your **own API key**, choose a model, and install. API usage is billed by your provider; a ChatGPT/Claude subscription is separate.
7. When prompted, unlock the tablet and open a notebook to finish firmware indexing. The app may restart the tablet interface and require another unlock.
8. In a disposable notebook, write `What is 7+8?` and tap the wand. The answer should appear as ink.

After a reboot, reconnect USB and click **Start**. This beta deliberately uses a temporary startup override. **Return to previous setup** unloads rePly and restores prior startup settings; it does not erase notebooks.

## This fork: Claude on a local vellum package

This fork (`TheurgicDuke771/rePly`) adds first-class **Claude** support and packages rePly for [vellum](https://github.com/vellum-dev/vellum) as a **local** package. The vellum package, not the desktop app, carries these changes; the desktop app's bundled payload is still the original build.

What changed compared with upstream `4851e8d`:

- **Claude (Anthropic Messages API):** structured answers, streamed ink, web search with citations, effort via `output_config.effort`, and pictures drawn as SVG and rendered on the tablet. Default model `claude-haiku-5-5`, effort `medium`.
- **Wand only:** answers start when you tap the toolbar wand. The zigzag detector, pen monitor and auto-send button were removed. Tap the wand again to cancel; a `!` on the wand means the request failed, and the reason is logged as `[reply] Request failed: ...`.
- **Colour pens and dotted grids:** the page-changed check tolerates colour e-ink settling, and grid specks no longer push the answer to the bottom of the page.
- **Better tables and charts:** long table titles render as body text, chart requests become pictures, and the prompts ask the model to re-derive facts instead of copying earlier mistakes. Search answers contain only what was asked.
- **Per-notebook memory:** every notebook gets its own folder (agent settings, recent questions and answers, page notes). A model sees only the newest `recent_exchanges` (default 20) question and answer pairs and short notes for at most the last `memory_pages` (default 25) pages, and is told this limit. Tap the **book** button in the toolbar to read the current page and the pages before it (never forward) from the notebook's stroke files and write the notes; the view never moves. Typed text and PDF backgrounds are not read. Notes may be out of date. Layout and settings are in `packaging/vellum/README.md`.
- **Configurable pen speed:** `ink_step_px`, `ink_step_us`, `ink_stroke_us` in `config.json`. A Paper Pro wrote cleanly at 6 / 300 / 1500, about 35-55% faster than the defaults (2 / 1000 / 8000).
- **On-device tool:** `reply-config` sets provider, key, model, effort and timezone without a restart.

### Install it with vellum

Prerequisites: a Paper Pro on OS 3.29.x with developer mode and SSH, [vellum](https://github.com/vellum-dev/vellum) installed on the tablet, a backup of your notebooks and an Anthropic **API key from the Console**. Nothing needs to be built on your computer: GitHub Actions builds and signs the package and publishes it under [Releases](https://github.com/TheurgicDuke771/rePly/releases).

1. **Trust the release signing key** (once per tablet; compare it with [`packaging/vellum/reply-ci.rsa.pub`](packaging/vellum/reply-ci.rsa.pub) first):
   ```sh
   ssh root@<tablet-ip> 'wget -qO /home/root/.vellum/etc/apk/keys/reply-ci.rsa.pub https://github.com/TheurgicDuke771/rePly/raw/main/packaging/vellum/reply-ci.rsa.pub'
   ```
2. **Install the latest release:**
   ```sh
   ssh root@<tablet-ip> 'wget -qO- https://github.com/TheurgicDuke771/rePly/releases/latest/download/install-reply.sh | sh'
   ```
   On a first install, then run `reply-config` (provider, API key, model, effort), `/home/root/xovi/rebuild_hashtable` and `/home/root/xovi/start` on the tablet.
3. **Change settings later** with `reply-config --effort low|medium|high`, `--model <id>`, `--show`. To feed the key without shell history: `ssh root@<tablet-ip> 'reply-config --provider anthropic --key-stdin' < /path/to/private/key-file`.
4. **Upgrade:** run the install command from step 2 again (it restarts the UI). After a reboot run `/home/root/xovi/start`; after an OS update run `vellum reenable`.

Details, the release process and notebook memory are in [packaging/vellum/README.md](packaging/vellum/README.md); notes for contributors and coding agents are in [AGENTS.md](AGENTS.md).

Never commit signing keys, API keys, passwords, tablet addresses, `config.json` or built `.apk` files. Estimated running cost with Haiku 5.5 is a fraction of a cent per question (web search adds a per-search fee), so a $10 monthly budget goes a long way; set a spend limit in the Anthropic Console.

## Compatibility

**Paper Pro (Ferrari), firmware 3.29.0.153 or 3.29.1.0 only.** The installer refuses other hardware/firmware because native ink integration depends on internal APIs. Paper Pro Move, reMarkable 1 and 2 are not supported. Do not downgrade firmware to use this beta. Firmware updates can require rebuilding and retesting the integration.

The original tablet pipeline was tested on the author's Paper Pro. The separate public installer and Claude integration need end-to-end beta testing. macOS packaging is checked locally; Windows and Linux packages are cross-built and have not been run on those systems. See [release checks](docs/RELEASE.md).

## Providers

| Capability | OpenAI | Claude |
| --- | --- | --- |
| Read handwritten pages | Yes, with a vision-capable model | Yes, with a vision-capable model |
| Text, tables, supported local diagrams | Yes | Yes |
| Live ink output | Yes | Yes (streamed) |
| Web search | Supported, model permitting | Yes, Anthropic server-side web search tool |
| Pictures | Separate OpenAI image call (raster) | Black-and-white SVG line art drawn by Claude, rendered on the tablet |
| Reasoning effort control | Low / medium / high where supported | Low / medium / high (`output_config.effort`, Claude 4.6+ models) |

The default is Claude with `claude-haiku-5-5` at medium reasoning effort; with OpenAI the default model is `gpt-5-mini`, also at medium effort. Claude web search is capped at 5 searches per question. Model availability depends on your account; you can enter another compatible model ID. The key-check button verifies credentials and looks for the model; it does not prove vision/structured-output compatibility.

This release starts with a generic assistant. It does **not** include the author's personal context, Physics tutor, notebook mappings, lesson history, API keys or wallpaper. Advanced profile/history code remains in the source for contributors but has no setup UI and is not a supported cross-provider feature yet.

## Privacy and safety

The app has no analytics or project-operated server. Requests go from the tablet to the selected provider. Page screenshots can include surrounding handwriting: use a notebook whose contents you are comfortable sending. Keys are sent over SSH and stored in a root-readable configuration file on the tablet, not in the desktop app's settings. They are not encrypted at rest. Developer mode changes the tablet's security protections.

Native ink insertion uses undocumented tablet APIs. Use backups and test in disposable notebooks before using important documents. See [privacy](docs/PRIVACY.md), [recovery](docs/SETUP.md) and [security reporting](SECURITY.md).

## Build and contribute

See [BUILD.md](docs/BUILD.md). Contributions should include a firmware/device version and a reproducible test. Do not attach personal notebook captures, API keys, SSH passwords or unredacted logs to issues.

GPL-3.0-only. Credits and dependency licenses are in [THIRD_PARTY.md](THIRD_PARTY.md). An independent community project, unaffiliated with reMarkable, OpenAI, Anthropic or the owners of the rePly name.
