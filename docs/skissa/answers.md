# Decisions on the owner's December questions

The owner picked from the recommendations and left the rest to us. Each line is the decision. **Do** items are work to build (most important first within an area); **No** and **Later** are settled and need no more asking. Build each with the standing ask: minimal, principled, no regressions, Krita-compatible.

## Layers
1. **Do:** lock, alpha lock and inherit alpha as one set beside "+" for the active layer. A small mark stays on a row whose lock is on. The eye column is as narrow as the icon. "+" has no text and is centered when narrow. "+ New" leaves the row menu.
2. **Do:** Convert to moves under the row's ⋯, with only Paint layer, Group, Filter mask, Transparency mask and Selection. The two names become "Split transparency into a mask" and "Make a mask of it".
3. **Do:** Isolate goes to the eye's right-click. Pin to timeline goes into the timeline. Flatten becomes Merge down on ⋯ and Ctrl+E.
4. **Do:** a gap shows "+" only after a ~400 ms rest. A quick click there picks the nearer row.
5. **No:** blend-mode glyphs. Twenty-odd modes don't read as pictures. The readable text (done) stays.
6. **No:** CSP clipping view for now. Inherit alpha covers it.
7. **Do:** Settings → Layers → Color by name (word → color). It applies on make or rename and never overrides a hand-picked color.
8. **Do:** one row-color style, a stripe plus a light wash.
9. **Do, narrowly:** a "Linear" switch in the mode menu for Multiply, Screen, Add, Overlay and glow. It is offered only when the image is not already linear; in a linear image nothing changes and nothing is shown. New mode ids read as the plain mode upstream. The default color space of new images stays as it is (a change would alter how every brush blends).
10. **Do:** Ctrl+Shift+V pastes into the active layer as a floating move. Ctrl+V is unchanged.

## Brushes
11. **Do:** the display renames (Airbrush, Smooth, G-pen, Pencil, Blend, Smudge, Watercolor, Charcoal, Marker, Wet bristles, Eraser, Soft eraser). Files keep Krita's names.
12. **No** new G-pen preset; the rename covers it.
13. **Do, the safe part only:** one picker that searches tips and patterns together. The two-picture editor waits until it feels right.
14. Answered: MyPaint has no textures. Nothing to build.
15. **No** default changes; presets aren't changed by loading. Wash and Pigment mixing stay one click away.
16. **Do, as a bug fix with no new setting:** pressure smoothing stays. It starts from the pen's first real reading instead of zero, and the last dabs keep the last real pressure, so starts and ends are no thinner than drawn. No taper setting.
17. **Do, with no new setting:** a one-euro filter on rotation alone, tuned for no visible lag.
18. **Later,** and only if it adds no UI and stores nothing new.

## Fill
19. **Later:** neck cutting, once the owner sends a failing image.
20. **No change:** the Fill tool stays. Letting drops carry patterns and gradients is the better path; it is a later item.

## Canvas and view
21. **Do:** the overview rotates in 15° steps by a vertical drag. Its wheel zooms the overview itself, and right-click resets it.
22. **Do:** sharp bilinear above 100%: crisp pixel squares with a one-screen-pixel soft edge, which keeps line art smooth and pixel art exact. Lanczos below 100%. Check on the owner's halo image before and after.
23. **Do:** "Crop layers to the canvas" in Image and Find.

## Tools
24. **Later:** tools as items, the groups plan's later step.
25. **Do:** Push as a brush in the brush list. Each stroke is one undo step, with no apply.
26. **Do:** the right-click radial: undo, redo, the color under the pointer, recent brushes, eraser, and selection actions when there is a selection. Every slot can be swapped by right-clicking it, with a reset. Press-drag-release picks; a tap shows it. Krita's pop-up palette goes.
27. **Do:** 1–9 for the first nine favourite effects, Shift+E for fill/drop, Ctrl+Shift+V.
28. **Do:** the eyedropper button in the color panel's corner, as an action that takes a shortcut. Alt on the canvas stays.
29. **Later or never:** vectors.

## Effects
30. **Do:** one standalone "Distance" effect. It maps the paint's distance field through width, falloff and a color ramp, which gives outlines (inside, outside or centered), glow, shadow, offset and contour rings. It duplicates nothing that layer styles already do well. It uses JFA.

## Look
32. **Try:** inner surfaces at 4% text alpha. It stays only if captures show it reads better on every theme.
33. **Do, clear wins only:** on-canvas handles drawn on half pixels and with GL. ClearType can't work on glass: subpixel AA needs an opaque background of known color to tint the fringes against, and Qt turns it off on translucent windows.
34. **Do:** pictures where a picture says it better: cursor shapes, the pressure curve, the smoothing preview.
35. **Do:** Segoe UI Variable Text with grayscale antialiasing.
36. **Do:** a Size slider in Settings → Look, with fractional scaling on. Snap to whole device pixels so nothing blurs.

## History and the rest
37. **Do:** a snapshot's right-click offers Save as image… (.kra) and Open as new image.
38. **Do:** the per-layer brush memory is off by default and on in Settings.
39. **Later:** cache the layers above and below during opacity and mode drags (a performance pass).
40. **Do:** while transforming, the full-quality result is computed in the background as soon as the pointer rests and replaces the preview when ready. Dragging stays on the fast preview.
41. **Do:** an alpha track in the color picker, hidden unless turned on in Settings (as with the gradient). Fills and drops respect it.
