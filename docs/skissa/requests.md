# Owner's requests (December 2026)

Every request from the owner's long December list, so none is lost to a new session or compaction. Mark `[x]` when done, `[s]` when answered with suggestions only (waiting for the owner to pick), remove a line when the owner declines it. Kept in the owner's order, grouped by area.

Decisions areas 1–5: done
Decisions area 6: done

## Crashes and data (first)
- [x] After reopening from an autosave, Save asks for a name again; it should save over the file the autosave came from.

## Layers panel
- [x] Layer right-click: while a submenu is open the main menu can't be clicked; submenus should open on hover.
- [x] More submenu (Flatten layer, Isolate, Pin to timeline) is mostly useless: Isolate to the eye's right click, drop Pin to timeline, Flatten as a button somewhere handy. (Isolate on the eye's right click, for that row; Merge down on ⋯; Pin to timeline left the menu, still in Find.)
- [x] Convert to: "Alpha into mask" vs "Transparency mask": explain, merge if sensible. (Under ⋯: Paint layer, Group, Filter mask, Make a mask of it, Split transparency into a mask, Selection.)
- [x] Wrong color at the rounded right end of a color-tagged row.
- [x] Blend mode text on rows unreadable, especially when selected.
- [x] Thumbnail hover preview: use Lanczos3? (Read at twice the size and brought down with Lanczos, as the rows are.)
- [x] Lock / inherit alpha / alpha lock: one set beside "+" for the active layer instead of on every row; eye left or right; drop "New layer" text; drop "+ New" from the row menu; what to do with Convert to; Flatten as a button.
- [x] Clicking between layers creates layers by accident: find a better gesture. ("+" in a gap only after a 400 ms rest; a quick click picks the nearer row.)
- [s] Blend mode as icons (icons / icons+text / text).
- [x] Wasted space at the left of rows (eye column). (Checked in a capture: the column is the eye's width, 22 px.)
- [x] "+ New layer" centered? and the text when the panel is minimized.
- [x] Colored rows: hover/selected highlight must stay clear on any color. (A stripe and a light wash.)
- [x] Layer styles: clicking a selected style again doesn't always deselect; the selected highlight is too weak. (A ring marks the one being changed; off styles show faded.)
- [x] Layer styles: right click disables a style; inner shadow needs distance and angle (Shape effect too); many styles lack angle; Bevel is ugly, make it principled and soft. (Angle dial for shadows and bevel, one light; soft bevel defaults.)
- [x] Shape effect: inner shadow distance and angle. (Shape's Shadow tab has distance and angle, and Inside makes it an inner shadow.)
- [x] Layer styles color swatch: click opens the picker; another way (middle click?) sets the current color; dragging the current color onto any swatch must work without closing popups. (Any color field: middle click takes the paint color, a dropped color is taken.)
- [x] A color drag started outside an open popup closes it on the press (KisPopupCloser); keep popups open for color drags. (A press on a drag source, `KisPopupCloser::markDragSource`: color swatches, the rail, the top bar, closes popups only when let go without a drag.)
- [x] Ctrl+E on a filter mask merges it into its parent; easier flatten for masks. (The action was disabled on masks; now any mask merges into its layer, groups and vector layers flatten.)
- [s] CSP-style clipping as an option over Krita's groups (same data underneath).
- [x] Layer name rules → colors ("color" green, "lines" blue) in Settings; other automation of repeated chores; stripe vs full row color option.
- [s] Linear-light / OKLab layer blending for Multiply and the like; linear as default?
- [x] Paste into the same layer (Ctrl+Shift+V?). (Krita's paste_into already does it as a floating transform.)

## Tags, brushes, brush editor
- [x] Tag tooltip (Ctrl+click add, Alt+click leave out…) as icons and bold keys instead of a text block.
- [x] Creating a new tag: spacing issues.
- [x] "★" tag when adding brushes reads odd: call it "All".
- [x] Selected tag: a background, not just bolder text (emoji names can't look bolder).
- [x] Brush search seems to only search the hidden tag.
- [x] Brush list wheel scroll skips brushes: sensible step.
- [x] Saved a brush under a new name and can't find it in the panel (bug?).
- [x] Brush right-click: make the tags it's in obvious (not just × vs +).
- [x] Picking a brush switches to the brush tool.
- [x] Shortcuts assignable to brushes (from the brush's right-click / card). (Key… on a brush's right click; `KisStudioBrushKeys`, setting `StudioBrushKeys`.)
- [x] Pressure smoothing starts from the pen's first real reading and keeps the last real one at the lift (answer 16).
- [x] One-euro filter on the pen's barrel rotation (answer 17, `KisPaintingInformationBuilder::filteredRotation`).
- [x] Eyedropper button in the color panel, the color sampler tool's action (answer 28).
- [x] Shift+E for the Fill tool (answer 27). 1–9 stay Tool 1–9 on the rail: moving them to effects would take them from the tools; ask the owner which keys effects get.
- [ ] One picker that searches tips and patterns together (answer 13): not started.
- [ ] Push in the brush list (answer 25): no special row (the owner turned down a pinned row as a hack). Brushes, Push, the lasso, fill and the other tools become one kind of item, put in any list, tagged, pinned, colored and ordered with the same gestures; picking one sets what the pen does. Build it as part of the one item model (`groups-plan.md`).
- [x] "Fine brush" with a pencil icon: odd name; hide it.
- [s] Brush renames: suggest simpler names (Super soft → Haze; Incredibly smooth?).
- [x] Per-layer brush memory off by default, on in Settings (answer 38).
- [s] G-Pen like CSP's: is Krita's the same? differs from Size?
- [x] Texture tab: bugged large gaps between sliders.
- [x] Color tab: "Build up" sometimes does nothing: grey it out with the reason or remove.
- [s] Mask + texture system more intuitive/powerful while staying Krita-compatible; texture search including tips (unify?).
- [s] MyPaint brushes: textured tips?
- [s] Opacity brushes stack unnaturally; most natural way to lay paint.
- [s] Smooth pressure makes thin starts/ends; principled fix for pretty line art.
- [s] Pen rotation jumpy: principled smoothing/prediction, else skip.
- [s] Replay saved strokes with other brushes (rare, hidden, off by default).

## Color
- [x] OKLCH triangle: dragging past the tip should pick the most saturated color (nearest point, Euclidean).
- [x] Color tool inside the color panel? (The eyedropper button.)
- [x] Fill with transparent color / color alpha. (Opacity strip in the color panel, from the picker's style menu: answer 41. Fills with it are unchecked.)
- [x] Changing color while a color drop is live recolors the live fill.
- [x] Middle click on swatches sets the current color (see layer styles). (Every color field; palette swatches not yet.)

## Fill
- [x] Gap size goes to 64 px.
- [ ] Close gaps by hand while the fill is live (strokes refill).
- [x] "Under lines" leaves gaps between strokes (hair example): fill the whole shape.
- [s] Speckles, partial fills: a more principled line-art fill. Proposal: on the line-art path, flood with gaps open, then cut the flood at its narrowest necks: distance transform of the flood's own shape, union-find by descending distance, two parts kept apart where the neck is no wider than the gap and under 0.7 of both parts' widths (cost independent of gap size; an exact distance transform `distancesSquared` is in `KisLineArtFill`). Build it once a real failing case shows Krita's gap closing at fault.
- [s] Is the Fill tool needed with color drops?
- [x] Tested on a real anime picture (a group per part: lines, clipped Multiply shadow, color): a drop with another part's layer active painted unseen under it, and with a lines layer active flooded the whole character (skin has no outlines); the drop now changes the layer seen there (`seenLayer`). The hair rule chained across a whole character and cut it straight at 64 px windows (a hair mass and a face counted as strands); a strand is now at most 3 gaps wide. Line-art preview reuses its lines and its gap search's flood (hair: 1.8 s to 0.2 s).
- [x] Still wrong: a drop in a thin stripe (a lapel) joins hair strands across the picture (the strand rule; the merge tree below removes it).
- [x] Owner's direction (Dec 6): line-art fill from first principles, not heuristics. Plan: the distance field of free space (everything not ink) and its merge tree (union-find by descending distance, 0-dim persistence): peaks are regions, saddles are gaps; two regions stay apart where the neck is narrow for the thinner one's thickness (one ratio, scale-free), which replaces the gap size, Auto's search and the strand rule. Regions thinner than the strokes inside the chosen region's outline are taken in (texture, and under lines alike). Continuation, if measurements show it is needed: tensor voting on the ink's orientation adds implied contours as faint ink before the distance field. The click picks the most stable tree level, as color fills do (one model for both). Built once per picture change; hovering becomes a lookup (fixes the slow preview). Steps: Python prototype on the owner's line art and the drawn cases scored by missed/spilled against today's fill; tune the one ratio; port behind `KisLineArtFillTest` (`testImage`) only if it wins everywhere. **Approved (Dec 6): build it, resilient and fast (GPU only if it pays); afterwards explain the idea and its inner workings to the owner in depth, who wants to reuse it in other projects and shaders.**
  - Prototype: `C:\code\krita-deps\fill-lab` (`mergetree.py`: numba union-find over the exact distance field, the frame a wall; `python -I mergetree.py lineart.png out 0.5 x,y …` writes random-color flats and seed fills; `score.py cases 0.5` scores the unit test's drawn cases, dumped by `KRITA_LINEART_CASES=<dir>`; `lineart.png` is the owner's line art (all `lines` layers of their next-time.kra). Cost on 1905×1479: distance field ~0.35 s in scipy, flood ~1.7 s in numba (port in C++ and on threads).
  - Learned: (1) a neck against the image frame is the background narrowing, never a gap (else the background split along straight lines); a gate on "a stroke ends near the neck" was too strict (two overlapping strokes leave a channel with no end near its middle). (2) With rule "apart where the neck < 0.5 × the thinner side's peak" the owner's drawing segments well: hair, face, each finger, the lapel stripe alone, ear, gun parts, one background; the lapel case today's fill gets wrong is right. (3) Drawn cases: closed rings, sketchy box, thin band perfect; rings with openings 4–56 px close but bulge 27–498 px at the opening (the watershed boundary isn't the chord); a 70 px opening in a ring 60 px from the frame leaks (the outside corridor is thin, so against it the opening isn't narrow: judge a gap by the contour it completes, e.g. opening against the enclosed side's outline length, tracked in union-find as edge count); stroke-by-stroke hair misses its slivers (needs texture: regions about as thin as the strokes, inside the chosen region's outline).
  - [x] Prototype finished (Dec 6, `mergetree.py`; the first version kept as `mergetree_v1.py`): every drawn case 0 missed / 0 spilled with no gap (hair 1 px), the owner's six seeds (hair, face, finger, lapel stripe, ear, muzzle plate) each alone, 396 regions. The rules: (a) the frame is not ink (the picture goes on past it; a 70 px opening 60 px from the frame then is a real saddle), a saddle touching the frame still always merges; (b) apart if d < 0.5 × the smaller peak, or if d < 0.5 × the enclosed side's peak (enclosed = shorter outline, counted as 4-neighbour edges to unflooded pixels in union-find) and the opening 2d < 0.25 × that outline and both ink points across the neck (nearest ink, and the nearest ink on the opposite side within d+3) lie on ink components at least 2d across (specks don't complete contours; without this the sketchy box split between its dust); (c) each kept neck's chord, a 4-connected line between those two ink points, is drawn as ink, the distance field built again and flooded once more (bulges gone); (d) texture: a region is a strand when its peak < 6 × the median ink half-width on the ridge of the ink assigned to it (hair slivers peak ≤ 11 at half-width 2; the owner's thinnest wanted region peaks at 36); a click on a strand takes every strand it reaches through touching strands, a click elsewhere takes only its region. Ink takes the label of its nearest free pixel. Tried and dropped: a looser "narrows at all" share (0.8) for the contour rule split the muzzle plate around its hole.
  - [x] Built (Dec 6): `KisLineArtRegions` (C++, threaded exact distance field, radix-sorted union-find flood, chords and a second pass, strands, flats), cached per picture; a drop's Auto and Auto flats use it, a set Gap stays Krita's gap closing. Every drawn case 0 missed/spilled with no gap (`testRegions`), the owner's six seeds each alone; 0.6 s per picture, a click 20 ms. How it works, for reuse and shaders: `docs/skissa/mergetree.md`.
  - Weighed and dropped (Dec 7): strands by the click's most stable tree level instead of the 6× ratio. Strokes between strands (2–4 px) are as wide as the hair's outline against the face (3 px), so no level parts hair from face; what does is the areas' thickness against the lines', the ratio already used (any factor from about 6 to 15 gives the same result). Revisit only if hatching chains into hair on a real picture.
  - [ ] The Fill tool's Auto still sizes a gap: it fills by color on the whole picture, where dark colors count as walls. Use the regions there too (cut the color flood by them), if the owner wants.
- [ ] Suggested panel corrections for a drop's guesses (owner to pick): which layer it painted (seen / active / new), and what stops it (lines / colors); reading only the line layers when lines are split over groups; recolor keeping painted shading.

## Selection
- [x] Selection additive without Shift (bug).
- [x] Soft/Grow wheel step 1 px, not 3.

## Canvas, view, overview
- [x] Zoomed-in Lanczos3 looks blurry and rings (halos at edges): fix the high-zoom filter (sharp but not harsh). (Sharp bilinear above 100%; still to check on the owner's halo image.)
- [x] Overview: vertical right-drag turns the view in 15° steps; the wheel zooms the overview itself; a right click shows it whole again (answer 21).
- [x] Crop layers to the canvas in the image page (when paint lies outside) and Find (answer 23).
- [x] Remove the Bilinear zoom option unless it's noticeably faster. (Smooth samples as cheaply; saved Bilinear reads as Smooth.)
- [x] "Zoom by dragging sideways": explain or remove. (It only turned the zoom drag's axis: out of Settings.)
- [x] Overview: right-click reset gives a different zoom when rotated.
- [s] Overview rotation by fixed steps (drag up/down) instead of view-dependent; wheel zooms the overview itself.
- [x] Mirror on the zoom pill mirrors at the view center, not the cursor.
- [x] Squint and other pill toggles change icon when on/off.
- [x] Rotation readout on the pill: same font, wheel changes it.
- [x] On-canvas handles (selection, transform) badly antialiased. (Handles centered on device pixels so their 1 px outlines are crisp; GL drawing not done.)

## Tools
- [x] Push never changes the layer; acts like a brush: its modes and a ratio Size on its bar, pressure sets strength, the brush's string smoothing, each stroke one undo step (`KisStudioToolStrip::addPushModes`, tools.md). Stays sharp? not looked at.
- [x] Push/Liquify on several selected layers (the layers' jobs shared one worker and crashed; each has its own copy now, `KisLiquifyInPlace::transform`). Checked: 6 strokes on two layers, no crash; whether both layers moved is not checked by eye.
- [s] Shapes, lines as brushes with special engines; all tools as brushes / one panel (groups idea).
- [s] Right click redesigned from intent; remove useless Krita rings/popups.
- [s] Shortcuts review; shortcuts for common effects.
- [x] Default effects as filter masks: owner prefers direct pixel change. (Pixels by default; the mask button and Settings keep masks. A profile that saved the old default keeps it.)

## Effects
- [x] Color effect overloaded: icons, layout, fewer presets; multi-channel curves (shift-click R,G,B); alpha curve. Six presets in one row; tabs and axes are ramps (names in tooltips); RGB tab has R, G, B, A with Shift-click for several (Shift not testable with posted input: check by hand); alpha curve `curve_alpha`.
- [x] UI cut off / tiny sliders at 1080p (Color effect, home screen…). Effect panels take up to 80% of the canvas before scrolling; the start page's large picture fits the room under the tiles and Custom (built, not seen at 1080p).
- [x] Right-click on a curve point removes it (all graphs). (Studio curves already did; Krita's curve widget now too.)
- [x] SDF / Jump Flood effects: distance gradients, outlines, glow, etc. (the Distance effect)

## Time-lapse and animation
- [x] Recording: Save button with a dropdown/right-click ("Save MP4", "Save frames"…) instead of ⋯.
- [x] Duration, speed, per-action vs per-time settings, minimal. (Nothing added: the dragged length is the duration and speed; a frame per step beats per-time, which films pauses.)
- [x] MP4 quality too low; intro transition slower/uglier: faster or remove; no log file unless error; GIF slow.
- [x] FFV1 MKV? No: it plays almost nowhere; Save frames is the lossless one.

## App-wide look
- [s] Secondary darker gray for inner surfaces (rows, palette)?
- [x] Text: nicer, more modern font / ClearType / slightly bolder. (Segoe UI Variable Text, grayscale antialiasing: answer 35.)
- [s] Rounded rectangles / antialiasing polish (skip if not significant); ClearType for icons?
- [s] Icons and widgets instead of text in Settings; simplify Settings.
- [x] Interface scale setting; UI looks small at 1440p: check Windows scaling. (Size slider 75–200% in Settings → Appearance → Interface: answer 36. Snapping to whole device pixels not done: the screen's scale isn't known before Qt starts.)
- [x] Cursor shapes as pictures in Settings → Cursors (answer 34). Pressure curve and smoothing preview pictures: not done.
- [x] Title shows ".kra": hide the extension unless it isn't .kra.

## History
- [x] Snapshots: how they work, recover a snapshot (as .kra?). A snapshot's right click: Save as image… and Open as new image.

## Housekeeping
- [x] Haiku scan of the repo (its null guards, 30 Hz clip timer and Title Case strings fixed): outdated docs, quick bugs, cleanups, text, todo items, full refresh rate, crashes.

## Decisions area 6 (answers.md 37, 26, 30, 9, then the code review)
- [x] 37: a snapshot's right click: Save as image… (.kra) and Open as new image.
- [x] 26: the right-click radial (replaces the pen panel). Verified in the app: tap opens it, drag toward Undo and release undoes.
- [x] 30: the Distance effect (Width, Offset, Falloff, Rings, Near and Far colors). Verified: outline, rings and falloff on a stroke.
- [x] 9: linear blending: a Linear switch at the bottom of a layer's blend mode picker (Multiply, Screen, Add, Overlay, Add (glow), Glow dodge), only in images that aren't linear. Verified: the switch shows, a mode picked with it on is kept as the linear twin. Not compared by eye on colored paint; .kra round trip checked in code only.
- [x] Verify the code review's findings, fix the real ones, delete the false ones. Two fixed (squint poll, the brush list's drag ghost), two false.

## Verify 0.4.16 and finish (Dec 6; resume here)
Work in this order; tick as you go. Read `docs/skissa/devtools.md` "Testing beside the owner" first: the apart twin now has its own profile (`Skissa dev apart`); before that it shared the installed app's, which the owner keeps open.
- [x] Checked in the app: layer locks beside +, ⋯ (Convert to, Merge down), color label stripe and wash, the right-click radial (empty recent slots stay faint), the Color effect's R G B A tabs, the layer blend picker's Linear switch, the color picker's eyedropper and Opacity strip, sharp zoom at 300%.
- [x] Distance effect: one ramp over the distance (From, To, Repeat), Outline / Inline / Glow / Shadow / Rings as ramps. Checked in the app: Outline, Glow and Rings on a circle and a stroke, the bar's checkerboard. Not checked: a drag on the image, editing a stop's alpha.
- [x] Checked in the app: the overview's turning (15° steps by a right drag), wheel zoom and right-click reset; brush keys (right click → Key…, the key picks the brush); a snapshot's right click and Open as new image; the tag menu. Fixed on the way: the interface Size slider never showed (wrong id); a copied image (Open as new, Create copy) emptied the brush list until a tag was picked; the time-lapse fade over the overview covered half the picture (it is what read as a white overview; now a short band).
- [x] Checked in the app: brush tooltips (stroke and name), Color by name (a layer renamed "line" gets the blue stripe and wash), the Distance effect's drag on the image (sideways sets To) and a stop's alpha (bar, swatch and image follow), Save as new. The time-lapse GIF's ffmpeg graph run on test frames: intro, dissolve, painting, held end, 720 px at 15 fps, under half a second. Fixed: Save as new opened Krita's old dialog (helper text, five thumbnail buttons); it now saves the copy at once as "Flow 2" (next free number), its picture kept, and picks it.
- [x] The Brushes section showed only its title while the twin shared the installed app's profile; in its own profile the brushes show.

## Ratings picks (Dec 6; `ratings.md`)
- [x] Crash risks (fixed, see `ratings.md`): Under lines' `d.found.result()` uncaught; `blockingMap` callers in KisColorAreas, KisColorDrop, KisStudioSelectionAdjust; `processEvents` in `KisStudioEffectOverlay::keepBeforeClosing`.
- [x] Merge overlapping effects: neither is lossless, so both stay. Radial blur's rays stream from one middle (god rays), Light's Star is each light's diffraction; they already share `shineOf`. Shape's Grow, Bevel and moved Shadow have no ramp form, so folding Shape into Distance would lose them; the overlap is only that both draw outlines and glows.
- [x] Linear on by default for the light blend modes in new layers (the switch remembers; existing layers untouched). Upstream reads the plain mode already (`skissa-linear` attribute), so files stay compatible.
- [x] Retire: the mixer, LUT, compositions and grid panels were already not built; Bezier and magnetic selection already off the Select slot; Krita's covered filters already in `KisRetiredEffects`. Measure left the Guides slot (Find opens it). Compare layers is a peek: Alt+C tapped shows the lower layer in place of the upper, held it goes back when let go.
- [x] Heavy effects off the GUI thread: they already run as a stroke; `waitForDone` in `KisFilterManager::apply` only waits for work queued before (a stroke still drawing), so nothing is won and the order would be at risk. Left as is.
- [x] Color drop: a drop by color already commits the preview's area (`previewCovered`); a drop on line art fills again through Krita's fill for antialiasing, the selection and patterns, which the preview leaves out, so reusing it would change the result. Left as is.
- [x] Pinned brush settings: the re-read is compressed and skipped while nothing shows it (`slotUpdateOptionsWidgetPopup`); reading only pinned rows would split Krita's one `readOptionSetting` for about a millisecond. Left. Picking layers: layers whose paint doesn't reach the spot aren't read.

## Ratings list, second round (Dec 6; numbers from the sorted list in the ratings session)
Approved:
- [x] 2. Move what's selected: a plain drag inside moves the pixels (in Replace); Ctrl+drag, Krita's replace key, draws a new selection inside; Add and Subtract still draw from inside (`tools.md`).
- [x] 8. Zoom pill: kept. By default it holds only the looks (mirror, values, squint), the zoom and, with a selection, the outline switch; badges show only while their mode is on and a click turns each off. Grid and any other switch can be added from its right click.
- [x] 10. A gradient dropped on an area: already built (`KisStudioGradientDrag::dropOnCanvas` fills the area a color would, its ends left as handles to drag).
- [x] 12. One gap closer: already one law (Area and the Fill tool both take 0 as Auto through `KisColorDrop::autoGap`). Left: the failing fill image, from the owner.
- [x] 13. Tool forms: Move's three layer choices on the bar, their box tucked; Fill's Anti-aliasing, Use selection as boundary, Use custom blending options and Reset behind its ⋯; the colorize mask's Update on the bar and its four switches behind ⋯ (its colors and amounts stay in its form). Checked in the app.
- [x] 14. Detail, Blur and Smooth average in linear light: new effects carry `light` (old masks and Krita's own blur ids keep their look); 8- and 16-bit images are decoded as sRGB unless their profile is linear. Not compared by eye yet.
- [x] 15. Selection gestures: the snapped shape already shows while held (`KisSelectionGestures`); a ghost before the 350 ms would flicker while drawing.
- [x] 16. Tweaked brushes: lists show a dot (`kis_preset_chooser.cpp`), and so do brushes pinned to the rail (`RailButton::tweaked`, drawn when the rail repaints). Not checked in the app.
- [x] 17. Trim "Convert to" only if no function is lost. Isolate stays as it is. Nothing to trim: its six entries (Paint layer, Group, Filter mask, Make a mask of it, Split transparency into a mask, Selection) each do something the others can't.
- [x] 20. Glass cost: already measured at about 0.1 ms a frame (glass.md); caching the frost would save nothing noticeable.
Wanted, held: 18. Shader effects: so well made that a few lines can recreate any Skissa effect. Design first, with the owner.
Not decided (owner unsure; bring a proposal, don't build): 3 one brush sorting (keep colors for recognizing kinds), 4 one deform tool (only if strictly better; perspective stays), 5 one brush editor (owner thinks of widgets as on-canvas editors), 6 blend mode grouping (not principled enough as proposed), 11 palette with pinned colors (palette not always shown), 19 tap picks similar color (feels odd).

## Opens in Krita (Dec 6, approved)
- [x] A check of the open image against upstream Krita, opened deliberately (Find, the image page's ⋯; never shown unasked, no badge for artists who don't use Krita). Each layer or mask that differs, with its thumbnail: **error** (no fallback: lost or can't be read), **warning** (falls back or looks different: Skissa effects on masks, OKLCH and Glow modes falling to Normal, linear blends mixing in gamma), **info** (written differently but looks the same). One-click fixes where there is one (bake the mask, nearest Krita mode, bake the layer). A preview of the image as Krita would show it (each layer with its fallback). Sweep `kis_kra_savexml_visitor.cpp` and the filters' ids for every Skissa-only attribute, not from memory; a dev round-trip test against `C:\code\krita-deps\build-upstream` keeps the list honest.

## Text, polish and squint (Dec 6)

- [x] Text looks heavy, loaded and blurry everywhere (settings, menus, rail key badges): find what changed (hinting, weight, gamma, ink) and make it as crisp as it can be without ClearType.
- [x] Test the pen and Tablet area: rehaul, maybe one widget in Settings instead of two buttons. Design: in the Tablet card (`KisStudioSettings.cpp`, "pen"/"tablet"), replace both buttons. (1) A pen pad: a soft squircle area (~120 px tall) to scribble on; strokes are drawn with width from pressure run through `tabletPressureCurve` (so the Pressure card's curve shows its effect live), a short line from the tip shows the tilt with `tiltDirectionOffset` applied (so Tilt offset visibly turns it), quiet values in a corner (pressure %, tilt °); strokes fade a couple of seconds after the lift; right-click clears. Mouse works too (full pressure). (2) Tablet area as a choice row in Settings (registry, kritadisplayrc `wintabResolutionMode`: `wintab` "Tablet's own", `virtual-screen` "All screens", `custom` "Custom"), shown only while Windows Ink is off; Custom reveals X, Y, Width, Height rows (`wintabCustomResolution*`); a change calls `KisDlgCustomTabletResolution::applyConfiguration` at once. Keep TabletTestDialog reachable from Find only if something still needs it.
- [x] Brush icon in the brush row (top bar "Flow" pill): squircle corners, not square.
- [x] Changed dot on brush tiles: on the left, since brushes come from the right.
- [x] Squint blur breaks past 300% zoom; zooming in/out with it on feels slow and laggy (fix, or at least smooth the transition).
- [x] Layer row blend mode label: too little gap before the clip icon; the label looks too defined and ugly.
- [x] Settings, the owner's picks (read `settings.md` first; no regressions, no visual glitches; principled, minimal, in the common theme):
  1. Each card shows what it changes, live, beside its rows: the pressure curve with a stroke drawn under it that follows the curve as it is edited (like the brush editor's smoothing preview; done: `KisStudioPenPreview::pressureStroke`, the pen pad), cursor settings as the cursor over a sample stroke, look settings as swatches.
  2. Many settings are fine if they are easy to browse and find: rare rows fold under a "More" in their card (remembered), Find stays the way in; better than VS Code's long searchable list.
  3. A "Changed" view: only what differs from the default, each with its reset.
  4. Fewer, larger sections; lighter section headers than the caps (BRUSH, ERASER).
  Done: cursors over a sample stroke, swatches for checkerboard, pixel grid and selection; the Changed view lists only changed rows, each with a reset; six sections (Canvas under Appearance, Files under System) with quiet sentence-case headings; More folds in Cursors, Interface, Saving, Starting and Speed. Squint past 300% showed only grey (the read came back mostly empty) and is fixed. The pad's "°" needs a tilting pen to see; the source is right.

## Next (Dec 7, owner: "finish everything, start with lasso smoothing and push brush")
1. [x] Lasso smoothing: the freehand line trails the pen on a string from the brush's smoothing (`tools.md`). Then the rest of D.
2. [x] Push as a brush (answer 25): done but the brush-list entry (open under "Tags, brushes").
3. Then: finish B (timeline, its session holds uncommitted edits), E, and the open items above, in list order.
4. [ ] Reference panels feel odd: rethink references from intent (an image the artist looks at while painting) before fixing details.
5. [x] Panels can't be resized from a corner: the bottom of a group's resize edge is a corner, sizing the width and the last panel's height at once (`dragLast`; not yet tried in the app).
6. [x] Brush latency vs hold to sample: hold to sample never waited; Krita's helper painted no dab at the press (only on a move, or at release for a tap). Every brush now dabs at the press (`initPaintImpl`); a hold still cancels it to sample.
7. [ ] Release the finished changes (owner asked Dec 7): blocked while other sessions' edits sit uncommitted (`skissa-release.py` needs a clean tree); release once they commit.

## Second list (Dec 6, evening; work in this order, one fresh session per area)

Decided with the owner: the failing fill, the Tab freeze, the white overview, Sky icons and inner surfaces are fixed; the brush renames, the performance list, the November hand checks, layer-style drops, answers 20 and 39, file versions and G'MIC are dropped. Light and Radial stay unclipped (a tuned look), Feather stays Krita's, WinTab falls back to Windows Ink already.

**A. Small items** (one session):
- [x] Isolate mode: similar-color selection, the fill and the color drop sample only the isolated layer. (Already so: in isolation `KisImage::projection()` is the isolated layer's, and Solo hides the others from the projection; all three read it.)
- [x] Paint outside the canvas: Krita's Image > Trim to image size already cleans it; make Find reach it from "clean outside", "crop layers", "off canvas" (no new UI).
- [x] Vector layers: vector choices out of new-layer menus and Find until the file has a vector layer; "Convert to paint layer" on a vector layer's card.
- [x] Palette panel sized to its content (or resizable); every color list starts with "no color". (Item colors start with none; layer labels already did. The palette takes its rows and the picker the rest, checked with a 2-row and a 7-row palette; the line under the panel resizes it.)
- [x] Eraser vs per-layer brush memory: check that switching layers keeps the eraser state the artist expects; fix or drop. (While erasing, picking a layer swapped the eraser's brush for the layer's: now erasing stays as it is.)
- [x] Esc leaves canvas-only (Tab) mode. (After a selection: the first Esc deselects.)
- [x] Find of an effect while a group or vector layer is active: add it as an effect mask on that layer instead of doing nothing.
- [x] Old UI: Transform's "Filter" with greyed Reset/Apply, Measure's readout, the on-canvas brush editor's "No settings chosen" and "Opacity: 1", Bezier and magnetic selection forms, the line tool's grey "Snap eraser" (tuck or restyle, `KisStudioToolStrip` `tuck`). (Done: greyed push buttons tucked like greyed switches, the brush HUD shows all a brush has when nothing is chosen and fractions in percent, Measure on one line without captions, the line tool's Snap eraser away while not snapping; Transform's Filter is Smooth or Pixel in its ⋯; Curve's smoothing and angle snap are ⋯ switches, the angle shown while snapping; Magnetic's values without the title or Complete and Discard, its threshold on the bar. All checked in the app.)
- [x] Krita Preferences pages Settings doesn't cover: none left; every Preferences setting is a Settings row or retired on purpose (`forgetRetired`). The Advanced fold is the cards' More.
- [x] Home screen preview: confirm it can't show a blurry autosave thumbnail; remove the item. (It could: an autosave has no merged image, so Home showed its 256 px preview; autosaves now write it at 1024.)

**B. Animation timeline, redesigned from intent** (one session): start from what an animator does (draw a frame, hold it, see neighbours as onion skins, play, retime, loop) and design the fewest gestures for that; reuse `KisStudioTimeline` where it fits. Fix the hold-edge and block drags giving unexpected keys, pin-to-timeline, a sensible default size, then turn it on by default. (Found in the code, `KisStudioTimeline.cpp`: a hold's edge drags only between two keys, so the last drawing has none (`mousePressEvent`, `k + 1 < keys.size()`); a moved block lands on later keys and Krita's move command overwrites them (`mouseMoveEvent` clamps only at frame 0; `moveKeys` moves every channel's keys at those times).)
- [x] Drags: a moved block or hold stops short of (or jumps past) other keys of any channel; the last drawing has an edge (past the end lengthens the playback range, shorter puts an empty drawing where it ends). Checked in the app.
- [x] Pin in the timeline: a pin at a row name's end (on hover, or quiet when pinned); Pin to timeline leaves the layer menu in the Studio.
- [x] Size and place: under the canvas across it (no title bar), shown for an animated image; ruler and four rows. On by default (`StudioTimeline=false` keeps Krita's).
- [ ] Left for later (not asked yet): the timeline's height following its rows; glass for the bottom strip (it is a dock outside the canvas, so it has the window's fill).

**C. Settings rehaul** (one session; done): the four picks under "Text, polish and squint" (live previews beside rows, "More" folds, a Changed view, fewer larger sections) (the pen pad is done). Read `settings.md` first; another session may hold `KisStudioSettings.cpp`, so start after its commit.

**D. Selection redesign** (one session): one simple selection bar with every option; soft edge wider and softer, outline easy to see and never missing ("Mask color" kept only if useful); lasso line easier to see without being louder; lasso smoothing like brush smoothing; handles to reshape, "Snap to edges" on any selection; a tap picks similar color. Read `tools.md` and `ui-review.md` (selection outline).
- [x] Soft edge wider and softer: sigma half the reach (was a third), dragged and turned by ratios up to 1000 px (was linear to 200).
- [x] Lasso smoothing (see "Next" 1).
- [ ] One simple selection bar with every option (modes, Grow, Soft, Follow edges, Deselect, Invert, similar color's threshold); check what `KisStudioToolStrip` already mirrors and what Krita's options panel still holds.
- [ ] Outline easy to see and never missing (`KisSelectionDecoration`; the dimmed-outside plan in `ui-review.md`, mockups `selection-outline-mockup*.png` at the repo root); keep "Mask color" only if useful.
- [ ] Lasso line easier to see without being louder (`KisToolOutlineBase` paint: a thin dark line under a light one).
- [ ] Handles to reshape a selection (grow/soft handles exist: `KisStudioSelectionHandles`); "Snap to edges" on any selection (Follow edges' step finder applied to a whole outline).
- [ ] A tap with a selection tool picks similar color (the lasso's click starts corners: the tap is for rectangle and ellipse, or a tap held still).

**E. Canvas speed** (one session): Transform's preview turns full quality once it rests (Krita's LoD stroke framework runs full-size jobs only at the end); everything at the display's full refresh rate (find what caps frames: compressors, timers, the canvas update path).

**Proposal for the owner (not to build):** deforming as two things by intent. Reshaping a little by hand is one brush, Push, whose modes are Liquify's (push, grow, shrink, twirl) picked on its bar; it replaces the Liquify tool. Reshaping a whole layer or selection is Move's handles: corners free (perspective), an edge pulled (Bend), a double-click for a grid (warp).

## Third list (Dec 12; one fresh session per area, in this order)

Answered in the session that wrote this (questions only, nothing to build): fill-like selection, CSP's vector tools and what to take from CSP, smoothing vs CSP, speed-based stabilization, phone ideas. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

**F. Keys page and shortcuts** (one session; `KisKeysPage.cpp`, `KisStudioRings`, `KisStudioHoldKeys`, `small-systems.md` shortcuts):
- [x] Assigning a key also records a mouse button that wasn't clicked; side mouse buttons sometimes can't be assigned.
- [x] A changed shortcut works at once (no restart, no reopening).
- [x] The "Changed" pill doesn't filter as expected; the pills look ugly: redesign the filter row.
- [ ] Mouse buttons and modifiers as icons (left, right, middle, side buttons, wheel, Ctrl/Shift/Alt/Space glyphs) wherever an icon can't be misread; review the whole page from intent (UI/UX). Mouse buttons and the wheel are pictures in the key caps; ⇧ was too small to read in the tabs, so modifiers stay words. Left: the whole-page review (keys 1–9 all read "Tool"; the list gets only a few rows under the keyboard).
- [x] Rings (custom radial menus on a key; none exist by default): fold into the right-click menu redesign (G) and drop the Keys page's Rings group, unless G finds a use.
- [ ] Defaults: the fewest, most obvious keys that painters expect, no collisions, and working with a Wacom Intuos Pro's express keys and pen buttons (rotate, smooth zoom, pan, undo, size, eyedropper); check each in the app.
- [ ] Right click (and pen side buttons) can be assigned to a held action, e.g. lasso while held: press starts the lasso, drag selects, release ends.
- [x] Rotate and zoom with one held key: sideways movement turns the canvas, up and down zooms (a key like Space+drag or a mouse button; pick from the existing view gestures so it fits, not as an extra mode).

- [ ] Whole-page review of the Keys page: in a 1280-wide window keys 1–9 all read "Tool"; the list under the keyboard shows only about four rows; the modifier tabs say "Ctrl Shift" (⇧ was too small in this font). Turn and zoom (Shift+Space, Shift+middle) is default only in a fresh key setup: check how it feels.

**G. Right-click menu** (one session): rethink from intent (what an artist reaches for over the canvas): better UI/UX, more useful, quicker to react; decide whether it becomes a ring (F).
[x] First version built (`KisStudioCanvasRing`; not yet tried in the app): ring, drops, size in the middle, undo/redo/straighten, Layer here (again: the one below), fling. [ ] Doesn't appear yet: in the Dec 12 build right click still opened Krita's palette, though `libkritaui` has the ring (`KisCanvas2::canvasPopup` seems to return the palette; find why before anything else). [ ] Left: the artist's own slots (Rings' gestures); Straighten's icon.
Design (Dec 12; build it, no further OK needed): it is Krita's popup palette (`libs/ui/kis_popup_palette.cpp`, barely touched). Replace it in the Studio, keep Krita's for classic.
- What it is for: what the hand reaches for mid-stroke without travelling to the chrome: a brush, a color, the size, undo, the layer under the pen, the view put straight.
- One ring, the Rings' engine (`KisStudioRings`: tap leaves it open for a click, held right click flicks toward a slot and picks on release, so a repeated pick becomes a motion). It replaces the Rings group on the Keys page (F).
- Middle: the current color and the brush's dab at its size; dragging out from the middle changes the size by ratio, as the Size scrubber does. Around it, small paint drops of the recent colors.
- Ring slots: the pinned brushes (or the current tag's first ones) as stroke thumbnails, the current one lit; the artist's own slots by the same gestures as rings (drag to swap, right click to replace from Find, reset).
- Under the ring, one row: undo, redo, the layers with paint under the pen (Krita's pick-layer list), view straight (rotation and flip reset).
- Appears at the pointer at once, whole, on glass (`KisStudioMotion::showFaded`); thumbnails cached so it opens in one frame; hover lights at once; it never covers the spot under the pen (opens centered on it, the middle is see-through).

**H. Panel layout** (one session; `layout.md`): [x] a slow approach doesn't snap (`followSpeed`; not yet tried in the app). [ ] The rest: panels jump to unexpected places, their snap boxes seem larger or smaller than what is seen, and snapping misses where expected. A slow drag near another panel doesn't snap (snap only at fast and medium speed). With "Next" 5 (corner resize).

**I. Pressure curve presets** [x] (`pressurePresets`; checked in the app: shown, a click switches): save pen pressure curves; small thumbnails above the curve to switch and compare, one to add, an X on hover to delete.

**J. References from anywhere** [x] (`fetch`; not yet tried with Chrome or Firefox): a drop from the file explorer works; from a browser (Pinterest and the like) it does not: take web URLs (download), an `<img>` in dropped HTML, and Windows' virtual files (FileGroupDescriptor/FileContents). Check in the app with Chrome and Firefox.

**K. Fill and selection as one engine** (proposal first, owner wants suggestions): enclose-and-fill without gaps (CSP's 隙間無く囲って塗る), lasso fill, paint-unfilled-area brush, fill referring to other layers (https://tips.clip-studio.com/en-us/articles/6283); unified with lasso, Area and the selection tap (D's last item).
Proposal (Dec 12, awaiting the owner's pick): one engine, two results. Select and Fill take the same gestures: a tap is the area under it (`KisColorDrop`'s area, line art across layers, auto gap), a drag is a lasso around everything to take (enclosed regions with their gaps closed, under the lines: Krita's Enclose and Fill underneath), Shift adds, Alt takes away; Fill also scrubs (a stroke over leftover pixels gives them the neighbouring fill). With a selection tool the result is a selection, with Fill it is color. Straight edges by holding the pen still mid-lasso. Also "Select last stroke" (right-click menu) and painting the selection with any brush.

**L. Brushes that know line art and new tip kinds** (proposal first): "stay inside the lines" for any brush (erase along edges, paint inside); ribbon/chain/frill brushes (a tip bent along the stroke); a best-effort CSP brush (.sut) importer.
Proposal (Dec 12, awaiting the owner's pick): (1) "Stay inside the lines", one switch on any brush: a stroke keeps to the line-art area it started in (`KisLineArtRegions`), which gives erase along edges, painting inside and gap touch-ups. (2) Ribbon tips: a new paint op that bends the tip image along the smoothed path, its width by pressure: chains, frills, lace, with no gaps at curves. (3) .sut import: a .sut is SQLite holding tip PNGs and settings; map them to the pixel engine, tips kept exact, the rest approximate. (4) Further off: strokes kept as data (an editable stroke layer, saved as pixels Krita opens plus data it ignores), which gives CSP's vector eraser to crossings, width adjusting by brushing, re-brushing a line, and a stroke turned into a selection.

**M. Phone** (ideas given Dec 12, owner to pick numbers; nothing to build until then): 1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen (a reference or the whole image beside a zoomed-in canvas); 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

**Owner's answers on the Dec 12 ranking** (later; don't start until the owner says):
- Effects crash: dropped until the owner reproduces it.
- Selection redesign (D): decent; wanted most is selection/lasso, fill and brushes as one system with no extra clicks (see K).
- Canvas speed (E): wanted, done in a principled way.
- Keys leftovers (F), panels jumping (H): ok.
- Line-art brushes (L1): erase or paint along the edge is wanted, as any other brush in the UI (a brush setting, not a tool).
- Chain/frill (L2) and .sut import (L3): only if they can work as in CSP with a minimal UI.
- Fill extras: closing gaps by hand should need nothing special (switch to a brush and back); keep only if that isn't already easy.
- References rethink, one tip/pattern picker: only with clear wins and few downsides.
- Timeline: just functional and intuitive; the owner has no opinion on details.
- Editable vector strokes (L4): skipped for now.
- Phone (M): the owner will pick once they've read the list.
- The owner will give feedback on the ring, presets, browser drops and panels once tested.

**N. Tools, fewer and by intent** (opinion given Dec 12; for later, owner to pick). Five intents, one tool each; the rest become settings, gestures or outputs:
1. Draw: one Brush. Eraser stays a mode of any brush (as now). Line: hold the pen still at a stroke's end to straighten it (and a quick shape snap: ellipse, rectangle), so the Line tool and most of Shapes go. Dyna, Multibrush and Calligraphy become brush settings (smoothing kind, symmetry as a view switch). Curve stays as "draw, then bend".
2. Areas: Select and Fill as one gesture set (see K): tap = area, loop = enclosed, scrub = where the pen went, Shift adds, Alt takes away. Rectangle, ellipse, lasso, polygon, Area, similar color, magnetic, Enclose and Fill and the Fill tool collapse into it; the tool only says the result (selection or color). Gradient is a fill whose drag sets its direction. Rectangle and ellipse come back as the shape snap of a loop.
3. Reshape: Move with handles on the picture (corners free for perspective, an edge pulled to bend, a double click for a grid) plus the Push brush; perspective, warp, cage, mesh and Liquify as modes go. Crop is Move on the canvas's own edges (canvas size).
4. Text: as it is, typed on the canvas.
5. Look: sampling is a hold on any tool (exists); zoom, pan and turn are gestures, not tools; Measure becomes a guide that shows its length; assistants and guides are one Guides with snapping.
Rail: Brush, Select/Fill, Move, Push, Text, plus what the artist pins. Smart patch becomes an effect brush (Patch). Keep a removed tool reachable through Find while people relearn.

**O. Unprincipled spots** (found Dec 12, owner asked; fix 1–3 first):
1. Four things open from a click or key (Krita's popup palette, the right-click ring, Rings, the pen popup), each picking brushes or values its own way: one place under the pen, made of the same items as the rail and bars.
2. Krita's modes kept behind ⋯ (Transform's perspective, warp, cage, mesh; Push's Restore, Push sideways, Restore shape): each earns a gesture (handles on the picture) or goes.
3. Tool options hidden widget by widget by name in `KisStudioToolStrip` (`tuck`): a list that breaks as Krita adds widgets; each tool should name what it shows instead.
4. Brush state in many places (smoothing per brush file, the eraser's memory, brush per layer, Push's own size): one answer to "what does a brush remember", kept in one place.
5. Pressure in three layers (global curve and its presets, each brush's curves, smooth pressure): one curve per brush, the global one as its default.
6. Ad hoc constants: panels snap 16 px to each other but 20 px to edges; slow-drag thresholds from feel (100/200 px/s); "offered once" flags (`StudioRailPushOffered`). Derive from how people move (snap by physical size, speed relative to it).
7. Seven selection tools and four fill tools for "this area" (see N and K).
