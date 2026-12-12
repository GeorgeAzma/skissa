# Owner's requests (open only)

Only what is still open, grouped by area; finished items live in git history and the area docs. Tick an item when it is done and say what changed in its area doc; ticked items are cleared out from time to time. The owner has Clip Studio Paint EX until about March 2027: look at its features and UI when useful.

## Waiting for the owner's feedback
- The right-click ring, pressure presets, pictures from a browser into References, slow-drag panel snapping and corner resize (Dec 12): the owner will test and report.

## Right-click ring (`KisStudioCanvasRing`, `layout.md`)
- [ ] It doesn't appear: right click still opens Krita's palette although `libkritaui` has the ring (`KisCanvas2::canvasPopup` seems to return the palette). Find why first.
- [ ] The artist's own slots with the same gestures as everywhere (drag to swap, right click to replace from Find, reset); a fitting Straighten icon.
- Design: what the hand reaches for mid-stroke (a brush, a color, the size, undo, the layer under the pen, the view put straight); tap leaves it open, a held right click flung toward a slot picks on release; at the pointer at once, whole, on glass; never covers the spot under the pen.
- It is one of four things opening under the pen (O1): end as the one place, made of the same items as the rail and bars.

## Keys (`KisKeysPage.cpp`, `small-systems.md` shortcuts)
- [ ] Defaults: the fewest, most obvious keys painters expect, no collisions, working with a Wacom Intuos Pro's express keys and pen buttons (rotate, smooth zoom, pan, undo, size, eyedropper); check each in the app.
- [ ] Right click or a pen side button held for an action, e.g. lasso while held (switch to it while held, back on release).
- [ ] Whole-page review: in a 1280-wide window keys 1–9 all read "Tool"; the list under the keyboard shows only about four rows; modifier tabs say "Ctrl Shift" (⇧ too small in this font). Turn and zoom (Shift+Space, Shift+middle) is default only in a fresh key setup: check how it feels.

## Panels (`layout.md`)
- [ ] Panels jump to unexpected places; snap boxes seem larger or smaller than what is seen; snapping misses where expected. Reproduce by dragging in the app before changing code.

## Selection, fill and brushes as one system (owner's most wanted)
The owner wants selection/lasso, fill and brushes to work as one system with no extra clicks. Proposal (owner to confirm): the gesture says what, the tool says the result. Tap = the area under the pen (`KisColorDrop`'s area, line art across layers, auto gap); a loop = everything enclosed, gaps closed, under the lines (Krita's Enclose and Fill underneath; CSP's 隙間無く囲って塗る and its fills, https://tips.clip-studio.com/en-us/articles/6283); a scrub = where the pen went (a fill scrub gives leftover pixels the neighbouring fill). Shift adds, Alt takes away, everywhere. With a selection tool the result is a selection, with a brush or fill it is color. Straight edges by holding the pen still mid-lasso; rectangle and ellipse as the shape snap of a loop; "Select last stroke"; painting the selection with any brush.
- [ ] Selection outline easy to see and never missing (`KisSelectionDecoration`; the dimmed-outside plan in `ui-review.md`, mockups `selection-outline-mockup*.png` at the repo root); keep "Mask color" only if useful.
- [ ] Lasso line easier to see without being louder (`KisToolOutlineBase`: a thin dark line under a light one).
- [ ] One simple selection bar with every option (modes, Grow, Soft, Follow edges, Deselect, Invert, similar color's threshold).
- [ ] Handles to reshape a selection (grow/soft handles exist: `KisStudioSelectionHandles`); "Snap to edges" on any selection (Follow edges' step finder over a whole outline).
- [ ] The Fill tool's Auto still sizes a gap (fills by color where dark colors count as walls): use the line-art regions there too.
- [ ] Panel corrections for a drop's guesses (owner to pick): which layer it painted (seen / active / new), what stops it (lines / colors); reading only line layers when lines are split over groups; recolor keeping painted shading.
- Closing gaps by hand should need nothing special (switch to a brush and back); build nothing for it unless that turns out hard.

## Brushes
- [ ] Erase or paint along the edge: "Stay inside the lines", one brush setting (not a tool): a stroke keeps to the line-art area it started in (`KisLineArtRegions`). Wanted.
- [ ] Chain and frill brushes: a paint op bending the tip image along the smoothed path, width by pressure, no gaps at curves. Only if it works as CSP's does, with a minimal UI.
- [ ] CSP brush (.sut) import: SQLite holding tip PNGs and settings, mapped to the pixel engine (tips exact, the rest approximate). Only if doable well.
- [ ] Push in the brush list: no special row (the owner turned a pinned row down as a hack). Brushes, Push, the lasso, fill and other tools become one kind of item (put in any list, tagged, pinned, colored, ordered with the same gestures; picking one sets what the pen does): part of the one item model (`groups-plan.md`). Also check that pushed areas stay sharp.
- [ ] One picker searching tips and patterns together (answer 13): only with clear wins and few downsides.
- Suggestions not yet decided: simpler brush names (Super soft → Haze); is Krita's G-Pen like CSP's; mask and texture system more intuitive while Krita-compatible; textured MyPaint tips; opacity brushes stacking unnaturally; smooth pressure making thin starts and ends; jumpy pen rotation (smoothing or prediction, else skip); replaying saved strokes with other brushes.
- Skipped for now: editable vector strokes (a stroke layer kept as data: vector eraser, width by brushing, re-brushing).

## Canvas speed (wanted, principled)
- [ ] Transform's preview turns full quality once it rests (Krita's LoD strokes run full size only at the end).
- [ ] Everything at the display's full refresh rate: find what caps frames (compressors, timers, the canvas update path).

## Timeline (`KisStudioTimeline`)
- [ ] Functional and intuitive (the owner has no opinion on details): height following its rows; glass for the strip under the canvas.

## References
- [ ] Rethink from intent (an image the artist looks at while painting) only if there are clear wins.

## Tools, fewer and by intent (opinion for later; owner to pick)
Five intents, one tool each; the rest become settings, gestures or results:
1. Draw: one Brush. Eraser stays a mode of any brush. Hold the pen still at a stroke's end to straighten it, with a shape snap (ellipse, rectangle), so Line and most of Shapes go. Dyna, Multibrush, Calligraphy become brush settings (smoothing kind; symmetry a view switch). Curve stays ("draw, then bend").
2. Areas: the one system above; Gradient is a fill whose drag sets its direction.
3. Reshape: Move with handles on the picture (corners for perspective, an edge pulled to bend, a double click for a grid) plus Push; perspective, warp, cage, mesh, Liquify as modes go; crop is Move on the canvas's edges.
4. Text: as it is.
5. Look: sampling is a hold on any tool; zoom, pan, turn are gestures; Measure a guide that shows its length; assistants and guides one Guides with snapping.
Rail: Brush, Select/Fill, Move, Push, Text, plus what the artist pins. Smart patch becomes an effect brush. Removed tools stay reachable through Find.
Earlier undecided picks (ratings, Dec 6): one brush sorting (keep colors for kinds), one deform tool (only if strictly better; perspective stays), one brush editor (the owner thinks of widgets as on-canvas editors), blend mode grouping, palette with pinned colors, tap picks similar color (felt odd then; see the one system above). Held: shader effects so well made a few lines recreate any Skissa effect (design first, with the owner).

## Unprincipled spots (fix 1–3 first)
1. Four things open under the pen (Krita's popup palette, the ring, Rings, the pen popup), each picking its own way: one place, made of the same items as the rail and bars.
2. Krita's modes kept behind ⋯ (Transform's perspective, warp, cage, mesh; Push's Restore, Push sideways, Restore shape): each earns a gesture or goes.
3. Tool options hidden widget by widget by name (`KisStudioToolStrip::tuck`): each tool should name what it shows instead.
4. Brush state in many places (smoothing per brush file, the eraser's memory, brush per layer, Push's own size): one answer to "what does a brush remember".
5. Pressure in three layers (global curve and presets, each brush's curves, smooth pressure): one curve per brush, the global one its default.
6. Ad hoc constants: panels snap 16 px to each other but 20 px to edges; slow-drag thresholds from feel (100/200 px/s); "offered once" flags (`StudioRailPushOffered`). Derive from how people move.

## Layers and look (suggestions not yet decided)
- Blend modes as icons; CSP-style clipping over Krita's groups (same data); linear-light or OKLab blending for Multiply and the like.
- Overview rotation by fixed steps, the wheel zooming the overview itself.
- A darker inner surface gray (rows, palette); rounded-rectangle and antialiasing polish; icons and widgets instead of text in Settings; shortcuts for common effects.

## Phone (owner to pick numbers)
1 companion pad (touch shortcuts, two-finger turn and zoom, color picker, the PC screen all canvas); 2 reference screen; 3 camera in (a sketch or a real color into the image or References, straightened); 4 live preview at real size; 5 sketching on the phone in files and brushes that open in Skissa as they were; 6 hand-off through one shared folder, no account.

## Dropped until they recur
- Effects crash with a similar-color selection active (not reproduced; jobs now log `A job threw …` in the usage log if it happens).
