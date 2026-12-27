# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Drawing must never regress (owner, Dec 26, evening)

His words: "I think brush and drawing is bugged after latest changes/release? drawing should be one thing that is never regressed."

- [x] A stroke begun within about 0.3 s of the pen reaching the canvas from a panel was lost whole, in 0.4.26 and 0.4.27: the press gives the canvas the keys, which moved the input manager within the list of event filters Qt was going through. Fixed (`CanvasSwitcher::takeEventsFirst`). Whether that is what he saw is asked.
- [x] A drawing check that every release must pass: `devtools\drawcheck.ps1`, 12 s (`devtools.md`, `release.md`). Left: the eraser end, other zooms, big brushes, and a picture compared with the last release's.

## Bugs found by reading v0.4.27's code (owner, Dec 27, afternoon; not double-checked, check each first)

- [ ] 1 (critical) A recovered PNG/JPEG/PSD saves as .kra data under the picture's own name: `KisDocument.cpp` openPath puts the path back after the autosave, not the mime type.
- [ ] 2 A recovered unnamed image gets Pictures/document_N.kra, so Ctrl+S can overwrite another file: `KisMainWindow.cpp:1249`.
- [ ] 3 An autosave that crashes on opening crashes every start: `KisApplication.cpp:1292`, guard it as `StudioOpeningLastImage` does.
- [ ] 4 "Don't save" can leave a new autosave: `KisView.cpp:1278`.
- [ ] 5 Scratchpad painting crashes, no image: `kis_tool_freehand_helper.cpp:452`.
- [ ] 6 A brush change after a hold-to-sample replaces the last stroke with a dot: same file, cancelPaint() should forget().
- [ ] 7 Undoing a swatch swap deletes both: `KoColorSet.cpp:137`.
- [ ] 8 Reopening the selection menu can crash: `kis_selection_tool_helper.cpp:360`, `KisPopupWidgetAction.cpp:75`.
- [ ] 9 The classic layout deletes Overview's contents: `KisStudioLayout.cpp` leave(), run pageUndos in reverse.
- [ ] 10 Dragging a .kra slightly on Home opens a flat PNG copy: `KisStudioStartPage.cpp:2763`.
- [ ] 11 Push strokes lose their end: `kis_liquify_transform_strategy.cpp:190`.
- [ ] 34 more serious ones, in `skissa-bugs-unchecked.md` in the owner's main Claude chat (not on this computer's repo): "They can wait."

## Before the release: Settings, themes, looks (owner, Dec 27, morning; the owner's words kept)

"whenever it comes back make sure to finish ALL possible tasks in requests, then make sure to test application make sure UI and everything looks and functions correctly, then wait for sessions to finish, archive them and release the app."

- [x] First: "themes do not seem to be working right now. all should be fixed completely." Done: Light and Dark had their lightness mixed up on a profile that never set it (repaired at start); test copies looked for the theme where it was not saved. The tour checks every theme.
- [ ] "improve UI look for all themes." "fix visual UI bugs."
  - Settings session, from the dark tour of Dec 27 (`krita-deps/tour/run/dark`, `05 panels`): On-canvas brush editor stays white after a change of theme; Advanced color selector has a white ground; LUT management is a greyed-out form while off (only its switch should show).
  - Bars session (`06 tool options`): still Krita's forms for Rectangle, Ellipse, Guides (perspective helpers), Calligraphy, Zoom, Edit shapes and Pan ("No options"); two sizes of rows among the cards (Dynamic brush, Crop, Gradient, Comic panel larger than the rest); the Text card is noise in the picture: see if it is so in the app.
- [x] "I don't think we need cursor settings as long as we have amazing defaults, which is just Outline: Brush probably, maybe something extra if desired but yeah." Done: none on the page; the outline is the default, the plain pointer is found by search.
- [x] "fix settings Help page look. keep making settings more intuitive and nice looking while eliminating textual or unneeded settings." Done: four sections, Help is a row of four buttons, rare rows only by search.
- [x] "we won't have many pen pressure presets so make sure they don't waste space and have empty space, they should look nice, also by default we should have linear, S shaped, Curved up and Curved down presets." Done.
- [x] "also improve the whole settings including tablet area section. and everything that can be made visual without trying too hard." Done: the screens are drawn, the area is dragged on them.
- [x] "is there no way to make interface resize live? if not that is fine. also I am not liking the interface size widget UI stuff, it can be improved." Live isn't possible in Qt 5 (the scale is read before any window exists); the row now shows a piece of the interface at its true size while dragged.

## Release when the Dec 26 lists are done (owner, Dec 26: "after you are done with all requested features release")

- [ ] The session that gave out the work (not the ones doing it) releases once every open item of the Dec 26 sections below is done or its gap is written down, all sessions have committed, and the app was built from that commit and checked. Questions still with the owner don't hold it up. It is the first release with small updates (`docs/skissa/release.md`): try the full build, a changes update and the fall back to the full zip before publishing.
- [ ] Before that release (owner, Dec 27: "once they all finish up and final features and screenshot looks bugless, make sure to release"): one whole UI tour of the final build, light and dark, on a fresh profile and on one used before, every picture looked at; what looks broken is fixed first.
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
- [x] "I mostly like all the ghost animations and stuff, and fluidity, so I want everything to be as fluid and nice as possible, with anything that would benefit from ghost animations and animations in general to be with animations."
  - Built Dec 27 (`layout.md`, Motion; `small-systems.md`, Motion), tried by simulated input with animations slowed. Groups, their lanes and panels glide to their place and size; the drop mark glides, a dragged panel has its picture under the pointer; rows of layers, brushes and tags glide; popups fade as they close; a value reset glides back; items on bars glide. Left: each step of a panel's glass repaints the canvas and the bars over it, because the canvas draws the glass (no cheap way round it). Not seen in motion: rows of the tag list, the drop mark on bars and the tools. The owner to say how it feels.

## One docking and resizing, and the window's bar as a group (owner, Dec 26, evening: "lets do it but lets also watch out for any edge cases or any unexpected or unprincipled behaviors")

- [x] Docking (panels-motion). His words: "I like controllability more of the panel resizing when it is docked to the side, but often times I don't want to dock it to the side and make it take up whole vertical size"; "dock to the side, but also allow for custom non full height? so basically height would be fixed for docked items and free for non docked items, we could still squeeze UI under the fixed height if there is enough free space though." So: docked is touching a side, the canvas makes room, and the group keeps the height it was given; full height is only its edge caught on the screen's edge. Every edge is a handle, docked or not. In a docked group the lines between panels share its fixed height, and folding or closing one gives its room to the rest; a floating group's height follows its panels as today. Other groups can stand above or below a shorter docked one, on the same side. Built Dec 27 (`layout.md`, Placement). Different from the above: pushing a group into the side no longer makes it full height, so docking has one result; opening or joining a panel makes a docked group taller when they don't all fit; the edge lying on the window's side is not a handle, as it could only pull the group off the side.
- [x] The lines between panels (panels-motion), with a capture of four lanes side by side: "should we make this separator lines a bit nicer, bit more elegant, bit more low-key and good to look at?" No line at rest, the room between panels tells them apart; near the pointer the handle shows, short and soft.
- [x] (panel-and-list-motion) "I don't want to leave anything bugged, UI looks bugged for now", with a capture of the color and brush panels docked in one group at the left: the color picker is stretched to the group's whole height, the brushes are tiny tiles in one corner with the rest of the panel empty, an empty band runs along the top, and the tools stand loose beside it. What a panel holds sets the room it takes: no stretched picker, no empty half, no blank band. Done Dec 27 (`layout.md`, Placement): the picker is no taller than it is wide, no panel gets more height than it can use, and a group joined by another grows from the height seen (it sprang to a remembered full height: that made the picture). The tiny tiles were test runs' tile size, not the program.
- [x] (panel layout) A group pulled to full height by hand with the picker in a lane of its own still has empty glass under the picker. Decided: the lanes share one pane of glass and one bottom edge; a picker stretched to fill it is worse, and the free foot is where another panel is dropped.
- [x] (panel layout) Closing a panel that is alone in its lane leaves the lane empty in the group; its room should close up. Done.
- [x] "top UI widgets look stretched vertically, fix that before release." Every one-icon tile is square, the size of the tools', and what lies on a tile is centered on it.
- [x] Before the release, with the top bar: "also when UI is unusable or locked out, like that blending modes thing, it should not even be shown." The blend mode stands greyed out ("Normal") in the top bar with a MyPaint brush, which has none. Go through every bar, card, panel and menu for controls that are greyed out because the tool, brush or layer in hand can't use them, and hide them; what is left closes up with a glide. Done for the blend mode; the other places are left. Bars done: every tool gone through, only Paste (references) and Deselect and Invert were left, and the ··· menu's entries.
- [ ] Small tasks. His words: "if in requests.md we have small tasks, let some Session handle all the tasks." One session takes every small open item in this file, in one go.
- [ ] Docking, left to check (panel layout): with a real pen and touch (the handle shows only on hover or once pressed), a full-height layout saved by an older version, and a wide top bar pushing into a docked group.
- [ ] The top right bar (ui-finish). His words: "maybe the top right bar with window actions, settings, find, project actions and stuff should also just be a widget group? but I may want to have it pinned to the top right". An ordinary group of tiles that starts pinned in the top right corner, with the same gestures and items as any other. The window can always be closed and minimized.

## History panel and panel edges (owner, Dec 26, evening; the owner's words kept)

- [x] The History panel's rows (his capture: a picture and "Select color", the current row lit as two boxes): "this is pretty ugly, redesign make it nice make it feel fluid and good." Built Dec 26 (`small-systems.md`), tried by simulated input. The owner to say how it feels.
- [ ] "it is a little hard to differentiate panels and their boundaries, but not sure if that is something that should be fixed and if we should redesign UI a little." Pictures of three ways sent Dec 27. Edges are lost only where the glass is like the picture behind it, and between stacked panels. Suggested: a soft shadow only where they are alike, and a quiet ground under each stacked panel; built with the depth rule below.

- [x] Bug: "when UI group does not have a background, it still has one when we are using glass backgrounds." Gone with the groups' box (`c37691d26b`): turned off, it left its glass registered; groups are only tiles now and register none.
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

- [x] "some UI can be quite bad and bugged", with a capture of the shape tool's card: its shape pictures are near black on a dark panel, so only the hovered and picked ones can be made out. The pictures took their ink once, before the theme was set; they are drawn in the theme's ink of the moment now. Handles on the shape instead of sliders: a question still with the owner.
- [x] "we still have leftover ugly UI, there should be none", with a capture of the fill tool's card: Krita's own form (Reference, Fill extent, Adjustments, spin boxes, lines between, empty room above and below). Every Krita form still shown in the Studio is to be found and replaced, not only this one. Every tool looked at. Rows of the Studio's now stand for what was left of the forms of Fill, Enclose and fill, Gradient, Crop, Color sampler, Magnetic selection and Colorize mask (`KisStudioOptionRows`); Measure's length and angle are on the bar; Line and Bezier curve no longer open an empty card.
- [ ] Still Krita's form: Select shapes (three tabs: geometry, outline, fill) and the list of key strokes under Colorize mask's rows. Select shapes wants a small design of its own: its handles do the geometry, so what is left is a fill and an outline as chips on the bar, as the shape tool has. Files: `plugins/tools/defaulttool` (`InteractionTool`), `plugins/tools/tool_lazybrush`, `KisStudioToolStrip.cpp`.
- [ ] (history-look) "make sure nothing and no UI anywhere feels flat and they should all feel elegant and minimal", with a capture of Settings, Appearance (Night theme, glass). This settles the inset color question: depth is wanted everywhere, from one shared rule.
- [x] (history-look) Settings redesigned: "intuition of this settings page is bad, feels riddled with text in random places, not visually consistent enough and just annoying to look at, I want elegant fluid intuitive feel with minimal settings, especially minimal text, mostly visuals." Done with the above.
  - Where it stands: Appearance is done (47640a9fc0), panel edges and docked grounds too (8e7f9705eb; moving and resizing a panel still to check for trails). Next: the other Settings pages with Help gone, then depth on the other surfaces, then sharper text. Plan and open checks: `settings-handover.md` in the shared notes.
- [x] (history-look, with Settings) "for some settings, UI is stupid, like why is Autosave just option between different minutes? it should be most intuitive and fast way to set minutes, not just couple of rigid options, though it is not terrible." Every setting that is a number offered as a few fixed choices becomes the ordinary value row. Done: a value row.
- [x] (history-look, with Settings) "I don't like "Changed X" text in settings, it should never be text, maybe it can just be a dot that is clickable." Done: a dot.
- [x] (docs-sweep) The brush tooltip, with a capture (glass off or light theme): "also this UI is wrong color and stuff": near-white name, tags and stroke on a light grey card, unreadable. Ink must follow the surface it is on, in every theme, glass on and off; the resource file's path has no place there. Done (ink and ground from the current theme, no path). Left: not seen after a theme switch with the tooltip already made, nor dark with glass off.
- [x] (history-look, with Settings) The Help page, a bare list of eight links with mixed icons: "like what is this, do you think this looks any good at all??" No page of its own: the logs and system information go into one Report a problem, All commands is Find, and what is left (handbook, gestures, about) fits at the end of System. Done.
- [x] (this session) "when scrolling through settings I accidentally modify sliders": on a page that scrolls the wheel only scrolls. Tried in Settings, both ways.
- [x] (docs-sweep, with the UI tour) "some things maybe missing quick tooltips": every control that shows only a picture has its name, and key if any, as a tooltip; ones with their name in sight have none. Done (the tour flags them; More, Keep ratio, Filters, Settings added). Left out, being redone elsewhere: Settings, tool cards, top bar, History (the Rectangle tool's lock buttons, Select shapes).
- [ ] (history-look, after Settings) Sharper text: "I wish text had cleartype or similar everywhere, feels a little blurry on 1080p, but if you can't do it perfectly whatever." His capture of Settings on glass has no color fringes, so it is grayscale there: ClearType needs to know what is behind each letter, and a glass panel's pixels are see-through. To try, in a small Qt program first (`krita-deps/texttest`), at 100% scale, a few hours at most: ClearType kept per channel on glass (text drawn over black and over white gives each channel's own coverage, blended by the canvas's shader), or where that is too slow or fringes on moving glass, sharper grayscale (stems on whole pixels, more contrast for light text on dark). Solid panels should have ClearType already: check. Taken only if it is better in every theme and costs no frame time, else left with what was found. See lessons.md on `NoSubpixelAntialias`.
- [x] (docs-sweep) "for UI tours, should we have some kind of script which can do it quickly and fully and then save it in a way that other AIs can very easily search and access without wasting token usage or seeing billion images?" Done: `devtools\tour.ps1` (`devtools.md`), about 11 minutes, not the few asked; effects and tooltips only by -Phases.
- [x] (docs-sweep) "do we have any outdated scripts or any documentation that we should remove, update or rewrite? if you see any mostly useless scripts or docs delete them." Done.
- [ ] A question to the owner, asked Dec 26: the shape card's sliders replaced by handles on the shape itself, on the canvas and in a big preview ("basically not have sliders and just be visual live modification of a shape? not entirely sure"). Not to be built before he says so.

## Before Dec 26: what is still open

What was built and only waited for "how does it feel" is out of this list (the area docs describe it): the owner says when something feels wrong. So is what was weighed and left.

- [ ] (history-look, with Settings) A theme's sliders apply live: today as they are let go, since putting a theme into every widget takes about 150 ms.
- [ ] (glass-between-tiles, with the leftover Krita forms) Krita's old controls drawn as Skissa's everywhere: one value row, switch, picture choice and button (slider boxes with arrows, checkboxes among switches).
- [ ] (the widget groups package) Groups "are not very polished or powerful": they hold anything (button, widget, brush, tool), and everything in them can be customized, at least resized.
- [ ] (panels-motion) Motion that keeps its speed when caught or sent elsewhere; lists that glide on the wheel and coast after a flick. Only if clean: never slower, less responsive, finicky or buggy. What is held sticks to the pointer, clicks act at once, a touch stops any motion.

Only the owner can settle:
- One brush (his yes, Dec 24): the Paint, Blend and Erase buttons on the rail become one brush button and the eraser leaves the top bar, once he says the held brush switches and the transparent color (E) feel good.
- From the brush lab: chain brushes, Smooth shade and Form go into Skissa once he has tried them there (`brush-engine.md`).
- Whether Crop stays a tool of its own.

Later, not for this release: the phone as a companion (touch pad, reference screen, camera into References, one shared folder), MIDI, editable vector strokes.

Left, and why: Transform's preview at full quality while it rests (a big engine change; up to 12 MP it is full quality already); the last frames a pan or stroke misses at 240 Hz (the input's own rate limits them now).
