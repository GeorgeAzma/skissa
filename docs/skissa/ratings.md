# Ratings (December 2026)

Every system rated 1–5 on five questions, worked backward from what the artist is trying to do. Read from the docs and the code, not from painting with it: where a score depends on feel, the owner's eye wins. Mark what to rework, retire or build; the picked ones go to `requests.md`.

**F** fundamental (a building block others stand on, not a special case) · **P** principled (follows the design principles, one law not exceptions) · **U** useful (how often it helps real painting) · **I** intuitive (found and understood without being told) · **M** minimal (no more parts, names or options than it needs)

Verdicts: **keep** · **polish** (small fixes) · **rework** (right idea, wrong shape) · **merge** (overlaps another) · **retire**

## Shell and layout

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Studio layout (rails, top bar, canvas-only peek) | 5 | 4 | 5 | 4 | 3 | rework via groups: rail, top bar and pill are one idea built three times |
| Zoom pill | 4 | 3 | 4 | 3 | 2 | rework: zoom, rotation, pixel grid, onion skins, four badges, selection outline, guides, mirror, values, squint. A drawer for whatever had no home; the "view" idea (`ui-review.md`) should own the view looks, the badges should live on what they describe |
| Panel columns and flyouts | 4 | 4 | 4 | 4 | 4 | keep |
| Krita panels not restyled (grid, LUT, compositions, digital mixer) | 2 | 1 | 2 | 2 | 1 | retire mixer and LUT (Settings only); grid onto the pill's card; compositions as thumbnails or retire |
| Start page | 4 | 4 | 4 | 5 | 4 | polish: blurry preview after a crash (open request) |
| Image page in place of a main menu | 5 | 5 | 4 | 4 | 5 | keep |
| Item cards (right-click any button) | 5 | 5 | 5 | 4 | 5 | keep: the best single idea in the shell |
| Timeline (off by default) | 3 | 3 | 2 | 3 | 3 | decide: finish it as the one timeline or keep it out of sight |
| Window frame | 3 | 4 | 3 | 5 | 5 | keep |
| Glass | 2 | 3 | 2 | 4 | 2 | keep if loved, but know its cost: ~2k lines plus shaders, and "chrome is a cost" (principle 1). Measure its GPU time while painting; cache the frost while the canvas under it is still |

## Tools

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| 9 slots, 30 tools, variants remembered | 5 | 4 | 5 | 4 | 3 | polish: 30 is many; see the deform merge below |
| Erase slot with its own brush | 5 | 5 | 5 | 5 | 4 | keep |
| One lasso (drag freehand, click corners) | 5 | 5 | 5 | 4 | 5 | keep; a tap can't pick similar color (limitation) |
| Selection gestures (rough shape snaps clean) | 4 | 5 | 4 | 3 | 4 | polish: "hold still" isn't discoverable; show the snapped shape as a ghost while held |
| Grow and Soft grips, soft edge shown | 4 | 4 | 4 | 4 | 4 | keep; finish "drag inside moves the pixels" |
| Bezier and magnetic selection | 2 | 2 | 3 | 2 | 1 | rework or retire: Krita forms; the one lasso's "follow edges" covers magnetic |
| Shapes (hold to snap), Shape tool, Line tool | 5 | 5 | 5 | 4 | 5 | keep |
| Free transform look, Bend (puppet) | 4 | 4 | 4 | 4 | 4 | keep |
| Deforming: Push, Liquify, warp grid, Bend, perspective (Ctrl in Move) | 3 | 3 | 4 | 3 | 2 | merge: five ways to bend pixels under four names. One "Bend" with a brush-like push and pins on the same image |
| Move tool options form | 2 | 2 | 3 | 2 | 1 | rework: tuck the form, keep the layer choice |
| Canvas size by handles | 5 | 5 | 4 | 5 | 5 | keep |
| Image size, Color space popups | 4 | 4 | 4 | 4 | 4 | keep |
| Symmetry | 4 | 4 | 4 | 4 | 4 | keep |
| Text tool | 3 | 3 | 3 | 3 | 3 | polish when used |
| Comic panels (behind Krita's Knife) | 3 | 3 | 3 | 2 | 4 | rename to Panels where the artist looks for it |
| Measure | 2 | 2 | 2 | 2 | 3 | retire into a live readout on the Line tool and guides |
| Peeks (held key goes back) | 5 | 5 | 4 | 4 | 5 | keep |
| Right-click radial | 4 | 4 | 4 | 4 | 4 | keep; watch whether recent slots earn their place |
| Canvas handles for what was just done | 5 | 5 | 4 | 5 | 5 | keep; extend to every command that has a size |

## Brushes

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Brush editor rows (a row is its value) | 5 | 5 | 5 | 4 | 4 | keep |
| Quick editor, Pen tab, Stroke tab | 4 | 5 | 5 | 4 | 3 | polish: three editors of one brush (quick, full, on-canvas); the on-canvas one still says "No settings chosen", "Opacity: 1" |
| Smoothing as a fill behind the brush name | 5 | 5 | 5 | 3 | 5 | polish: a fill behind a name doesn't read as a control until dragged once |
| Pinned controls | 5 | 5 | 4 | 4 | 5 | keep; fix the editor re-read it causes (performance) |
| Brushes as strokes | 5 | 5 | 5 | 5 | 5 | keep |
| Make brush from a selection | 5 | 5 | 4 | 4 | 5 | keep |
| Pigment mixing | 5 | 4 | 5 | 5 | 5 | keep; the Mixbox-fitted constants are the one license risk left |
| Behind lines | 4 | 4 | 4 | 3 | 4 | keep |
| Sorting brushes: tags, item colors, rail pins, curation, replaced originals | 3 | 3 | 4 | 3 | 2 | rework: five ways to organize one list. Proposal: tags are the only grouping, a color is a tag's look, pins are a tag that lives on the rail |
| Brush tweaks kept across a restart | 4 | 4 | 4 | 3 | 4 | polish: show a tweaked brush as tweaked (a dot), with right-click reset |
| Save as new, brush keys | 4 | 4 | 4 | 4 | 4 | keep |

## Color and fill

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| OKLCH picker, hue ring spaced by eye | 5 | 5 | 5 | 4 | 4 | keep; sRGB only (limitation) |
| Colors pinned on the rail | 5 | 5 | 5 | 5 | 5 | keep |
| Palette panel | 3 | 3 | 3 | 3 | 3 | merge: pinned colors and palettes are one thing at two sizes |
| Color drop (drop a color on an area) | 5 | 5 | 5 | 5 | 5 | keep; it computes its fill twice (performance) |
| One Fill tool (click fills, drag draws) | 5 | 5 | 5 | 4 | 5 | keep |
| Line-art fill, auto gap, Area's close gap | 4 | 4 | 5 | 4 | 3 | merge the two gap closers into one law; the failing fill image is open |
| Fill tool panel form | 2 | 2 | 3 | 2 | 2 | rework: dense Krita form |
| Pattern tint, pattern drags | 4 | 4 | 3 | 4 | 4 | keep |

## Layers and blending

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Layer rows (drag, locks, ⋯, colors) | 4 | 4 | 5 | 4 | 3 | polish: Isolate on the eye's right click is hidden; "Convert to" has six entries |
| Picking layers by click | 5 | 5 | 5 | 4 | 5 | keep; reads every layer per click (performance) |
| Clip to layers below | 5 | 5 | 5 | 5 | 5 | keep |
| Layer styles (six tiles) | 4 | 4 | 3 | 4 | 4 | keep |
| Compare layers (Alt+C) | 3 | 3 | 3 | 2 | 4 | merge into a peek |
| Blend modes: Krita's + OKLCH + Glow + Linear twins | 3 | 4 | 4 | 3 | 2 | rework: too many modes. Group by what they do to light (Darken, Lighten, Contrast, Color, Glow), picture each on the image (done), and let Glow modes simply be linear |
| Linear switch in the blend picker | 4 | 5 | 3 | 2 | 3 | rework: "Linear" is an engineer's word; the artist sees "light that adds up like light". Make it the default for the light modes in new images and drop the switch |
| Hidden colors (erasing keeps color under alpha) | 3 | 4 | 3 | 2 | 4 | keep, but nothing tells the artist; it surprises when alpha is raised again |

## Effects

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Effects live on the canvas, dropped where they act | 5 | 5 | 5 | 5 | 4 | keep |
| The plan by what an effect does to a pixel | 5 | 5 | 5 | 4 | 4 | keep |
| Color, Detail | 5 | 5 | 5 | 4 | 4 | keep; Detail and Blur average in gamma, not light |
| Noise, Lens blur, Replace color | 4 | 4 | 4 | 4 | 4 | keep |
| Lens, Radial blur, Light | 4 | 4 | 4 | 4 | 3 | merge rays: Radial's light rays and Light's spikes are one effect |
| Shape, Distance | 3 | 4 | 3 | 3 | 3 | merge: both read the layer's alpha into a ramp; Shape as Distance's first picture |
| Drawing, Painting, Fewer colors | 3 | 3 | 3 | 4 | 4 | keep as "looks"; low use |
| Paint an effect (effect brush) | 5 | 5 | 4 | 4 | 5 | keep |
| Baking a filter mask | 4 | 4 | 4 | 3 | 4 | keep |
| Krita's own filters kept beside them | 2 | 2 | 3 | 2 | 1 | retire each one a Skissa effect covers (blurs, HSV, levels, curves, sharpen); keep the rest in Find only |

## Find, settings, input

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Find (Ctrl+K) | 5 | 5 | 5 | 5 | 4 | keep; scores every entry per key (performance) |
| Settings registry, one undo for settings | 5 | 5 | 4 | 4 | 4 | keep; finish the Advanced fold |
| Themes from four numbers | 5 | 5 | 4 | 5 | 5 | keep |
| Value law (drag, wheel, right-click reset, Shift finer) | 5 | 5 | 5 | 4 | 5 | keep: the fork's spine |
| Command previews on menus | 5 | 5 | 3 | 5 | 5 | keep |
| Tooltips with gesture pictures | 4 | 4 | 4 | 4 | 3 | keep |
| Gestures page, help card | 3 | 3 | 3 | 3 | 3 | keep small; each entry is a sign something isn't self-evident |
| Touch mode | 4 | 4 | 3 | 4 | 4 | keep |

## Files

| System | F | P | U | I | M | Verdict, why |
|---|---|---|---|---|---|---|
| Safe save, autosave at a pause | 5 | 5 | 5 | 5 | 5 | keep |
| Export popup | 5 | 4 | 5 | 5 | 4 | keep |
| Time-lapse | 4 | 4 | 4 | 4 | 4 | keep; the pinned pause button is unchecked by hand |
| References and overview | 4 | 4 | 4 | 4 | 4 | rework as "views" (`ui-review.md`) |
| Updater, settings transfer | 4 | 4 | 4 | 4 | 4 | keep |

## Missing, worked back from intent

1. **Groups** (planned): one container for rail, bars, pill and panels. The largest minimalism win left; most "M 2–3" scores above fall with it.
2. **Move what I selected**: a drag inside a selection moves its pixels, with no tool switch. The most common thing after selecting.
3. **Gradient dropped on an area**, as colors and patterns are; then a gradient's direction by the drag.
4. **Versions of the file**: the snapshot list made durable (saved with the .kra, a strip of thumbnails); "go back to before I ruined it" without undo archaeology.
5. **Colors in light**: Detail, Blur and the picker in linear light and wide gamut, so blurs don't darken edges between saturated colors.
6. **Shader effects** the owner liked: a GLSL snippet as an effect, its uniforms as rows.
7. **Pick similar color with a tap** in the lasso: a tap without drag that isn't a corner start (e.g. a tap that ends within 150 ms and doesn't move).

## Bugs and limitations found

- **Crash risk, Under lines** (`KisStudioUnderLines.cpp:80`): `d.found.result()` rethrows whatever `KisColorDrop::fillTarget` threw on the worker (it can run out of memory: the drop's other workers catch `bad_alloc`). Nothing catches it there, so a huge image can crash a stroke. A press without hover also blocks on it.
- **Crash risk, parallel loops**: `QtConcurrent::blockingMap` in `KisColorAreas.cpp:127,431`, `KisColorDrop.cpp:400` and `KisStudioSelectionAdjust.cpp:152–162` allocate per band; an exception there comes back to the caller as `QUnhandledException`. Check that every caller catches it.
- **Reentrancy** (`KisStudioEffectOverlay.cpp:1326`): `processEvents` while closing runs timers and queued signals inside the close; one that touches the closing view or image would crash. Better: wait for the undo step's own signal.
- Open from `requests.md`: effects crash with a similar-color selection; blurry home preview.
- Known and kept (`backlog.md`): Light and Radial not reclipped; Feather's cut gaussian; a Find of a group's effect does nothing silently; WinTab refused by some drivers.

## Performance, biggest first

1. **Filter apply waits on the GUI thread** (`KisFilterManager::apply`): the UI freezes for the length of a heavy effect. Make it a stroke with progress.
2. **Color drop fills twice** (preview, then commit): reuse the preview when the selection and antialiasing are the same; halves the time of the most frequent fill.
3. **Pinned brush settings re-read the whole editor** on each outside change (`slotUpdateOptionsWidgetPopup`): update only the pinned rows.
4. **Picking a layer reads every layer** (`KisToolUtils::findNodes`): test bounds first, read pixels only under the point.
5. **Outline job redoes the whole outline** (`KisUpdateOutlineJob`): update the dirty rect.
6. **A 30 ms floor for costly compressors** instead of one frame.
7. **Find scores every entry per key**: score only the previous key's survivors while typing forward.
8. **Line-art grow reads the fill's whole box**; **stabilized replays build per-millisecond samples**.
