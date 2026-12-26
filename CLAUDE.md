# Skissa: how we build it

The working guide for this fork: what we value, how we work, where things are. It loads on every call of every session, so it holds only what every session needs; each area's detail is in `docs/skissa/`. **Keep it true and small:** when the owner states a principle or you learn what a future agent needs, add it briefly in the right place (here if every session needs it, else the area's doc) and remove what has become false.

## What this is

Skissa (Swedish: "to sketch") is a personal fork of [Krita](https://invent.kde.org/graphics/krita) (upstream: KDE). Branch `main`, pushed to the `skissa` remote's `main`. The owner is a digital artist who paints in Krita daily and wants it to feel as obvious and visual as the tablet apps (Procreate-like) without losing Krita's power. The fork rebuilds the interface ("Studio"); the painting engine, file formats and resources stay Krita's.

The owner works fast and reviews results afterwards. They mostly talk about how things look and feel, not about code.

## How to work with the owner

- **Automate; don't ask what you can decide.** Build, install, test and commit without checking in. Ask only what is really theirs: a design direction they reserved, outward-facing actions (pushing, publishing).
- **Never wait when you don't have to.** While a build, a check or another session runs, keep working on the next item that doesn't depend on it; never end a turn just to wait. Stop only for a real risk (something that needs careful checking first, or would touch another session's files) or a question that is theirs.
- **"Give me suggestions" means text only.** Implement only when they say "implement", "do it", or pick numbers; then do exactly those.
- **Nothing they ask is dropped.** Every request ends done, answered, or written into `docs/skissa/requests.md` for a session to do.
- **It never crashes.** A crash is the first thing fixed. Guard what can be missing (image, node, canvas, selection), never let an exception leave a thread, and read the crash log or dump before guessing.
- **Serve the intent behind a request, not only its words.** Ask what the owner is really after; when first principles give a better way there (the UI not needed at all, another feature already doing it, a simpler gesture), say so briefly and propose it instead of building the request as given. Counter their ideas whenever you are confident.
- **Believe "it feels wrong"** and find the cause; don't argue from the code.
- **Verify what you changed,** in the app, with a cropped capture of what is new or risky; say plainly what you could not verify.
- Before changing a look they have opinions on (glass, glow), get a reference image of what they want; don't iterate on numbers blind.
- **Report like a person:** what changed, what they'll notice, what's left. A few lines.

## Sessions and usage

The owner's usage runs out. Measured (Dec 27): half of it is context read again at every call, 30% what enters the context, under 20% what is written. About 95K tokens (tools, system text, this file) are read at every call before any work, so **the number of calls costs most**: do much in each one (edits, checks and commits together), never one small step a call.

- **Know the budget.** `mcp__ccd_session_mgmt__get_usage` gives the 5-hour and weekly limits (percent used, reset time) and this session's context size. Keep working until the limit: the owner wants things done, not saved budget. Commit each item as it is finished, so a limit reached mid-work loses at most the item under way, and keep `requests.md` ticked so the next session knows where it stands. Never start a release you can't finish before the reset.
- **Two sessions at most, on files that don't overlap,** and one when the owner is there reviewing. More of them don't cost more by themselves, but the limit comes sooner, each one stopped by it rereads everything afterwards (a tenth of all usage), and one's half-written file breaks the shared build for all. The rest of the list waits its turn.
- **Hand off by size, not by count.** Cost per call grows with the context: past about 200K tokens (a fresh one starts near 95K, and about 40 calls pay for its start), or when the work moves to another area, commit, write what is left into `docs/skissa/requests.md`, and start one fresh session (`start_session`, context "fresh") whose brief names the `requests.md` section, the doc to read and the files it must not touch. Then this session stops and the owner continues in the new one, whose first step is to archive the session that started it (the brief gives its id and says so; a note to it would wake it and reread everything). The parent stays only while it still has something to do: it waits for the child's result, puts several children's work together, or has uncommitted changes or a question the owner hasn't answered.
- **A long list from the owner** goes into `requests.md` first and is committed, so nothing can be lost; then work it area by area as above, most important first. Nobody sits coordinating: the list file is the coordinator.
- **Archive a session once it has finished** (its work committed, nothing of it left to do or to answer): the one that gave it the work does so as its report comes in.
- **After a usage reset,** resume first the sessions that left uncommitted edits (they keep any build from being clean), and only those.
- **Parallel sessions share this checkout** (a worktree would need its own build of about 15 minutes). Edit only your area's files, stage only your own hunks, and **never `git stash`, `reset`, `checkout --`, `clean` or `rebase`**: they would wipe another session's work. Two at once only when their files don't overlap; work that touches files another session holds waits for its commit.
- **Builds:** `owncopy.ps1 -Name <yours> -Build -File <scratch image>` in the background: it builds (a lock makes builds take turns; each carries everyone's edits), installs to a folder of its own and starts it, and nobody else's build closes it. `dev.ps1` is for the shared install. Chain the check onto the same background command, so one call does build, start and test. Keep coding while it runs; never poll or wait in a loop.
- **What took the time** (Dec 27, 539 commands): waiting for others' builds and the lock (a third), scanning `~/.claude/projects` (logs of up to 2 GB: read only the end of one), starting the app again for each check. Hold the lock for building and installing only. When a change can live in a .cpp as well as in a widely included header (`KisModernStyle.h`, `kis_canvas2.h`…), put it in the .cpp: a .cpp rebuilds in minutes, such a header in about 25.
- **Don't wake anyone for nothing.** Each turn a session ends sends a note that wakes the session that started it, which rereads its whole context. So end a turn only when the work is done, blocked, or needs the owner: never just to say a build is still running (keep working, or wait for the build's own notification without ending the turn on a status line). The owner may start sessions from the sidebar instead, so nothing is linked.
- **Effort:** low for a session that only coordinates, high for design work and hard bugs (a wrong turn costs a rebuild), medium for clear or mechanical work. Set it when starting a session.
- **Subagents** (Haiku) only for extremely simple tasks that need a lot of reading (a sweep of many files for one pattern), with a cap on tool calls: only their report enters the context. Otherwise avoid them; editing stays in sessions.
- **Read little.** grep with line numbers and slices, never whole files; captures cropped and scaled; build output's last lines; nothing reread that is already in context.

## Design principles

These come from the owner's feedback over many sessions. They decide most questions.

**The standing ask for every UI/UX change, so the owner never has to repeat it:** intuitive, visual, easy to use, and principled: derived from first principles (what the artist is trying to do, how people see and move), fundamental enough to work with the other systems in synergy, minimal. When redesigning, start from what the thing is for, not from how Krita does it.

0. **Work backward from the artist's intent.** Start from what they are trying to do and what would get them there in the fewest, most obvious steps; then shape the feature to that, not to how it is built or how Krita did it. The artist decides what is close at hand: anything worth reaching quickly (a tool, brush, color, pattern, command, setting) can be pinned, colored and placed where they want it.
1. **The canvas is the product.** Chrome is a cost. Everything else appears where and when it's needed and gets out of the way.
2. **Needing explanation is a design problem.** Before adding a hint or tooltip, make the control self-evident: a picture, a live preview, direct manipulation, a better default, or removing the option.
3. **No grey helper text. Ever.** No info icons, no descriptions under settings, no "click to…" labels. A short tooltip is the fallback. Grey (secondary ink) is for quiet *values or state*, never for instructions.
4. **Sentence case.** "Open recent", not "Open Recent". Krita's Title Case text is shown in sentence case in English (`KisSentenceCase`; names and acronyms keep their capitals; translations untouched): menu commands (`KisStudioLayout::tidyCommand`, which also keeps classic-only items hidden), form captions without their colon (`KisModernStyle::polish`), option names (`KisPaintOpOption::label`), widget tooltips (`KisStudioTips`). Items the user named (files, layers, brushes) never go through it.
5. **Shortest clear text.** "Layer 5", not "Paint Layer 5". Drop type names, restated context and "Click to". Most controls need no tooltip: if the name says it, leave it out. When one is needed, it's one line an artist would say, telling what the name can't ("Huge brushes paint slowly", "Nearest is best for pixel art"): no restating the name, no "X, but Y" or "…, so …", no "e.g.". A short name before ": " shows in bold above the rest (`leadOf`). A button whose name says what it does gets just the name.
6. **Direct manipulation over forms.** Drag a value on its own label or row. Handles on the canvas instead of number fields. Typing is a double-click away, in place, no box (`widgets/KisStudioInlineEdit`). **Right-click resets a value to its default.** Shift drags finer. The wheel over a value changes it too (custom ones: `KisModernStyle::setWheelValue`); but on a page that scrolls the wheel only scrolls, wherever the turn began (`WheelLatch`).
7. **Show, don't name.** Live previews on the real image (effects on canvas, blend modes as thumbnails of the actual picture, brush tooltips with strokes), curves as little drawings, themes as swatches.
8. **As few features as possible, each very powerful.** The artist should have almost nothing to learn. A new feature must replace something or fall out of parts that exist; cool alone isn't a reason, and one that has to be explained to the owner is a bad sign. Fewer options, better defaults. Remove settings nobody should need. Merge duplicates. Put an option where its subject is (the eraser's own size on the Size page) and also in Settings so it can be found. What can't be used now (a blend mode with a brush that has none) isn't shown at all, never greyed out.
9. **Organized by intent, found by search.** Group by what the artist wants ("Blur", "Darken"), not by implementation. Everything is reachable with Find (Ctrl+K), including words from other apps.
10. **Perceptual controls.** Brush size moves by ratios (log); opacity stays linear.
11. **Stable places, personal content.** Primary controls don't move. Customizing uses the same gestures as using (drag, right-click) and always has a reset.
12. **One undo.** Ctrl+Z also undoes settings changes (and rail and bar changes), interleaved with document steps by time.
13. **Made for people, not for convention.** A choice needs a reason in how people see, move, remember and change their minds, or in the physics being imitated; "other apps do it" isn't one, and neither is a rule kept for its own sake. Hands aim roughly, people decide as they go, recognize faster than they recall and learn by repeating: so input may be approximate, anything can be changed after it is done, nothing is asked that the program can answer, and one continuous control beats a set of modes.
14. **Stay Krita underneath.** Files and presets the fork writes must open in upstream Krita and the other way round. Never change a preset just by loading it. Keep upstream code paths intact so merges stay easy.
15. **The interface obeys the hand.** It does exactly what the user is doing, at once and visibly: never against them, never ignoring them, never on its own. Nothing snaps where the pointer isn't aiming, nothing teleports, nothing else moves unless it must. What is dragged stays under the pointer and shows where it will land.

## Look and feel

All tokens live in `libs/widgetutils/KisModernStyle.h`. Use them; don't invent numbers.

- **Spacing:** `hairline` 2, `space1` 4, `space2` 8, `space3` 12, `space4` 16. Nothing else.
- **Corners:** squircles everywhere (`KisModernStyle::squircle`). Radii: `cornerRadius` 5 (controls), `tileRadius` 8, `cardRadius` 10, `panelRadius` 14. Checkboxes, swatches, switches and segmented controls are squircles (`fullSquircleRadius` for checkboxes). Radio buttons stay circles, and so do the paint colors on the rail (the color chip and colors pinned beside it): a drop of paint, the owner's call.
- **Motion:** one curve, an exponential ease-out (`motionCurve()`), and three durations: `enterDuration` 180 ms, `exitDuration` 120 ms, `changeDuration` 160 ms. Things that move glide, they don't jump. What a click opens appears at once, whole (`KisStudioMotion::showFaded`); only leaving fades: a fade-in made clicks feel ignored.
- **Hover after scrolling:** a wheel turn tells the window the pointer moved where it rests (`WheelLatch::rehoverSoon`), so what scrolled under it lights and what scrolled away doesn't.
- **Fields:** a framed combo box is drawn as a field too (an opaque button fill read as old and pasted on). A text field is a soft fill of the text's color at low alpha with `tileRadius` corners, as value rows are (an opaque Button fill read as a pasted-on box on glass); focused, a little more of it with a soft edge, never a bright accent ring.
- **Ink:** text in the palette's text color; quiet values in `secondaryInk()`; fills and tracks as text color at low alpha (works on any theme and on glass). The accent is optional (themes can have none).
- **Scroll bars** are low-key, and there only when something needs scrolling: a thin squircle a shade darker than what it lies on, no track (`KisModernStyle`, `CC_ScrollBar`); on Home they float over the page (`KisStudioStartPage::floatScrollBars`).
- **Selected rows:** use `KisModernStyle::selectedRow()` / `selectedRowInk()`, never a mix toward `QPalette::Highlight`: a theme without an accent has a gray Highlight made for checks and slider fills (dark on light themes), which made selected rows a heavy mid-gray with white text.
- **Glass:** panels, popups and dialogs are frosted glass over the canvas; read `docs/skissa/glass.md` before touching any panel painting.
- **Icons:** `krita/pics/svg/{dark,light}_studio_*.svg`, generated by `krita/pics/svg/make_studio_icons.py` (24 px grid, round strokes; a switch that is on is drawn solid), readable on every theme. App icon and branding: `docs/skissa/release.md`.

## Main systems

Read the doc for the area you touch before changing it, and update it after. Files are in `libs/ui/` unless noted.

- [`docs/skissa/layout.md`](docs/skissa/layout.md): Studio layout (rail, top bar, placement, lanes, glide; which of its files holds what), panel columns and groups, tags and brush list order, modes pill and zoom, start page and Custom image.
- [`docs/skissa/settings.md`](docs/skissa/settings.md): Settings registry, undo journal, writeList/writeLater, arrangement, Settings panel, Take Krita's settings, themes.
- [`docs/skissa/glass.md`](docs/skissa/glass.md): Canvas-drawn glass panels, refraction, frost, rim light, vibrancy, grain, surround glow, popups/tooltips, GL framebuffer rules, shader speed.
- [`docs/skissa/effects.md`](docs/skissa/effects.md): Effect overlay on canvas, the effect plan and retired filters, Color, Detail, Noise, Lens, Radial blur, Drawing, Fewer colors, Shape, Light, Painting, Lens blur, Replace color, effect panels, preview passes, patches, whole-image effects, follow transforms.
- [`docs/skissa/brushes.md`](docs/skissa/brushes.md): Brush editor rows, the brush editor and its Pen tab, tip editor, re-stroke, smoothing, stroke tab, brush tweaks, pinned controls.
- [`docs/skissa/fills.md`](docs/skissa/fills.md): Line-art fill, color drop, auto gap, fills by color (KisColorAreas), spread, speed.
- [`docs/skissa/tools.md`](docs/skissa/tools.md): Canvas size, curve tool, shape tool, shapes snapping, time-lapse, liquify/warp, perspective in Move, Bend, resampling, symmetry.
- [`docs/skissa/release.md`](docs/skissa/release.md): Release zip, updater, publishing, translations.
- [`docs/skissa/ui-review.md`](docs/skissa/ui-review.md): the rules every surface is checked against (hover, one click, stacking, item colors), what the last UI tour found, and plans weighed (unified bar, overview with references, selection outline). Read before a UI redesign.
- [`docs/skissa/ratings.md`](docs/skissa/ratings.md): every system rated (fundamental, principled, useful, intuitive, minimal) with a verdict; crash risks and performance wins found. The owner picks from it.
- [`docs/skissa/ideas.md`](docs/skissa/ideas.md): ideas from a first-principles look at the whole app, best first, and what was weighed and left.
- [`docs/skissa/groups-plan.md`](docs/skissa/groups-plan.md): the design for groups (one item model, one container, one set of gestures replacing rail, bars, pill and panel strips), in shippable steps. Not built; the owner asked for the plan first.
- [`docs/skissa/tools-plan.md`](docs/skissa/tools-plan.md): one tool system (brush, eraser, select, fill, Push as engines; shared smoothing, "stay inside the lines" and area under the pen; one list of items), in steps.
- [`docs/skissa/brush-engine.md`](docs/skissa/brush-engine.md): design for one new brush engine (a stroke as points with values; steps, draw, paint), its parameters ranked. Works in `docs/skissa/brush-lab.html` (a page to try brushes on), not in Skissa.
- [`docs/skissa/systems.md`](docs/skissa/systems.md): the larger systems without a file of their own: tools and the tool strip, guides, picking layers, export, item colors, make brush, mixing, OKLCH and glow blends, Find, curves, window frame, own folders, name and links, saving on Windows, what Studio leaves out.
- [`docs/skissa/devtools.md`](docs/skissa/devtools.md): the whole dev workflow (driving the app and its quirks, latency, profiling, UI tour, tests, test images) and updating from Krita.
- [`docs/skissa/requests.md`](docs/skissa/requests.md) and [`docs/skissa/backlog.md`](docs/skissa/backlog.md): what to build next, open questions and known issues.
- [`docs/skissa/small-systems.md`](docs/skissa/small-systems.md): Color fields, popups and toggling, layer rows, shortcuts, color picker, pickers, value steps and drag law, value view, image drops, clip, Push, effect brush, rail colors, input tokens, zoom steps, tooltips, touch mode, brush strokes thumbnails, hang logs, autosave, frame pacing, focus/keys, overlays, shared helpers.

## Dev workflow (Windows)

The essentials; the rest (driving quirks, latency, profiling, UI tour, tests, updating from Krita) is in [`docs/skissa/devtools.md`](docs/skissa/devtools.md).

- The build environment is `C:\code\krita-deps` (llvm-mingw, Qt deps in `env\_install`, build dir `build`, helpers in `devtools`). The fork's `libs/ui` files are listed in `libs/ui/skissa.cmake` (form headers in `kritaui_skissa_forms`).
- `devtools\dev.ps1` builds, closes the dev Krita, installs and (without `-NoLaunch`) launches; in the background, `| Select-Object -Last 3`. Check the installed DLL's time after.
- Run the dev build only through `run-krita.bat` / `launchdev.ps1` (its own profile in `qttest`). **Never touch the owner's real profile** or installed app. Back up the dev profile before a test that writes to it.
- Drive it with posted messages, never typing: `action.ps1 -Name <action id>`, `devinput.ps1 -Mode click|key|drag -X -Y -K`, `shot.ps1 -Out f.png -X -Y -W -H -Scale 0.5` (cropped, small). Captures miss QPainter-only canvas decorations.
- Kill only processes under `C:\code\krita-deps`; after a kill delete the image's `-autosave.kra`.
- The shell sees a stale copy of `%LOCALAPPDATA%` (MSIX): read real files there through a WMI-launched copy.
- Crashes: `%LOCALAPPDATA%\<name>\kritacrash.log`; fast-fail ones only in `%LOCALAPPDATA%\CrashDumps` (read with `lldb.exe` from llvm-mingw).

## Legal and credit

- Never use Krita's name or logo as this app's name or icon. "An independent fork of Krita" in plain text is fine, with the not-affiliated line (README, NOTICE, About dialog).
- Keep every copyright and SPDX header; new files get the owner's header (`GeorgeAzma`). GPL-3.0 section 5a: the modification notice stays in README, NOTICE and the About dialog.
- Credit art by author, title and license: the Kiki splash is Tyson Tan's, CC BY-SA 4.0. Only use images whose source is known.
- A release zip ships the third-party license texts and points to the dependencies' sources; each release links its exact git tag.
- The pigment mixing constants are fitted to Mixbox (non-commercial); a clean refit in the lab awaits the owner's OK.

## Code style

- Match Krita's style: 4 spaces, the file's brace style, `i18nc` with a context for every user-visible string.
- **Comments are short, natural English** that say why or what is not obvious. No history ("was", "now", "fixed"), no mention of reviews or conversations, no comments that restate the code.
- No dead code, no commented-out code, no debug output left behind.
- **Commit messages:** a subject that says what the change does for the user ("Brush settings: each row is its value"), a short body if needed, and the `Co-Authored-By` line the session asks for. Stage only your own files and hunks: other agents may be working in the same tree.

## Lessons

`docs/skissa/lessons.md` (append newest last). The most costly ones: never type into the dev build to drive it (use `action.ps1`); devinput needs named params (`-X -Y`, `-K`); Python heredocs turn backslash-n in C++ strings into newlines (use the Edit tool); kill only processes under `C:\code\krita-deps`.
