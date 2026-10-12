# UI spike: RmlUi on SDL_GPU

**Date:** 2026-10-12 · **Plan reference:** §9.1, phase 2 · **Status:** spike done; RmlUi
recommended. Awaiting the user's look-and-feel verdict.

## Question

Can RmlUi, rendered in-window through SDL_GPU over a running core, deliver a polished, designed UI
for the launcher and in-game menus? Is it practical to build?

## What was built

| Area | Contents |
|---|---|
| `src/frontend/` | `App` (window, SDL_GPU device, main loop, spike pacing, spike keymap), `Presenter` (upload + scaled blit of the core framebuffer), `Ui` (RmlUi context, data models, documents) |
| `ui/` | `theme.rcss` (dark theme, Inter, accent `#5b8cff`), `launcher.rml` (system cards from the core registry, plus two "coming soon" placeholders), `overlay.rml` (pause menu with an entrance animation), `hud.rml` (fading "Esc menu" toast) |
| `external/rmlui_sdl_gpu/` | RmlUi 6.3's own SDL3 platform layer and SDL_GPU renderer, vendored (MIT) |
| Dev options | `vitrine --core <id> [--pause-at <frame>]`, for driving the GUI into a state without input (used for screenshots) |

## Findings

1. **It works, and RmlUi ships an official SDL_GPU renderer** (`RmlUi_Renderer_SDL_GPU`, with
   precompiled SPIR-V, DXIL and MSL shaders). We did not have to write a render interface, which
   was the plan's main risk for RmlUi. It runs on Direct3D 12 on this machine.
2. **The look is good.** Inter at several weights renders crisply. Supported and verified:
   - rounded corners
   - translucency
   - a vertical gradient background
   - hover and focus transitions
   - keyframe animation
   - flexbox layout
   - `dp` units for DPI scaling
   - data binding from C++ (the launcher cards come from the core registry)
3. **Keyboard and gamepad-style navigation is built in.** Use `nav` / `tab-index: auto` in RCSS;
   Enter and Space click the focused element.
4. **Limitation: the stock SDL_GPU renderer has none of RmlUi 6's advanced effects.** There are
   no shader gradients (`linear-gradient` and similar), no `box-shadow`, no `filter` (blur,
   drop-shadow) and no render layers or masks. The spike avoids them. Options, roughly in order of
   value:
   - **Frosted glass behind the overlay:** do it in *our* presenter (blur and dim the emulator image
     while paused) rather than in RmlUi. It needs our own shader pipeline, which the filter chain
     needs anyway.
   - **Shader gradients:** add `CompileShader`/`RenderShader` to our copy of the renderer. This is
     small.
   - **Box shadows and filters:** add render layers to our copy of the renderer, porting from
     RmlUi's GL3 renderer. This is larger. Only worth doing if the design calls for it.
5. **CSS semantics apply.** An absolutely positioned element paints above in-flow siblings.
   The pause scrim initially covered the panel; the fix was `position: relative` on the panel.
6. **Cost.** The GUI dependencies (SDL3, SDL3_image, RmlUi, FreeType, libpng) build once through
   vcpkg in a few minutes. The debug `vitrine.exe` is about 17 MB.

## Follow-up (done after the spike, 2026-10-12)

The rest of phase 2 was built on this foundation:

| Area | What was built |
|---|---|
| Audio | Ported BizHawk's dynamic rate control, plus an SDL3 audio stream. |
| Pacing | Pause, frame advance, and 4x fast-forward with frame skip. |
| Input | Binding grammar, the input chain, hotkeys and `config.json`. |
| Settings | A settings screen generated from the schemas, with click-to-rebind. |
| Rendering | Our own shader pipeline: sharp-bilinear scaling, and frosted menus that blur the paused game. This was finding 4's first option. |
| OSD | Notifications and an optional FPS / frame counter readout. |

**Still open:**
- **Linux GUI build.** WSL needs SDL's X11/Wayland development packages. Linux is built headless for
  now (`-DVITRINE_BUILD_GUI=OFF -DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON
  -DVCPKG_MANIFEST_FEATURES=tests`).
- **Firmware manager UI.** No core needs firmware yet. Build it with the first core that does.

## Recommendation

**Adopt RmlUi for the shell, as planned (D2).** The base renderer already gives a clean, modern
look. Background blur belongs in our own presenter, and the RmlUi extras (gradients first) can be
added to our vendored renderer when the design needs them.
