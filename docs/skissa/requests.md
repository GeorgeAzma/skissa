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
- [ ] Push's ⋯ menu without Push sideways and Restore shape (decision 4) and the brush kinds as ordinary folded tags (`makeKindTags` in `KisBrushListArranger`, `StudioKindTags`): built and syntax-checked, never seen in the app; patch `tool-system-tags-menu.patch` in the tool-system notes (`git apply` it). Test: Push's ⋯ menu; the tag list's fold holds Blend, Ink… with their brushes, an existing tag of the same name untouched. The apart profile's resources are in `%APPDATA%\qttest\Skissa dev apart` (read through WMI; the copy in the last test found no `tags` table, so check the path).
- [ ] Alt restores with Push (`KisLiquifyTransformStrategy::beginPrimaryAction`): check with a real keyboard.
- [ ] Selection edge (`9fd381d2d7`): the plain dashes came from the apart profile, which had `StudioSelectionSoft=false` (switched off by an earlier test; nothing writes it unasked). With it on, see the edge in the app. Still not seen: `pw.ps1`'s crop broke (PIL read the window size wrong); crop the saved PrintWindow bitmap with explicit sizes.
- [ ] Still to check: latency of a long lasso on a big image.
- [ ] One list of items (`tools-plan.md`, step 2): engine items in the brush list, kept per tag in `StudioTagItems`. Not started. Suggested shape, so the resource model stays upstream's: a row of item tiles at the top of the list for the shown tag (a strip inside `KisResourceItemListView`'s viewport, laid like `KisStudioChips`), filled by drops of `KisStudioShortcuts::itemMimeType()` keys in `KisBrushListArranger`'s drop handler (it already takes `brush:` keys), dragged out to remove; click runs the item, right click its card (`KisStudioItemCard`). Decision 6 (tool bars as item groups) waits for this and `groups-plan.md`.
- [ ] One simple selection bar with every option (modes, Grow, Soft, Follow edges, Deselect, Invert, similar color's threshold).
- [ ] Handles to reshape a selection (grow/soft handles exist: `KisStudioSelectionHandles`); "Snap to edges" on any selection (Follow edges' step finder over a whole outline).
- [ ] Panel corrections for a drop's guesses (owner to pick): which layer it painted (seen / active / new), what stops it (lines / colors); reading only line layers when lines are split over groups; recolor keeping painted shading.
- Closing gaps by hand should need nothing special (switch to a brush and back); build nothing for it unless that turns out hard.

## Brushes
- Later (owner): chain and frill brushes, a paint op bending the tip image along the smoothed path, width by pressure, no gaps at curves; only if it works as CSP's does, with a minimal UI.
- [ ] CSP brush (.sut) import, tips only (approved): SQLite holding tip PNGs, brought in as Krita brush tips. The owner likes CSP's Real G-Pen: its tip is a good first test. Waits for the owner to export Real G-Pen from CSP (the installed tip file is encrypted).
- [ ] Check that pushed areas stay sharp. (Push in the brush list is the one list of items above; no special row.)
- Owner's answers (Dec 13): masks and textures more intuitive (Krita-compatible) after the one tool system; one brush editor, settings as on-canvas widgets; smooth pressure and jumpy pen rotation are decision 3. Dropped: G-Pen comparison, opacity stacking (fine as is), textured MyPaint tips (if ever, rework the brush system on principle instead), replaying strokes with other brushes.
- Skipped for now: editable vector strokes (a stroke layer kept as data: vector eraser, width by brushing, re-brushing).

## Canvas speed (wanted, principled)
- [ ] Transform's preview turns full quality once it rests (Krita's LoD strokes run full size only at the end): the whole image is in LoD for the stroke (`InplaceTransformStrokeStrategy`, `forceLodMode || slow` in `kis_tool_transform.cc`), so a sharp rest needs the LoD0 jobs run mid-stroke and the canvas switched back; a big engine change, not started.
- [ ] Everything at the display's full refresh rate: find what caps frames (compressors, timers, the canvas update path). Already at the screen's rate: the canvas compressor (`detectFpsLimit`), freehand updates, the animation driver, the pacer; fixed 16–30 ms ticks moved to `KisFrameRate::frameMs()` (5b4d9454be). Measured (Dec 13, 240 Hz screen, 480 Hz scripted pen, `fps.py`/`vblank.py` in the shared notes' session scratchpad): a stroke drew 158 canvas frames a second, a pan 113, the pan exactly every other refresh. Cause found: `KisCanvas2::slotDoCanvasUpdate` skips an update while the last frame's GPU fence (`isBusy`) is unsignaled and retries on the 4 ms compressor, missing the next refresh. Patch in the shared notes folder (`canvas-frame-rate.patch`, not committed): with the pacer, skip the fence check (`KisUpdatePacer::paces()`) and let the upload compressor (`frameRenderStartCompressor`) tick at half a refresh. Measured once on a quiet machine: pan 113 → 173; later runs ran during another session's build and are not comparable, so measure again with no build running (check no clang processes) before committing. Tried and worse: passing canvas updates straight past `canvasUpdateCompressor` (pan fell to ~110: more canvas frames landed in a frame with the overview's repaint, and Qt then repaints every panel over the canvas). What is still left: those whole-panel repaints in canvas frames during a pan (rail and brush grid, up to 20–70 ms) whenever another widget (the overview's view box) is dirty in the canvas's frame; the stroke's missing frames (~30% of refreshes get no new dabs). Warp and mesh transform recalc every 40 ms (`kis_warp_transform_strategy.cpp`, tool-system's area).

## Timeline (`KisStudioTimeline`)
- [ ] Glass strip built (11f1075281) and seen with an animated image: panels and the zoom pill sit above it. Not yet checked: dragging its top edge, a flat tool rail at the bottom edge, the top bar dropped at the bottom.

## Tools, fewer and by intent (opinion for later; owner to pick)
Five intents, one tool each; the rest become settings, gestures or results:
1. Draw: one Brush. Eraser stays a mode of any brush. Hold the pen still at a stroke's end to straighten it, with a shape snap (ellipse, rectangle), so Line and most of Shapes go. Dyna, Multibrush, Calligraphy become brush settings (smoothing kind; symmetry a view switch). Curve stays ("draw, then bend").
2. Areas: the one system above; Gradient is a fill whose drag sets its direction.
3. Reshape: Move with handles on the picture (corners for perspective, an edge pulled to bend, a double click for a grid) plus Push; perspective, warp, cage, mesh, Liquify as modes go; crop is Move on the canvas's edges.
4. Text: as it is.
5. Look: sampling is a hold on any tool; zoom, pan, turn are gestures; Measure a guide that shows its length; assistants and guides one Guides with snapping.
Rail: Brush, Select/Fill, Move, Push, Text, plus what the artist pins. Smart patch becomes an effect brush. Removed tools stay reachable through Find.
Still open with the owner: blend modes found and tried by intent (a better way than a list, for quick experimenting: design first). Held: shader effects so well made a few lines recreate any Skissa effect (design first, with the owner).
- [ ] **Pinned colors are the palette** (owner likes it): colors pinned beside the color chip take no room when there are none and grow into a palette when there are many; a palette preset is a named set of pinned colors, and choosing one swaps the set (the palette panel's list of palettes picks it). One system instead of a palette panel plus a pinned row.
- [ ] **One way to sort brushes: tags.** The automatic kinds (`KisBrushKinds`: Blend, Paint, Ink…) become ordinary tags made once, editable like any other and folded away by default (the tag list's fold), not a second hidden system.

## Owner's decisions, Dec 13 (do in this order of value; each only if it stays principled)
1. **One thing under the pen:** the radial, Rings and the pen popup become one ring of items (the same items as the rail and bars); each ring is bound to a button or key (held: fling and let go; tapped: stays open); a brush's settings are its item's card on right click. The aim: anything the artist does often, reached without moving the brush. Go ahead if it is clearly the most efficient design.
2. **What a brush remembers:** tip, size, opacity, smoothing, pressure curve, Stay inside the lines; nothing else holds brush state (no brush per layer, no Push size of its own, no eraser memory: the eraser is a switch on the current brush with one eraser size). Changes stay until reset (right click on the item). Approved.
3. **Pressure:** two curves, physically meant: the pen curve in Settings (hand and tablet: force to intent, with the presets) and each brush's curve (intent to look). Smooth pressure stops being its own setting: one adaptive filter in time (1€: smooths little changes, lets quick deliberate ones through, started at the first sample so strokes don't start thin) for position, pressure, rotation and tilt, each with its own constants. It must hold at every stroke speed and stay mathematically simple. Approved. It must be perfect: record real pen strokes (pressure and time) and compare the current smoothing with the new filter offline (lag, noise, thin starts and ends, at slow and fast speeds); ship only if clearly better, else leave the brush's feel as it is.
4. **Modes earn gestures:** Transform corner = scale, Ctrl+corner = perspective, Alt+edge = bend; cage and mesh go; Liquify is Push. Push: Alt restores (Alt takes away everywhere), Restore shape merges into it, Push sideways goes. Approved.
5. **Any command on any input:** nearly every shortcut assignable to anything: keys, mouse buttons, pen buttons, even MIDI. Find the few that can't be and make them so.
6. **Tool bars as groups of items** (ends `KisStudioToolStrip::tuck`): only with no downsides or regressions.
7. **A color drop's guesses** (which layer, what stops it, recolor keeping shading): only principled rules, no arbitrary guesses; else keep fill simple to understand. A session found every candidate rule guesses the artist's meaning: keep the drop as it is unless a principled rule turns up.
8. **Tools by intent** (the five above): approved, in steps with the one tool system.
9. **.sut import, tips only:** approved. Chain and frill brushes: later. One picker for tips and patterns: no. Needs a sample: the owner exports Real G-Pen from CSP (its sub tool, right click, Export sub tool) into `C:\code\krita-deps`; CSP's installed tip materials are encrypted, so they are not read.
10. **One snap reach** everywhere (about 3 mm on the physical screen) and "aiming" as one measured slow speed for panels and handles: approved.
11. **Overview rotation:** done (262bc75b94).
12. **The mouse is the view hand:** seen working in an apart twin (`0464648c7f`): left drag pans, right drag turns and zooms with no radial, a right tap undoes, the pen paints, panel clicks work; wheel and Ctrl+wheel zoom, digits 1 and 5 no longer zoom or turn. It turns on at the first pen press for someone who never set it. Not checked: recording a mouse button on the Keys page (including the left one to a held tool such as the lasso), a held tool on the mouse's left button doing that tool's work, a pen press while the mouse pans, Z held for flow, a smooth wheel panning (devinput sends only whole notches). Needs a real Wacom: whether the pen's side button arrives as a pen press (opens the radial) and not as a mouse press.
13. **Shape stays after layer styles (reproduced):** with Shape open and Glow chosen, `layer_style` hides the Shape panel and keeps the glow (moving on keeps a preview, by design), but the layer styles popup never shows, so the owner's Escape that follows does nothing. Escape before layer styles drops it as it should. Path: `KisLayerManager::layerStyle` → `blockUntilOperationsFinished` → `requestStrokeEnd` → `KisFilterManager::slotStrokeEndRequested` → `KisStudioEffectOverlay::accept`, which in the non-edit path only restarts the compressor and keeps the stroke running, so the busy-wait dialog decides. Likely fix: in Studio, `layerStyle` (and other commands that block on the image) finish the inline effect first, then open the popup; check what `accept()` should do when an end is requested (finish the stroke).
14. **Panels jump to unexpected places** (see Panels above): reproduce by dragging in the app first.

## Layers and look (owner's answers, Dec 13; careful with tokens)
- [ ] Transform's sharp preview at rest is wanted (Canvas speed above), done carefully with tokens.
- [ ] The wheel zooms the overview itself.
- [ ] Icons and widgets instead of text in Settings where a picture says it better; shortcuts for common effects (comes with decision 5); a careful rounded-corner and antialiasing sweep once the big changes land. Dropped: blend modes as icons, CSP-style clipping, OKLab Multiply, a darker inner gray (the owner asks for UI redesigns when wanted).

## Phone (later, owner's call; 1 and 6 suggested)
1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen; 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

## Dropped until they recur
- Effects crash with a similar-color selection active (not reproduced; jobs now log `A job threw …` in the usage log if it happens).
