# One tool system: brushes, selection, fill

The owner's ask (requests.md, "One tool system"): brushes, eraser, selection, fill and Push as one system of engines, each with its own parameters, sharing gestures, smoothing and "stay inside the lines", with one list of items in place of the brush-preset-only list. Minimal, nothing new to learn.

## What the artist is doing

Every one of these tools answers the same two questions: **where** (an area of the picture) and **what happens there** (paint, erase, select, fill, push). The pen already says where in three ways, whatever the tool:

- **a stroke**: where the pen went (brush, eraser, Push; a lasso line);
- **a loop**: everything it encloses (lasso, rectangle, ellipse, Fill's loop);
- **a tap**: the area under the pen as the line art or the colors divide it (a drop, Fill's click, Area select).

So an engine is only "what happens", and its parameters are only about that (brush: the preset's size, opacity…; select: the mode and Grow/Soft; fill: color or pattern, spread; Push: its kind and size). Where, and how the pen's line is steadied, are shared.

## Shared parts (built)

- **One smoothing** (`tool/KisStrokeSmoother`): the brush tool's own weighted smoothing and stabilizer, with the brush's settings and the view's zoom, for lines that aren't painted. The lasso and Push use it, so a selection line and a push trail the pen exactly as a stroke does.
- **One "Stay inside the lines"** (`StrokeInsideLines`, action `stroke_inside_lines`, on the brush editor's Stroke tab, the selection bar and in Settings): a stroke keeps to the line-art area it starts in, under the lines as far as fills reach. That is right from the artist's side: color laid under the lines meets them with no gap, and the lines stay on top. The eraser is the brush tool, so it shares it. A drawn selection (lasso, rectangle, ellipse) follows the line art: the areas it mostly covers are taken whole, and a loop inside one area keeps to it (`KisColorDrop::followLines`). A rough loop around a character is a clean selection of its parts.
- **One area under the pen** (`KisLineArtRegions`): a drop, the Fill tool at Auto and Area select at Auto on line art all take the same area, so "select everything inside the lines" is a tap with the lasso, exactly what a fill there would fill.

## One list of items (built)

The brush panel's list holds brushes, and above them a row of engine items (Select, Area, Fill, Push, Erase…) as tiles, with the same gestures: click picks, drag to the rail pins, right click is the card.

- Engine items live in the list only where the artist put them: dragged in from the rail or from Find, removed by dragging out. Nothing appears by default, so no tag changes.
- Tags stay brush tags (resource tags, upstream's, saved in the resource database). An engine item dropped into a tag's view is kept with that tag in the fork's config (`StudioTagItems`), shown in that tag, and in All with every other tag's. Renaming a tag carries its items; deleting a tag drops them. Upstream never sees them.
- Search finds engine items by name as it finds brushes.

## Steps (each ships alone)

1. Done: lasso and Push smoothed as brushes are; selections follow the line art with the shared switch; Area select at Auto takes the fill's area.
2. Done: the list's engine items (above), kept per tag.
3. Done: one selection bar: modes, Grow, Soft, Follow edges, Stay inside the lines, Deselect, Invert and the threshold on one bar for every selection gesture, so the selection tools become one Select engine whose gesture is the shape (stroke = lasso, loop held still = rectangle or ellipse snap, tap = area).
4. Done (`fills.md`, "One Fill tool"): Fill as an engine with the same three gestures (click, loop, line) and its output a choice of color, pattern or selection, so "select inside the lines" and "fill inside the lines" are one tool with one switch.
5. Done (Dec 23): the five intents. Gradient is what Fill fills with, Area and Similar color are a tap of the lasso (Everywhere is its switch), Dynamic brush left Paint, Smart patch became Patch among the effects, Measure a readout on lines and guides. Kept apart on purpose: Crop (moving the canvas's edges with Move would clash with a layer's own box, which often lies on them, and one slip would cut the picture).
