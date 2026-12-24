# Attribution

- `src/inserter.inc` derives from [Zen-Ink/xovi-content-inserter](https://github.com/Zen-Ink/xovi-content-inserter), commit `309519ddeaa1b279fd60fcfec31cf89e553df844`, copyright © 2026 NFJ / Nuanfengjia, GPL-3.0-only. Changes: removed constructor diagnostics, limited exported API, added cancellation/page identity guard before each ink run. Original upstream native insertion code remains in the source but is not exported by this plugin.
- The DocumentView QMD selector comes from [rmitchellscott/xovi-qmd-extensions](https://github.com/rmitchellscott/xovi-qmd-extensions), `3.27/penLayerMemory.qmd`, copyright Mitchell Scott, GPL-3.0-only. The inserted control is new.
- The answer font, Kalam Light (`Kalam-Light.ttf`, copyright © 2014 Indian Type Foundry), comes unmodified from [Google Fonts / Kalam](https://github.com/google/fonts/tree/main/ofl/kalam) under SIL Open Font License 1.1. The vellum package downloads it and its `OFL.txt` from a pinned google/fonts commit and installs the licence as `Kalam-OFL.txt`.
- `fonts/Caveat.ttf` comes from [Google Fonts / Caveat](https://github.com/google/fonts/tree/main/ofl/caveat), under SIL Open Font License 1.1; see `fonts/OFL.txt`. It is upstream's answer font and is now used only by the host tests.
- XOVI generated glue is produced by [asivery/xovi](https://github.com/asivery/xovi) commit `2b99649f5e4fd6288be7792a8570bd16418adb70`.
- Runtime dependency [rm-shot](https://github.com/rmitchellscott/rm-shot), GPL-3.0, downloaded separately by the installer from a checksum-pinned upstream release.

New code in this project is GPL-3.0-only. The bundled LICENSE retains the upstream attribution and full license text.


- DejaVu Sans Mono: bundled for code rendering under the Bitstream Vera font license; see `fonts/DejaVu-LICENSE.txt`.

- The legacy `tablet/icons/chatgpt.svg` asset is the OpenAI knot icon from Simple Icons 11.15.0, CC0-1.0: https://github.com/simple-icons/simple-icons/tree/11.15.0 . Brand trademarks remain with their owners.
