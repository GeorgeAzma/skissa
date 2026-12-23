# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Next, by importance (Dec 23)
The owner: do everything left here in this order, without waiting for builds or for them.
1. Groups (`groups-plan.md`): steps 1 to 5 are built (Dec 23). Step 6, retiring the rail, bar and pill as special cases, with decision 6 (tool bars as item groups), waits until the owner has used groups for a while. Dragging an item with a real pointer is not yet seen: drops were simulated.
2. Tools by intent (decision 8, `tools-plan.md` step 5): done (Dec 23). The owner to say whether Crop should stay a tool of its own (it does for now, why is in the plan).
3. A fresh UI tour and the old UI it found: done (Dec 23; what it found, fixed and left is in `ui-review.md`). Krita's color selector popups are gone (one Color picker, `small-systems.md`). Built but not seen: "Stroke ending" in the smoothing options, the language button's "American English", "Select all" in a text field's menu; the tour's last part, paging through tool panels, was stopped.
4. Never seen working: all seen (Dec 23): the timeline (edge, flat rail and top bar at the bottom), recording a mouse button on the Keys page, a pinned "Record time-lapse" button while recording, an old profile tidied at first load.
5. Canvas speed: panels repainting whole in canvas frames while the overview's view box moves: done (Dec 23; a pan had 100 such frames in 665, now 3 in 744, each the overview's own).

Now (Dec 23, the owner: finish everything, improve any UI that could look sleeker in Skissa's own style, archive finished sessions, then release without asking):
- [ ] A palette's card, "Pin these colors": in the test copy a click closed the card and pinned nothing (dev clicks, `seq.ps1`; the row didn't light under the pointer either). Find out whether the click never reached the card (`KisDevHooks::mouse`) or the command is broken; then see From pinned in the palette list make a palette of the pins (built, not seen).
- [ ] The tour's last part, paging through tool panels, and the three small texts not seen (item 3).
- [ ] Release once the groups session has committed and the tree is clean: notes in `C:\code\krita-deps\release\notes-next.md` (add the groups work), `devtools\release.ps1 -NotesFile`.

Waits for the owner:
- The pressure filter (decision 3), tuned offline on the owner's strokes: waits for them to switch on Settings > Pen > Record pen strokes, draw for some days (slow and fast, light and heavy) and say so. The file is `pen-strokes.csv` in the profile folder (`small-systems.md`, Pen recording).

## Waiting for the owner's feedback
- Pressure presets, pictures from a browser into References, slow-drag panel snapping and corner resize (Dec 12): the owner will test and report.

## Rings under the pen (`KisStudioRings`, `small-systems.md`)
- The right-click radial and Rings are one ring now (Dec 22). The owner to say how it feels: letting go back in the middle closes it, removed items leave their place free, a slightly smaller ring for the keys. Seen with a simulated mouse, not a real pen.
- What the ring could take as items, only if wanted: the size by dragging the middle out or in, recent colors as drops, Straighten view, Layer here (the layer painted under the pen, again for the one below).

## Keys (`KisKeysPage.cpp`, `small-systems.md` shortcuts)
- Keys defaults seen in an apart twin (Dec 22): wheel and Ctrl+wheel zoom, a smooth wheel pans, digits pick the rail, F fits and straightens, Z drags flow, N opacity, S squints. Left: an old profile tidied at its first load (`tidyProfiles`); Alt+click stays with the tool system.

## Panels (`layout.md`)
- Dragging reworked (Dec 22): a group stays in the hand, a box or bar shows where it lands, one 3 mm snap. The owner to say how it feels.

## One tool system: brushes, selection, fill (owner's top priority, Dec 13)
Owner's words, in short: unify every tool that can be unified without losing function or ease. Brushes, selection, fill (and Push, eraser) become one system of "engines", each exposing its own parameters: shown on the top bar now, later perhaps as a widget/UI group. Designed from first principles as if Skissa had it from the start: minimal UI, same working patterns everywhere, nothing new to learn unless necessary; as intuitive and fast as the effects system (in principle).
- Selections feel badly bugged, not working as they should: find and fix first. A selection stroke is drawn with minimal latency and the exact same smoothing as brushes.
- Select everything inside line art (same system as fill).
- Fill on rough line art with big gaps: two bugs found and fixed (Dec 22, `fills.md`): a loop filled nothing where the lines had openings, and coloring one area opened the areas beside it. The owner to say whether it still feels limited.
- Brush or eraser coloring along the line art without crossing it (or under it: decide from the artist's view; "Stay inside the lines" exists since `8cef671ff8`, check it is that). Selections get the same option, the same system, fast and intuitive; Krita's own along-the-edge selection need not be reused.
- Brush presets stop being the only kind of item: the list becomes more like a shortcut list or a UI group/widget holding brushes, selection, fill and others, rendering brushes' icons or strokes nicely. Tags then matter mostly for brushes: work out how tags fit with no regressions.
- Earlier proposal (owner had not confirmed): the gesture says what, the engine says the result. Tap = the area under the pen (`KisColorDrop`'s area, line art across layers, auto gap); a loop = everything enclosed, gaps closed (Krita's Enclose and Fill; CSP's 隙間無く囲って塗る, https://tips.clip-studio.com/en-us/articles/6283); a scrub = where the pen went. Shift adds, Alt takes away. Straight edges by holding still mid-lasso; rectangle/ellipse as a loop's shape snap; "Select last stroke"; painting the selection with any brush. See also `groups-plan.md` (one item model) and "Tools, fewer and by intent" below.
- [ ] Engine items in the brush list are built (Dec 22, `brushes.md`). Seen by simulated drags only: the owner to try dragging from the rail and Find, and dragging one out to remove it. Decision 6 (tool bars as item groups) waits for `groups-plan.md`.
- [ ] Panel corrections for a drop's guesses (owner to pick): which layer it painted (seen / active / new), what stops it (lines / colors); reading only line layers when lines are split over groups; recolor keeping painted shading.
- Closing gaps by hand should need nothing special (switch to a brush and back); build nothing for it unless that turns out hard.

## Brushes
- Later (owner): chain and frill brushes, a paint op bending the tip image along the smoothed path, width by pressure, no gaps at curves; only if it works as CSP's does, with a minimal UI.
- [ ] Check that pushed areas stay sharp. (Push in the brush list is the one list of items above; no special row.)
- Owner's answers (Dec 13): masks and textures more intuitive (Krita-compatible) after the one tool system; one brush editor, settings as on-canvas widgets; smooth pressure and jumpy pen rotation are decision 3. Dropped: G-Pen comparison, opacity stacking (fine as is), textured MyPaint tips (if ever, rework the brush system on principle instead), replaying strokes with other brushes.
- Skipped for now: editable vector strokes (a stroke layer kept as data: vector eraser, width by brushing, re-brushing).

## Canvas speed (wanted, principled)
- [ ] Transform's preview turns full quality once it rests (Krita's LoD strokes run full size only at the end): the whole image is in LoD for the stroke (`InplaceTransformStrokeStrategy`, `forceLodMode || slow` in `kis_tool_transform.cc`), so a sharp rest needs the LoD0 jobs run mid-stroke and the canvas switched back; a big engine change, not started. Worth little: up to 12 MP moved at once the preview is already full quality while dragging (`slowTransformPixels`).
- [ ] Everything at the display's full refresh rate: find what caps frames (compressors, timers, the canvas update path). Already at the screen's rate: the canvas compressor (`detectFpsLimit`), freehand updates, the animation driver, the pacer; fixed 16–30 ms ticks moved to `KisFrameRate::frameMs()` (5b4d9454be). Measured (Dec 13, 240 Hz screen, 480 Hz scripted pen, `fps.py`/`vblank.py` in the shared notes' session scratchpad): a stroke drew 158 canvas frames a second, a pan 113, the pan exactly every other refresh. Cause found: `KisCanvas2::slotDoCanvasUpdate` skips an update while the last frame's GPU fence (`isBusy`) is unsignaled and retries on the 4 ms compressor, missing the next refresh. Committed: with the pacer, skip the fence check (`KisUpdatePacer::paces()`) and let the upload compressor (`frameRenderStartCompressor`) tick at half a refresh. Measured on a quiet machine (Dec 14, mouse pan at 480 Hz scripted): the canvas drew 147 frames a second for 148 input moves, so the pan is now limited by the moves arriving (scripts: `devtools\fps.py`, `vblank.py`). Tried and worse: passing canvas updates straight past `canvasUpdateCompressor` (pan fell to ~110: more canvas frames landed in a frame with the overview's repaint, and Qt then repaints every panel over the canvas). What is still left: those whole-panel repaints in canvas frames during a pan (rail and brush grid, up to 20–70 ms) whenever another widget (the overview's view box) is dirty in the canvas's frame; the stroke's missing frames (~30% of refreshes get no new dabs).

## Timeline (`KisStudioTimeline`)
- [ ] Glass strip built (11f1075281) and seen with an animated image: panels and the zoom pill sit above it. Not yet checked: dragging its top edge, a flat tool rail at the bottom edge, the top bar dropped at the bottom.

## Tools, fewer and by intent
The five intents (draw, areas, reshape, text, look) are built: `tools-plan.md` step 5. The rail's own list stays as the artist has it.
Still open with the owner: blend modes found and tried by intent (a better way than a list, for quick experimenting: design first). Held: shader effects so well made a few lines recreate any Skissa effect (design first, with the owner).
- [ ] **Pinned colors are the palette** (owner likes it): colors pinned beside the color chip take no room when there are none and grow into a palette when there are many; a palette preset is a named set of pinned colors, and choosing one swaps the set (the palette panel's list of palettes picks it). One system instead of a palette panel plus a pinned row. Built: a palette's card pins its colors in place of the ones pinned. Left, if the owner likes it: many pinned colors drawn as a small grid instead of one long row, (a pinned set is saved as a palette with From pinned in the palette list).

## Owner's decisions, Dec 13 (do in this order of value; each only if it stays principled)
1. **One thing under the pen:** built (Dec 22, `small-systems.md` Rings).
2. **What a brush remembers:** built (Dec 22, `brushes.md`).
3. **Pressure:** two curves, physically meant: the pen curve in Settings (hand and tablet: force to intent, with the presets) and each brush's curve (intent to look). Smooth pressure stops being its own setting: one adaptive filter in time (1€: smooths little changes, lets quick deliberate ones through, started at the first sample so strokes don't start thin) for position, pressure, rotation and tilt, each with its own constants. It must hold at every stroke speed and stay mathematically simple. Approved. It must be perfect: record real pen strokes (pressure and time) and compare the current smoothing with the new filter offline (lag, noise, thin starts and ends, at slow and fast speeds); ship only if clearly better, else leave the brush's feel as it is.
4. **Modes earn gestures:** Transform corner = scale, Ctrl+corner = perspective, Alt+edge = bend; cage and mesh are gone from ⋯ (Find has them); Liquify is Push. Push: Alt restores (Alt takes away everywhere), Restore shape merges into it, Push sideways goes. Approved.
5. **Any command on any input:** nearly every shortcut assignable to anything: keys, mouse buttons, pen buttons, even MIDI. Find the few that can't be and make them so. Checked (Dec 23): any command takes keys and a mouse's two side buttons, with modifiers; held rows take every button, the pen's too. Left: a mouse's further buttons, and MIDI (the owner has a controller but cares little: last, if ever).
6. **Tool bars as groups of items** (ends `KisStudioToolStrip::tuck`): only with no downsides or regressions.
7. **A color drop's guesses** (which layer, what stops it, recolor keeping shading): only principled rules, no arbitrary guesses; else keep fill simple to understand. A session found every candidate rule guesses the artist's meaning: keep the drop as it is unless a principled rule turns up.
8. **Tools by intent:** built (Dec 23, `tools-plan.md`).
9. **.sut import:** dropped by the owner (Dec 23). Chain and frill brushes: later. One picker for tips and patterns: no.
10. **One snap reach** (3 mm on the screen, `snapReach` in `KisStudioReach.h`): done for panels, the tool rail, the top bar and the canvas handles (from a handle's rim). Left: "aiming" as one measured slow speed for both.
11. **Overview rotation:** done (262bc75b94).
12. **The mouse is the view hand:** seen working in an apart twin (`0464648c7f`): left drag pans, right drag turns and zooms with no radial, a right tap undoes, the pen paints, panel clicks work; wheel and Ctrl+wheel zoom, digits 1 and 5 no longer zoom or turn. It turns on at the first pen press for someone who never set it. Not checked: recording a mouse button on the Keys page (including the left one to a held tool such as the lasso), a held tool on the mouse's left button doing that tool's work, a pen press while the mouse pans, Z held for flow, a smooth wheel panning (devinput sends only whole notches). Needs a real Wacom: whether the pen's side button arrives as a pen press (opens the radial) and not as a mouse press.
13. **Shape stays after layer styles:** fixed: a command that waits on the image finishes an effect previewed on the canvas first, outside the wait (`blockUntilOperationsFinishedImpl`); seen: Shape, then layer styles, opens the popup.

## Layers and look (owner's answers, Dec 13; careful with tokens)
- [ ] Icons and widgets instead of text in Settings where a picture says it better; shortcuts for common effects (comes with decision 5); a careful rounded-corner and antialiasing sweep once the big changes land. Dropped: blend modes as icons, CSP-style clipping, OKLab Multiply, a darker inner gray (the owner asks for UI redesigns when wanted).

## Phone (later, owner's call; 1 and 6 suggested)
1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen; 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

## Dropped until they recur
- Effects crash with a similar-color selection active (not reproduced; jobs now log `A job threw …` in the usage log if it happens).
