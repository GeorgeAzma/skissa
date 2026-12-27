# Backlog, open questions and known issues

New requests go under the first heading, the owner's words kept; what is done is taken out (its area's doc has it).

## Owner's list, Dec 27 (start after Jan 2, when the weekly limit resets)

Screenshots 01–20 in `C:\code\krita-deps\owner-shots\2026-12-27`. The owner's words in quotes; **Idea** is the agent's proposal, not yet agreed. "It just takes 3000 prompts to get anything actually nice, since you have no perspective": so look at a whole surface in a capture, on a light, a dark and a tinted theme, and judge it as an artist would before calling it done; for the looks (first group) show the owner one picture of the whole before coding it everywhere.

**Broken (first)**
- "I can't drag brush order without tags getting in the way" (01). The tag bar (`DropBar`) covers the rows being ordered. **Idea:** tags show only when the brush is carried to the tag name on top.
- "When selecting a text box and deselecting it, it gives this weird artifact with black bars" (13: the size's value).
- "Sometimes when using plus thing for widget groups and for rings, the find thing does not appear, or is invisible."
- "Classic editor for brush settings, and perhaps classic UI in general does not work, either ditch the classic UI support, or if easy make them work." The classic layout started and showed its welcome page on Dec 27; nothing further was tried. **Idea:** ditch both.
- "Why does fill with Color thing show patterns?" (17): with Color chosen the pattern grid is still shown.
- "Switching themes can feel a little laggy, like the theme color selector circles move laggy."
- "Hidden tags should not be shown" when adding a brush to a tag, nor in the brush's right-click menu (08): "hidden tags are called hidden for a reason".

**One look for everything lit, chosen or hovered** (one job, one shared set of drawing functions)
- "The highlights on the widgets and stuff do not look nice, they can look much nicer"; "not a fan of how highlighted tools and widgets look" (10–12).
- "On pills like that the rounded rectangle selection can look awkward at the edges because the pill is much more rounded" (19); also minimize and close, "check to make sure highlights and all looks good". **Idea:** a highlight's corner is always its holder's corner less the gap between them.
- Icons (06, 12, 14, 16): "there is a visibility problem, and also icon size is inconsistent and slightly smaller than regular widget icon size"; "icons should also be clear in all themes": dark icons on mid-tone themes and on item colors.
- "Tooltips can look cooler. also ensure no contrast issues for some themes (do you think nice double outline makes sense for some?)"
- "Handle bars on top bar does not looks the same as handle bar on other widget groups" (10): may go with the top bar becoming groups.

**Settings**
- "Settings layout and just visual pleasure is off" (02, 03).
- "The section selector in settings is wasting too much space, considering we only have 4 sections, maybe they should be tabs on top instead?" **Idea:** yes.
- "I don't like Undo button, either remove it completely since everyone knows Ctrl+Z or place it at the top as arrow." **Idea:** remove it.
- "Glass selector should never be like this (it is for white sketch paper), ideally it should be very obvious what it does all the time" (04): its picture is taken from the image, so a white one shows only a gradient. **Idea:** always the same colorful picture.
- Keys (09): "improve key shortcut settings menu visually, especially lower part, feels overloaded and hard."
- "Reset layout should reset to a great consistent intuitive minimal default layout for illustrating."

**Menus and panels**
- The image page (05): "confusing or just not immediately intuitive and obvious, feels overloaded … maybe we could change way it works completely if desired."
- Brush right click (08): "overloaded"; "Keys... is stupid it should have same nice Key shortcut selection UI as any other Skissa tool. Back to saved brush is also stupid, remove it."
- Reference (07): no strip on top, "just a rounded rectangle of a reference image, no paddings, also lower side should also be rounded when reference image is filling the container."
- Panel selector (14): "no point on having sections", and icons clear in all themes.
- History (15): "not perfectly laid out. also do you think something should happen if I right click on undo history item? or if I hover it?"
- "Make palette menu much more intuitive and nice to use and minimal and cool, and make deleting palettes and stuff like that much more intuitive and easy."
- Rings: "not a fan of rings, might have to remove them or redesign them to make them much more useful and nice to use."
- "Do you think Maximize button should be brought back? more of a muscle memory and expectation thing."

**Tools and layers**
- "Check out three dots menus for different tools and stuff and try to redesign it in such an intuitive way that they become unnecessary, or just keep them if that is preferable, don't overload UI."
- Fill (17, 18): the color, pattern and gradient menu "needs a rework? does it make sense from first principles?"; "not sure if Grow/Soft edge thing like this is optimal"; tool names such as "Fill" on the bar may be unnecessary, but there must be some way to tell the tool in use.
- Timeline (16): "minimal and most intuitive and principled? do we even need the 3 dots menu"?
- "If I use an animation timeline thing on a layer, and it turns into an animated layer, how do I turn it back to regular layer?" No command for it was found: only removing the keys one by one.
- The pill that "popped up with two icons" with an animation (19; `KisStudioCanvasHud`): one is the onion skins switch, there as long as the image has any animation, with no way to put it away. **Idea:** move it to the timeline.
- "What do you think about layer styles? how do they differ from effect masks? if you see too much overlapping functionality remove them in favor of filter masks." They already show among the effects (`KisStudioLayerStyles`). **Idea:** keep how they work (they are what .psd files carry, and follow the layer as it is painted), but drop "layer style" as a thing of its own to learn.

**Keys**
- Find: "there are some commands and stuff that are practically useless or do close to nothing, so make sure finder only contains useful Skissa stuff." **Idea:** list everything Find offers, run each once, and keep only what does something an artist would look for; what only works in some state shows only then.
- Find's "Ctrl+K" (20) "should be an assignable shortcut similar as tools shortcut buttons."
- "How do I set eraser shortcut? or the switch foreground/background shortcut? right clicking on the transparent/foreground/background swatches on color selector does not show anything." **Idea:** right click on a swatch (and the eraser) sets its key where it is.

## Asked for, not done yet

- **34 bugs found by reading the code** (Dec 27), in `skissa-bugs-unchecked.md`, which is in the owner's main Claude chat and not here: "They can wait." The 11 worst are fixed. Ask for the file when its turn comes.
- **Everything a widget group** (after 0.4.28): the top bar and the top right corner become ordinary groups whose items come from the tool in hand ("I may want to have it pinned to the top right"; the window can always be closed and minimized; a tool's bar the owner changed stays changed for that tool, right click resets). An item's look comes from its size, with no style option: 1x1 a value over its name, wider a slider, taller upright, sized by pulling its edge by whole tiles. No widgets that control other widgets. Before it, a table of every tool's bar: what is on it, what an artist changes while working, what goes.
- **A smaller download:** Rakurri's set is trimmed to the 22 brushes shown (`release.md`). Left: ICU's data (12 MB), LZMA for the program files (about 45 MB, the updater must learn it first). The templates' `.source` files are the templates themselves: they stay.
- **Panel edges and depth:** "it is a little hard to differentiate panels and their boundaries"; "make sure nothing and no UI anywhere feels flat". Glass has a shadow and docked panels a ground; if it still reads flat, one shared rule: a soft shadow only where panel and picture are alike, a quiet ground under each stacked panel.
- **Krita's forms left:** Select shapes (its handles do the geometry; a fill and an outline as chips on the bar, as the shape tool has) and the key strokes under Colorize mask's rows. Krita's dialogs keep its spin boxes and check boxes in Studio's style.
- **Docking, to check by hand:** a real pen and touch, a full-height layout saved by an older version, a wide top bar pushing into a docked group.
- **Motion that keeps its speed** when caught, lists that coast after a flick. Only if clean: never slower, finicky or buggy.
- **The owner decides:** the shape card's sliders replaced by handles on the shape ("not entirely sure"; not to be built before a yes); chain brushes, Smooth shade and Form from the brush lab; whether Crop stays a tool; deleting old local releases (58 folders, 19 GB; keep the newest three).
- **Decided, no need to ask again:** a theme's sliders apply as they are let go (putting a theme into every widget takes 150 ms); text on glass stays grayscale (ClearType needs to know what is behind each letter); Line stays beside Shape (curves placed one after another and adjusted on the fly are a job of their own, as in animation); Select already moves what it selected.

## Open questions and known issues
- **The app is named Skissa** everywhere it names itself. The program is `skissa.exe` (`skissa.com` in a console; `krita/skissa.cmake`), and a tiny `krita.exe` beside it only starts it (`krita/skissa_bridge.cpp`) for old pins and pre-rename updates. Internal ids stay (`krita` application name, `.kra`): `main.cc` sets the application name before anything reads it. The splash art is Kiki (credited); art of the fork's own would separate it further.
- **The homepage is `github.com/GeorgeAzma/skissa`** (`KisProfile::homepage()`, `make-release.py`); change both if the repo moves.
- **The README says plainly that all the code is AI-written** and the ideas are the owner's; keep that true and visible. Its donate button goes to Krita.
- **Pre-5.0 brush engine paths were removed** (legacy smudge, spray center bias, hard flow). Old presets that used them paint slightly differently.
- **The owner asked to be reminded** of shader filters and custom blend modes written as shader-like code (Shadertoy-style GLSL in the effect panel, sliders from uniforms); they liked the idea.
- **Pen pressure:** a tablet driver can refuse WinTab to every program (seen with an XP-Pen, cause unknown). Skissa defaults to Windows Ink (`useWin8PointerInput`) and falls back to it for the session when WinTab is refused (`KisWinTab::refused()`, `krita/KisWinTab.cpp`). Test the app side with `pen.ps1`; for a real pen, log whether the canvas gets tablet or mouse presses.
- **Left from the November 2026 review:** Light's and Radial blur's light isn't reclipped (a white plateau near white lamps; a look the owner tuned); the picker can only make sRGB colors; Krita's Feather (and so the Fill tool's) is a gaussian of sigma N cut at one sigma, unlike Soft (changing it changes Krita's selection tests).
- **Settled in December, no need to ask again:** no blend modes as glyphs, no Clip Studio style clipping (inherit alpha covers it), no new G-pen preset, no changed brush defaults, no taper setting, no vector work. Later: cutting a drop at necks (needs a failing image), caching the layers above and below while opacity or a mode is dragged.
- **Ideas weighed and left:** handles to nudge a snapped shape, time-lapse trimming, a theme taken from the image, a canvas flip gesture, lasso fill (Krita's Freehand Path brush does it).

## Backlog
- **The very first start takes about 18 s** (a new user's; a splash says what is read after 4 s). Measured: 8 s reading resources (about 2 s making font pictures, 2 s writing PNG pictures into the database, 1.5 s waiting for the disk), 4.6 s in the main window (2 s of it `curateBrushes`, saving each renamed brush). Gathering the lists' updates or turning off SQLite's waits gains nothing.
Proposed and not built yet; build from the top when there is nothing else, remove what is done or declined.

- **Approved by the owner (November 2026), in this order** (and later all the items below but Fewer settings, Vector and the small ones; the selection outline is wanted visible but easy to hide, now a zoom pill switch):
  7. Retire Krita dialogs: Image size, Color space, Layer properties and Export are done; the rest only have Studio's style.
  9. Cut text nobody needs: "… options" group titles are cut (`groupTitle`); left: a sweep of a fresh UI tour for headers in small popups and labels repeated in tooltips.
- **Selections:** the one lasso, rough shapes snapping clean, following edges, the edge flash and a still soft edge (`StudioSelectionSoft`, a shadow fading outside; the owner is trying it against the ants and may want it more visible) are done; left: "Snap to edges" on any selection. A tap can't pick similar color: a click starts the lasso's corners.
- **Groups:** what is left is in `groups-plan.md`.
- **Old UI to retire or restyle** (the owner said all of it may go): what `docs/skissa/ui-review.md` lists as left.
- **Fewer settings:** only cuts that lose no function (the owner's rule). Done: the eraser's cursor rows show only with its own switch on, the tooltip delay under Tooltips. Rare rows fold under each card's More (EXR profile, memory, fonts, the color sampler).
- **Vector layers (low):** the owner never uses them. Quick wins only: vector choices out of new-layer menus and Find until a file has a vector layer; Convert to paint layer on a vector layer's card.
