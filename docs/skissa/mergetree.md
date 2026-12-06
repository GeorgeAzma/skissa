# Regions of line art: the merge tree of the distance field

How Auto finds the area a drop fills on line art, with no gap size (`libs/image/floodfill/KisLineArtRegions`). Written to be reused: the idea works for any picture where "walls" enclose "rooms" with openings in the walls (line art, maps, floor plans, masks, cells under a microscope), on the CPU or in shaders.

## The question

A flood fill stops at ink and leaks through every opening. Krita's answer is a gap size: openings narrower than N px count as closed. That's a number the artist must guess, and no number is right everywhere: a hair strand is 3 px wide, the opening in a sleeve is 40 px, and both appear in one drawing.

What an artist means by "an area" is scale-free: a room is a place that is **wide compared to its doors**. A 40 px opening into a 300 px face is a door; a 40 px passage between two 45 px stripes is just the stripe going on. So the rule must compare an opening with the thickness of what it opens, never with a fixed size.

## 1. The distance field: how thick every place is

For each free pixel p (not ink), D(p) = the distance to the nearest ink pixel: the radius of the largest ink-free disc centred at p.

- The **peaks** of D are the middles of the areas; a peak's height is how thick that area is (half its width).
- A **saddle** is the narrowest point of a neck between two areas, D there is half the neck's width.
- Ink has D = 0.

So the picture becomes a landscape: each area is a mountain, each opening between areas a mountain pass. "Wide compared to its doors" becomes "the pass is low compared to the mountain".

**Exact Euclidean distance (CPU):** Felzenszwalb and Huttenlocher's separable transform. A pass down each column gives the distance to the nearest ink in that column; a pass along each row takes, at every x, the lowest of the parabolas (x − c)² + column²(c), found as their lower envelope in one sweep. O(pixels), exact, and every column and every row is independent, so both passes run on all cores. Keep also **which** ink pixel is nearest (the feature transform): later steps need the ink points on both sides of a neck.

**On the GPU:** the **jump flooding algorithm** (JFA). Each ink pixel stores its own coordinate, every other pixel "none". Then log2(N) passes with step k = N/2, N/4, …, 1: each pixel looks at its 9 neighbours at offsets of ±k, and keeps whichever stored coordinate is nearest to itself. The result is the nearest-ink coordinate for every pixel (D is its distance). JFA is very rarely off by a pixel; an extra pass with k = 1 at the end (JFA+1) fixes almost all of those. The separable transform also works in compute shaders (a thread per column, then a workgroup per row).

## 2. The merge tree: flooding the landscape from the top

Sort the free pixels by D, highest first (squared distances are integers, so a radix sort; ties in reading order so the result never depends on the machine). Add them one by one, as if water drained from the top down, keeping the connected pieces in a **union-find** (every pixel points to a parent; the root of a piece holds what we know about it; path compression makes lookups almost constant time):

- A pixel touching no piece yet starts a new piece: it is a **peak**, and the piece remembers its height (its thickness).
- A pixel touching one piece joins it.
- A pixel touching two or more pieces is a **saddle**: here the pieces would merge. This is where we decide.

Merging the pieces at their saddles in order builds a tree (the merge tree; in topology, 0-dimensional persistent homology of the superlevel sets of D). By the **elder rule** the piece with the higher peak survives a merge. The **persistence** of the younger piece is peak − saddle: how much it stood out before it ran into another. Classic persistence keeps the pieces above some fixed threshold; that would be a gap size again in disguise. We compare **ratios** instead, which don't change when the picture is scaled.

Neighbours: pieces join through 8 neighbours (diagonals count), so walls must be 4-connected to hold; the chords below are drawn that way.

## 3. When two regions stay apart

At a saddle of half-width d between pieces A and B, they stay apart when one of these holds (and never when the saddle is shallow: both peaks must be at least 1 px above it):

**a. The neck is narrow for the thinner side:** d < 0.5 × min(peak A, peak B). A door less than half as wide as the room is thick. This alone segments most drawings: a face, each finger, a lapel stripe.

**b. The neck is narrow for the outline it would complete.** A ring with a 70 px opening, standing 60 px from the picture's edge: outside, the corridor between the ring and the edge is thin, so against it the opening isn't narrow and (a) merges them. But to the eye the ring is clearly closed, because the opening is small compared to the ring's whole outline. So: the **enclosed side** E is the one with the shorter outline, and they stay apart if d < 0.5 × peak E and the opening 2d < 0.25 × outline E. The outline is counted in the union-find for free: each new pixel adds its 4-neighbour edges to pixels not yet flooded and removes the edges it closes on its neighbours; a merge adds the two counts.

   Guard: both sides of the opening must be **strokes at least as long as the opening** (the 8-connected ink component each ink point belongs to reaches at least 2d across). Two specks of dust don't complete a contour; without this a sketchy box split between the dust inside it.

**c. The frame is not a wall.** The picture goes on past its edge, so the frame isn't ink (a shape cut by the frame is closed only by its own lines), and a saddle touching the frame (within d + 1.5 px) always merges: there the background is just narrowing against the edge, never a gap.

## 4. Chords: the line the eye draws across the opening

Kept apart at a saddle, the two pieces meet along the watershed between them, which bulges far into the opening (a ring with a 56 px opening spilled 500 px out of it). The eye closes an opening with the straight line between its two ends. So each kept neck is closed by its **chord**: from the ink pixel nearest the saddle (from the feature transform) to the nearest ink pixel on the **other** side (searched within d + 3 px of the saddle, on the side where the dot product with the first one is negative), drawn as a 4-connected line of implied ink. Then the distance field and the merge tree are built once more; now the regions end at the chord. This is the simplest form of **contour completion** (illusory contours).

## 5. Ink belongs to the nearest free pixel

Each ink pixel takes the region of its nearest free pixel (the feature transform of the free pixels this time). A fill so reaches exactly to the middle of every line, where the region on the other side meets it; a thick line splits down its middle. With Under lines off, ink is left out.

## 6. Strands: texture is not a region

Hair drawn stroke by stroke leaves slivers of paper between the strokes, each a region of its own: clicking one would fill a 3 px sliver. A region is a **strand** when its peak is under 6 × the median half-width of the lines around it. The half-width is read on the lines' own ridge: the ink pixels whose distance to the nearest free pixel is a local maximum (the medial axis of the stroke, whose value is the stroke's half-width). A click on a strand takes every strand it reaches through touching strands (a connected component of the region adjacency graph, strands only); a click elsewhere takes its region alone. Flats give a group of strands one color.

## 7. Using it

The whole segmentation is made once per picture (`KisLineArtRegions::of`, kept by content, the last two pictures); a click is a lookup of its pixel's label and, from a strand, a walk on the small region graph. The drop shows its preview while hovering from that lookup.

Measured, 1905×1479 px, the owner's drawing (396 regions): read and segment 0.6 s, each click 20 ms (making the selection). Every drawn case in `KisLineArtFillTest` (closed rings, openings 2 to 70 px, a sketchy box with dust, a thin band, a lock of hair) fills with no gap given and 0 pixels missed or spilled (hair: 1).

In Skissa: a drop with Gap on Auto and Auto flats use the regions; a set Gap is still Krita's gap closing, as a manual override; so is a picture over 32 MP (`largest`), and a drop on a line itself floods the line. The Fill tool keeps its own Auto (it fills by color on the whole picture, where dark colors would count as walls).

## Reusing it elsewhere

The recipe, independent of Krita:

1. Walls: a binary mask (here ink ≥ 64 of 255 of darkness × coverage).
2. D = exact distance of every free pixel to the nearest wall, with the nearest wall pixel.
3. Free pixels sorted by D descending; union-find flood with per-root peak and outline length; at each saddle the rules of section 3 (constants: 0.5 thickness ratio, 0.25 outline share, 1 px depth).
4. Kept saddles: chords between the two wall points across them, as walls; steps 2–3 once more.
5. Walls labelled by their nearest free pixel; strands by the ratio of peak to line half-width.

What maps to the GPU, and what doesn't:

| Step | GPU form |
|---|---|
| Distance field and nearest wall | Jump flooding (log2 N passes of 9 taps), or the separable exact transform in compute |
| Line half-widths, ridge | JFA on the inverse mask; a 3×3 max filter |
| Regions (basins) | Each pixel points to its highest neighbour (ties by index), then pointer jumping (log passes, `p = parent[parent[p]]`) gives every pixel its peak: the basins of D, the regions before merging |
| Saddles | Per pair of touching basins, the highest D on their shared border: an atomic max into a small table |
| Merge decisions | The region graph is tiny (hundreds of nodes): sort its saddles and run the union-find on the CPU or in one workgroup |
| Chords | One thread per kept saddle drawing its line; then the passes again |
| Final labels, fills | A lookup table from basin to merged region; a fill is one compare per pixel |

The union-find over pixels in sorted order is inherently sequential, but only its result on the region graph matters: basins plus their saddles carry the whole tree, and those are parallel. On the CPU the whole segmentation, both passes, is fast enough (0.6 s for 2.8 MP); the basins-first form is what to write in shaders.

Pitfalls met on the way: plateaus and ties need a fixed order (reading order) or results change between runs; the frame must not be a wall; a "stroke ends near the neck" test for gaps was too strict (overlapping strokes leave channels with no end near their middle); a looser share for the outline rule split a gun's muzzle plate around its hole.
