# UI review

What a sweep of the whole UI found, and the rules it is judged by. Read this before a UI redesign; add to it and strike what gets done. The tour that fed it: `KRITA_DEV_TOUR` (see CLAUDE.md), photos in `C:\code\krita-deps\tour\<date>`; contact sheets of a section: `python sheet.py "<tour>/05 panels" out.png 4 360 [start]` (16 photos per sheet, ~1.5k tokens).

## Rules every surface is checked against

- **Hover:** what is secondary to the thing under the pointer appears while it is pointed at (a row's eye and blend button, a theme's ×, the references' tabs); what is primary never moves or hides. With touch mode on, everything hover would show is shown.
- **One click:** anything done often is one click (or one drag) from where the artist already is. A menu that opens a menu, a card whose only entry opens a dialog, and a "pick, then confirm" are bugs unless the step can't be taken back.
- **Stacking:** popups, cards, tooltips and the drag ghost are top-level windows; nothing drawn by a panel overlaps another panel's content. A label never prints over another (the "Hidden" chip did). A tooltip never covers what it describes.
- **Color means the artist's choice:** item colors (`KisStudioTints`) are the artist's sorting; the app's own colors stay ink, accent and the blend previews. A tinted tile is a wash under a transparent icon, a stripe along the bottom of a picture.

## Found in the tour (November 2026)

Retire or restyle (still Krita's forms, colons, Title Case, small type):

- Grid and guides panel: "X spacing:" colons, "Grid Offset", unframed checkboxes. Grid belongs on the zoom pill as a switch with its spacing on its card.
- LUT management (OCIO): Krita's form with "Input ColorSpace". Rarely used: Settings only.
- Compositions panel: "Insert Name" field plus five icon buttons in a row; should be a list of thumbnails with + and a right-click card, as layers are.
- Digital colors mixer: Krita's swatch-and-slider grid; the rail's pinned colors and the color panel cover it (retire candidate).
- Move tool options: Krita's small form (selection mode radios, "Move shortcut" Amount/Unit/Multiplier, x/y). The bar already shows the layer choice; tuck the rest.
- Rectangle/ellipse (shape and selection) Size: "Width: 0 px" spin boxes with lock icons. The canvas handles do this; tuck.
- Line tool: a "?" help icon and grey "Snap eraser" (principle 3).
- Bezier and magnetic selection: "Path options" header, "Activate angle snap", "Filter Radius"/"Search Radius" Title Case, Complete/Discard buttons that are greyed until a path exists.
- Transform: "Filter: Smooth" with greyed Reset/Apply (the bar's ⋯ has them).
- Colorize mask: Krita's dense form at small type.
- Fill tool panel at small type with "Use custom blending options".
- On-canvas brush editor: "No settings chosen for this brush" grey text; "Opacity: 1" not a percent.
- Measure: "Distance 0.0 Pixels (px)" then an empty "Angle".
- Arrange: its panel tooltip prints over the panel's own content.

Two clicks where one would do:

- A brush's color and tags: one right-click menu (done: color row under the name).
- Grid on/off: View menu or panel; wants the zoom pill.
- A rail tool's color: one row of colors on its card, as on a brush (done); dropping a color on it is one move.

Stacking: the drag ghost (done), "Hidden" chip (done), the selection bar on pan/zoom (done). Tour photos show earlier panels through glass: a tour artifact, check by hand.

## Plans weighed

- **Unified bar:** one kind of strip that holds anything (tools, brushes, colors, patterns, commands, switches) and can be a column, a row or a square grid by dragging its edge. The rail, the top bar and the zoom pill are three cases of it: same items (`StudioRailItems` keys), same card, same pin/unpin, same colors. Steps: share `RailButton` and `BarButton` as one button; let a strip lay out in N columns from its width; let any strip take any item kind; then let the artist make new strips (drag an item off onto the canvas). Primary places stay where they are by default.
- **Overview and references:** one panel whose first tab is always the overview (the whole image, live) and the rest are references; the overview tab can be dragged out into a panel of its own. Color picking, fit on right-click and floating tabs work the same on both.
- **Selection outline:** a dimmed outside with a thin light/dark edge instead of marching ants; mockup in the scratchpad was shown to the owner before building.

## Groups (brainstorm with the owner, not built)

One primitive instead of rail, bars, pill and panels: a **group**, an ordered set of items, placed somewhere, laid out by its shape.

- **Items** are anything Find has a key for: tools, brushes, colors, patterns, gradients, commands, switches, settings and brush values (a value is a slider row you drag), and big items (layers, a view of an image). Each kind has one look wherever it sits (a brush as its stroke, a color as a drop, a switch lit when on, a recorder button red while recording).
- **Layout** comes from the shape: drag a group's edge and it becomes a row, a column or a grid; no layout setting.
- **Place**: against a window edge, floating on the canvas, or inside a panel. The rail, top bar, zoom pill and panels become predefined groups with the same card, colors and pin/unpin.
- **Editing is using**: drag anything out of anywhere (a value row out of the brush editor, a color, a tool) and the real control lifts and follows the pointer; drop it in a group or on the canvas to start a new group. No edit mode and no Done button (Moko has one); Alt drops without snapping. Right-click: the item's card (color, remove), or the group's card (show with a tool, hide).
- **Per tool**: a group can show only with a tool (the tool options strip is this).
- **Look**: no background, items float on the canvas with a soft shadow; a group's grip shows on hover (the hover rule).
- **Widgets worth having**: size, opacity and flow as tall sliders; the color drop plus recent colors; record and pause with its frame count; undo and redo; the current layer (thumbnail, opacity); mirror, values and squint; symmetry; a session timer; the eyedropper.

## Views (brainstorm, not built)

Overview, references and a canvas popped out are one thing: a **view** of an image (the open one, another open one, or a reference picture) in a panel. Mirror, values and squint belong to a view: their buttons act on the view they sit on (on the zoom pill: the canvas; shown on hover over a reference: that reference), and their keys act on the view under the pointer. One set of actions, no copies; nothing depends on hidden "last focused" state.
