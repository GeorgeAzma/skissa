# Backlog, open questions and known issues

New requests go under the first heading, the owner's words kept; what is done is taken out (its area's doc has it).

## Asked for, not done yet

- **34 bugs found by reading the code** (Dec 27), in `skissa-bugs-unchecked.md`, which is in the owner's main Claude chat and not here: "They can wait." The 11 worst are fixed. Ask for the file when its turn comes.
- **Everything a widget group** (after 0.4.28): the top bar and the top right corner become ordinary groups whose items come from the tool in hand ("I may want to have it pinned to the top right"; the window can always be closed and minimized; a tool's bar the owner changed stays changed for that tool, right click resets). An item's look comes from its size, with no style option: 1x1 a value over its name, wider a slider, taller upright, sized by pulling its edge by whole tiles. No widgets that control other widgets. Before it, a table of every tool's bar: what is on it, what an artist changes while working, what goes.
- **A smaller download** (271 MB zip): "I like having some of them, but at the same time they take too much space considering I am gonna ignore most of them." Rakurri's bundle is 59 MB for 231 brushes; the 22 Skissa shows (`curateBrushes`) need 9 MB of presets and 6 MB of tips and patterns, so a bundle of those saves about 44 MB. Brushes of the set someone brought back, pinned or tagged must keep working after the update (copy them into the profile first). Then: templates' `.source` files, the SeExpr examples, ICU's data (12 MB).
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
- **The very first start takes about 24 s** (a new user's; the page is there after 1.4 s and says Getting ready…): 11 s reading resources (making font and brush pictures, `KisResourceCacheDb::addResources`), 10 s in the main window, much of it `curateBrushes`, where each of 45 renames makes every resource model ask its query again (`KisAllResourcesModel::renameResource`). Turning off SQLite's waits for the disk gains nothing.
Proposed and not built yet; build from the top when there is nothing else, remove what is done or declined.

- **Approved by the owner (November 2026), in this order** (and later all the items below but Fewer settings, Vector and the small ones; the selection outline is wanted visible but easy to hide, now a zoom pill switch):
  7. Retire Krita dialogs: Image size, Color space, Layer properties and Export are done; the rest only have Studio's style.
  9. Cut text nobody needs: "… options" group titles are cut (`groupTitle`); left: a sweep of a fresh UI tour for headers in small popups and labels repeated in tooltips.
- **Transform's turning point catches the middle:** a drag from the very middle of the box moves the point it turns about, not the picture. It shows under a hovering pointer, but the middle is where a small paste is grabbed first. To weigh: a smaller reach, or only with a key held.
- **Selections:** the one lasso, rough shapes snapping clean, following edges, the edge flash and a still soft edge (`StudioSelectionSoft`, a shadow fading outside; the owner is trying it against the ants and may want it more visible) are done; left: "Snap to edges" on any selection. A tap can't pick similar color: a click starts the lasso's corners.
- **Groups:** what is left is in `groups-plan.md`.
- **Old UI to retire or restyle** (the owner said all of it may go): what `docs/skissa/ui-review.md` lists as left.
- **Fewer settings:** only cuts that lose no function (the owner's rule). Done: the eraser's cursor rows show only with its own switch on, the tooltip delay under Tooltips. Rare rows fold under each card's More (EXR profile, memory, fonts, the color sampler).
- **Vector layers (low):** the owner never uses them. Quick wins only: vector choices out of new-layer menus and Find until a file has a vector layer; Convert to paint layer on a vector layer's card.
