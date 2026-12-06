# Backlog, open questions and known issues

The owner's December list is in `requests.md` (work it first). Below: older approved items and known issues.

## Open questions and known issues
- **The app is named Skissa** everywhere it names itself. The program is `skissa.exe` (`skissa.com` in a console; `krita/skissa.cmake`), and a tiny `krita.exe` beside it only starts it (`krita/skissa_bridge.cpp`) for old pins and pre-rename updates. Internal ids stay (`krita` application name, `.kra`): `main.cc` sets the application name before anything reads it. The splash art is Kiki (credited); art of the fork's own would separate it further.
- **The homepage is `github.com/GeorgeAzma/skissa`** (`KisProfile::homepage()`, `make-release.py`); change both if the repo moves.
- **The README says plainly that all the code is AI-written** and the ideas are the owner's; keep that true and visible. Its donate button goes to Krita.
- **Pre-5.0 brush engine paths were removed** (legacy smudge, spray center bias, hard flow). Old presets that used them paint slightly differently.
- **G'MIC-Qt isn't built**, nor the bridge. The idea on the table is wrapping the useful G'MIC filters as native effects.
- **The owner asked to be reminded** of shader filters and custom blend modes written as shader-like code (Shadertoy-style GLSL in the effect panel, sliders from uniforms); they liked the idea.
- **Performance left on the table:** Krita's compressor delays on costly slots are one frame (`KisFrameRate::frameMs()`); a floor such as 30 ms for the costly ones would save work. In Krita's code: `KisUpdateOutlineJob` redoes the whole outline, `KisToolUtils::findNodes` reads every layer, `KisPaintopBox::slotUpdateOptionsWidgetPopup` re-reads the whole editor. The fork's own: long stabilized replays build per-millisecond samples, Find scores every entry per key (its index is rebuilt at each opening on purpose: much of it has no change signal), a pinned brush setting makes the paintop box re-read the whole editor on each outside change, the line-art grow reads the fill's whole bounding box (a band around the fill changes results).
- **Pen pressure:** a tablet driver can refuse WinTab to every program (seen with an XP-Pen, cause unknown). Skissa defaults to Windows Ink (`useWin8PointerInput`) and falls back to it for the session when WinTab is refused (`KisWinTab::refused()`, `krita/KisWinTab.cpp`). Test the app side with `pen.ps1`; for a real pen, log whether the canvas gets tablet or mouse presses.
- **Left from the November 2026 review:** Light's and Radial blur's light isn't reclipped (a white plateau near white lamps; a look the owner tuned); the picker can only make sRGB colors; Krita's Feather (and so the Fill tool's) is a gaussian of sigma N cut at one sigma, unlike Soft (changing it changes Krita's selection tests); a Find of a group or vector layer's effect does nothing silently (the picker says why).
- **Ideas weighed and left:** handles to nudge a snapped shape, time-lapse trimming, a theme taken from the image, a canvas flip gesture, lasso fill (Krita's Freehand Path brush does it).

## Backlog
Proposed and not built yet; build from the top when there is nothing else, remove what is done or declined.

- **The owner's December list** lives in [`docs/skissa/requests.md`](docs/skissa/requests.md): work through it before the items below, tick what is done.

- **Approved by the owner (November 2026), in this order** (and later all the items below but Fewer settings, Vector and the small ones; the selection outline is wanted visible but easy to hide, now a zoom pill switch):
  1. Drag onto what it should change: colors, gradients, patterns and effects drop on the canvas, a selection and layer rows (`KisStudioItemDrop`, `KisStudioPatternDrag`; patterns fill the area under the pointer as colors do); left: layer styles.
  7. Retire Krita dialogs: Image size, Color space, Layer properties and Export are done; left: Preferences pages Settings doesn't cover.
  9. Cut text nobody needs: "… options" group titles are cut (`groupTitle`); left: a sweep of a fresh UI tour for headers in small popups and labels repeated in tooltips.
- **Selections:** the one lasso, rough shapes snapping clean, following edges, the edge flash and a still soft edge (`StudioSelectionSoft`, a shadow fading outside; the owner is trying it against the ants and may want it more visible) are done; left: handles to reshape it (Grow and Soft grips are done), "Snap to edges" on any selection. A tap can't pick similar color: a click starts the lasso's corners.
- **Groups** (approved as a direction, plan first): build `docs/skissa/groups-plan.md` step by step, one release per step, starting with one item widget for rail, bar and pill.
- **Old UI to retire or restyle** (the owner said all of it may go): what `docs/skissa/ui-review.md`'s tour list still names (Transform's "Filter" with greyed Reset/Apply, Measure's readout, the on-canvas brush editor's "No settings chosen" text and "Opacity: 1", Bezier and magnetic selection's forms, the line tool's grey "Snap eraser"). Use `tuck`/`TuckedWhile` in `KisStudioToolStrip`. Then run a fresh UI tour (`KRITA_DEV_TOUR`) and sweep for what is left, the hover rule and two-click paths (rules in `ui-review.md`).
- **Not checked by hand:** a pinned "Record time-lapse" rail button changing to pause while recording.
- **Fewer settings:** only cuts that lose no function (the owner's rule). Done: the eraser's cursor rows show only with its own switch on, the tooltip delay under Tooltips. Left: an Advanced fold for proofing, EXR profile, frames at once, threads, memory, renderer and bit depth.
- **Vector layers (low):** the owner never uses them. Quick wins only: vector choices out of new-layer menus and Find until a file has a vector layer; Convert to paint layer on a vector layer's card.
