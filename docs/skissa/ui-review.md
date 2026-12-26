# UI review

What a sweep of the whole UI found, and the rules it is judged by. Read this before a UI redesign; add to it and strike what gets done. The tour that fed it: `devtools\tour.ps1` (`devtools.md`), its latest in `C:\code\krita-deps\tour\latest`; contact sheets of a section: `python tour_sheet.py "<tour>/dark/05 panels" out.png 4 360 0 16` (columns, width, first photo, how many; 16 photos, ~1.5k tokens; not `sheet.py`, which deletes what it joins).

## Rules every surface is checked against

- **Hover:** what is secondary to the thing under the pointer appears while it is pointed at (a row's eye and blend button, a theme's ×, the references' tabs); what is primary never moves or hides. With touch mode on, everything hover would show is shown. Grips follow it too (`MoveMark`: a rail, bar, panel or group shows its grip while pointed at).
- **One click:** anything done often is one click (or one drag) from where the artist already is. A menu that opens a menu, a card whose only entry opens a dialog, and a "pick, then confirm" are bugs unless the step can't be taken back.
- **Stacking:** popups, cards, tooltips and the drag ghost are top-level windows; nothing drawn by a panel overlaps another panel's content. A label never prints over another (the "Hidden" chip did). A tooltip never covers what it describes.
- **No box in a box:** a value row, a field or a curve is a soft fill on the panel's glass; what holds them (a settings card, a page) has a title and room around it, no fill or outline of its own.
- **Color means the artist's choice:** item colors (`KisStudioTints`) are the artist's sorting; the app's own colors stay ink, accent and the blend previews. A tinted tile is a wash under a transparent icon, a stripe along the bottom of a picture.

## In the tour's pictures only

Not faults in the app: dialogs on black with white fields (glass without its canvas), retired panels and empty tool cards (the tour opens what the Studio never does), earlier panels through glass, the text tool's card as noise.

## Still open (Dec 23)

The question for each thing: whose is it, how often is it reached for, and is it already somewhere else?

- **On and off look the same everywhere.** The Stroke page had checkboxes, the grid page switches. Left: the text tool, crop and Krita's forms behind a tool's chip.
- **The fill bar is the longest left:** six kinds of fill, three ways to pick the area, a reference switch, then the paint buttons, about 17 in all. Kinds of fill are one choice: one button picturing the kind in use, the others behind it. Waits for the owner, since it hides what is one click now.
- **The effects list shows a favorite twice,** on top and in its group. Kept: the group is where it is looked for by what it does.

## Views (brainstorm, not built)

Overview, references and a canvas popped out are one thing: a **view** of an image (the open one, another open one, or a reference picture) in a panel. Mirror, values and squint belong to a view: their buttons act on the view they sit on (on the zoom pill: the canvas; shown on hover over a reference: that reference), and their keys act on the view under the pointer. One set of actions, no copies; nothing depends on hidden "last focused" state.
