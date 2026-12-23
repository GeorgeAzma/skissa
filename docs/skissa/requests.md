# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Systems from first principles (owner approved Dec 24: "do literally all of it, then release it"; work top to bottom)

The owner reviewed the suggestions and answered each. His standing words: "design all systems I approve of in the best way you can, most principled/fundamental/minimal and nice"; "you can delete anything you want, especially if it does not regress anything or mess up Krita compatibility". Skissa's own timeline stays ("hell no" to deleting it). Commit each item as it is finished; update its area doc.

First, small and clear:

Then, larger:
- [ ] **Guides stop being a tool:** one Guides button opening pictures: mirror, radial, tile, line, perspective, ellipse, curve, grid. Picking one lays it on the picture and the brush stays in hand; its handles answer only while the button is open or V is held, so no stroke catches one. It takes in the symmetry button and the grid page's switches. Files keep Krita's assistants.
- [ ] **One current paint** (owner: minimal, "only when user needs it", not overloading the color selector, no function lost, "a definite upgrade"): color, transparent, pattern or gradient. The picker itself doesn't change. Patterns and gradients are choices in the palette menu at the end of the history row, showing their rows below as a palette does; one used joins the history row as a swatch, so the way back is one click; picking any color ends it. The bar's current half shows it. Brush: a pattern lies fixed on the picture and the stroke reveals it (Krita's color source, as an override of the stroke, never written to the preset); a gradient runs with pressure. Engines that can't do it paint the plain color and the bar says so by showing that color. Fill, shapes and drops use it, dropped gradients and patterns keep their canvas handles. Fill's bar: one swatch of the current paint in place of its kinds, "As a selection" a switch. Tint stays with patterns. If the brush with a gradient feels odd, leave gradients to Fill and shapes. *Owner, Dec 24: go ahead as designed.*
- [ ] **Layer styles and effects are one:** outline, shadow, glow and bevel are found once, among the effects; they always follow the paint, are saved as Krita's layer styles, and show as a mark on the layer that opens them. The styles popup's content becomes their panel. Shape keeps only what styles can't do (Grow, moved parts), old Shape and Distance masks still open.
- [ ] **A change can be reopened until the layer is painted on** (owner: "if you can do this without any regressions … very nice elegant and clean", no extra resources): an effect changes the pixels as now, so files are whole and open in Krita at any time; the layer only remembers, for this sitting, the effect's settings and the pixels before (tiles are shared with undo, so nearly no memory). A mark on the layer reopens it from those pixels, as one new undo step. The first stroke, fill or other change to the layer ends it. Real filter masks stay as they are. Effects first; Transform the same way if it falls out.
- [ ] **References belong to the picture:** saved in the .kra as Krita's reference images, so they come back with it; web pages stay in the program. Unsaved or other formats: as now. Those there today are kept.
- [ ] **Small interface items** (relayed Dec 24 by the session that does the release, as approved by the owner; same release; none started):
  - [ ] **Effects list, bug, first of all:** resting on a tile previews it on the canvas (`previewOnCanvas`, `KisStudioEffectsPicker.cpp`), but the owner thinks the picture doesn't go back when the pointer leaves the tile. Reproduce it, also leaving to an empty part of the list, leaving the list for the canvas, and closing it by Esc or a press elsewhere. Leaving always brings the original back.
  - [ ] **A value changed by key** (size, opacity, flow) shows as a small number beside the brush outline, never over the spot under the pen, gone at once when the pen touches down and otherwise within about a second. Nothing at the pen for a brush picked by key (artists know what they switch to; it must not be obstructive at all); the top bar's flash stays for brushes. If the number feels in the way, leave it out and write why here.
  - [ ] **Quiet text and headings readable on glass over any picture** ("if done well and pretty"): the ink answers to what the glass shows, with a contrast floor; the glass doesn't change. Check Find's headings over `tour-sunset.png`, a white and a black canvas.
  - [ ] **Bigger targets, same icons:** the space around size, opacity and the bars' small icons belongs to them, no dead gaps. Grips and the gaps where items are dropped keep working.
  - [ ] **Headings in pickers and Find in sentence case** (`AllUppercase` in `KisStudioPicker.cpp` and `KisStudioFind.cpp`).
  - [ ] **A favorite effect is listed only among the favorites,** not again in its group; search still finds it, and unstarring puts it back in its group.
  - Not to build: outlining a layer's paint when its row is pointed at, moving S to the right corner, removing the lines inside panels.
- [ ] **The top bar as an ordinary group**, last, only if it feels better than now (owner: "it depends on quality of the implementation, and how nice this system would feel"). Otherwise leave it and say why.
- [ ] **Sliding along the blend modes** (the owner, after reviewing: as written): sliding along the pictured blend modes shows each on the picture and letting go picks; no mode is hidden. The blurs stay separate: he fears a more complicated UI, and a single Blur was only a "maybe".
- Declined by the owner: holding undo to travel through time. One set, three looks (a key that opens a group as a ring, palettes and tags as groups): he doesn't really use rings, and a group that also opens as one sounds weird to him; today's ring stays as it is. One Blur with kinds: the blurs stay separate.
- [ ] Then the release, with the colors work before it. The session that wrote this list does it: the owner gave that yes there.

## Owner's list, Dec 24 (next; work top to bottom)

- Color selector (Dec 24): only the picker and one bar of the color now and the last one; codes, eyedropper and the rest come with the pointer on the bar. One pair of colors, seen in the color panel only (the owner: no swatches among the tools, no swap spot in the middle), and one row of the colors painted with, a palette under it when chosen (`small-systems.md`), tried by simulated input. The owner to say how it feels.
- Groups (Dec 24): loose groups join at the side they touch, every item keeping its place, and go into a folded one. The owner to say whether it feels like lego now; tried by simulated drags only.
- References: a real mouse drag of a file onto the panel is untested (the drop itself is, by a sent event).
- [ ] One brush (owner's yes, Dec 24): no separate eraser and blending brush. Built: a brush's key held switches for that moment; the transparent color (`KisStudioClear.h`, `small-systems.md`) for brushes, shapes, Fill and gradients, on E as before. Left, once the owner says these two feel good: take the Paint, Blend and Erase buttons off the rail for one brush button (blenders are ordinary brushes in the list; a pinned brush then keeps the transparent color, as the list does), and the eraser off the top bar. Later: the transparent color dragged onto the picture to clear an area.
- [ ] Fill, first click in an area whose outline has a small opening (a box, 3840 x 2400, nothing filled yet): it filled everything outside the lines, twice of two. With another area filled first, the same click kept to the box. Seen while testing Dec 24, not looked into.

## Owner's list, Dec 23 evening (work top to bottom; the owner's words kept)

Speed (as fast as physically possible, independent of canvas size):
- [ ] Anything else in the interface below the full refresh rate (left: the theme sliders, which apply as they are let go: putting a theme into every widget takes about 150 ms, so a live one needs that made cheap first).

## Owner's list, Dec 23 night: everything fundamental, nothing bolted on (owner's words kept)

- [ ] Look through the project and the whole UI for what feels unpolished or like a last minute addition, and make it part of the whole: fundamental, principled, minimal, extremely functional. Judge layout, sizes, looks and whether each thing serves what the artist wants: rare UI not in the face or too big, nothing in an unexpected place or grouped oddly, nothing rigid. Findings in `ui-review.md` (third look). To check in the app: the button that puts a brush back leaves after it is pressed. (Seen: pictures of a references panel without a button come back as tabs.)
- [ ] Groups "are not very polished or powerful": they hold anything (button, widget, brush, tool), and everything in them can be customized, at least resized.
  - Built: a group's corner, and the tool strip's, pulled makes its tiles larger or smaller (24 to 96 px, right click: back); the edge still sets how many side by side.
- [ ] The color selector could take on choosing what to fill with, "and should it?" (owner; answered yes). A color, a pattern and a gradient are all what one paints with: the color selector picks any of them, the current one shows on the color chip, and Fill uses whatever is current. That takes the colors, pattern and gradient buttons off Fill's bar. "As a selection" is no paint: it stays on the bar as a switch. Picking a plain color stays as quick as it is. Settle first what a brush does while a pattern or gradient is current.

## Next, by importance (Dec 23)
1. Groups (`groups-plan.md`): steps 1 to 5 are built. The zoom pill is a group since Dec 23 (step 6's first part). The tool strip is one too. Left of step 6: the top bar, with tool bars as item groups; the owner finds them slightly unprincipled too. To watch: a button dragged with a real mouse or pen (tests start the drag from a real press but carry it by messages).

Waits for the owner:
- Whether Crop should stay a tool of its own (it does for now, why is in `tools-plan.md`).
- The pressure filter (decision 3), tuned offline on the owner's strokes: waits for them to switch on Settings > Pen > Record pen strokes, draw for some days (slow and fast, light and heavy) and say so. The file is `pen-strokes.csv` in the profile folder (`small-systems.md`, Pen recording).

## Waiting for the owner's feedback
- Docking a group to the window's side, and dragging groups by hand (Dec 23; seen by simulated drags only).
- Pressure presets, pictures from a browser into References, slow-drag panel snapping and corner resize (Dec 12): the owner will test and report.

## Rings under the pen (`KisStudioRings`, `small-systems.md`)
- The right-click radial and Rings are one ring now (Dec 22). The owner to say how it feels: letting go back in the middle closes it, removed items leave their place free, a slightly smaller ring for the keys. Seen with a simulated mouse, not a real pen.
- What the ring could take as items, only if wanted: the size by dragging the middle out or in, recent colors as drops, Straighten view, Layer here (the layer painted under the pen, again for the one below).

## Keys (`KisKeysPage.cpp`, `small-systems.md` shortcuts)
- Keys defaults seen in an apart twin (Dec 22): wheel and Ctrl+wheel zoom, a smooth wheel pans, digits pick the rail, F fits and straightens, Z drags flow, N opacity, S squints. Alt+click stays with the tool system.
- Right button held erases (Dec 23): a mouse's ring now opens as the button is let go, so press, move and let go on an item in one motion is only the pen's. The owner to say how it feels. A key with a command of its own (Q) still runs it on its press when it is held for the wheel: pick a free one.
- Keys like Clip Studio (Dec 23): read from the owner's own Clip Studio; the owner to say what still differs. Not there: ruler, frame and select-layer tools, Shift+Del, merge visible. Bringing settings in from a file with a set on is not tried in the app.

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
- [ ] Then a release (the owner's order, Dec 24; leftovers and cleanup are done).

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
