# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Waiting for the owner's feedback
- Pressure presets, pictures from a browser into References, slow-drag panel snapping and corner resize (Dec 12): the owner will test and report.

## Right-click radial (`KisStudioPenPanel`, `small-systems.md`)
- A second ring (`KisStudioCanvasRing`) was built and removed: the radial already replaces Krita's palette and took the click. What it had that the radial could take as slot kinds, only if wanted: the size by dragging the middle out or in, recent colors as drops, Straighten view, Layer here (the layer painted under the pen, again for the one below).
- [ ] It is one of three things opening under the pen (O1): end as the one place, made of the same items as the rail and bars.

## Keys (`KisKeysPage.cpp`, `small-systems.md` shortcuts)
- [ ] Keys defaults built (commit "Keys and the mouse as the view hand"), NOT yet seen in the app: no digits on Zoom/Rotate (rail wins; F fits and straightens), flow drag S -> Z (S stays squint), Ctrl+wheel zooms, smooth (non-120) wheel deltas pan (Wacom Pan/Scroll, touchpads). Old profiles tidied once at load (`tidyProfiles`, kritarc `[StudioInput] tidied`). Check each in an apart twin; Alt+click stays with the tool system.

## Panels (`layout.md`)
- [ ] Panels jump to unexpected places; snap boxes seem larger or smaller than what is seen; snapping misses where expected. Reproduce by dragging in the app before changing code.

## One tool system: brushes, selection, fill (owner's top priority, Dec 13)
Owner's words, in short: unify every tool that can be unified without losing function or ease. Brushes, selection, fill (and Push, eraser) become one system of "engines", each exposing its own parameters: shown on the top bar now, later perhaps as a widget/UI group. Designed from first principles as if Skissa had it from the start: minimal UI, same working patterns everywhere, nothing new to learn unless necessary; as intuitive and fast as the effects system (in principle).
- Selections feel badly bugged, not working as they should: find and fix first. A selection stroke is drawn with minimal latency and the exact same smoothing as brushes.
- Select everything inside line art (same system as fill).
- Fill doesn't feel right: rough sketchy line art with big gaps feels limited; look for bugs and inconveniences.
- Brush or eraser coloring along the line art without crossing it (or under it: decide from the artist's view; "Stay inside the lines" exists since `8cef671ff8`, check it is that). Selections get the same option, the same system, fast and intuitive; Krita's own along-the-edge selection need not be reused.
- Brush presets stop being the only kind of item: the list becomes more like a shortcut list or a UI group/widget holding brushes, selection, fill and others, rendering brushes' icons or strokes nicely. Tags then matter mostly for brushes: work out how tags fit with no regressions.
- Earlier proposal (owner had not confirmed): the gesture says what, the engine says the result. Tap = the area under the pen (`KisColorDrop`'s area, line art across layers, auto gap); a loop = everything enclosed, gaps closed (Krita's Enclose and Fill; CSP's 隙間無く囲って塗る, https://tips.clip-studio.com/en-us/articles/6283); a scrub = where the pen went. Shift adds, Alt takes away. Straight edges by holding still mid-lasso; rectangle/ellipse as a loop's shape snap; "Select last stroke"; painting the selection with any brush. See also `groups-plan.md` (one item model) and "Tools, fewer and by intent" below.
- [x] Lasso and Push steadied exactly as brush strokes are (`KisStrokeSmoother`); selections follow the line art with the shared Stay inside the lines switch (on the selection bar too); Area select at Auto takes the fill's area. The design is `tools-plan.md`.
- [x] Seen in the app: lasso and Push steadied; Stay inside the lines for the brush and lasso (a loop over most of a shape takes it whole, one spilling past an edge is clipped to it); Area select at Auto takes the fill's area; hatching inside a shape fills with it. Add, subtract, corners by taps and the rectangle work.
- [x] Selection bugs found and fixed: a drag inside a selection on a layer without that paint slid only the outline off the picture (now it moves the layer that is painted there, topmost shown, and picks it); a smoothed lasso stopped where its trailing line was when the pen lifted, and the closing chord cut off the shape's edge (it now finishes along the pen's own path).
- [x] A fast smoothed lasso cut a sliver off the shape near where the loop started and ended: the trailing smoothing cuts inside every curve and the loop's start. On release the lasso settles onto the pen's path smoothed centered (`KisStrokeSmoother::settle`). Seen in the app: a fast r 120 loop around the 105 px circle fills it whole.
- [ ] Push can't move paint past the box around what the layer holds (Krita's liquify grid spans only `transaction.originalRect()`, `KisTransformUtils::resetArgsForMode`). Growing it to the image's bounds made Push do nothing at all (try `KisLiquifyInPlace` and level of detail first). Bend uses the same grid (`resetArgsForMode` LIQUIFY), but its puppet is built on `transaction.originalRect()` and only maps the grid's points (`writeArgs`), so a grown grid costs Bend a map per extra point, not a bigger solve. Nothing in `KisLiquifyInPlace::transform` or `KisLiquifyTransformWorker::runChanges` assumes the grid matches the content; check first whether the earlier try's bounds came out empty (`if (!srcRect.isEmpty())` then leaves no worker, which would do nothing); take the bounds from a transformed node's `paintDevice()->defaultBounds()->bounds()`. Tried again (patch `tool-system-push-eraser.patch` in the tool-system notes): the grid grown to the device's `defaultBounds()->bounds()` (not empty) built, but the first push in the apart twin raised `m_d->paintOp` in `KisLiquifyPaintHelper::endPaint` (an end with no begin), so it was not kept; find why the press never configured the paint op before trying again.
- [x] Lasso line (`3a47172a75`) seen in the app mid-stroke: light over a soft dark edge, readable on black and on the checkerboard. Captures through PrintWindow (full content) show the canvas's overlays.
- [ ] Selection edge (`9fd381d2d7`): the plain dashes came from the apart profile, which had `StudioSelectionSoft=false` (switched off by an earlier test; nothing writes it unasked). With it on, see the edge in the app.
- [ ] Still to check: latency of a long lasso on a big image.
- [ ] One list of items (`tools-plan.md`, step 2): engine items in the brush list, kept per tag in `StudioTagItems`.
- [ ] One simple selection bar with every option (modes, Grow, Soft, Follow edges, Deselect, Invert, similar color's threshold).
- [ ] Handles to reshape a selection (grow/soft handles exist: `KisStudioSelectionHandles`); "Snap to edges" on any selection (Follow edges' step finder over a whole outline).
- [ ] Panel corrections for a drop's guesses (owner to pick): which layer it painted (seen / active / new), what stops it (lines / colors); reading only line layers when lines are split over groups; recolor keeping painted shading.
- Closing gaps by hand should need nothing special (switch to a brush and back); build nothing for it unless that turns out hard.

## Brushes
- Later (owner): chain and frill brushes, a paint op bending the tip image along the smoothed path, width by pressure, no gaps at curves; only if it works as CSP's does, with a minimal UI.
- [ ] CSP brush (.sut) import, tips only (approved): SQLite holding tip PNGs, brought in as Krita brush tips. The owner likes CSP's Real G-Pen: its tip is a good first test.
- [ ] Check that pushed areas stay sharp. (Push in the brush list is the one list of items above; no special row.)
- Owner's answers (Dec 13): masks and textures more intuitive (Krita-compatible) after the one tool system; one brush editor, settings as on-canvas widgets; smooth pressure and jumpy pen rotation are decision 3. Dropped: G-Pen comparison, opacity stacking (fine as is), textured MyPaint tips (if ever, rework the brush system on principle instead), replaying strokes with other brushes.
- Skipped for now: editable vector strokes (a stroke layer kept as data: vector eraser, width by brushing, re-brushing).

## Canvas speed (wanted, principled)
- [ ] Transform's preview turns full quality once it rests (Krita's LoD strokes run full size only at the end): the whole image is in LoD for the stroke (`InplaceTransformStrokeStrategy`, `forceLodMode || slow` in `kis_tool_transform.cc`), so a sharp rest needs the LoD0 jobs run mid-stroke and the canvas switched back; a big engine change, not started.
- [ ] Everything at the display's full refresh rate: find what caps frames (compressors, timers, the canvas update path). Already at the screen's rate: the canvas compressor (`detectFpsLimit`), freehand updates, the animation driver, the pacer; fixed 16–30 ms ticks moved to `KisFrameRate::frameMs()` (5b4d9454be). Left: measure with `KRITA_DEV_FRAMELOG` and vblank counting (a stroke, a pan, a panel glide) to find any cap still there; warp and mesh transform recalc every 40 ms (`kis_warp_transform_strategy.cpp`, tool-system's area).

## Timeline (`KisStudioTimeline`)
- [ ] Functional and intuitive (the owner has no opinion on details): glass for the strip under the canvas (it is a dock beside the canvas, not over it: glass needs it floated over the canvas). Its height following the rows is built, not yet seen with an animated image.

## Tools, fewer and by intent (opinion for later; owner to pick)
Five intents, one tool each; the rest become settings, gestures or results:
1. Draw: one Brush. Eraser stays a mode of any brush. Hold the pen still at a stroke's end to straighten it, with a shape snap (ellipse, rectangle), so Line and most of Shapes go. Dyna, Multibrush, Calligraphy become brush settings (smoothing kind; symmetry a view switch). Curve stays ("draw, then bend").
2. Areas: the one system above; Gradient is a fill whose drag sets its direction.
3. Reshape: Move with handles on the picture (corners for perspective, an edge pulled to bend, a double click for a grid) plus Push; perspective, warp, cage, mesh, Liquify as modes go; crop is Move on the canvas's edges.
4. Text: as it is.
5. Look: sampling is a hold on any tool; zoom, pan, turn are gestures; Measure a guide that shows its length; assistants and guides one Guides with snapping.
Rail: Brush, Select/Fill, Move, Push, Text, plus what the artist pins. Smart patch becomes an effect brush. Removed tools stay reachable through Find.
Still open with the owner: blend modes found and tried by intent (a better way than a list, for quick experimenting: design first); palette with pinned colors (the owner is unsure how it differs from now: show first); one brush sorting (explain first). Held: shader effects so well made a few lines recreate any Skissa effect (design first, with the owner).

## Owner's decisions, Dec 13 (do in this order of value; each only if it stays principled)
1. **One thing under the pen:** the radial, Rings and the pen popup become one ring of items (the same items as the rail and bars); each ring is bound to a button or key (held: fling and let go; tapped: stays open); a brush's settings are its item's card on right click. The aim: anything the artist does often, reached without moving the brush. Go ahead if it is clearly the most efficient design.
2. **What a brush remembers:** tip, size, opacity, smoothing, pressure curve, Stay inside the lines; nothing else holds brush state (no brush per layer, no Push size of its own, no eraser memory: the eraser is a switch on the current brush with one eraser size). Changes stay until reset (right click on the item). Approved.
3. **Pressure:** two curves, physically meant: the pen curve in Settings (hand and tablet: force to intent, with the presets) and each brush's curve (intent to look). Smooth pressure stops being its own setting: one adaptive filter in time (1€: smooths little changes, lets quick deliberate ones through, started at the first sample so strokes don't start thin) for position, pressure, rotation and tilt, each with its own constants. It must hold at every stroke speed and stay mathematically simple. Approved. It must be perfect: record real pen strokes (pressure and time) and compare the current smoothing with the new filter offline (lag, noise, thin starts and ends, at slow and fast speeds); ship only if clearly better, else leave the brush's feel as it is.
4. **Modes earn gestures:** Transform corner = scale, Ctrl+corner = perspective, Alt+edge = bend; cage and mesh go; Liquify is Push. Push: Alt restores (Alt takes away everywhere), Restore shape merges into it, Push sideways goes. Approved.
5. **Any command on any input:** nearly every shortcut assignable to anything: keys, mouse buttons, pen buttons, even MIDI. Find the few that can't be and make them so.
6. **Tool bars as groups of items** (ends `KisStudioToolStrip::tuck`): only with no downsides or regressions.
7. **A color drop's guesses** (which layer, what stops it, recolor keeping shading): only principled rules, no arbitrary guesses; else keep fill simple to understand.
8. **Tools by intent** (the five above): approved, in steps with the one tool system.
9. **.sut import, tips only:** approved. Chain and frill brushes: later. One picker for tips and patterns: no.
10. **One snap reach** everywhere (about 3 mm on the physical screen) and "aiming" as one measured slow speed for panels and handles: approved.
11. **Overview rotation:** smooth, with a gentle catch at right angles (not fixed steps).
12. **The mouse is the view hand:** built (`PenOnlyPaints`, Settings > Pen > Mouse; small-systems.md shortcuts), partly tested. Seen in an apart twin: the switch shows and turns on; with it on a mouse left drag no longer paints. Not working yet when tested: the left drag did not pan, because the apart profile's Pan mouse entry was missing after the toggle (Rotate's was there; `ensureMouseBindings` now adds each missing one: rebuild and recheck, and find what dropped it, maybe the Keys page's `storeHolds` on leaving Settings); the right drag opened the radial (fixed after: `KisStudioPenPanel::eventFilter` lets the real mouse through; rebuild and check right drag turns/zooms and a right tap undoes). Still to check: the pen paints with the switch on (`path.ps1`), a pen press while the mouse pans, clicks on panels, recording a mouse button on the Keys page.
13. **Possible bug, to reproduce:** a Shape effect seemed to stay applied after Escape when layer styles were opened next (around `408e9e2349`). Suspects: `KisStudioEffectOverlay::reject` (editing an existing mask restores via `setEdited`, else cancels the stroke) and `setShownInstead` left on the GL textures.
14. **Panels jump to unexpected places** (see Panels above): reproduce by dragging in the app first.

## Layers and look (owner's answers, Dec 13; careful with tokens)
- [ ] Transform's sharp preview at rest is wanted (Canvas speed above), done carefully with tokens.
- [ ] The wheel zooms the overview itself.
- [ ] Icons and widgets instead of text in Settings where a picture says it better; shortcuts for common effects (comes with decision 5); a careful rounded-corner and antialiasing sweep once the big changes land. Dropped: blend modes as icons, CSP-style clipping, OKLab Multiply, a darker inner gray (the owner asks for UI redesigns when wanted).

## Phone (later, owner's call; 1 and 6 suggested)
1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen; 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

## Dropped until they recur
- Effects crash with a similar-color selection active (not reproduced; jobs now log `A job threw …` in the usage log if it happens).
