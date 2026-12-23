# UI review

What a sweep of the whole UI found, and the rules it is judged by. Read this before a UI redesign; add to it and strike what gets done. The tour that fed it: `KRITA_DEV_TOUR` (see CLAUDE.md), photos in `C:\code\krita-deps\tour\<date>`; contact sheets of a section: `python tour_sheet.py "<tour>/05 panels" out.png 4 360 0 16` (columns, width, first photo, how many; 16 photos, ~1.5k tokens; not `sheet.py`, which deletes what it joins).

## Rules every surface is checked against

- **Hover:** what is secondary to the thing under the pointer appears while it is pointed at (a row's eye and blend button, a theme's ×, the references' tabs); what is primary never moves or hides. With touch mode on, everything hover would show is shown. Grips follow it too (`MoveMark`: a rail, bar, panel or group shows its grip while pointed at).
- **One click:** anything done often is one click (or one drag) from where the artist already is. A menu that opens a menu, a card whose only entry opens a dialog, and a "pick, then confirm" are bugs unless the step can't be taken back.
- **Stacking:** popups, cards, tooltips and the drag ghost are top-level windows; nothing drawn by a panel overlaps another panel's content. A label never prints over another (the "Hidden" chip did). A tooltip never covers what it describes.
- **No box in a box:** a value row, a field or a curve is a soft fill on the panel's glass; what holds them (a settings card, a page) has a title and room around it, no fill or outline of its own.
- **Color means the artist's choice:** item colors (`KisStudioTints`) are the artist's sorting; the app's own colors stay ink, accent and the blend previews. A tinted tile is a wash under a transparent icon, a stripe along the bottom of a picture.

## Found in the tours (November and December 2026)

November's list is done: shape and selection sizes, the line tool's help and "Snap eraser", the path and magnetic selections' forms, Transform's Filter, Measure's readout, and the panels Krita had for what the Studio does otherwise. December's tour (`tour\2026-12-23`; its last part, paging through tool panels, not run) found, and fixed:

- Captions on the first page of a tabbed dialog kept their colons and Title Case (a page is polished before its texts are set): `KisModernStyle::polish` tidies a dialog's captions once more when it is whole.
- A tool's card showed titles with nothing to tell apart, or nothing under them, and lines at its ends (`tidySections` in `KisStudioToolStrip.cpp`); "Close Gap" in values, the Snap menu, "Stroke Ending", Qt's "Select All".
- A language's name lost its capital ("American english"): "keepCase" on the button.

What only looks wrong in the photos: dialogs on black with white fields (glass without its canvas), retired panels and empty tool cards (the tour opens what the Studio never does), earlier panels through glass, the text tool's card as noise.

## Third look (Dec 23, from the photos and the running app)

The question for each thing: whose is it, how often is it reached for, and is it already somewhere else?

- **One home for each thing.** Clip to layers below stood on the top bar and in the layers panel, Shapes on the bar and in the brush editor (and showed for the rectangle tool, where it does nothing). A bar button is for what is turned on and off between strokes; a layer's things are with the layers, a brush's with the brush. *(done)*
- **A button that can't do anything isn't there.** Putting a brush back shows only while there is something to put back. *(done)*
- **One name in a list for one thing.** Further references panels were listed as References 2 to 4. *(done: one entry; a second panel comes from dragging a picture out)*
- **On and off look the same everywhere.** The Stroke page had checkboxes, the grid page switches. *(the Stroke page done)* Left: the text tool, crop and Krita's forms behind a tool's chip.
- **A heading is for telling groups apart.** The brush picker wrote "Other" over all the brushes there are. *(done)*
- **The fill bar is the longest left:** six kinds of fill, three ways to pick the area, a reference switch, then the paint buttons, about 17 in all. Kinds of fill are one choice: one button picturing the kind in use, the others behind it. Waits for the owner, since it hides what is one click now.
- **The effects list shows a favorite twice,** on top and in its group. Kept: the group is where it is looked for by what it does.

## Plans weighed

- **Unified bar:** one kind of strip that holds anything (tools, brushes, colors, patterns, commands, switches) and can be a column, a row or a square grid by dragging its edge. The rail, the top bar and the zoom pill are three cases of it: same items (`StudioRailItems` keys), same card, same pin/unpin, same colors. Steps: share `RailButton` and `BarButton` as one button; let a strip lay out in N columns from its width; let any strip take any item kind; then let the artist make new strips (drag an item off onto the canvas). Primary places stay where they are by default.
- **Overview and references** (built): the overview is the references' first tab (`StudioOverviewInReferences`, `referencesPage` in `KisStudioPanelPages`); dragging its tab out of the panel, or opening the Overview panel, gives it a panel of its own.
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
