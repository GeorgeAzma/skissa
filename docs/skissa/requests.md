# Owner's requests (December 2026)

Every request from the owner's long December list, so none is lost to a new session or compaction. Mark `[x]` when done, `[s]` when answered with suggestions only (waiting for the owner to pick), remove a line when the owner declines it. Kept in the owner's order, grouped by area.

## Crashes and data (first)
- [ ] Effects crash when opened with a similar-color selection active. The app must never crash. Not reproduced on sunset.png; the Dec 4 dump was an exception escaping a worker thread: jobs now catch and log it (`A job threw …` in the usage log), so the next one names its type. Push crashes (Dec 3) fixed.
- [x] After reopening from an autosave, Save asks for a name again; it should save over the file the autosave came from.
- [ ] Home screen preview is sometimes blurry (maybe after a crash, from an autosave thumbnail).

## Layers panel
- [x] Layer right-click: while a submenu is open the main menu can't be clicked; submenus should open on hover.
- [ ] More submenu (Flatten layer, Isolate, Pin to timeline) is mostly useless: Isolate to the eye's right click, drop Pin to timeline, Flatten as a button somewhere handy.
- [ ] Convert to: "Alpha into mask" vs "Transparency mask": explain, merge if sensible.
- [ ] Wrong color at the rounded right end of a color-tagged row.
- [x] Blend mode text on rows unreadable, especially when selected.
- [ ] Thumbnail hover preview: use Lanczos3?
- [s] Lock / inherit alpha / alpha lock: one set beside "+" for the active layer instead of on every row; eye left or right; drop "New layer" text; drop "+ New" from the row menu; what to do with Convert to; Flatten as a button.
- [ ] Clicking between layers creates layers by accident: find a better gesture.
- [s] Blend mode as icons (icons / icons+text / text).
- [ ] Wasted space at the left of rows (eye column).
- [ ] "+ New layer" centered? and the text when the panel is minimized.
- [ ] Colored rows: hover/selected highlight must stay clear on any color.
- [ ] Layer styles: clicking a selected style again doesn't always deselect; the selected highlight is too weak.
- [ ] Layer styles: right click disables a style; inner shadow needs distance and angle (Shape effect too); many styles lack angle; Bevel is ugly, make it principled and soft.
- [ ] Layer styles color swatch: click opens the picker; another way (middle click?) sets the current color; dragging the current color onto any swatch must work without closing popups.
- [x] Ctrl+E on a filter mask merges it into its parent; easier flatten for masks. (The action was disabled on masks; now any mask merges into its layer, groups and vector layers flatten.)
- [s] CSP-style clipping as an option over Krita's groups (same data underneath).
- [s] Layer name rules → colors ("color" green, "lines" blue) in Settings; other automation of repeated chores; stripe vs full row color option.
- [s] Linear-light / OKLab layer blending for Multiply and the like; linear as default?
- [ ] Paste into the same layer (Ctrl+Shift+V?).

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
- [ ] Shortcuts assignable to brushes (from the brush's right-click / card).
- [x] "Fine brush" with a pencil icon: odd name; hide it.
- [s] Brush renames: suggest simpler names (Super soft → Haze; Incredibly smooth?).
- [s] G-Pen like CSP's: is Krita's the same? differs from Size?
- [x] Texture tab: bugged large gaps between sliders.
- [x] Color tab: "Build up" sometimes does nothing: grey it out with the reason or remove.
- [s] Mask + texture system more intuitive/powerful while staying Krita-compatible; texture search including tips (unify?).
- [s] MyPaint brushes: textured tips?
- [s] Opacity brushes stack unnaturally; most natural way to lay paint.
- [s] Smooth pressure makes thin starts/ends; principled fix for pretty line art.
- [s] Pen rotation jumpy: principled smoothing/prediction, else skip.
- [s] Replay saved strokes with other brushes (rare, hidden, off by default).
- [ ] Erase brush vs per-layer brush memory confusing; check eraser follows layer changes.

## Color
- [x] OKLCH triangle: dragging past the tip should pick the most saturated color (nearest point, Euclidean).
- [ ] Palette panel: resizable or sized to content.
- [ ] Color tool inside the color panel?
- [ ] Color lists everywhere start with "no color".
- [ ] Fill with transparent color / color alpha.
- [x] Changing color while a color drop is live recolors the live fill.
- [ ] Middle click on swatches sets the current color (see layer styles).

## Fill
- [x] Gap size goes to 64 px.
- [ ] Overfill; Auto sometimes picks a bad gap: clean drawn cases (rings, sketchy box, thin band) fill right in `KisLineArtFillTest`; needs the owner's failing image to find the cause.
- [ ] Close gaps by hand while the fill is live (strokes refill).
- [x] "Under lines" leaves gaps between strokes (hair example): fill the whole shape.
- [s] Speckles, partial fills: a more principled line-art fill. Proposal: on the line-art path, flood with gaps open, then cut the flood at its narrowest necks: distance transform of the flood's own shape, union-find by descending distance, two parts kept apart where the neck is no wider than the gap and under 0.7 of both parts' widths (cost independent of gap size; an exact distance transform `distancesSquared` is in `KisLineArtFill`). Build it once a real failing case shows Krita's gap closing at fault.
- [s] Is the Fill tool needed with color drops?

## Selection
- [x] Selection additive without Shift (bug).
- [ ] Soft edge ugly: wider, softer; outline ugly/hard to see; sometimes not visible at all; "Mask color" useful?
- [ ] Drawn lasso line easier to see without being louder.
- [ ] Lasso smoothing like brush smoothing.
- [ ] Selection bar: include all options, simpler; redesign selection UI.
- [ ] In isolate mode, sampling (similar color etc.) only from that layer; all/one layer switch easier to reach.
- [x] Soft/Grow wheel step 1 px, not 3.

## Canvas, view, overview
- [ ] Zoomed-in Lanczos3 looks blurry and rings (halos at edges): fix the high-zoom filter (sharp but not harsh).
- [x] Remove the Bilinear zoom option unless it's noticeably faster. (Smooth samples as cheaply; saved Bilinear reads as Smooth.)
- [x] "Zoom by dragging sideways": explain or remove. (It only turned the zoom drag's axis: out of Settings.)
- [ ] Overview: white background too much (dark mode?). The overview shows only the picture on the panel's glass; the white is likely the image's own white paper. Need a capture from the owner.
- [x] Overview: right-click reset gives a different zoom when rotated.
- [s] Overview rotation by fixed steps (drag up/down) instead of view-dependent; wheel zooms the overview itself.
- [x] Mirror on the zoom pill mirrors at the view center, not the cursor.
- [x] Squint and other pill toggles change icon when on/off.
- [x] Rotation readout on the pill: same font, wheel changes it.
- [ ] Tab (canvas only) seems to stop taking input. Not reproduced with mouse or keys (real or posted, peeking at edges too); maybe pen only: ask the owner. Tried: Tab by action and by the real key (several in a row), real and posted mouse strokes after it, peeking at the top edge then stroking; the owner's profile covers the screen (ANGLE D3D11), no hang log.
- [ ] Transform preview blurry: switch to full quality once ready.
- [ ] On-canvas handles (selection, transform) badly antialiased.
- [ ] Everything at full refresh rate.
- [ ] Drawing outside layer bounds: a way to clean what's outside (suggest).

## Tools
- [ ] Push never changes the layer (done). Left: act like a brush; strokes not in history (must undo); stays sharp?
- [ ] Push/Liquify on several selected layers; everything should work on multiple layers.
- [s] Shapes, lines as brushes with special engines; all tools as brushes / one panel (groups idea).
- [s] Right click redesigned from intent; remove useless Krita rings/popups.
- [s] Shortcuts review; shortcuts for common effects.
- [ ] Vector layers: drawing feels slow; ideas.
- [x] Default effects as filter masks: owner prefers direct pixel change. (Pixels by default; the mask button and Settings keep masks. A profile that saved the old default keeps it.)

## Effects
- [x] Color effect overloaded: icons, layout, fewer presets; multi-channel curves (shift-click R,G,B); alpha curve. Six presets in one row; tabs and axes are ramps (names in tooltips); RGB tab has R, G, B, A with Shift-click for several (Shift not testable with posted input: check by hand); alpha curve `curve_alpha`.
- [x] UI cut off / tiny sliders at 1080p (Color effect, home screen…). Effect panels take up to 80% of the canvas before scrolling; the start page's large picture fits the room under the tiles and Custom (built, not seen at 1080p).
- [x] Right-click on a curve point removes it (all graphs). (Studio curves already did; Krita's curve widget now too.)
- [s] SDF / Jump Flood effects: distance gradients, outlines, glow, etc.

## Time-lapse and animation
- [x] Recording: Save button with a dropdown/right-click ("Save MP4", "Save frames"…) instead of ⋯.
- [x] Duration, speed, per-action vs per-time settings, minimal. (Nothing added: the dragged length is the duration and speed; a frame per step beats per-time, which films pauses.)
- [x] MP4 quality too low; intro transition slower/uglier: faster or remove; no log file unless error; GIF slow.
- [x] FFV1 MKV? No: it plays almost nowhere; Save frames is the lossless one.
- [ ] Animation timeline redesign: minimal, intuitive, powerful. Built (`KisStudioTimeline`, layout.md), behind kritarc `StudioTimeline=true`. Checked: opens as a glass panel, + adds drawings (first keeps the picture), blocks show holds, ruler scrubs. Left: dragging a hold's edge (and blocks) gave unexpected keys in one test, so check Move/Hold drags and empty-drawing outlines, then turn it on by default; a wider default size (it opens lane-wide, ~270 px).

## App-wide look
- [s] Secondary darker gray for inner surfaces (rows, palette)?
- [ ] Text: nicer, more modern font / ClearType / slightly bolder.
- [s] Rounded rectangles / antialiasing polish (skip if not significant); ClearType for icons?
- [ ] Sky theme icons hard to see.
- [s] Icons and widgets instead of text in Settings; simplify Settings.
- [ ] Interface scale setting; UI looks small at 1440p: check Windows scaling.
- [x] Title shows ".kra": hide the extension unless it isn't .kra.

## History
- [s] Snapshots: how they work, recover a snapshot (as .kra?).

## Housekeeping
- [x] Haiku scan of the repo (its null guards, 30 Hz clip timer and Title Case strings fixed): outdated docs, quick bugs, cleanups, text, todo items, full refresh rate, crashes.
