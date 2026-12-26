# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Drawing must never regress (owner, Dec 26, evening)

His words: "I think brush and drawing is bugged after latest changes/release? drawing should be one thing that is never regressed."

- [x] A stroke begun within about 0.3 s of the pen reaching the canvas from a panel was lost whole, in 0.4.26 and 0.4.27: the press gives the canvas the keys, which moved the input manager within the list of event filters Qt was going through. Fixed (`CanvasSwitcher::takeEventsFirst`). Whether that is what he saw is asked.
- [x] A drawing check that every release must pass: `devtools\drawcheck.ps1`, 12 s (`devtools.md`, `release.md`). Left: the eraser end, other zooms, big brushes, and a picture compared with the last release's.
- [ ] A quick tap (under about 50 ms, 2 px) paints only the faint first touch, however hard it was pressed: Krita's way, the same in 0.4.26 and before Steady. A dot should be as strong as the press.
- [ ] (this session) "in terms of smoothing, what happens during start and end of the stroke, does it work correctly, does it work correctly if there is only one or a few samples when you just quickly place down a dot?"
- [ ] (this session) "does smooth pressure work similar to steady? ideally they should both feel optimal."

## Release when the Dec 26 lists are done (owner, Dec 26: "after you are done with all requested features release")

- [ ] The session that gave out the work (not the ones doing it) releases once every open item of the Dec 26 sections below is done or its gap is written down, all sessions have committed, and the app was built from that commit and checked. Questions still with the owner don't hold it up. It is the first release with small updates (`docs/skissa/release.md`): try the full build, a changes update and the fall back to the full zip before publishing.
- [ ] "okay now all the held messages has came through, so make sure that everything is done and no requests.md remains." Every open item in this file, older sections too, ends done or decided with the owner; then the file goes, with its mentions in `CLAUDE.md` and the docs.

## Owner's list, Dec 26 (work top to bottom; the owner's words kept)

- [x] "cursor moves at 60Hz, it should use full refresh rate, everything should." Fixed, measured 240 a second.
- [x] "dragging with the "S" home button is very slow, also I should be able to snap it to the top edge of the screen to use maximum screen width/height and to the left or right edges to snap and resize them to left or right halves. also maybe by right click dragging on it I should be able to resize window (with cursor wrapping around the screen edges)? I just want some great intuitive way to resize the window. do we need maximize button if we have this system?" Built (`KisStudioWindowDrag`); snapping, halves and right-drag resizing tried with the real pointer, maximize button gone. Moving is now 420 a second, sizing about 75 (13 ms a size: every panel is laid out and painted again, the window's picture made anew; faster would need the panels' pictures kept while sizing). Going to maximized and back no longer shrinks the window. Measured with posted moves; wrapping round the screen's edges needs the real pointer and is not tried.
- [x] "color selector wastes too much space, and selected color squircle outline is bit small." Built; the ring round a selected swatch not looked at.
- [x] "tools thing has a bit too much wasted space on top. maybe toolbar should not be anything special, but just a group of widgets (gaps between), with plus button widget that appears on hover, able to add anything, most useful stuff like tools listed first." The top bar in the same widget style with gaps. Built. The "+" shows on hover, can be reached and adds what is picked (tools first), undone by Ctrl+Z; the misses were an older build or the real pointer elsewhere. Light theme, tucked and start page looked at: a stray tile gone.
- [x] "I don't know what "Only with brushes" thing is but I doubt we need it."
- [x] "no tools have subtools except shape, feels off, maybe we should stop having subtools? for shape top bar may have bugs or at least unprincipled things." Line has its own button; the shape bar shows the size only with an outline and the pattern only when filled with one (looked at).
- [x] "not sure about similar color selection and contiguous selection being separate tools." Both are the lasso.
- [x] "patch tool brush feels underpowered, or unresponsive, maybe it should somehow use current brush and its pen pressure settings?" Tried with a pen's strokes: heals cleanly. Its outline stood still while painting, which is likely what felt unresponsive; it follows the pen now, as wide as it presses. The mark itself does not show in captures, so not seen.
- [x] "how can I reset the window layout to Skissa default (new releases change a lot so i want to make sure to have best latest release layout)?" "Reset layout" in Find and Settings ⋯, one undo.
- [x] "for some reason "Effects" tool has "Add button" thing which is weird and it does not have color tag/selection thing." Built, looked at.
- [ ] "if you have great ideas of fluid animation to add to places that definitely need it, feel free (as long as it does not reduce responsiveness)."
- [x] "animation timeline seems to flicker and disappear when enabled. make sure it is all bug free." Its button and the picker opened it as an ordinary panel, which its strip took back and hid; one place decides now, each image remembers it open or closed. Not tried: sound, export, a second window, the classic layout.
- [x] Smaller downloads and updates ("continue finishing all the work"). Copies inside Rakurri's presets left out (177 to 59 MB), Krita 3's bundle, debug files and vpl too: about 270 MB. Updates fetch only changed files (tried whole, swap included; the fall back to the full zip not tried). In effect one release after the next.
- [x] Brush lab: Frill redraws less per frame. About a quarter faster, same pixels.

## Panel layout and motion (owner, Dec 26, evening; the owner's words kept)

- [x] "resizing panel groups does not feel very nice. I think panel layout stuff in general has small bugs or at least unprincipled or unexpected behaviors in some cases, I want it to feel elegant intuitive and controllable."
  - Built Dec 26 (`layout.md`, sizing has one law), tried by simulated drags. The owner to say how it feels. Left: the brush grid resizes at about 75 a second, the rest at the screen's rate (the canvas is painted whole at each step, and the bars over it with it).
- [ ] "I mostly like all the ghost animations and stuff, and fluidity, so I want everything to be as fluid and nice as possible, with anything that would benefit from ghost animations and animations in general to be with animations."
  - To build, one shared helper in `KisStudioMotion`, in this order: a group's size glides as its place does (opening, closing, joining, reset), and the panels in it glide where they go; the drop mark glides from place to place; a panel dragged has a picture of itself under the pointer; rows of lists (layers, brushes, tags) glide as others come, go or move; then cards and pickers closing, values reset by a right click, items on bars. What a click opens appears at once, what is held isn't eased, nothing blocks input, an interrupted one goes on from where it is, nothing over the canvas while painting.

## One docking and resizing, and the window's bar as a group (owner, Dec 26, evening: "lets do it but lets also watch out for any edge cases or any unexpected or unprincipled behaviors")

- [ ] Docking (panels-motion). His words: "I like controllability more of the panel resizing when it is docked to the side, but often times I don't want to dock it to the side and make it take up whole vertical size"; "dock to the side, but also allow for custom non full height? so basically height would be fixed for docked items and free for non docked items, we could still squeeze UI under the fixed height if there is enough free space though." So: docked is touching a side, the canvas makes room, and the group keeps the height it was given; full height is only its edge caught on the screen's edge. Every edge is a handle, docked or not. In a docked group the lines between panels share its fixed height, and folding or closing one gives its room to the rest; a floating group's height follows its panels as today. Other groups can stand above or below a shorter docked one, on the same side.
- [ ] The lines between panels (panels-motion), with a capture of four lanes side by side: "should we make this separator lines a bit nicer, bit more elegant, bit more low-key and good to look at?" No line at rest, the room between panels tells them apart; near the pointer the handle shows, short and soft.
- [ ] The top right bar (ui-finish). His words: "maybe the top right bar with window actions, settings, find, project actions and stuff should also just be a widget group? but I may want to have it pinned to the top right". An ordinary group of tiles that starts pinned in the top right corner, with the same gestures and items as any other. The window can always be closed and minimized.

## History panel and panel edges (owner, Dec 26, evening; the owner's words kept)

- [x] The History panel's rows (his capture: a picture and "Select color", the current row lit as two boxes): "this is pretty ugly, redesign make it nice make it feel fluid and good." Built Dec 26 (`small-systems.md`), tried by simulated input. The owner to say how it feels.
- [ ] "it is a little hard to differentiate panels and their boundaries, but not sure if that is something that should be fixed and if we should redesign UI a little." Pictures of three ways sent Dec 27. Edges are lost only where the glass is like the picture behind it, and between stacked panels. Suggested: a soft shadow only where they are alike, and a quiet ground under each stacked panel; built with the depth rule below.

- [ ] Bug (ui-finish): "when UI group does not have a background, it still has one when we are using glass backgrounds."
- [ ] A question, with the panel edges (history-look): "do you think we need some kind of secondary color for UI? color where it is like darker for the inner UI so that stuff feels more elegant and a little inset and with a bit more depth and nice look, because just glass can look a bit flat, or just solid colors, at least it is simple and not overloaded though."

## The top bar, and everything as widget groups (owner, Dec 26, evening)

His words: "audit/review the top bar to be most intuitive and minimal possible for all tools." "top bar will be basically like an UI/widget group thing that spawns in for each tool?" "I should be able to drag any slider any parameter any color any setting from anywhere onto any widget group, and have it nicely, also I would want different styles for sliders, like 1x1 style etc. but at the same time I don't want it to overload UI with customization options". "should settings be just a giant set of widget groups? with sections widget group that can switch widget group sets/sections [...] just a fundamental system where everything is just a one thing *widget groups* I think that could make sense but we might need widgets that control other widgets? I don't know I just don't want you to introduce bugs since this system is complex."

In this order, each committed and working on its own (`groups-plan.md` is the design; this is its step 6):

- [ ] Top bar review: every tool's bar (brush, eraser, Push, select, move, fill, shape, line, effects, Patch, text, crop and the rest) as a table of what is on it, what an artist changes while working, and what goes: to the item's card, to Settings, or away. The same thing in the same place for every tool. Then do it.
- [ ] The top bar is an ordinary group whose items come from the tool in hand (the group's card already has "show only with a tool"); its own code goes. A tool's bar changed by the owner stays changed for that tool; right-click resets.
- [ ] Anything with a value can be dragged from where it is (a tool card, the brush editor, a panel, Settings) onto any group, by its name or icon, never by its value, with the same ghost. It is a second handle on the same value, not a copy.
- [ ] No style option: an item's look comes from its size. A value is a square tile at 1x1 (name over value, dragged up and down, as `setUpright` does on a rail), a slider when wider, upright when taller. Pulling the item's edge resizes it by whole tiles; right-click puts it back.
- [ ] Settings stays a page, not groups: it is found and read, not arranged. It is made of the same items, so any row can be dragged out of it. No widgets that control other widgets: a group that needs one is two groups or a panel.

## Broken-looking surfaces, the UI tour, old scripts (owner, Dec 26, evening)

- [ ] (ui-finish) "some UI can be quite bad and bugged", with a capture of the shape tool's card: its shape pictures are near black on a dark panel, so only the hovered and picked ones can be made out.
- [ ] (ui-finish) "we still have leftover ugly UI, there should be none", with a capture of the fill tool's card: Krita's own form (Reference, Fill extent, Adjustments, spin boxes, lines between, empty room above and below). Every Krita form still shown in the Studio is to be found and replaced, not only this one.
- [ ] (history-look) "make sure nothing and no UI anywhere feels flat and they should all feel elegant and minimal", with a capture of Settings, Appearance (Night theme, glass). This settles the inset color question: depth is wanted everywhere, from one shared rule.
- [ ] (history-look) Settings redesigned: "intuition of this settings page is bad, feels riddled with text in random places, not visually consistent enough and just annoying to look at, I want elegant fluid intuitive feel with minimal settings, especially minimal text, mostly visuals."
- [ ] (history-look, with Settings) "for some settings, UI is stupid, like why is Autosave just option between different minutes? it should be most intuitive and fast way to set minutes, not just couple of rigid options, though it is not terrible." Every setting that is a number offered as a few fixed choices becomes the ordinary value row.
- [ ] (history-look, with Settings) "I don't like "Changed X" text in settings, it should never be text, maybe it can just be a dot that is clickable."
- [ ] (docs-sweep) The brush tooltip, with a capture (glass off or light theme): "also this UI is wrong color and stuff": near-white name, tags and stroke on a light grey card, unreadable. Ink must follow the surface it is on, in every theme, glass on and off; the resource file's path has no place there.
- [ ] (history-look, with Settings) The Help page, a bare list of eight links with mixed icons: "like what is this, do you think this looks any good at all??" No page of its own: the logs and system information go into one Report a problem, All commands is Find, and what is left (handbook, gestures, about) fits at the end of System.
- [x] (this session) "when scrolling through settings I accidentally modify sliders": on a page that scrolls the wheel only scrolls. Tried in Settings, both ways.
- [ ] (docs-sweep, with the UI tour) "some things maybe missing quick tooltips": every control that shows only a picture has its name, and key if any, as a tooltip; ones with their name in sight have none.
- [ ] (history-look, after Settings) Sharper text: "I wish text had cleartype or similar everywhere, feels a little blurry on 1080p, but if you can't do it perfectly whatever." His capture of Settings on glass has no color fringes, so it is grayscale there: ClearType needs to know what is behind each letter, and a glass panel's pixels are see-through. To try, in a small Qt program first (`krita-deps/texttest`), at 100% scale, a few hours at most: ClearType kept per channel on glass (text drawn over black and over white gives each channel's own coverage, blended by the canvas's shader), or where that is too slow or fringes on moving glass, sharper grayscale (stems on whole pixels, more contrast for light text on dark). Solid panels should have ClearType already: check. Taken only if it is better in every theme and costs no frame time, else left with what was found. See lessons.md on `NoSubpixelAntialias`.
- [ ] (docs-sweep) "for UI tours, should we have some kind of script which can do it quickly and fully and then save it in a way that other AIs can very easily search and access without wasting token usage or seeing billion images?"
- [ ] (docs-sweep) "do we have any outdated scripts or any documentation that we should remove, update or rewrite? if you see any mostly useless scripts or docs delete them."
- [ ] A question to the owner, asked Dec 26: the shape card's sliders replaced by handles on the shape itself, on the canvas and in a big preview ("basically not have sliders and just be visual live modification of a shape? not entirely sure"). Not to be built before he says so.

## Systems from first principles (owner approved Dec 24: "do literally all of it, then release it"; work top to bottom)

The owner reviewed the suggestions and answered each. His standing words: "design all systems I approve of in the best way you can, most principled/fundamental/minimal and nice"; "you can delete anything you want, especially if it does not regress anything or mess up Krita compatibility". Skissa's own timeline stays ("hell no" to deleting it). Commit each item as it is finished; update its area doc.

First, small and clear:

Then, larger:
- [x] **Guides stop being a tool:** built Dec 24 as the Guides button (`systems.md`), tried by simulated input. Symmetry now takes two presses (open, Mirror) instead of one; its keys are as before. The owner to say how it feels.
- [x] **One current paint:** built Dec 24 (`small-systems.md`), tried by simulated input. Only Krita's default brush engine can paint with a pattern or a gradient; others keep the color, and the color bar then shows it. Shapes take a pattern, not a gradient.
- [x] **Layer styles and effects are one:** built Dec 24 (`effects.md`), tried by simulated input. Shape is now Grow. Masks made with the old Shape's other parts, or with Distance, keep their settings and open with all their parts; that was not tried on an old file.
- [x] **A change can be reopened until the layer is painted on:** built Dec 24 for effects (`effects.md`), tried by simulated input. Transform is left out: a transform is not one run over the layer's pixels but its own tool with handles, so bringing it back means keeping the tool's whole state, not a few settings.
- [x] **References belong to the picture:** built Dec 24 (`tools.md`), tried by simulated input; saved, closed and opened again. Not opened in upstream Krita yet: it should show them beside the picture's right edge.
- Small interface items: all six done.
  - Not to build: outlining a layer's paint when its row is pointed at, moving S to the right corner, removing the lines inside panels.
- [x] **The top bar as an ordinary group:** looked into Dec 24 and left as it is. It already moves, catches at edges, tucks away and takes any item as a group does; what is its own is that its contents are the tool in hand (the brush and its values, Fill's swatch, a crop's size), changing in number and width with each tool. As a group that would be one large special item that is the whole bar, inside a second frame, or a group whose tiles jump at every tool, against "stable places". Nothing would be gained that the artist can see. The code it would retire is the bar's own placing (`KisStudioLayoutBars.cpp`), worth doing only if something there needs changing anyway.
- [x] **Sliding along the blend modes:** built Dec 24 (`small-systems.md`): pressed and slid along the pictured modes, each shows on the picture and the one let go on is taken; off them, none. Moving a favorite is a press held first, then a drag. None hidden, the blurs stay separate.
- Declined by the owner: holding undo to travel through time. One set, three looks (a key that opens a group as a ring, palettes and tags as groups): he doesn't really use rings, and a group that also opens as one sounds weird to him; today's ring stays as it is. One Blur with kinds: the blurs stay separate.
- [x] Then the release, with the colors work before it: done from the session that built the list, on the owner's word.

## Owner's list, Dec 24 (next; work top to bottom)

- Color selector (Dec 24): only the picker and one bar of the color now and the last one; codes, eyedropper and the rest come with the pointer on the bar. One pair of colors, seen in the color panel only (the owner: no swatches among the tools, no swap spot in the middle), and one row of the colors painted with, a palette under it when chosen (`small-systems.md`), tried by simulated input. The owner to say how it feels.
- Groups (Dec 24): loose groups join at the side they touch, every item keeping its place, and go into a folded one. The owner to say whether it feels like lego now; tried by simulated drags only.
- References: a real mouse drag of a file onto the panel is untested (the drop itself is, by a sent event).
- [ ] One brush (owner's yes, Dec 24): no separate eraser and blending brush. Built: a brush's key held switches for that moment; the transparent color (`KisStudioClear.h`, `small-systems.md`) for brushes, shapes, Fill and gradients, on E as before. Left, once the owner says these two feel good: take the Paint, Blend and Erase buttons off the rail for one brush button (blenders are ordinary brushes in the list; a pinned brush then keeps the transparent color, as the list does), and the eraser off the top bar. Later: the transparent color dragged onto the picture to clear an area.

## Owner's list, Dec 23 evening (work top to bottom; the owner's words kept)

Speed (as fast as physically possible, independent of canvas size):
- [ ] Anything else in the interface below the full refresh rate (left: the theme sliders, which apply as they are let go: putting a theme into every widget takes about 150 ms, so a live one needs that made cheap first).

## Owner's list, Dec 23 night: everything fundamental, nothing bolted on (owner's words kept)

- [ ] Look through the project and the whole UI for what feels unpolished or like a last minute addition, and make it part of the whole: fundamental, principled, minimal, extremely functional. Judge layout, sizes, looks and whether each thing serves what the artist wants: rare UI not in the face or too big, nothing in an unexpected place or grouped oddly, nothing rigid. Findings in `ui-review.md` (third look). To check in the app: the button that puts a brush back leaves after it is pressed. (Seen: pictures of a references panel without a button come back as tabs.)
- [ ] Groups "are not very polished or powerful": they hold anything (button, widget, brush, tool), and everything in them can be customized, at least resized.
  - Built: a group's corner, and the tool strip's, pulled makes its tiles larger or smaller (24 to 96 px, right click: back); the edge still sets how many side by side.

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
- **Set a brush by touch, in Skissa's brush editor** (Dec 26; built in the brush lab and described in `brush-engine.md`): waits for the owner to try it there.
- **A real blur brush** (Dec 26; the owner likes the lab's and asked whether Skissa should have it, and on Dec 26 asked for the leftover tasks to be done: next): blurs the picture as it was before the stroke, pressure sets how much, with its own blur size. Skissa's Blur preset is a smudge (`colorsmudge`) that drags color.
- **Smooth shade and Form** (lean the pen for a firm edge) (Dec 26; in the brush lab, `brush-engine.md`): wait for the owner to try them.
- **Chain brushes in Skissa** (Dec 26; the lab has the engine and the maker, `brush-engine.md`): wait for the owner to try the maker. Long repeats are slow in the lab (Frill about 58 ms a frame: its last three repeats are redrawn each time); redraw less there first. A paint op of its own, so upstream Krita can't load its presets (pictures painted with it open fine). Default ones to consider: Frill, Chain, Lace, Braid.
- Later (owner): chain and frill brushes, a paint op bending the tip image along the smoothed path, width by pressure, no gaps at curves; only if it works as CSP's does, with a minimal UI.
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
