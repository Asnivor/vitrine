# Branding: the icon and the logo

The user asked (2026-10-14) for an application icon and logo: "Black background with a capital 'V'
is a good starting point. It should look slick and professional. Using a license-suitable
typeface." Three directions were drafted (a prism, a screen and a plain letter). The user chose the
prism, then, asking whether it was too similar to other companies' marks, chose to redraw it as a
**V in a display case** (below).

## The design (since 2026-12-14)

The user replaced the drawn design with a new **logomark** (`branding/vitrine-logomark.png`, a generated
image the user supplied), to be used everywhere:

- **The icon:** a dark glass tile with rounded corners and a bright rim, holding a **faceted glass V** in
  cyan and blue with violet highlights, standing on a glowing shelf that reflects it: still a V in a
  display case, which is what a vitrine is.
- **The logo:** the tile, then **VITRINE** in bold white capitals, widely tracked, and **MULTI-SYSTEM
  EMULATOR** in blue beneath, on black.

The icons are made from **the tile alone**, cut from the logomark: everything outside its rounded rim is
made transparent (a flood fill of the black from the corners, so the corner shape is the artwork's own),
and each size is resampled from the full-size tile, the small ones (48 px and under) sharpened a little.
It reads down to 16 px.

**Distinctiveness.** Before any public release, check the mark properly: search the EUIPO and USPTO
trademark databases (classes 9 and 42), and run a reverse image search.

The first design (2026-10-14 to 2026-12-14) was drawn by `tools/branding/make_branding.py` itself: a flat
V in cool white and blue on a black tile, with the wordmark set in Inter Display Bold. It is in the git
history.

## The files

`tools/branding/make_branding.py` makes them all from the logomark (Pillow; run it after replacing it):

| File | What it is |
|---|---|
| `branding/vitrine-logomark.png` | the source: the logomark as supplied, 3774 x 1076 |
| `branding/vitrine-icon.png` | the icon (the tile alone), 1024 px, transparent corners |
| `branding/vitrine-media-icon.png`, `.ico` | vitrine-media's icon: the same tile with a glass floppy disk on the shelf, drawn by the script |
| `branding/vitrine-logo.png` | the logo: the whole logomark, 538 px tall, on black |
| `branding/vitrine.ico` | the Windows icon, 16 to 256 px, each resampled from the full-size tile |
| `ui/vitrine-icon.png` | the icon, 256 px: the window's icon, and the launcher's logo |
| `branding/vitrine.desktop` | the Linux desktop entry |

Where they're used:
- **Windows:** `src/frontend/vitrine.rc` and `src/cli/vitrine.rc` put the `.ico` in both programs, so
  Explorer and the taskbar show it.
- **Every platform:** the GUI sets the window's icon from `ui/vitrine-icon.png` (`SDL_SetWindowIcon`).
- **Linux:** the package installs `share/applications/vitrine.desktop` and
  `share/icons/hicolor/{256x256,1024x1024}/apps/vitrine.png`.

The artwork is Vitrine's own, under the project's licence (GPL-3.0-or-later).
