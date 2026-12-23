# Groups: a design

A plan for one system that replaces the rail, top bar, zoom pill and panel strips, and lets the artist build their own panels out of anything. Steps 1 to 5 are built (Dec 23, `systems.md` Strips, Floating groups, Items in panels). Each step below ships on its own and leaves the app working; nothing is torn out until its replacement has been used for a while.

## What it is for

The artist wants what they use close at hand, arranged the way they think about it ("my blenders", "inking set", "the sliders I touch every stroke"), and the rest out of the way. Today that takes four different systems with four sets of rules: the rail (tools, brushes, colors), the top bar (brush values), the zoom pill (view switches) and panels (lists). Each can pin some kinds of things and not others. The goal is one rule: **anything can go anywhere, and every place works the same**.

## The parts

Only three ideas, each already half built:

1. **Item.** Anything with a Find key: tool, slot, brush, color, pattern, gradient, command, switch, setting, brush value, panel, recipe, ring. An item knows how to draw itself at a size (an icon, a stroke, a drop of paint, a slider row, a whole panel) and what a click, drag, wheel and right-click do. Its card (shortcut, color, remove) is the same wherever it sits. *Exists:* Find keys, `KisStudioItemCard`, `KisStudioTints`, rail items.
2. **Group.** An ordered list of item keys plus a place and a size. It lays its items out from its own shape: a thin strip is a row or column, a wider box is a grid, a box with one big item (layers, references) is that item with the small ones in a strip along its edge. No layout setting: the shape is the setting. *Exists:* `StudioRailItems`, the bar's and pill's item lists, panel groups.
3. **Place.** A group sits against a window edge (docked, as panels are), floats over the canvas (as the zoom pill does), or sits inside another group (as panels stack). *Exists:* the Studio layout's lanes and glide.

The rail, top bar, zoom pill and today's panels become **groups that ship with the app**, with their current contents as defaults and Reset to get back there.

## Gestures (the same everywhere)

- **Use**: click, drag a value, wheel, as today.
- **Move an item**: drag it; the real control lifts and follows the pointer, and the items it passes make room (the brush list's drop bar, generalized). Drop into any group, or onto the canvas to make a new floating group of one: what is put somewhere stays there. Only what acts on the picture acts instead (a color fills, an effect applies), and Alt floats those too.
- **Copy instead of move**: Alt while dropping.
- **Take out**: drag it out of the window, or Remove on its card.
- **Resize a group**: drag its edge; the layout follows the shape live.
- **Move a group**: its grip, shown on hover (the hover rule).
- **Fold a group**: tap its grip, as every pill; it becomes one tile picturing what is in it, and a click opens it.
- **Join groups**: drop one on another by its grip.
- **Show only with a tool**: on the group's card, for the kind of tool in hand ("Only with brushes"). Tool options are this.
- **Undo**: every change is one Ctrl+Z step (arranged settings, as today).
- **No edit mode.** Arranging is always possible and never in the way: an item is moved only by a drag past the drag distance from a press, which using it never does (sliders take sideways drags on their value, items move from their edge or icon).

## Look

No box behind a floating group: items float on the canvas with the glass shadow, a tinted tile if the artist colored them. Docked groups keep the panel glass. One size scale (`StudioInterfaceSize`) for all.

## Why this and not something else

- **Principled**: one item model, one container, one set of gestures, reusing systems that exist and work (Find keys, cards, tints, undo of arranged settings, layout lanes). Every special case today (pin a brush here but not there; colors only on the rail; view switches only on the pill) disappears instead of growing.
- **Not a mode or a dialog**: Moko's "Canvas controls" window is a separate editor with Done; here using and arranging are the same gestures (principle 11).
- **Small surface**: three concepts. Everything the artist sees is an item in a group.
- **Stays Krita underneath**: groups are Skissa settings (JSON lists of keys); files and presets are untouched.

## Risks and how the plan avoids them

- **Breaking what works**: each step keeps the old place working, and switching back is one setting until the step has been lived with.
- **Clutter**: groups start as today's layout; new groups only come from the artist's drags.
- **Accidental moves**: the drag distance and "moves start from the edge or icon" rule; every move undoable.
- **Slow painting**: items draw from caches (strokes, thumbnails) as the rail does; nothing new runs per frame.
- **Scope**: big items (layers, references, the brush list) stay their own widgets placed in a group; only small items are redrawn by the group.

## Steps

1. *(built)* **One item widget.** Merge the rail's `RailButton` and the bar's `BarButton` into one item button that can draw every small kind (tool, brush, color, pattern, command, switch, value as a compact slider). Rail and bars use it; nothing else changes. *Check:* every rail, bar and pill item looks and acts as before.
2. *(built)* **Any item in any strip.** The rail takes values and switches; the top bar and pill take tools, brushes and colors. Drag between them with the lifting ghost.
3. *(built for the rail)* **Shape-driven layout.** A strip laid out from its size: drag the rail wider and it becomes a grid of tiles (Moko's quick tools).
4. *(built)* **Floating groups.** Drop an item on the canvas to make a group there; grip on hover; snap to edges and other groups; per-tool visibility on the group's card.
5. *(built)* **Panels as groups.** A panel is a group holding its big item (layers) plus any small items around it, so "the layers with opacity and the blend mode I use" is one place.
6. **Retire the special cases.** *(the pill and the rail are done, Dec 23: groups with Zoom, the tools and the current colors as items; `RailOverlay` is gone, `KisStudioToolRail` only knows the tools)* The rail and bar become ordinary shipped groups; their own code goes. Waits until the owner has used groups for a while: nothing is torn out before. The tool bars as item groups (decision 6 in `requests.md`) go with it.

Each step is a release. Stop after any step if it doesn't feel right.
