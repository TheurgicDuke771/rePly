# Changelog

Tablet package releases of this fork are named `<pkgver>-r<pkgrel>`. The 0.1.0_beta1 releases (r3 to r24) are described one by one in [packaging/vellum/README.md](packaging/vellum/README.md#version-history).

## Tablet 0.1.0_beta2-r5 (2026-12-25)

- **Missing first letter:** the first stroke of an answer could be lost (the "I" of "I can't"). The pen now hovers over the starting point for 0.15 s before the first stroke of each block of writing.

## Tablet 0.1.0_beta2-r4 (2026-12-25)

- **Same context for every step:** web searches and Claude pictures now get what a normal answer gets: the notebook's background, page notes, recent exchanges, the page image and the question as written. Before, a search saw only a rewritten question, so it could not follow "what you said above". OpenAI's image generator still takes only a text prompt.
- **Fewer forced searches:** words like "currently" or "this week" in a question about your own work no longer replace the model's answer with a web search. Public facts (news, weather, prices, officeholders, short questions about the latest something) are still searched.
- **History matches the page:** the model is shown each past question with the answer you saw, not a draft that was replaced by a search.
- **Full history with Claude:** all `recent_exchanges` are sent; a limit of 40 messages used to drop the older ones. If the page notes are too long, the oldest are left out instead of the newest.
- Several unanswered questions on one page are all answered, in order.
- The log says what each step was given: `Context for the web search: 20 exchanges, notes on 25 pages, background`.

## Tablet 0.1.0_beta2-r3 (2026-12-25)

- **Failures are logged as `ERROR`:** API errors, failed requests, failed notebook memory and failed hardware or firmware checks were logged as `WARN`. `WARN` now marks details that do not end a request by themselves, and a request you cancel is logged as `INFO`.

## Tablet 0.1.0_beta2-r2 (2026-12-25)

- **Smoother letters:** beta2-r1 reduced each stroke to a few points joined by straight lines, which gave round letters visible corners. Strokes are now smoothed and followed with evenly spaced points, including short pieces such as the tail of a "g". Dots and bullets are unchanged. The estimated writing time stays about the same as in beta2-r1. New default: `ink_step_px` 2 (was 4).

## Tablet 0.1.0_beta2-r1 (2026-12-25)

- **Faster writing:** a stroke is reduced to the points that define its shape (within 0.35 px) instead of one pen report per pixel, and the default pauses are shorter. The estimated writing time of a 4500-character answer drops from about 216 s to 58 s. New defaults: `ink_step_px` 4, `ink_step_us` 600, `ink_stroke_us` 1500; values set in `config.json` still apply.

Main changes since the first beta, all released during 0.1.0_beta1:

- Claude support: web search, streaming ink and pictures drawn as SVG.
- Memory per notebook, built from the notebook's own stroke files with the book button.
- Answers start only from the wand; automatic sending is gone.
- Kalam Light answer font at about 12 pt, with a thin pen and adjustable width.
- Long answers are written in sections, up to 32000 px (about 15 screens).
- Log files kept on the tablet for `log_days` days, with the provider's explanation for failed requests.
- Packages are built, signed and released by GitHub Actions.

## 0.1.0-beta.1

Initial public edition: USB desktop setup, isolated tablet runtime, OpenAI and Claude adapters, zigzag trigger, live ink, tables/diagrams and page continuation. Removes the gesture animation and all private profiles. Includes firmware guards, pinned dependency downloads and return-to-previous-setup control. Cross-platform packages require platform beta testing.
