# Branding: the icon and the logo

The user asked (2026-10-14) for an application icon and logo: "Black background with a capital 'V'
is a good starting point. It should look slick and professional. Using a license-suitable
typeface." Three directions were drafted (a prism, a screen and a plain letter). The user chose the
prism, then, asking whether it was too similar to other companies' marks, chose to redraw it as a
**V in a display case** (below).

## The design

- **The icon:** a black rounded tile (corner radius 22.5% of its width), lit faintly from above, with
  a hairline rim (#3C465C).
- **The V:** a bold geometric V like a piece of glass in a display case, which is what a vitrine is:
  - one shape, cool white (#ECF2FF) fading to blue (#6086F5);
  - a glint of light across both arms, from upper left to lower right;
  - it stands on a thin glass shelf in the UI's blue (#5B8CFF), its top edge catching the light,
    which faintly reflects the V;
  - a soft blue glow.

  The V is **drawn, not set in a font**, so it stays crisp at every size and owes nothing to a
  typeface. It reads down to 16 px.
- **The logo:** the icon, then **VITRINE** in Inter Display Bold, widely tracked, white on black. In
  the GUI's launcher it's live text (the same font, `letter-spacing`) beside the icon.

The colours are the UI's own (theme.rcss), so the icon, the logo and the program match.

**Distinctiveness.** The first choice, a "prism" V split into a light face and a blue face, was too
close to other two-tone V marks: Vuetify's (two blues) and, less so, Vue.js's (green and navy). The
user asked whether it was too similar to other companies' marks, and it was redrawn as the display
case: one colour family, the glint, and the shelf with its reflection. **Before any public release,
check it properly:** search the EUIPO and USPTO trademark databases (classes 9 and 42), and run a
reverse image search.

## The typeface

The only type is the wordmark, in **Inter Display Bold**, from Inter 4.1, already vendored in
`ui/fonts/inter/` under the **SIL Open Font License 1.1** (THIRD-PARTY-NOTICES.md). The OFL lets a
font be used to make artwork such as a logo; the images aren't the font and carry no obligation of
their own. Nothing new is brought in.

## The files

`tools/branding/make_branding.py` draws them all (Pillow; run it after changing the design):

| File | What it is |
|---|---|
| `branding/vitrine-icon.png` | the icon, 1024 px |
| `branding/vitrine-logo.png` | the logo: the icon and the wordmark, 256 px tall, on black |
| `branding/vitrine.ico` | the Windows icon, 16 to 256 px, each size drawn on its own |
| `ui/vitrine-icon.png` | the icon, 256 px: the window's icon, and the launcher's logo |
| `branding/vitrine.desktop` | the Linux desktop entry |

Where they're used:
- **Windows:** `src/frontend/vitrine.rc` and `src/cli/vitrine.rc` put the `.ico` in both programs, so
  Explorer and the taskbar show it.
- **Every platform:** the GUI sets the window's icon from `ui/vitrine-icon.png` (`SDL_SetWindowIcon`).
- **Linux:** the package installs `share/applications/vitrine.desktop` and
  `share/icons/hicolor/{256x256,1024x1024}/apps/vitrine.png`.

The artwork is Vitrine's own, under the project's licence (GPL-3.0-or-later).
