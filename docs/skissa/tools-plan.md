# One tool system: brushes, selection, fill

The owner's ask (requests.md, "One tool system"): brushes, eraser, selection, fill and Push as one system of engines, each with its own parameters, sharing gestures, smoothing and "stay inside the lines", with one list of items in place of the brush-preset-only list. Minimal, nothing new to learn.

## What the artist is doing

Every one of these tools answers the same two questions: **where** (an area of the picture) and **what happens there** (paint, erase, select, fill, push). The pen already says where in three ways, whatever the tool:

- **a stroke**: where the pen went (brush, eraser, Push; a lasso line);
- **a loop**: everything it encloses (lasso, rectangle, ellipse, Fill's loop);
- **a tap**: the area under the pen as the line art or the colors divide it (a drop, Fill's click, Area select).

So an engine is only "what happens", and its parameters are only about that (brush: the preset's size, opacity…; select: the mode and Grow/Soft; fill: color or pattern, spread; Push: its kind and size). Where, and how the pen's line is steadied, are shared.

All of it is built: one smoothing (`KisStrokeSmoother`), one "Stay inside the lines", one area under the pen (`KisLineArtRegions`), engine items in the brush list kept per tag (`StudioTagItems`, never seen by upstream), one selection bar and one Fill tool (`tools.md`, `fills.md`, `systems.md`). Crop stays a tool of its own: moving the canvas's edges with Move would clash with a layer's box, and one slip would cut the picture.
