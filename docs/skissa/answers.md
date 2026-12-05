# Answers to the owner's December questions

Recommendations for every `[s]` item in `requests.md`, plus the questions asked in passing. Nothing here is built; the owner picks by number ("do 3, 7"). Each pick goes back into `requests.md` as a `[ ]` item.

## Layers

1. **Row controls (lock, alpha lock, inherit alpha):** yes, one set for the active layer, beside "+" at the top of the list, lit when on. Rows keep thumbnail, name, eye; a small mark stays on a row whose lock or alpha lock is on, so state is still visible at a glance. Eye stays on the left: it lines up in one column and the hand reaches it first; the wasted left space goes by making the eye column as narrow as the icon. "+" without "New layer" text, centered when the panel is narrow. Drop "+ New" from the row menu (the "+" button and its right-click cover it).
2. **Convert to:** keep, but only the useful targets (Paint layer, Group, Filter mask, Transparency mask, Selection), and move it under the row's ⋯. **Alpha into mask** splits a layer's own transparency off into a transparency mask on it (the layer turns opaque, the mask holds the shape: useful to paint behind edges and restore them). **Transparency mask** turns the whole layer into a mask on the layer below. Different jobs; keep both, named "Split transparency into a mask" and "Make a mask of it".
3. **More menu:** Isolate moves to the eye's right-click (it is about seeing), Pin to timeline goes into the timeline panel (only animators need it), Flatten layer becomes "Merge down" on the row's ⋯ and Ctrl+E (done for masks).
4. **Clicking between layers adds one:** keep the gesture but make it deliberate: a gap shows a "+" only after the pointer rests there ~400 ms, and a single click in a gap without that rest just picks the nearer row. Accidents stop, the feature stays.
5. **Blend modes as icons:** yes, one glyph per family (darken, lighten, contrast, compare, color, glow) with the name on hover; the row shows the glyph only, the mode menu shows glyph + name. One look, not a setting with three choices.
6. **CSP-style clipping:** yes as a look, not as a setting: Krita's "clip to the layer below" already exists as inherit alpha on a group; show a clipped layer indented with a hook to the layer it clips to, and Alt+click between two rows clips (as CSP). Data stays Krita's.
7. **Name rules → colors:** yes, small: Settings → Layers → "Color by name" with rows "word → color" (defaults: line/ink → blue, color/flat → green, shadow → purple, light → yellow, sketch → gray). Applied when a layer is made or renamed, never overriding a color picked by hand. Other automations worth the same treatment: a new image's starting layers (Sketch, Lines, Colors) as a template.
8. **Row color as stripe:** one style only: a stripe at the row's start plus a light wash (what tools and brushes use already); the full-row fill goes.
9. **Linear or OKLab blending for layer modes:** worth it for Multiply, Screen, Add, Overlay and the glow modes: done in linear light they match how light and pigment really mix (shadows stay saturated, no muddy midtones). Offer it per layer as a "Linear" switch in the mode menu, default on for new layers in new images only: old files must look the same and upstream Krita reads the mode by name, so it would need new mode ids (`skissa_linear_multiply` etc., read as the sRGB mode upstream). OKLab is right for Hue/Color/Lightness (done) but wrong for Multiply.
10. **Paste into the same layer:** Ctrl+Shift+V pastes into the active layer (as a floating move, Enter to place), Ctrl+V keeps making a new layer.

## Brushes

11. **Renames** (shortest clear name, by what it does): Airbrush soft → Airbrush; Basic-5 Size → Size (kept); Super soft → Haze (kept); Incredibly smooth → Smooth; Fine brush → hidden; Ink-3 Gpen → G-pen; Pencil-2 → Pencil; Blender basic → Blend; Smudge rough → Smudge; Watercolor texture → Watercolor; Charcoal rough → Charcoal; Marker chisel → Marker; Bristles wet → Wet bristles; Eraser hard → Eraser; Eraser soft → Soft eraser. Names stay Krita's in the files; the display name is the fork's (as Haze is now).
12. **G-pen:** Krita's "Ink-3 Gpen" is a pressure-sized round tip with no flow change, very close to CSP's G-pen; CSP's adds a short taper at both ends regardless of pressure and slight velocity thinning. Size is the same tip without those. Worth a "G-pen" preset = Size + 15% start/end taper + speed thinning, if the owner wants that CSP feel.
13. **Mask + texture:** the principled model is two layers of the same thing: a *tip* (the shape of one dab, can rotate with the stroke) and a *grain* (a pattern fixed to the canvas that the paint catches on). Show them as two pictures side by side with one slider between them for how much grain bites, and one picker that searches tips and patterns together. Compatible with Krita: tip = brush tip, grain = texture option; only the editor changes.
14. **MyPaint textured tips:** MyPaint's engine has no image tips or textures, only procedural dabs; texture needs Krita's own engines.
15. **Opacity brushes stacking:** the most natural model is paint with *wetness*: within one stroke, dabs don't stack (Krita's "Build up" vs "Wash": wash caps a stroke at its opacity), and across strokes it mixes as pigment (the fork's Pigment mixing). So: Wash as the default for opacity brushes, Pigment mixing on for paint brushes. Both exist; it is a defaults change.
16. **Thin starts and ends with smoothing:** the cause is smoothing averaging pressure along with position, so the first and last dabs get the low pressure of the pen landing/lifting. Fix: smooth position only, and give pressure its own short (20 ms) smoothing that starts at the first real reading instead of zero; plus a "taper" setting per brush for the deliberate pointed ends line artists want. Principled, predictable, pretty.
17. **Pen rotation jumps:** cheap pens report tilt/rotation noisily. A one-euro filter (smooths slow changes strongly, lets fast turns through) on rotation alone fixes it with no lag felt; worth doing, small.
18. **Replay strokes with other brushes:** feasible (re-stroke already records strokes), hidden in the History panel's ⋯ as "Paint again with…": pick a brush, the strokes since a point are repainted into a new layer. Off unless used; low priority.

## Fill

19. **Principled line-art fill:** the proposal in `requests.md` (cut the flood at its narrowest necks with a distance transform) is the right direction; it needs a failing image from the owner to verify against.
20. **Is the Fill tool needed?** Mostly not: color drops cover filling. Keep the Fill tool only for gradients and patterns into an area; it can live as a variant of Fill on the rail, not a slot of its own.

## Canvas and view

21. **Overview rotation:** yes, rotation by fixed 15° steps from a vertical drag, independent of where the view is; and the wheel over the overview zooms the overview itself (up to 4×, its own center), right-click resets. Predictable, and it doesn't fight the main view.
22. **High zoom blurry, ringing (the halos in the screenshot):** Lanczos3 rings at hard edges and is blurry when magnifying. Past 100% the principled filter is *sharp bilinear*: each image pixel stays a crisp square with only a one-screen-pixel smooth edge between pixels. Below 100% keep Lanczos (or a mipmapped bicubic). This removes both the halos and the blur; it is what the owner asked for.
23. **Drawing outside the canvas:** keep allowing it (moving things in and out is useful), and add "Crop layers to the canvas" (removes everything outside, all layers or the active one) to Image and Find.

## Tools

24. **Shapes and lines as brushes; all tools as brushes:** the groups plan (`groups-plan.md`) already unifies rail, bars and pill as items; tools-as-brushes is its next step: a tool becomes an item with its settings page, sortable, colorable, pinnable, in the same panel as brushes, with tags as the switch. Recommended, but as the groups plan's later step, not a rework now.
25. **Push as a brush:** yes, behind the scenes it stays liquify, but shown as a brush in the brush list with its size and strength, each stroke one undo step committed at once (no "apply").
26. **Right click from intent:** on the canvas, right-click = a radial of what the hand most often needs next: undo, redo, the color under the pointer, the last 5 brushes, eraser toggle, and the selection's actions when one exists. Drag toward an item and release picks it (no aim needed after learning); a tap shows it. Krita's pop-up palette and its ring of tags go.
27. **Shortcuts:** keep Krita's painting keys (B, E, Ctrl+Z, Space, R, M, Tab). Add 1–9 for the first nine effects in Favorites (already numbered in the picker), Shift+E for Fill/drop, Ctrl+Shift+V paste in place. Every rail item already takes a key from its card.
28. **Color tool in the color panel:** yes, the sampler becomes the eyedropper button in the color panel's corner, Alt on canvas stays.
29. **Vector layers:** drawing is slow because each stroke becomes a vector shape re-rendered whole; the fix is to rasterize the shape once into a cache tile. Redesign only if the owner starts using vectors (they said they don't).

## Effects

30. **SDF / Jump Flood:** yes, one effect "Distance" that turns the layer's paint (or selection) into a distance field and then maps it: outline (any width, perfectly even, inside/outside/centered), glow and shadow with true distance falloff, offset/inflate shapes, gradient-map the distance (contour lines, halos, posterized rings), rounded corners, and "fill gaps" (close small gaps by distance) for line art. JFA runs in log2(size) passes on the GPU or threads, fast at any width.

## Time-lapse

31. **FFV1 MKV:** see the time-lapse session's report; lossless and large, only for re-editing, so not worth a place in the menu unless the owner edits time-lapses.

## Look

32. **Darker secondary gray for inner surfaces:** a slight one, yes: rows, wells and the palette grid at the text color's 4% alpha over the panel (not a new color), so it works on every theme and glass.
33. **Antialiasing:** squircles are already analytic; the visible gain is snapping strokes to half pixels on 100% screens and drawing on-canvas handles with GL instead of QPainter. ClearType for icons isn't possible (subpixel rendering needs text glyph hinting and breaks on glass).
34. **Settings with icons and widgets:** yes, where a picture says it better: theme swatches (done), cursor shapes as pictures, pressure curve as a curve, smoothing as a stroke preview. Plain switches stay text; adding icons to every row would add noise, not clarity.
35. **Font:** use Segoe UI Variable (Windows 11's own) at its "text" optical size, grayscale antialiasing (ClearType fringes on glass), weight 450 where the font allows; one setting less to think about.
36. **Interface scale:** yes, a "Size" slider in Settings → Look (80–150%) on top of Windows' scaling; the dev profile turns fractional scaling off, which is why it looks small at 1440p: turn fractional scaling on by default.

## History

37. **Snapshots:** Krita's history snapshots keep a full copy of the image at that step, so you can jump back to it even after the undo steps are gone. Recommended: a snapshot's right-click gets "Save as image…" (writes it as a .kra) and "Open as new image", so a version can be kept before risky changes.

## Smaller questions

38. **Eraser brush:** erasing keeps its own brush, but picking a brush while erasing should make it the eraser's brush (it does); the confusion comes from the per-layer brush memory switching the brush when the layer changes. Recommend: per-layer memory off by default, on as a setting.
39. **Layer operation speed (opacity drags):** the projection is re-merged for the whole layer stack on every change; caching the merged layers above and below the changed one (Krita's "cache below/above" in the walker) makes opacity and mode changes one composite per tile. Worth a performance pass.
40. **Transform preview blurry:** the preview runs at a lower level of detail; after the pointer rests for ~150 ms the full-resolution result should replace it (Krita has it but waits for apply).
41. **Fill with transparency:** the color picker gets an alpha track; fills and drops respect it.
