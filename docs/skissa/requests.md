# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Owner's list, Dec 23 evening (work top to bottom; the owner's words kept)

Brushes panel (their picture: tags fill five rows, one row of brushes left):
- [x] Tags are rarely used and are in the way: hide them most of the time. See tons of brushes at once, search and add stay small, adding a brush to a tag stays fast.
- [x] Ctrl+wheel resizes the tiles so that they always fill the width: no empty strip on the right.
- [x] Ctrl+wheel resizing for other grids too, the palette first: its default swatches are way too big.

Stacking:
- [x] The zoom group (and maybe others) draws over UI it should be under, such as the effects menu. Stacking of everything must be right always. "Not a big fan of the zoom pill."

Color panel:
- [x] The color selector takes the largest size possible: no empty space at its sides.
- [x] "Brighter than white": icon and text joined into one native-looking control, less room, perhaps a better name. ("Intensity", one tile.)
- [x] Should current/previous color change when a color is only picked, not painted with? (Decide from the artist's side.) (The previous color is the last one painted with; clicking it swaps.)

Overview:
- [x] Zooming in on it and right click to reset feel awkward, repeated right clicks above all. (The wheel zooms the canvas there, right click is F.)

Dragging, groups, panels:
- [x] Every drag fluid, responsive, visual and clear (ghosts, physics if useful): exactly the user's intent, never snapping where the pointer isn't aiming, never teleporting, never ignoring them.
- [x] Changing the heights of panels in a group against each other is weird, the bottom panel above all.
- [x] Docking as in Clip Studio is missed: a group or panel taken to the window's side fills it from top to bottom (`layout.md` Placement). The owner to say how it feels.
- [x] Groups are still very buggy: a dragged group was held off the others, away from the pointer; it stays in the hand, with an outline where it lands. Seen by simulated drags; the owner to try it by hand.

Speed (as fast as physically possible, independent of canvas size):
- [x] Every effect. (Zoomed out on 9600 × 6000: the first picture in 14 to 124 ms, 140 to 400 before; a drag shows 7 to 17 a second, 2 to 5 before; the full result comes after the settings rest.)
- [x] Tools that slow down on big canvases. (Timed at 9600 × 6000, `tools.md`: the gradient about a third faster; a selection of thousands of pieces froze the window, now drawn in the background.)
- [x] The brush cursor feels like 60 fps: measured (Dec 23, 240 Hz screen, simulated input): hovering draws about 210 frames a second over clear canvas, a stroke 214 (200 Hz pen) to 261; it draws every report, so a pen's own rate is the cap. Not measured with the real pen.
- [ ] Anything else in the interface below the full refresh rate (left: theme sliders, every 40 ms because each step reloads the theme into every widget).

Effects:
- [x] Smart patch is "very stupid": remove it, or make it really good, fast and intuitive. (Rewritten: `SkissaHeal`.)
- [x] Some effects feel too complex because of presets and such: simpler at a glance, if it costs neither speed nor ease; else leave them. (The looks that did nothing, "Original", are gone from Detail, Lens and Radial blur, so each row shows whole; the rest stays: Drawing is the densest, but folding its rows would cost a click.)

Selection, Push, line art:
- [x] Contiguous, lasso and similar color don't feel like separate tools: one intuitive, fast tool. Question whether the selection system is the best one.
- [x] The lasso very powerful: along edges when wanted. (Follow edges on its bar; a tap takes the area, holding still starts corners.)
- [x] Reacting to line art in brushes as well, done in a good way. (Stay inside the lines: the stroke keeps to the area it starts in and its color goes under the lines.)
- [x] Push as a brush with another engine and its own parameters (checked: it shares the brush's size and smoothing, and has Push, Grow, Shrink and Twirl of its own; the lasso shares the smoothing).

Docs:
- [ ] Update what is outdated.

## Owner's list, Dec 23 night: everything fundamental, nothing bolted on (owner's words kept)

- [ ] Look through the project and the whole UI for what feels unpolished or like a last minute addition, and make it part of the whole: fundamental, principled, minimal, extremely functional. Judge layout, sizes, looks and whether each thing serves what the artist wants: rare UI not in the face or too big, nothing in an unexpected place or grouped oddly, nothing rigid. Findings in `ui-review.md` (third look). To check in the app: the button that puts a brush back leaves after it is pressed. (Seen: pictures of a references panel without a button come back as tabs.)
- [x] Top bar not overly complicated: "Clip to layers below" makes no sense there with the brush; less used buttons (snap to shapes) live in the brush settings by default.
- [ ] Groups "are not very polished or powerful": they hold anything (button, widget, brush, tool), and everything in them can be customized, at least resized.
  - Built: a group's corner, and the tool strip's, pulled makes its tiles larger or smaller (24 to 96 px, right click: back); the edge still sets how many side by side.
- [x] No side bar as an idea of its own: the tools are the first group (step 6 of `groups-plan.md`).
  - Left: `KisSettingsRegistry` still lists `StudioRailItems`, read only once to carry an old strip over.
- [ ] The color selector could take on choosing what to fill with, "and should it?" (owner; answered yes). A color, a pattern and a gradient are all what one paints with: the color selector picks any of them, the current one shows on the color chip, and Fill uses whatever is current. That takes the colors, pattern and gradient buttons off Fill's bar. "As a selection" is no paint: it stays on the bar as a switch. Picking a plain color stays as quick as it is. Settle first what a brush does while a pattern or gradient is current.
- [x] Fill feels very slow, possibly a bug: it was the first click, which worked out the areas of the line art (1.4 s on 3840 × 2160, 5.7 s on 6000 × 4500). Now done ahead, in the background.
  - [ ] A brush kept inside the lines finds the same areas at the start of a stroke, on the window's thread (`KisToolFreehandHelper`): it needs them ahead too (`KisColorDrop::prepareRegions`).
- [x] Search shows "References" and "References 2": one References panel there, a second one still possible when wanted, without it being listed.

## Next, by importance (Dec 23)
1. Groups (`groups-plan.md`): steps 1 to 5 are built. The zoom pill is a group since Dec 23 (step 6's first part). The tool strip is one too. Left of step 6: the top bar, with tool bars as item groups; the owner finds them slightly unprincipled too. To watch: a button dragged with a real mouse or pen (tests start the drag from a real press but carry it by messages).

Waits for the owner:
- Whether Crop should stay a tool of its own (it does for now, why is in `tools-plan.md`).
- The pressure filter (decision 3), tuned offline on the owner's strokes: waits for them to switch on Settings > Pen > Record pen strokes, draw for some days (slow and fast, light and heavy) and say so. The file is `pen-strokes.csv` in the profile folder (`small-systems.md`, Pen recording).

## Waiting for the owner's feedback
- Pressure presets, pictures from a browser into References, slow-drag panel snapping and corner resize (Dec 12): the owner will test and report.

## Rings under the pen (`KisStudioRings`, `small-systems.md`)
- The right-click radial and Rings are one ring now (Dec 22). The owner to say how it feels: letting go back in the middle closes it, removed items leave their place free, a slightly smaller ring for the keys. Seen with a simulated mouse, not a real pen.
- What the ring could take as items, only if wanted: the size by dragging the middle out or in, recent colors as drops, Straighten view, Layer here (the layer painted under the pen, again for the one below).

## Keys (`KisKeysPage.cpp`, `small-systems.md` shortcuts)
- Keys defaults seen in an apart twin (Dec 22): wheel and Ctrl+wheel zoom, a smooth wheel pans, digits pick the rail, F fits and straightens, Z drags flow, N opacity, S squints. Alt+click stays with the tool system.
- Right button held erases (Dec 23): a mouse's ring now opens as the button is let go, so press, move and let go on an item in one motion is only the pen's. The owner to say how it feels. A key with a command of its own (Q) still runs it on its press when it is held for the wheel: pick a free one.
- Keys like Clip Studio (Dec 23): read from the owner's own Clip Studio; the owner to say what still differs. Not there: ruler, frame and select-layer tools, Shift+Del, merge visible. Bringing settings in from a file with a set on is not tried in the app.
- Side buttons (Dec 23): once, a test copy driven with posted mouse messages (the real cursor elsewhere) stopped painting with the pen after a few taps; a replay of the same steps on three builds didn't. Look at `KisShortcutMatcher`'s `buttons` and `cursorEntered` first if it is ever seen by hand. Not tried with a real mouse and pen together.

## Panels (`layout.md`)
- Dragging reworked (Dec 22): a group stays in the hand, a box or bar shows where it lands, one 3 mm snap. The owner to say how it feels.

## One tool system: brushes, selection, fill (owner's top priority, Dec 13)
Owner's words, in short: unify every tool that can be unified without losing function or ease. Brushes, selection, fill (and Push, eraser) become one system of "engines", each exposing its own parameters: shown on the top bar now, later perhaps as a widget/UI group. Designed from first principles as if Skissa had it from the start: minimal UI, same working patterns everywhere, nothing new to learn unless necessary; as intuitive and fast as the effects system (in principle).
- Selections (Dec 23): two causes found and fixed in the lasso (a tap kept the old selection and hid a corner that the next loop was added to; a round loop held still became a box). Drawing, adding, taking away, moving, inverting and undo worked in a test copy, by simulated pen; the line trails as the brush does. The owner to say what still feels wrong.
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

## Look and feel (Dec 23)
- [ ] Motion that keeps its speed when caught or sent elsewhere, lists that glide on the wheel and coast after a flick. The owner wants it only if clean: never slower, less responsive, finicky or buggy. What is held sticks to the pointer, clicks act at once, a touch stops any motion.
- [ ] Krita's old controls drawn as Skissa's: one value row, switch, picture choice and button everywhere (the slider boxes with arrows, checkboxes among switches).
- Effect tiles keep one shared picture and their last values (the owner is split, leaning to that); no zoomed crops.
- [x] Start (Dec 24): no splash; the window and home as soon as can be, start time cut without big caches. A picture is never flashed (it may be one the owner wants private).
- [ ] Web pages (HTML) as references (Dec 24, the owner said yes): a demo such as a cube to turn with sliders, live in the references panel (`plugins/dockers/skissa_references`). WebView2 (Edge's view, part of Windows 11), never a bundled browser: made only when such a reference is shown, so starting costs nothing (`devtools.md`, Start). An .html file dropped is a reference like a picture, with its own tab. It is a native child window: first a small trial of how it looks under glass, with rounded corners, popups over it and scaling. No network and no leaving the page for local files. A picture of it stands in while the panel is folded; without the runtime the file is refused in a few words. `WebView2.h` is not on this computer: Microsoft's SDK package is needed (ask the owner before downloading).
- [ ] Then leftovers and cleanup, then a release (the owner's order, Dec 24): the brush's line-art areas ahead of the first stroke; what is outdated in the docs; the theme sliders' rate; ticked items cleared out of this list; whether `StudioRailItems` still does anything (`KisStudioToolRail.cpp`, the registry, the transfer list). Clean only what is surely the fork's own leftovers.

## Canvas speed (wanted, principled)
- [ ] Transform's preview turns full quality once it rests (Krita's LoD strokes run full size only at the end): the whole image is in LoD for the stroke (`InplaceTransformStrokeStrategy`, `forceLodMode || slow` in `kis_tool_transform.cc`), so a sharp rest needs the LoD0 jobs run mid-stroke and the canvas switched back; a big engine change, not started. Worth little: up to 12 MP moved at once the preview is already full quality while dragging (`slowTransformPixels`).
- [ ] Everything at the display's full refresh rate: find what caps frames (compressors, timers, the canvas update path). Already at the screen's rate: the canvas compressor (`detectFpsLimit`), freehand updates, the animation driver, the pacer; fixed 16–30 ms ticks moved to `KisFrameRate::frameMs()` (5b4d9454be). Measured (Dec 13, 240 Hz screen, 480 Hz scripted pen, `fps.py`/`vblank.py` in the shared notes' session scratchpad): a stroke drew 158 canvas frames a second, a pan 113, the pan exactly every other refresh. Cause found: `KisCanvas2::slotDoCanvasUpdate` skips an update while the last frame's GPU fence (`isBusy`) is unsignaled and retries on the 4 ms compressor, missing the next refresh. Committed: with the pacer, skip the fence check (`KisUpdatePacer::paces()`) and let the upload compressor (`frameRenderStartCompressor`) tick at half a refresh. Measured on a quiet machine (Dec 14, mouse pan at 480 Hz scripted): the canvas drew 147 frames a second for 148 input moves, so the pan is now limited by the moves arriving (scripts: `devtools\fps.py`, `vblank.py`). Tried and worse: passing canvas updates straight past `canvasUpdateCompressor` (pan fell to ~110: more canvas frames landed in a frame with the overview's repaint, and Qt then repaints every panel over the canvas). What is still left: those whole-panel repaints in canvas frames during a pan (rail and brush grid, up to 20–70 ms) whenever another widget (the overview's view box) is dirty in the canvas's frame; the stroke's missing frames (~30% of refreshes get no new dabs).

## Tools, fewer and by intent
The five intents (draw, areas, reshape, text, look) are built: `tools-plan.md` step 5. The rail's own list stays as the artist has it.
Still open with the owner: blend modes found and tried by intent (a better way than a list, for quick experimenting: design first). Held: shader effects so well made a few lines recreate any Skissa effect (design first, with the owner).
- [ ] **Pinned colors are the palette** (owner likes it): colors pinned beside the color chip take no room when there are none and grow into a palette when there are many; a palette preset is a named set of pinned colors, and choosing one swaps the set (the palette panel's list of palettes picks it). One system instead of a palette panel plus a pinned row. Built: a palette's card pins its colors in place of the ones pinned. (A pinned set is saved as a palette with From pinned in the palette list).

## Owner's decisions, Dec 13 (what is still open, by their numbers; each only if it stays principled)
3. **Pressure:** two curves, physically meant: the pen curve in Settings (hand and tablet: force to intent, with the presets) and each brush's curve (intent to look). Smooth pressure stops being its own setting: one adaptive filter in time (1€: smooths little changes, lets quick deliberate ones through, started at the first sample so strokes don't start thin) for position, pressure, rotation and tilt, each with its own constants. It must hold at every stroke speed and stay mathematically simple. Approved. It must be perfect: record real pen strokes (pressure and time) and compare the current smoothing with the new filter offline (lag, noise, thin starts and ends, at slow and fast speeds); ship only if clearly better, else leave the brush's feel as it is.
4. **Modes earn gestures:** Transform corner = scale, Ctrl+corner = perspective, Alt+edge = bend; cage and mesh are gone from ⋯ (Find has them); Liquify is Push. Push: Alt restores (Alt takes away everywhere), Restore shape merges into it, Push sideways goes. Approved.
5. **Any command on any input:** nearly every shortcut assignable to anything: keys, mouse buttons, pen buttons, even MIDI. Find the few that can't be and make them so. Done for keys and the mouse (Dec 23, `KisStudioMouseKeys`): hold a button, a key or modifiers, then the wheel or a click; held rows take every button, the pen's too. Left: MIDI (the owner has a controller but cares little: last, if ever).
6. **Tool bars as groups of items** (ends `KisStudioToolStrip::tuck`): only with no downsides or regressions.
7. **A color drop's guesses** (which layer, what stops it, recolor keeping shading): only principled rules, no arbitrary guesses; else keep fill simple to understand. A session found every candidate rule guesses the artist's meaning: keep the drop as it is unless a principled rule turns up.
10. **One snap reach** (3 mm on the screen, `snapReach` in `KisStudioReach.h`): done for panels, the tool rail, the top bar and the canvas handles (from a handle's rim). Left: "aiming" as one measured slow speed for both.
12. **The mouse is the view hand:** seen working in an apart twin (`0464648c7f`): left drag pans, right drag turns and zooms with no radial, a right tap undoes, the pen paints, panel clicks work, a pen press while the mouse pans paints, Z held drags flow; wheel and Ctrl+wheel zoom, digits 1 and 5 no longer zoom or turn. It turns on at the first pen press for someone who never set it. Not checked: recording a mouse button on the Keys page (including the left one to a held tool such as the lasso), a held tool on the mouse's left button doing that tool's work, a smooth wheel panning (devinput sends only whole notches). Needs a real Wacom: whether the pen's side button arrives as a pen press (opens the radial) and not as a mouse press.

## Layers and look (owner's answers, Dec 13; careful with tokens)
- [ ] Icons and widgets instead of text in Settings where a picture says it better; shortcuts for common effects (comes with decision 5); a careful rounded-corner and antialiasing sweep once the big changes land. Dropped: blend modes as icons, CSP-style clipping, OKLab Multiply, a darker inner gray (the owner asks for UI redesigns when wanted).

## Phone (later, owner's call; 1 and 6 suggested)
1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen; 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

## Dropped until they recur
- Effects crash with a similar-color selection active (not reproduced; jobs now log `A job threw …` in the usage log if it happens).
