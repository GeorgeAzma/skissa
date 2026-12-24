# Brush engine design

A design to be tried in a playground before any of it goes into Skissa. Nothing here is built.

## 1. The idea

**A stroke is a line of points that carry values. A brush is a short recipe that changes those points, draws something with them, and paints it.**

```
pen → LINE → [ steps ] → POINTS → draw → SHAPE → paint → canvas
```

| Stage | Question it answers | Choices |
|---|---|---|
| **Steps** | Where do things go, and how do they vary? | **Space** (re-place points), **Copy** (one becomes many), **Change** (set a value from another) |
| **Draw** | What appears there? | **At** each point, **between** two points, **bent** along the line, **inside** the line |
| **Paint** | What does it do to the canvas? | Color, erase, smear, blur, clone, push |

Four rules hold it together:

1. **The stroke is remembered.** Raw pen samples, the recipe and one random seed are kept; everything else is computed from them. The same three always give the same picture.
2. **The newest point is always the last point.** The end is drawn as an end at all times and moves with the pen. Lifting the pen only stops it moving.
3. **Nothing depends on how often the pen reports or how densely points are placed.** Everything is measured in distance, brush sizes or seconds, never in "N points".
4. **Any value can drive any other.** Pressure size, jitter, taper and alternating links are all the same mechanism.

## 2. Units

| Measure | Unit | Why |
|---|---|---|
| Anything about the hand (steadying, pull) | Screen distance | A hand wobbles as much zoomed in as zoomed out |
| Anything about the mark (gap, scatter, carry) | Brush sizes | The brush looks the same at every size |
| Grain on the canvas | Image pixels | Paper doesn't change with the brush |
| Size | Pixels, changed by ratio (log2) | 10 → 20 feels like 100 → 200 |
| Speed | Screen distance per second, log | Hands feel ratios of speed |
| Angles | Direction vectors in the math, degrees on screen | Averaging 359° and 1° must not give 180° |

## 3. Data

### Per stroke

| Property | Meaning | Known |
|---|---|---|
| `samples` | Raw pen input, never altered | grows |
| `recipe` | The brush as it was when the stroke began | at start |
| `seed` | Source of every random number | at start |
| `zoom`, `view angle` | Convert hand distance to image pixels | at start |
| `color`, `second color` | From the app | at start |
| `length`, `duration` | So far | grows |
| `finished` | The pen has lifted | at lift |
| `closed` | The end came back to the start | live |
| `before` | The canvas under the stroke, for undo and re-running | at start |

### Per point

**From the pen**, interpolated between samples:

| Property | Range | Notes |
|---|---|---|
| `pos` | image pixels | |
| `pressure` | 0–1 | |
| `tilt`, `tiltDir` | 0–1, direction | How far it leans, and which way |
| `twist` | direction | Only some pens |
| `time` | seconds | Since the stroke began |

**Worked out from the line:**

| Property | Range | How |
|---|---|---|
| `index` | 0, 1, 2… | Order in its line; alternation is `index mod N` |
| `dist` | brush sizes | Travelled since the start |
| `left` | brush sizes | Remaining to the current end |
| `through` | 0–1 | `dist / (dist + left)` |
| `dir` | unit vector | Where the line is heading (section 5) |
| `turn` | signed | How sharply it bends, per brush size |
| `straight` | 0–1 | 1 = straight, 0 = doubles back |
| `speed` | log | Smoothed |
| `under` | color, alpha | The canvas beneath it |
| `first`, `last`, `corner` | yes/no | |

**Set by steps, read by Draw and Paint:**

| Property | Default | Combines by |
|---|---|---|
| `offset` (along, across) | 0 | add |
| `size` | brush size | multiply |
| `round` | 1 | multiply |
| `angle` | 0 | add |
| `strength` | 1 | multiply |
| `softness` | tip's own | add |
| `color` | stroke's | add, in OKLCH |
| `picture` | 0 | replace |
| `distance` | 0 (near) | add |
| `order` | 0 | add |
| `flip` | no | toggle |

**Identity**, so copies stay traceable and random numbers stay put:

| Property | Meaning |
|---|---|
| `line` | Which line it belongs to, once Copy has made several |
| `copy` | Which copy it is of its parent point |
| `parent` | The point it came from |

### Index or distance?

Use `index` for things that are counted (links, letters, footprints). Use `dist` for things that change gradually (fading, color along the stroke). A gradual thing tied to `index` changes when the gap changes. `index` counts from the start, so it never shifts as the stroke grows.

### Random numbers

Never take "the next random number": adding one point would then reshuffle all the others. Compute each from its identity:

```
random(point, channel) = hash(seed, line, index, copy, channel)
```

Three kinds are enough: **per point** (leaves), **per stroke** (each stroke a slightly different color), and **drifting** (smooth noise over `dist`, for a hand-made wobble).

## 4. How a stroke runs

```
on every frame while drawing:
    add the new pen samples
    line   = steady(samples)
    points = line
    for step in recipe.steps:  points = step(points)
    draw and paint the points
```

**Start by re-running the whole stroke every frame.** It is simple, always correct, and fast enough to experiment with. Then add the one optimization below.

### Settled and live

Each step declares its **reach**: how far ahead of a point it looks.

| Step | Reach |
|---|---|
| Steady | half its window |
| Direction | half its window |
| Gap | one gap |
| End taper | the taper's length |
| Last picture, over/under | one or two links |
| `through`, closing a loop | the whole stroke |

Add the reaches up. Any point further than that from the pen can never change again: it is **settled** and painted once. The rest is the **live tail**, repainted each frame on a copy:

```
canvas shown = settled strokes + live tail
```

- Save each step's state (next index, distance to the next point) at the settled edge, and continue from it.
- A recipe using `through` keeps the whole stroke live. It works, but long strokes cost more.
- For paint that reads the canvas (smear, blur), the tail works on a copy of the settled canvas and is thrown away each frame.
- **Test:** the optimized result must match the full re-run exactly.

### Draw order

Paint in order of `index + order`. A settled piece may be painted once every piece with a lower order exists.

## 5. The steps in detail

### Steady (always first)

The intent: *remove wobble, keep my curves, don't lag.*

**Smooth over hand distance, rather than a number of points or a time.** A number of points depends on the tablet. A time window rounds fast strokes and leaves slow, shaky ones alone, which is backwards. "Remove wobbles shorter than 4 mm" means the same thing at every speed.

For each point, take the line within ±`window/2` and fit a curve to it:

```
half = min(window/2, distance to start, distance to end)
x    = (dist - here) / half
fit  pos ≈ a + b·x + c·x²   weighted by (1 - x²)²
result = a
```

- **Fit a curve, not an average.** Averaging shrinks circles.
- **The window narrows to nothing at the ends**, so the line always reaches the pen: no lag. The last bit settles into place as the pen moves on.
- **Keep corners:** where the direction turns more than about 60° within a small part of the window, split there and smooth each side alone.
- Apply the same fit to pressure and tilt, so the width doesn't wobble either.
- Before measuring distances, drop samples closer than half a pixel; jitter otherwise counts as length.

**Pull** is a different intent (slow, deliberate curves). The pen drags the tip on a string of a given length: the tip moves only when the string is tight, and then straight toward the pen.

### Direction and turning

Averaging angles breaks at 360°, and summing them depends on the point density. Both go away with one fact: **the average direction over a stretch of line is simply the straight line from its start to its end.**

```
a, b     = line at (here - w/2), (here + w/2)
dir      = normalize(b - a)
straight = |b - a| / w
turn     = signed angle from the first half's direction to the second's, × 2 / w
```

- `w` defaults to half the brush size, and at least a few screen pixels.
- `turn` measured per brush size means a corner is a corner at any zoom or size.
- `straight` comes free, and spots corners and scribbles without comparing angles.
- A tap has no direction: use the pen's tilt direction if there is one, else upright.

### Space

Walk along the line, placing points. The next gap depends on what was just placed:

```
place a point here
choose its picture and size
next = here + gap × (that picture's length × size)
```

| Mode | For | Rule |
|---|---|---|
| **Smooth** | Solid strokes | Automatic. For a hard round tip of radius r, a gap of `√(8·r·e)` keeps the edge within `e` pixels of perfect; soft tips can use about size/8 |
| **Every** | Separate pictures | The artist's gap: 1 = touching, 2 = one empty space between |
| **Joints** | Chains | Next point is where the line is exactly one link away *in a straight line*, so rigid links meet without stretching |

At the end, a joint chain keeps its last link hinged on the previous one and aimed at the pen. It appears once the pen is half a link away.

**Held still** (airbrush): treat time as travel, `extra distance = rate × seconds`, and place points on the spot.

### Copy

| Mode | Makes | For |
|---|---|---|
| **Around** | Many points near each one | Spray, leaves, stars |
| **Strands** | Many lines beside the line | Bristles, hair, parallel lines |
| **Join** | Segments to older nearby points | Sketchy web lines |

- **Around** counts copies *per brush size travelled*, so a denser line doesn't mean more leaves. For an even disc: `radius = R·√random`, `angle = 2π·random`.
- **Strands** happen *before* Space. Each strand has a fixed place across the brush; its offset is `across × size/2`, so pressing harder spreads them. Each strand keeps its own random values for the whole stroke, which is what makes it look like a hair.
- **Join** needs a grid of older points for quick lookup, a radius and a chance per pair.

### Change

One operation covers every dynamic:

```
target = combine(target, amount × curve(source))
```

`source` is any point property or random number, `curve` is drawn by the artist, and `combine` is the target's own rule from section 3.

| Effect | Change |
|---|---|
| Pressure size | size ← pressure |
| Alternating links | picture ← index mod 2 |
| Taper | size ← dist, and size ← left |
| Follow the stroke | angle ← dir |
| Jitter | anything ← random |
| Fade out | strength ← dist |
| Thick on curves | size ← turn |
| Light press = far away | distance ← pressure, falling curve |

**Every number in section 9 has an input button**, with no exceptions to remember. Pressing it adds an input and its curve; several inputs on one number combine by the target's rule. What differs is only how often the number may change:

| Follows inputs | Which | Why |
|---|---|---|
| **At every point** | Size, strength, softness, flow, gap, angle, roundness, scatter, copies, color, picture, grain depth, pick up, carry, distance, offset | The point owns them |
| **On the raw line** | Steady, pull | They run before points exist, so they can follow only the pen: pressure, tilt, speed |
| **Once per stroke** | Opacity, strands, grain scale, wet edge, outline, load | They describe the whole stroke. They follow the pressure at its start or a random number per stroke |

- **Opacity by pressure** along the stroke is `strength`. The interface shows one control, Opacity, and its pressure curve drives `strength`.
- **Choices** (paint, draw, blend) are not numbers and stay fixed. The picture is the exception: it is a number in a set, so pressure can pick it.
- **A driven value can drive others**, as long as they don't form a circle: run them in list order.

### Distance

One value for "how far into the picture", so one curve moves everything that distance changes:

```
size     × 1 / (1 + distance)
strength × (1 - fade × distance / (1 + distance))
```

- `fade` is how much far things pale. At 0, only the size changes.
- Gap, scatter and offset are measured in brush sizes, so they shrink along with it.
- **Chains:** choose a link's size where it starts, and use it for both its length and thickness. Links then get smaller one by one and their ends still meet.
- **Not solved:** where a chain crosses itself, the later part lies on top even if it is farther. Sorting by distance would fix that but break the over and under between neighbors.

## 6. Draw

| Mode | How |
|---|---|
| **At** | Picture centered on the point, turned, sized and squashed |
| **Between** | Each picture has two hooks. Move, turn and scale it so they land on this point and the next |
| **Bent** | A strip along the line: position along it picks the picture's column, position across it the row. Repeats every picture length |
| **Inside** | The line closed into an area and filled |

**Bent on tight corners:** where the line curves tighter than half the brush's width, the inner edge folds over itself. Limit the inner offset to the curve's radius.

**Tip:** a shape (round, square, with softness), a picture used as a shape, or a picture with its own colors. A tip can hold a **set** of pictures, plus optional ones for the **first**, **last** and **corner**.

**Grain:** contact is height against height, so light strokes touch only the paper's peaks:

```
touch = tip × smoothstep(0, soft, press + grain - 1 + (1 - depth))
```

It is read in one of three spaces: the **canvas** (paper), the **tip** (stamps), or the **stroke** (streaks that follow the line).

### Chains that really interlock

Drawing links in order only makes each lie on top of the last. A real link goes over its neighbor on one side and under it on the other. Cut each picture in two:

| Piece | `order` |
|---|---|
| The quarter where the link starts, on one side | 0 |
| The rest | 1.5 |

Painted by `index + order`, that quarter slips under the previous link while everything else lies over it. The same trick does ropes and braids.

## 7. Paint

### Strength of one touch

Two behaviors, because artists want two different things:

- **Even** (default): crossing your own stroke changes nothing. Keep the strongest touch: `A = max(A, touch × strength)`.
- **Builds up:** each pass adds more. For a point covering `ds` of travel:

```
w = 1 - (1 - flow) ^ (touch × strength × ds / size / average touch)
A = A + (1 - A) × w
```

So "flow 50%" means **one pass leaves 50%**, at any gap. `average touch` is the tip's mean along its center line; without it, soft tips come out lighter than the number says.

**Opacity** is the whole stroke's limit: `result = mix(before, stroke, opacity)`. That works for every kind of paint, erasing and smearing included.

### What is painted

Colors are premultiplied by alpha: `canvas = mix(canvas, S, w)`.

| Paint | `S` |
|---|---|
| Color | the point's color |
| Erase | nothing (0, 0, 0, 0) |
| Smear, wet color | `mix(own color, picked up, pick-up)` |
| Clone | the canvas at a fixed offset |
| Blur, push | below |

**Picking up.** The brush carries a small image, the size of its tip:

```
keep    = exp(-ds / (carry × size))
carried = mix(snapshot under the tip, carried, keep)
```

Read from a **snapshot** that is up to date everywhere except under the tip. Otherwise the brush picks up the paint it just laid down, over and over, and streaks turn to mush (Microsoft Research's paint model, 2010, section 4.2).

**Blur and push** also go soft if applied to their own result. Instead of changing pixels at each touch, store per pixel *how much* (a blur amount, or a displacement), and compute the picture once from `before`.

**Runs out:** own color's strength × `exp(-dist / load)`.

**Color mixing** goes through one function, `mix(a, b, t)`. Pigment mixing replaces that function and nothing else.

### Finish

Runs on the whole stroke's coverage `A`, before opacity and blending. Its reach is its radius.

| Effect | Rule |
|---|---|
| Dark wet edge | add `edge × A × (1 - blur(A))` |
| Crisp pixels | `A > 0.5 ? 1 : 0` |
| Outline | `grow(A) - A` in a second color |

## 8. Parts

A brush can have several **parts** sharing one steadied line, each with its own steps, draw and paint. A part goes **over**, **under**, or **only inside** the one before it. That covers a vine with leaves, a chain with a shadow, a road with markings, and dual brushes.

## 9. Parameters, most important first

Every number here can follow pressure, tilt, speed or any other input (section 5, *Change*). Cut from the bottom.

### Every brush needs these

| # | Parameter | What the artist gets | Default | If removed |
|---|---|---|---|---|
| 1 | **Size** | How big | 20 px | – |
| 2 | **Tip** | What it looks like: shape, picture or set | Round | – |
| 3 | **Paint** | Color, erase, smear, blur, clone, push | Color | Separate tools |
| 4 | **Pressure** | What pressing does, as a curve | Size | Lifeless lines |
| 5 | **Opacity** | How see-through the stroke is | 100% | Use layers |
| 6 | **Steady** | Wobbles smaller than this disappear | 2 mm | Shaky lines |
| 7 | **Softness** | Hard to airbrush edge | 0 | A soft tip picture |
| 8 | **Flow** | Off = even; else how much one pass leaves | Off | No soft shading |
| 9 | **Gap** | Smooth, or space between pictures | Smooth | No pattern brushes |
| 10 | **Angle** | Fixed, follows stroke, follows pen | Fixed | No calligraphy, no chains |

### These give a brush its character

| # | Parameter | What the artist gets | Default | If removed |
|---|---|---|---|---|
| 11 | **Grain** | Paper texture | None | No pencil or chalk |
| 12 | **Grain depth** | How much the paper shows | 50% | Merge into Grain |
| 13 | **Pick up** | How much canvas color it takes along | 0 | No wet paint |
| 14 | **Variation** | One amount of randomness for size, angle and strength | 0 | Stamps look copied |
| 15 | **Taper** | Thin start and end | 0 | Use pressure |
| 16 | **Scatter** | How far copies stray from the line | 0 | No spray or leaves |
| 17 | **Copies** | How many per brush size | 1 | Smaller gap |
| 18 | **Draw** | At, between, bent, inside | At | No chains, ribbons, lasso fill |
| 19 | **Roundness** | Flat to round | 100% | A flat tip picture |
| 20 | **Color variation** | Hue, lightness and strength shift | 0 | Flat foliage |
| 21 | **Carry** | How far picked-up color is dragged | 1 size | Merge into Pick up |
| 22 | **Blend** | Multiply, glow… | Normal | Use layer modes |
| 23 | **Grain scale** | Coarse or fine paper | 100% | Different grain picture |

### These make special brushes possible

| # | Parameter | What the artist gets | Default | If removed |
|---|---|---|---|---|
| 24 | **Distance** | Far things get smaller and paler together | 0 | Drive size and opacity separately |
| 25 | **Picture order** | In turn, back and forth, random, shuffled, by a value | In turn | No alternating chains |
| 26 | **End pictures** | First, last, corner | None | No arrows or zippers |
| 27 | **Strands** | Number of bristles | 1 | A bristle tip picture |
| 28 | **Parts** | Several brushes in one | 1 | No vines or dual brushes |
| 29 | **Wet edge** | Darker rim, like watercolor | 0 | Layer effect |
| 30 | **Smallest size** | Thin parts never vanish | 0 | Shape the pressure curve |
| 31 | **Over and under** | Links interlock | Off | Links lie on top |
| 32 | **Runs out** | Paint dries along the stroke | Never | Drive strength by distance |
| 33 | **Held still** | Keeps spraying | Off | Move the pen |
| 34 | **Color along** | Gradient over the stroke | None | Drive color by distance |
| 35 | **Pull** | Tip trails on a string | 0 | More Steady |
| 36 | **Keep upright** | Pictures never turn upside down | Off | Fixed angle |
| 37 | **Grain follows** | Canvas, tip or stroke | Canvas | Canvas only |
| 38 | **Size on screen** | Same size at any zoom | Off | Resize by hand |
| 39 | **Crisp pixels** | No smooth edges | Off | No pixel art |
| 40 | **Flip** | Never, random, every other | Never | Mirrored pictures in the set |
| 41 | **Offset** | Drawn beside the line | 0 | – |
| 42 | **Join** | Web lines to older points | Off | No sketch brush |
| 43 | **Outline** | Line around the stroke | None | Layer effect |

### First cuts and merges

- **Cut first:** 43 Outline, 42 Join, 41 Offset, 40 Flip, 35 Pull.
- **Merge:** 12 + 23 into Grain, 21 into Pick up, 16 + 17 into one Spray control, 32 + 34 into "Change along the stroke", 31 on by itself for pictures drawn between.
- **Smallest useful set:** 1–11, 13, 14, 16, 18, 25.

### Left out on purpose

| Usual setting | Why not |
|---|---|
| Spacing for solid strokes | The engine can work it out |
| Separate jitter for each setting | Variation, or any value driven by random |
| Smoothing by sample count, speed or delay | Depends on hardware, not intent |
| Lower density for tight spacing | The flow rule already does it |
| Airbrush, dual, ribbon, bristle "engines" | Recipes of the same parts |
| Symmetry, stay inside the lines, rulers | They belong to every tool, not to a brush |

## 10. Trying to break it

| Brush | Recipe | Verdict |
|---|---|---|
| **Ink pen** | size ← pressure · at | Works |
| **Pencil** | canvas grain, press ← pressure, tilt → size | Works |
| **Chain, alternating links** | joints · picture ← index mod 2 · between, over and under | Works |
| **Chain going into the distance** | the same + distance ← pressure | Works; crossing itself is not sorted by distance |
| **Rope, lace** | bent, repeating | Works; folds on very tight corners |
| **Zipper, arrow** | between + first and last pictures | Works |
| **Fence or battlements with corners** | between + corner picture | Works; one picture must suit many angles |
| **Text along a line** | letters as the set, gap = each letter's width | Works; needs kerning to look good |
| **Stitches, dashes** | every other picture is empty | Works |
| **Footprints** | across ← index mod 2, flip ← index mod 2 | Works |
| **Leaves, stars, rain** | copy around · random angle, size, picture | Works |
| **Bristles, hair** | strands · random strength per strand | Works; hairs don't clump or bend |
| **Vine with leaves** | two parts | Works |
| **Closed necklace** | joints + closed: spread the leftover over all links, even count | Works; the whole stroke stays live |
| **Smudge, wet oil** | smear, pick up, carry | Works; no paint thickness |
| **Liquify** | push | Works |
| **Lasso fill** | inside | Works |
| **Sketchy web** | join | Works |
| **Shape that follows the pen's speed** | anything ← speed | Works |
| **Chain turning tighter than one link** | – | Links overlap; no clean answer in reality either |
| **Branching lightning, trees** | copy lines from points, repeated 2–3 times | Works with a limit; the number of points explodes |
| **Flowing watercolor** | – | **Outside.** Needs a canvas that keeps moving afterwards; a brush can add water to it |
| **Bending 3D bristles, thick lit paint** | – | **Outside.** Needs a simulation and a height layer |
| **Brush that understands the picture** | – | **Outside,** beyond reading the color under it |

## 11. Building it

### The playground

**A single web page, run from localhost, in plain JavaScript.** Browsers already deliver pen pressure, tilt and every in-between sample (`PointerEvent`, `getCoalescedEvents`), sliders are free, and an edit shows on reload. Rust is a fine second choice for speed, but window, pen and interface code would come before the first stroke. Python makes live pen input awkward.

Keep the engine as plain functions over arrays, with no browser calls inside. That part is then easy to rewrite in C++ for Skissa.

The playground needs:

- **Recorded strokes.** Save pen input and replay it on every slider change. This matters most: brushes can be compared on the same stroke.
- **Show points:** dots, directions and indices over the stroke, live tail in another color.
- The recipe as a list that can be reordered, with a slider per value.

### Order

| Step | Build | Done when |
|---|---|---|
| 1 | Samples, line, recorded strokes | A replay looks identical every time |
| 2 | Steady, direction, turn | A circle keeps its size; the line reaches the pen |
| 3 | Smooth spacing, round tip, even and build-up | Changing the spacing doesn't change the look |
| 4 | Change | Pressure, taper and jitter need no code of their own |
| 5 | Every, joints, between, over and under | An alternating chain survives a zigzag |
| 6 | Copy, picture sets | Leaves don't reshuffle as the stroke grows |
| 7 | Bent, first, last, corner, parts | Zipper; vine with leaves |
| 8 | Grain | One pencil goes from grainy to solid by pressure |
| 9 | Pick up, carry, snapshot | Smearing across thin stripes keeps them sharp |
| 10 | Settled and live | Matches the full re-run exactly |
| 11 | Cut parameters, then port to Skissa as one new engine | Old presets are untouched |

**Into Skissa:** Krita paint engines are handed one touch at a time and don't look back. This one needs the whole stroke and a tail it can take back, so the port has to add that to the stroke code. It is the riskiest step.

### Already checked with a small script

| Claim | Result |
|---|---|
| Flow doesn't depend on the gap | At flow 50%, gaps from 1/80 to 1/5 of the size left 50–53% (hard tip) and 29–30% (soft tip, before dividing by average touch) |
| Curve fitting keeps circles | Radius 60 stayed 60.0; averaging gave 58.9. Both removed over 99% of the wobble |
| No lag | The line's end stayed exactly on the pen |
| Average direction = start to end | Equal to eight decimals |
| Over and under | Links interlock on a curved test chain |

Not checked: grain, picking up, corners, feel under a real pen.

## 12. Decisions for you

1. **Steady by distance or by time?** Distance is recommended above; try both in the playground, since only a hand can tell.
2. **Even or builds up by default?** Even is recommended: more predictable, and it is what ink does.
3. **How much of the recipe do artists see?** Recommended: a finished brush shows its few useful sliders, with the recipe behind "Edit brush".
