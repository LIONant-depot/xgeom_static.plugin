# Writing a model as a parts file

A parts file is a short text file that describes a model as a list of simple solid parts: boxes, cylinders, spheres, turned
shapes, rings, wedges and tubes. A checker reads the file and either says GOOD, with the size of every part, or tells you in words what to correct.

Units are metres. **Y is up. The floor is Y = 0.** X is left to right. Z is front to back, and **the front is +Z**. A part's `Pos` is its **centre**.

## The file

The file is a list of records. A record is a header line `[ Name : count ]`, a column line `{ Column:type ... }`, and then
exactly `count` lines, one per item. Column types: `s` a text in double quotes, `f` a number, `d` a whole number, `sss` three
texts. Columns are separated by spaces; lining them up is for your eyes only. Lines that begin with `//` are comments.

The records come in the order of the table below, from top to bottom (`Parts`, `Param`, `Value`, `Material`, `Finish`,
`Profile`, `Path`, `Part`, `Arg`, `Repeat`, `Hinge`, `Light`, `Group`); a record in another place is not found, and the checker
then complains about what should have been in it. `Parts`, `Param`, `Material` and `Part` are always there. `Value`, `Finish`, `Profile`, `Path`, `Arg`,
`Repeat`, `Hinge`, `Light` and `Group` are left out completely when the model has none. `Hinge` comes after `Repeat`, `Light` after `Hinge`, and `Group` comes last.

| Record | Columns | What it is |
|---|---|---|
| `Parts` (always 1 line) | `Name:s Version:d Size:sss Triangles:d` | The model's name, the format's version (write 4, or 5 when a material has a grain: version 5 adds the `Grain` column to `Material`), the size the whole must measure along X, Y, Z (formulas; "0" means not checked), and the most triangles it may have (0 = no limit) |
| `Param` | `Name:s Value:f Min:f Max:f Step:f Help:s` | A number a person may change later with a slider. Use it in formulas by its name. `Step` says which values the slider stops at: `0` any value, `1` whole steps from `Min` (use it for every count: seats, legs, a 0 or 1 switch), `0.05` every 5 cm. A value that is not on a step is moved to the nearest one |
| `Value` | `Name:s Formula:s` | A name for a formula, worked out once. Use it in other formulas by its name |
| `Material` | `Name:s Path:s Size:f Grain:d` (`Size` from version 3, `Grain` from version 5: 1 for a material with a grain like wood, 0 for one without, see "The grain of wood") | A short name for a material. `Path` is empty, or the name of one of the project's own material instances (one a person made, in the project's folders): the model then wears that material, with its textures. A name the project does not have, or has twice, is said in the editor and the `Finish` colour is used. `Size` is how many metres one repeat of the material's texture covers (1 in a file older than version 3) |
| `Finish` | `Material:s Color:fff Rough:f Metal:f` (`Glow:f Opacity:f` after them from version 4) | Optional, right after `Material`: how a material looks. Colour as three numbers from 0 to 1 (red green blue, as picked on a screen), how rough from 0 (mirror) to 1 (chalk), how much metal from 0 to 1. One line per material at most; a material without one is left to the project |
| `Profile` | `Name:s R:s Y:s` | The outline of a turned shape (`lathe`), one point a line; lines with the same Name make one outline |
| `Path` | `Name:s Point:sss` | The centre line of a `tube`, one point a line; lines with the same Name make one path |
| `Part` | `Name:s Shape:s Size:sss Pos:sss Rot:sss Mirror:s On:s Material:s` | One part |
| `Arg` | `Part:s Name:s Value:s` | An extra value for one part; which ones exist depends on the shape |
| `Repeat` | `Part:s Count:s Step:sss Turn:s` | Copies of one part |
| `Hinge` | `Name:s Parts:s At:sss Axis:s Angle:s Min:s Max:s` | Parts that turn together round a line, like a door on its hinges |
| `Light` | `Name:s On:s At:sss Color:sss Intensity:s Radius:s` | A lamp the model carries, like a lantern's flame |
| `Group` | `Name:s Parts:s Pos:sss Count:s Step:sss Turn:s` | Several parts that are placed and repeated together as one thing |

## Formulas

Every text in `Size`, `Pos`, `Rot`, `Point`, `R`, `Y`, `Count`, `Step`, `Turn` and in an Arg's `Value` is a formula: numbers,
parameter names, `+ - * /`, brackets, and `min(a, b)`, `max(a, b)`, `over(a, b)`, `mod(a, b)`, `rand(a)`, `abs(a)`, `floor(a)`, `round(a)`, `sqrt(a)`, `sin(a)`, `cos(a)`,
`tan(a)` and `atan2(y, x)`. `mod(a, b)` is what is left of a after whole b's (`mod(i, 2)` is 0 1 0 1 for the copies of a
Repeat). `rand(a)` is a number from 0 to 1 that looks like chance and is the same every time for the same a: `rand(i)`
gives each copy its own, `rand(i + 100)` another one for the same copy. Angles are in degrees, going in and coming out. Example: `"height - top/2"`.
A formula may start with a minus. There are no comparisons but one: `over(a, b)` is 1 when a is more than b, and 0
otherwise. "A third pair of legs when the bench is longer than 1.6 m" is a count of `"2 + over(length, 1.6)"`. These names cannot be used for a parameter or a value, and neither can `i` and `k` (the numbers of a copy, see Repeat and Groups).

**Named values.** A line in `Value` gives a formula a name, so that you write it once: `"n" "round(shelves)"`, then
`"gap" "(height - 0.2) / (n - 1)"`. A value may use the parameters and the values written above it. A slider can stop on
any number between Min and Max, also 4.5: a parameter that counts things needs `round()` or `floor()`, best once, in a value.

## A part

- `Name`: your name for it. Names are used by `On`, `Arg` and `Repeat`.
- `Shape`: one of the nine below.
- `Size`: the part's own width (X), height (Y) and depth (Z), before it is turned.
- `Pos`: where its centre is.
- `Rot`: degrees it is turned round X, then round Y, then round Z, about its own centre. `"0" "0" "0"` for none.
  Which way: a positive turn round X tips the part's top toward +Z (the front), a negative one toward the back. A positive turn
  round Z tips its top toward -X. A positive turn round Y swings its +X side toward -Z.
- `Mirror`: `"-"`, or any of `x y z` separated by spaces. `"x"` adds a second copy on the other side of the plane X = 0;
  `"x z"` makes four copies, one in each corner. The copies are named `leg.0`, `leg.1`, ...
- `On`: `"-"`, or a list of the words below, separated by spaces. Every copy of the part must do what each word says, or the
  file is refused:
  - `floor`: its underside is on the floor.
  - `rail`: it touches at least one copy of the part `rail`.
  - `all:rail`: it touches every copy of `rail` ("every rung touches both rails").
  - `same:picket`: it touches the copy of `picket` that has its own number (`tip.3` touches `picket.3`); the two parts must
    have the same number of copies.
  - `rail.1`: it touches that one copy.

  Use it to say what
  you mean ("the leg stands on the floor and reaches the top"): the checker then tells you when a formula does not do it.
- `Material`: a name from the `Material` record.

| Shape | What `Size` means | Its Args |
|---|---|---|
| `box` | width, height, depth | `bevel`: metres cut off every edge at 45 degrees, so the edge catches the light (default 0, none). `round`: in how many flat strips that bevel turns: 1 (default) is the plain cut, 2, 4, 6 or 8 make a rounded edge of radius `bevel` |
| `wedge` | width, height, depth | `top`: the top's width (X) as a part of the bottom's, 0 to 1. The default 0 makes a ridge along Z, like a roof; 0.5 a trapezoid. The depth is not changed |
| `cyl` | a cylinder standing on Y: its width (X), its height, its depth (Z) | `sides` (default 16), `top`: the top's width as a part of the bottom's, 0 to 1 (0 makes a cone, 0.5 a taper). `bevel`: metres cut off the two rims at 45 degrees. `hole`: the width of a hole through it from top to bottom, as a part of the outer width, 0 to 0.98: a pipe, a wheel's rim, a round wall. `sweep`: degrees, under 360 for a part of the turn only: a piece of cake, or with `hole` a box bent round (a sill on a round wall, one stone of a well) |
| `sphere` | its three widths | `sides` (default 16) |
| `ring` | a ring lying flat (its hole points up): its outer width (X), the thickness of its round bar, its outer depth (Z) | `sides` (default 24), `section`: the sides of the bar's own round section (default 8) |
| `lathe` | the box the turned shape fills: width, height, depth | `profile` (required): the name of an outline. `sides` (default 24). `sweep`: degrees, under 360 for a part of a turn |
| `plate` | width, height, thickness (Z) | `profile` (required): the name of an outline in the Profile record. The outline is drawn on the plate's face and pushed through its thickness: a gable, an arch, a bracket, a letter |
| `tube` | its thickness, then `"0" "0"` | `path` (required): the name of a path. `bend`: the radius corners are rounded with, 0 for sharp. `sides` (default 12). `taper`: the thickness at the far end as a part of the thickness at the start (0.5 ends half as thick; default 1). `turn`: degrees the section is turned round the tube |
| `tree` | the box the tree stays in: width, height, depth | a bare tree, see "A tree" below. `seed`, `levels` (1 to 4, default 2), `sides` (default 8), and the lists `trunk`, `branches`, `angle`, `length`, `bend`; `leaves`: a material and how many cards a last limb has |
| `use` | `"0" "0" "0"`: the used model has its own size | `file` (required): another parts file. Every other Arg sets one input of that file. See "Using another parts file as a part" |

Every shape also has the Arg `if`: the part is only there when the formula is not 0 (for a part that a parameter switches on).

**Bevels.** A real object has no razor edge, and an edge that is cut a few millimetres shows a line of light that makes a
model read as an object. `bevel` on a `box` or a `cyl` cuts its edges at 45 degrees. The faces stay flat and the light turns
smoothly across the cut. The part still fills the same box, so sizes, `On` and the checks are as before. A box goes from 12
triangles to 44 and a cylinder gains four triangles a side; raise the `Triangles` budget with it. A bevel must be less than
half of the part's thinnest side, and the checker says so. 3 to 5 mm suits furniture.

**A rounded edge.** `round` on a `box` that has a `bevel` turns the cut into a quarter circle of that radius, made of 2, 4, 6
or 8 flat strips (`round` 1, the default, is the plain cut). Use it where the edge is large enough to be seen as a shape: a
cushion, a bar of soap, a river stone, a moulded case; 2 or 4 strips are enough for most. For the few millimetres of a
furniture edge the plain bevel looks the same and costs far less. A rounded box has 12 x (round + 1) x (round + 1)
triangles: 108 for 2 strips, 300 for 4, 972 for 8. `round` without a `bevel`, or another number of strips, is refused in words.

**A tree.** `Shape "tree"` is a trunk and up to four levels of branches, bare or with leaf cards. It is one part like any
other: sliders, the checker, the budget, Undo. Its foot stands on the middle of the bottom of its box, and the tree is made
to fit the box: as tall as `Size` says, or smaller when it would be too wide, so another seed never breaks the file.

```
[ Part : 1 ]
{ Name:s  Shape:s  Size:sss                        Pos:sss            Rot:sss      Mirror:s  On:s     Material:s }
  "oak"   "tree"   "tall*0.9" "tall" "tall*0.9"    "0" "tall/2" "0"   "0" "0" "0"  "-"       "floor"  "bark"

[ Arg : 7 ]
{ Part:s  Name:s       Value:s }
  "oak"   "seed"       "pick"                // which individual: a slider here gives another tree of the same kind
  "oak"   "levels"     "3"                   // levels of branches on the trunk, 1 to 4
  "oak"   "trunk"      "0.035 0.35 0.15"     // radius at the floor and where the first branch leaves (parts of the height), a tip's thickness (part of its start)
  "oak"   "branches"   "5 3 3"               // how many children a limb has, one number for each level
  "oak"   "angle"      "55 45 40"            // degrees a child leaves its parent at
  "oak"   "length"     "0.5 0.55 0.5"        // a child's length as a part of its parent's, at most 1
  "oak"   "bend"       "0 0.03 0.07 0.05"    // the curve: sideways at even places from root to tip, as a part of the length (3 to 8 numbers)
```

A list is numbers with a space between them; a formula in a list has no spaces of its own (`tall/20`, not `tall / 20`).
The lists need one number for each level. The curve leans the trunk to a side the seed picks and lifts the branches towards
the sky. The example above is 1,506 triangles (66 limbs); a fourth level about triples that, and `sides` is the cheapest
saving. The checker refuses in words: a list that is too short, an angle above 120, a child longer than its parent, more than
4 levels, a branch that ends under the tree's own foot. For touching and collision the tree counts as its box for now.

**Leaves.** `"oak" "leaves" "leaf 2"` puts two leaf cards on every limb of the last level, in the material `leaf` of the
file's Material record. A card is a square that starts at its limb and reaches away from it; it shows one whole picture of
the material, and its side is that material's `Size` (so `Size 0.9` gives cards of 0.9 m). The material must cut out by
its picture (in the test project: `Parts leaf`). Each card has two faces, so it is 4 triangles: the example with `leaf 2`
has 90 cards, 360 triangles more (1,866 in all). Few, large cards read better and cost less than many small ones. The
cards are a second solid of the part, named `oak.leaves` in the checker's list; they are never a collision shape. With
leaves the wood is made one card smaller on every side, so the whole tree still stays in its box. Refused in words: a
material that is not in the file, a count that is not 1 to 12, a card larger than a third of the box.

**Where the corners of a round shape are.** `cyl`, `sphere`, `ring` and `lathe` have `sides` corners round their Y axis, evenly
spaced, the first one on the part's +X side. A `cyl` with 6 sides has corners at 0, 60, 120 ... degrees and its flat faces in
between; its `Size` is measured across the corners along X.

**A lathe's outline** is drawn in a square: `R` goes from 0 (the axis) to 1 (the full half width of `Size`), `Y` from 0 (the
bottom of `Size`) to 1 (the top). List the points from the bottom to the top, going up the outside. Start and end on the axis
(`R` = 0) to close the bottom and the top. An outline that does not end on the axis leaves the shape open there (a lampshade, a cup, a pipe's
flare). An open shape gets its inside by itself, so that one can look into it; its wall is 2 mm thin, and it costs its
triangles twice.

**A hole and a sweep in a `cyl`.** The hole is as round as the cyl and has straight walls, also when `top` makes the outside
lean; it must be narrower than the top. A cyl with 4 sides and a hole is a square frame (a 4-sided cyl's `Size` is across its
corners, which lie on the X and Z axes: for a square of side s lying straight write a width of 1.414 x s and `Rot` Y 45).
**With a sweep, `sides` counts the pieces of the swept part, not of the whole turn**: a stone of 9 degrees needs `sides` 3,
not 48, or the model is ten times as heavy as it needs to be. `sides` is 3 to 128. A `cyl` narrows upward
only (`top`); for one that widens upward turn it over with `Rot` X 180. A sweep starts on the part's +X side and goes toward +Z (seen from above: clockwise
when +Z is drawn downward); `Rot` Y or a Repeat's `Turn` put it anywhere. Both ends of a part of a turn are flat and
closed, so a cyl with a hole or a sweep can be cut like any other part. A cyl with a hole or a sweep cannot itself cut. Example, a well of 7 stones on a ring:

```
  "ring"    "cyl"   "1" "0.1" "1"     "0" "0.05" "0"   "0" "0" "0"            "-"  "floor"  "stone"
  "stone"   "cyl"   "1" "0.2" "1"     "0" "0.2" "0"    "0" "0" "0"            "-"  "ring"   "stone"
...
  "ring"    "hole"   "0.8"
  "stone"   "hole"   "0.8"
  "stone"   "sweep"  "360/7 - 4"
  "stone"   "bevel"  "0.01"
...
  "stone"   "7"      "0" "0" "0"      "360/7"
```

**A plate's outline** uses the Profile record as a `lathe` does, read another way: `R` goes across the plate's width, 0 its
left edge (-X) and 1 its right edge, `Y` from its bottom (0) to its top (1). The points go round the plate once, in either
direction, each joined to the next and the last to the first; 3 to 256 points; the outline must not cross itself. The plate
stands in the X Y plane and is as thick as `Size` Z; `Rot` lays it down or turns it. It is closed, so it can be cut (a window
in a gable), and it cannot itself cut. A house's gable, 0.6 wide and 0.8 high:

```
[ Profile : 5 ]
{ Name:s   R:s     Y:s }
  "gable"  "0"     "0"
  "gable"  "1"     "0"
  "gable"  "1"     "0.6"
  "gable"  "0.5"   "1"
  "gable"  "0"     "0.6"
...
  "end"    "plate"  "0.6" "0.8" "0.05"   "2" "0.4" "0"   "0" "0" "0"   "-"  "floor"  "wood"
...
  "end"    "profile"  "gable"
```

**A tube that tapers, a square beam.** `taper` 0.5 makes the far end (the path's last point) half as thick as the start, evenly
along the way; the path's points stay the middle of the tube, so a tapering tube lying on the floor rises off it toward its thin
end. `sides` 4 makes a square section, measured across its corners: a beam 0.1 thick has sides of 0.071. `turn` 45 lays that
square flat for a path that runs level or straight up.

**A tube's path** is a list of points in metres, measured from the part's `Pos`. The tube runs through them in order. Its two
ends are flat, cut square to the tube exactly at the first and the last point. With `bend` b, a corner is replaced by an arc
of radius b in six pieces; for a 90 degree corner the arc starts b before the corner and ends b after it. Rot and a Repeat's
Turn turn the whole path with the part.

**Triangles.** box 12; wedge 8 to 12; cyl 4 x sides (8 x sides with a hole); plate 4 x its points; sphere about sides x sides; ring 2 x sides x section; lathe 2 x sides for
each stretch of its outline; tube 2 x sides for each stretch (a rounded corner is six) plus 2 x sides for the ends. The checker
prints the total.

## Taking a shape out of another: a window, a doorway, a slot

A part with the Arg `cuts` is not drawn. It is taken out of the parts its `Value` names:

```
[ Part : 2 ]
{ Name:s   Shape:s  Size:sss                 Pos:sss                          Rot:sss      Mirror:s  On:s     Material:s }
  "wall"   "box"    "length" "height" "thick"  "0" "height/2" "0"               "0" "0" "0"  "-"       "floor"  "plaster"
  "window" "box"    "win_w" "win_h" "thick"    "win_x" "win_low + win_h/2" "0"  "0" "0" "0"  "-"       "-"      "brick"

[ Arg : 1 ]
{ Part:s    Name:s  Value:s }
  "window"  "cuts"  "wall"
```

- **What can cut:** a `box`, a `wedge`, a `cyl` (without `hole` and `sweep`) or a `sphere`. An L-shaped opening is two of them.
- **What can be cut:** any part that is closed. A `lathe` whose outline does not end on the axis is open and is refused.
- **Several:** write several names in `Value`, separated by spaces. A cutter with `Mirror` or a `Repeat` is taken out once
  for each of its copies, and out of every copy of the named part: a row of windows is one line and a Repeat.
- **The faces of the opening wear the cutter's `Material`**; the rest of the part keeps its own. So the wall above is
  plaster and the inside of the window is brick.
- **The opening is real for a player too**: the collision is worked out from the same cut, and a ball goes through.
- **The cutter is not part of the model.** It stands on nothing (its `On` is `"-"`), nothing stands on it, and it does not
  count for the size promised in `Parts`. Place it with `Pos`, `Rot`, `Size` and formulas like any part; the opening
  follows the sliders. With `if`, a parameter switches the opening on and off.
- **A cutter exactly as thick as the wall goes right through.** One that ends inside makes a niche. You need not make it
  stick out.
- A cutter and the part it cuts hang on the same hinge, or both on none: the keyhole goes with the door.
- The triangles of the result count for the budget. A box-shaped window costs about 60.

What the checker says:

| Message | What to do |
|---|---|
| "takes nothing away from 'wall': the two do not reach into each other" | The cutter misses the part or only touches it. Check its `Pos` and `Size` |
| "makes a hollow inside 'wall' that nobody can see" | The cutter is wholly inside. Make it reach a face, or take it away |
| "takes all of 'wall' away: nothing of it is left" | The cutter covers the whole part |
| "a ring cannot take away (Arg cuts); a box, a wedge, a cyl and a sphere can" | Use one of the four |
| "taking it out of 'rim' is more work than one check may take" | One check has an allowance of work (20 seconds, or millions of pieces), so that no file can hold the editor up. Fewer copies of the cutter, fewer cuts in one part, or fewer `sides` on what is round |

Not there yet: a tube that is cut keeps its collision uncut, and a round cutter leaves a square opening in the collision,
a little larger than the round one seen.

## Using another parts file as a part

A part of shape `use` is a whole parts file. Two drawers of different widths out of one file:

```
[ Part : 2 ]
{ Name:s    Shape:s  Size:sss      Pos:sss                        Rot:sss      Mirror:s  On:s  Material:s }
  "wide"    "use"    "0" "0" "0"   "-0.3" "0.58" "0.03"           "0" "0" "0"  "-"       "-"   "-"
  "narrow"  "use"    "0" "0" "0"   "0.4" "0.58" "0.03"            "0" "0" "0"  "-"       "-"   "-"

[ Arg : 4 ]
{ Part:s    Name:s   Value:s }
  "wide"    "file"   "drawer.xparts"
  "wide"    "width"  "0.7"
  "narrow"  "file"   "drawer.xparts"
  "narrow"  "width"  "length - 0.82"
```

- `file`: the parts file, looked for from the folder of this file.
- Every other Arg sets one input (a `Param`) of that file with a formula of this file. Inputs you do not set keep that
  file's own values. A value outside that file's Min and Max is refused.
- `Pos` is where the used model's floor middle goes. `Rot` turns it round Y only. `Size` is `"0" "0" "0"`: the model has its
  own size. `Mirror`, `On` and `Material` are `"-"`.
- Its parts are called `wide/front`, `wide/side.0` ... Another part can stand on one (`On "wide/side"`) or be cut out of one.
- A material of the used file with the same name as one of this file is this file's: give the desk a material `wood` and
  its drawers are of the desk's wood.
- The used file's parts count for this file's triangle budget and promised size. Nothing in it may float here either.
- `if` on the line switches the whole used model on and off.
- To change one drawer, change its Arg lines. To change all drawers, change `drawer.xparts`.

| Message | What to do |
|---|---|
| "part 'a' uses 'x.xparts', which is not there (looked for ...)" | Check the name; it is looked for next to this file |
| "... and that goes round in a circle: a.xparts uses b.xparts uses a.xparts" | A file cannot be inside itself |
| "'drawer.xparts' has no input 'widht'. Its inputs: width, depth, height" | Use one of the names listed |
| "the input 'width' of 'drawer.xparts' is 1.58, outside what that file allows (0.2 to 1)" | Change the formula, or widen the range in the used file |

Not yet: a used file with hinges; Mirror, a Repeat, a Group or a Hinge on the line that uses; turning round X or Z.

In the editor the line that uses a file is one box in the graph, with the file's name on it and a second frame round it. A
click on any part of the used model picks that line. When the used file is saved, every model that uses it is made again.

## Repeats

A line in `Repeat` replaces a part by `Count` copies. Copy number i (0, 1, 2, ...) is moved by i times `Step`, and then
turned i times `Turn` degrees round the Y axis that goes through the model's origin (X = 0, Z = 0); a turned copy also faces
the new way. So `Step` alone makes a row, and `Turn` alone, with the part placed away from the centre, makes a ring. A positive `Turn`
carries a part that stands at +Z toward +X (a cyl's `sweep` goes the other way round: from +X toward +Z). `i` can be used in Pos
and Rot only: for copies that differ in size or in an Arg, use a Group of the one part and its `k`, which is allowed there. The ring is always round the upright Y axis: for copies round another axis (the
spokes of a standing wheel) leave `Turn` at 0 and write `i` into Pos and Rot with `sin` and `cos`. `Count` must
come out a whole number: use `floor(...)` or `round(...)`. A part has at most one Repeat line; Mirror is applied after it.
Copies are named `name.0`, `name.1`, ... in one list: the repeated ones first, then their mirrored ones.

**The copy's own number.** In the `Pos` and `Rot` of a part (nowhere else) a formula may use `i`, the number of the copy: 0, 1,
2, ... up to Count - 1 (0 for a part without a Repeat). Each copy gets its own Pos and Rot from it, and Step and Turn are
applied after that. So copies can stand on any curve and each can lean its own way. An arch of `n` stones in the X-Y plane is
one part with `Pos "r * cos(180 * (i + 0.5) / n)" "h + r * sin(180 * (i + 0.5) / n)" "0"`, `Rot "0" "0" "180 * (i + 0.5) / n + 90"`
and a Repeat line with Count `n`, Step 0 and Turn 0.

**Mirror and a turned part.** The mirrored copy is the true mirror image: a part that leans toward +X has a mirrored copy that
leans toward -X.

**Names.** Every part needs a name of its own: two Part lines cannot share one. A name is letters, digits and `_`; do not put
a dot in it, since `name.3` means copy 3 of `name`.

## Groups

A line in `Group` takes the parts named in `Parts` (separated by spaces) and treats them as one thing. Write those parts as
if the thing stood at the model's origin: their own Pos, Rot, Repeat and Mirror work as always (so `Mirror "x z"` gives a
chair its four legs). Then the whole thing is moved by the group's `Pos` and replaced by `Count` copies: copy k is moved by
k times `Step` and then turned k times `Turn` degrees round the Y axis through the model's origin, facing the new way. A ring
of `n` chairs round a table: write one chair at the origin, and a Group line with Pos `"0" "0" "0.85"`, Count `"n"`, Step
0 and Turn `"360 / n"`. A part can be in one group. The copies of a part in a group are named in one list: all of the first
thing's copies, then all of the second thing's.

**The number of the group's copy.** In a part that is in a group, a formula may use `k`, the number of the copy of the group:
0, 1, 2, ... up to Count - 1. It can stand in the part's `Size`, `Pos`, `Rot` and in the `Value` of its Arg lines, so the copies
of a group can differ: each one smaller, each one turned a little more, one in two left out. A stand of `n` tiers, each
smaller than the one below, is one box and one Group line:

```
[ Part : 1 ]
{ Name:s   Shape:s  Size:sss                             Pos:sss         Rot:sss      Mirror:s  On:s  Material:s }
  "tier"   "box"    "w - 2*inset*k" "h" "w - 2*inset*k"  "0" "h/2" "0"   "0" "0" "0"  "-"       "-"   "wood"

[ Group : 1 ]
{ Name:s   Parts:s  Pos:sss      Count:s  Step:sss      Turn:s }
  "tiers"  "tier"   "0" "0" "0"  "n"      "0" "h" "0"   "0"
```

- With the Arg `if`, `k` leaves copies out: `"k - 2*floor(k/2)"` is 1 for the copies 1, 3, 5 and 0 for the others.
- A part whose copies lie on one another needs no `On`: the lowest is on the floor and the check that nothing floats sees the
  rest. `On "floor"` would ask every copy to be on the floor.
- `k` is the group's number, `i` is the number of a part's own Repeat. A part with both may use `k` everywhere and `i` in its
  Pos and Rot.
- Outside a group `k` is refused. The group's own line (its Pos, Count, Step, Turn) cannot use it.
- The limit: a change made to one single copy is not kept apart. The copies are made from the one line each time, and
  another Count renumbers them.

## Dragging a size in the picture

Click a part in the editor's picture: a dot stands on a face for each of its three sizes. A yellow dot can be dragged, and the
drag moves the slider of the one input that size comes from; the formula in the file stays as you wrote it (`length - 0.04`
dragged to 1.5 m sets `length` to 1.54). A hollow dot cannot be dragged, and says why when the mouse is on it: the size comes
from several inputs (it names them), or it is a plain number. To make a size draggable, write one input's name in it. A drag
is undone like a slider.

## Hinges: things that open

A door, a lid, a flap, a lever: write the leaf and everything fixed to it (handle, knob, vents, kick plate) **as they are when
it is shut**, with plain positions and no sines. Then one line in `Hinge` turns them together:

```
[ Hinge : 1 ]
{ Name:s  Parts:s                    At:sss                    Axis:s  Angle:s  Min:s  Max:s }
  "leaf"  "leaf knob_f knob_b kick"  "hx" "0" "-th/2 - 0.005"  "y"     "open"   "0"    "95"
```

- `Parts`: the parts that hang on it, separated by spaces. A part hangs on one hinge at most.
- `At` and `Axis`: the line it turns round goes through the point `At` and points along `Axis` (`x`, `y` or `z`). For a
  door that is the hinges' pin: `y`, at the pin's X and Z. For a chest's lid, `x`, at the back edge of the lid.
- `Angle`: how far it is turned, in degrees, usually a parameter so a slider opens it. The turn goes the same way as `Rot`:
  a positive turn round Y swings the +X side toward -Z (the back). Write `"-open"` to open the other way.
- `Min` and `Max`: how far it may turn. `Angle` must lie between them. A game that opens the door while playing uses them.

A part's own `Rot`, `Repeat` and `Mirror` work as always and come first; then the hinge turns it; then a `Group` it is in
moves and repeats the whole thing.

- **Where the pin goes:** on the face the door opens toward, a few millimetres off that face, as on a real door. A leaf
  that turns round its own edge swings through its hinge parts when it opens wide; they then lie inside the leaf and the
  checker refuses them as hidden (check 4).
- **What a hinged part stands on:** its `On` must name something it touches at every opening, which is a hinge part (a
  pin, a barrel, a knuckle that stays on the frame), not the wall it rests on when shut. A lid whose `On` names the
  chest's walls is good shut and floats once it opens.
- With `"-open"` as the angle, `Min` and `Max` are negative too: `"-95"` and `"0"`.
- **Every check holds at every opening.** Nothing may float with the door open either: the leaf must still touch a hinge
  part, and the hinge part the frame. Try the file with the slider at both ends and in between.
- **The promised size** in `Parts` is measured with the door as the slider stands. Write `"0"` for a side that an opening
  door changes.

## Lights: a model that shines

A lantern should light the street. One line in `Light` says where the model's lamp is and how it shines:

```
[ Light : 1 ]
{ Name:s   On:s      At:sss                 Color:sss            Intensity:s        Radius:s }
  "flame"  "flame"   "0" "gy + 0.23" "0"    "1" "0.75" "0.4"     "4 * lit + 0.01"   "6"
```

- **Name**: the lamp's own name.
- **On**: the part it sits on, or `"-"` for none. It only matters for a hinge: a lamp on a part that hangs on a hinge
  turns with that part.
- **At**: where the lamp is, in metres, as for a hinge. Formulas work, so the lamp follows the sliders.
- **Color**: red, green, blue, each 0 to 1. A flame is about `1 0.75 0.4`.
- **Intensity**: above 0, up to 100. A lantern is about 4. A formula with a slider can turn it down (0 itself is refused;
  write a small number).
- **Radius**: in metres, above 0, up to 50. No light reaches farther than this. A lantern is about 5.

A model carries 8 lamps at most: each one costs in every level the model stands in.

What a lamp is and is not:

- The lamp itself is not seen. Give the flame a part of its own with a glowing finish (see Glow below), and put the lamp
  in it. Light does not pass through glass yet, so the glowing part is what one sees behind a pane.
- It lights surfaces round it and glows in fog. It casts no shadows (that is the dear part of a light, and a flame does
  without), and it adds nothing to the light that bounces between walls.
- The model's own view and `Picture` show the lamps. In a level the model's entity gets them by `LightsFromParts`
  (see "Making a model by command"); there the lamp's place grows and shrinks with the entity's scale, its radius does not.
- A file used as a part of another file (shape `use`) brings its lamps: each stands where its own file puts it, placed and
  turned with the use, and is named like that file's parts (`a/flame` for the lamp `flame` of the use `a`). A use that its
  Arg `if` takes away takes its lamps with it. They count towards the 8. Such a lamp is changed in its own file; the panel
  of the using model shows it in grey.

A lamp can be set without writing the record by hand.

In the editor, the model's Description panel has a **Lamps** section under the sliders. Each lamp shows its colour, strength,
reach and place. A value the file has as a plain number is a control: drag it, the lamp in the picture follows, and when it is
let go the file has the new value (one step of undo). A value the file has as a formula is grey and shows what it comes to;
it follows the sliders and is changed in the text. The square beside the colour's three numbers opens a picker: choose in
its square and on its hue bar, the picture follows, and when the picker closes the file has the colour (one line, one step
of undo). `PartsLamps` says where each control is on the screen, the open picker too. **Add a lamp** puts a warm white lamp just above the model, or above the
part that is picked in the picture and sitting on it; the **x** beside a lamp takes it away.

By command, the same edits are `PartsEdit` lines (see "Changing a model by named edits"):

```
stool\PartsEdit -Do light -Name lamp -On glass -At "0 gy+0.5 0"
stool\PartsEdit -Do set -Record Light -Row lamp -Column Radius -Text 7
stool\PartsEdit -Do set -Record Light -Row lamp -Column Color -Index 1 -Text 0.6
stool\PartsEdit -Do delete -Kind light -Name lamp
```

`-On` and `-At` can be left out (no part, and 1 m above the floor's middle). A value of `-At` is written without spaces.
A new lamp is warm white (`1 0.85 0.6`), strength 4, reach 5 m. `PartsDescribe` ends with one line for each lamp: where it
is and how it shines as the sliders stand. Renaming a part or a slider reaches the lamps that name it. A part with a lamp
on it is not deleted: take the lamp away first, or set its `On` to another part.

## Collision: what a player bumps into

Nobody writes collision. It is worked out from the parts: a few boxes, cylinders and spheres that cover the model, fewer for a
small model (one for anything under 1 m, up to four under 2 m, up to eight above). Parts that hang on a hinge get a shape of
their own that turns with them. The checker prints them when asked (`--colliders`).

- **A thin part gets no shape**: a leg, a rail or a pole thinner than 5 cm is left out, and the checker says so
  ("NO shape for leg"). In a game one would walk through it. When a thin part must stop the player (the legs of a bench, a
  lamp's stand), give it the Arg `collide` with the value `"1"`. A model that gets only one shape keeps its thin parts anyway.
- The Arg `collide` with `"0"` on a part means it never stops anybody (a curtain, an open hatch).
- A `Value` named `colliders` sets how many shapes the model may have, when the usual number is wrong for it.
- The numbers count what stands still, and go by the model's longest side (exactly 1 m counts as "under 2 m", exactly 2 m
  as above). Each hinge adds one shape of its own on top.
- "Thinner than 5 cm" means thin in two directions, like a bar. A board (a seat 4 cm thick, a pane of glass) is thin in
  one direction only and gets its shape.
- A cupboard or a chest comes out as one closed box: nobody can step into it, also with its doors open.

## What the checker checks

1. Every formula can be worked out, every size is above 0, every name exists, every parameter is inside its Min and Max.
2. Every `On` statement is true.
3. Nothing floats: every part touches the floor, or touches a part that (through others) reaches the floor. Nothing goes below the floor.
   A thing that hangs (a lantern on a chain, a sign) is made standing: its lowest part on the floor, its ring or hook at the top.
   Where it hangs is decided when it is placed in a level.
4. No part lies completely inside a box, also a box that is turned (a vent placed inside a door instead of on it). Only a
   solid box hides: what stands inside a see-through box is seen (a handle in a glass case), so that is good.
5. The whole measures what the `Parts` record promises, within 5 mm, and has no more triangles than its budget.

Touching is judged on the box the part was made in, turned and placed with the part (not the upright box the list prints, which is only for reading where things are), with 1 mm of tolerance (a tube: one box for each straight
stretch). So a leaning board must really reach its neighbour. Parts may overlap one another; nothing is cut where two parts overlap
(to cut, see the Arg `cuts`). Two parts 2 mm apart do not touch. The box is still larger than a part that is round, so a round part can pass while
it visibly misses its neighbour by a little: work its numbers out, do not rely on the check alone. The checker's list shows each part's box and, after `from` ... `to`, where the middle of its underside and the middle of its top (as you made it, before turning) have ended up; for a tube, its first and its last path point. Read them to see which way a part leans and where an end really is.

When the file is GOOD the checker lists every part with the box it fills (x, y, z from - to), so you can see where things ended up.

## An example

This one is an **older file, version 2**: it shows a lathe, a tube and a Repeat, and its `Param` and `Material` records
lack the columns a version 4 file must have. Do not start a new file from it; start from the version 4 file after it.

```
// A small round garden table with a parasol pole. Metres, Y is up, the floor is Y = 0.

[ Parts : 1 ]
{ Name:s          Version:d  Size:sss           Triangles:d }
  "garden_table"      2      "0.9" "0" "0.9"       1500

[ Param : 3 ]
{ Name:s    Value:f  Min:f  Max:f  Step:f  Help:s }
  "height"  0.75     0.6    1.1    0       "floor to the table's top face"
  "braces"  3        3      6      1       "how many braces round the column"
  "pole"    1        0      1      1       "1 = the parasol pole is there"

[ Material : 2 ]
{ Name:s   Path:s }
  "steel"  ""
  "wood"   "Oak planks"

[ Profile : 6 ]
{ Name:s    R:s    Y:s }
  "column"  "0"    "0"
  "column"  "1"    "0"
  "column"  "0.6"  "0.2"
  "column"  "0.6"  "0.8"
  "column"  "1"    "1"
  "column"  "0"    "1"

[ Path : 3 ]
{ Name:s   Point:sss }
  "crook"  "0"    "0"    "0"
  "crook"  "0"    "1.0"  "0"
  "crook"  "0.3"  "1.3"  "0"

[ Part : 5 ]
{ Name:s    Shape:s  Size:sss                          Pos:sss                                Rot:sss      Mirror:s  On:s            Material:s }
  "foot"    "cyl"    "0.5"  "0.03"          "0.5"      "0"    "0.015"                 "0"     "0" "0" "0"  "-"       "floor"         "steel"
  "column"  "lathe"  "0.12" "height - 0.07" "0.12"     "0"    "0.03 + (height-0.07)/2" "0"    "0" "0" "0"  "-"       "foot top"      "steel"
  "top"     "cyl"    "0.9"  "0.04"          "0.9"      "0"    "height - 0.02"         "0"     "0" "0" "0"  "-"       "-"             "wood"
  "brace"   "box"    "0.3"  "0.02"          "0.03"     "0.2"  "0.3"                   "0"     "0" "0" "0"  "-"       "column"        "steel"
  "pole"    "tube"   "0.04" "0"             "0"        "0"    "height"                "0"     "0" "0" "0"  "-"       "top"           "steel"

[ Arg : 6 ]
{ Part:s    Name:s     Value:s }
  "column"  "profile"  "column"
  "column"  "sides"    "12"
  "top"     "sides"    "24"
  "pole"    "path"     "crook"
  "pole"    "bend"     "0.15"
  "pole"    "if"       "pole"

[ Repeat : 1 ]
{ Part:s   Count:s   Step:sss      Turn:s }
  "brace"  "braces"  "0" "0" "0"   "360 / braces"
```

Things that are easy to get wrong:
- The count in a record's header must be the number of lines under it.
- A record with no lines is left out completely (header and column line too).
- `Pos` is the centre: a 0.03 high foot standing on the floor has its centre at Y = 0.015.
- Every text needs its quotes, also numbers inside `sss` columns: `"0.5" "0.03" "0.5"`.

## A whole file as it is written today (version 4)

Every column of the newest version is here: `Step` in `Param`, `Size` in `Material`, `Glow` and `Opacity` in `Finish`. It
is a garden bench with a backrest of three boards and two armrests; the checker says good: 1.5 x 0.9 x 0.5 m, 11 solids,
228 triangles. Start a new file from this one.

```
// A garden bench with a backrest and two armrests. Metres, Y is up, the floor is Y = 0, the front is +Z.

[ Parts : 1 ]
{ Name:s          Version:d  Size:sss                          Triangles:d }
  "garden_bench"      4      "width" "back_height" "depth"        400

[ Param : 6 ]
{ Name:s         Value:f  Min:f  Max:f  Step:f  Help:s }
  "width"        1.5      1.0    2.4    0.05    "outer width of the bench, armrest to armrest"
  "depth"        0.5      0.4    0.7    0.01    "front to back"
  "seat_height"  0.45     0.35   0.5    0.01    "floor to the seat's top face"
  "arm_height"   0.65     0.6    0.75   0.01    "floor to the underside of the armrests"
  "back_height"  0.9      0.85   1.1    0.01    "floor to the top of the backrest"
  "slats"        3        2      4      1       "how many boards the backrest has"

[ Value : 4 ]
{ Name:s   Formula:s }
  "post"   "0.06"
  "lx"     "width/2 - post/2"
  "lz"     "depth/2 - post/2"
  "n"      "round(slats)"

[ Material : 2 ]
{ Name:s   Path:s  Size:f }
  "wood"   ""      0.5
  "iron"   ""      1

[ Finish : 2 ]
{ Material:s  Color:fff          Rough:f  Metal:f  Glow:f  Opacity:f }
  "wood"      0.55 0.36 0.20     0.7      0        0       1
  "iron"      0.12 0.13 0.14     0.5      1        0       1

[ Part : 6 ]
{ Name:s       Shape:s  Size:sss                              Pos:sss                                  Rot:sss      Mirror:s  On:s                        Material:s }
  "leg_front"  "box"    "post" "arm_height" "post"            "lx" "arm_height/2" "lz"                 "0" "0" "0"  "x"       "floor"                     "iron"
  "leg_back"   "box"    "post" "back_height" "post"           "lx" "back_height/2" "-lz"               "0" "0" "0"  "x"       "floor"                     "iron"
  "seat"       "box"    "width - 2*post" "0.04" "depth"       "0" "seat_height - 0.02" "0"             "0" "0" "0"  "-"       "all:leg_front all:leg_back"   "wood"
  "backrest"   "box"    "width - 2*post" "0.08" "0.04"        "0" "back_height - 0.04" "-lz"           "0" "0" "0"  "-"       "all:leg_back"              "wood"
  "rail"       "box"    "width - 2*post" "0.04" "0.03"        "0" "0.15" "lz"                          "0" "0" "0"  "-"       "all:leg_front"             "iron"
  "armrest"    "box"    "post" "0.03" "depth"                 "lx" "arm_height + 0.015" "0"            "0" "0" "0"  "x"       "same:leg_front same:leg_back" "wood"

[ Arg : 2 ]
{ Part:s      Name:s   Value:s }
  "seat"      "bevel"  "0.004"
  "armrest"   "bevel"  "0.004"

[ Repeat : 1 ]
{ Part:s      Count:s  Step:sss         Turn:s }
  "backrest"  "n"      "0" "-0.11" "0"  "0"
```

What to notice: the back legs are longer than the front ones and carry the backrest; `Mirror "x"` makes the second leg and
the second armrest; the armrest lies on both legs of its own side (`same:`); the `Repeat` makes the three boards, each
0.11 m lower; `slats` is a slider in steps of 1, and `round(slats)` makes sure it counts.

## Finish: what a material looks like

```
[ Material : 2 ]
{ Name:s   Path:s }
  "wood"   ""
  "steel"  ""

[ Finish : 2 ]
{ Material:s  Color:fff          Rough:f  Metal:f }
  "wood"      0.62 0.42 0.24     0.7      0
  "steel"     0.55 0.57 0.60     0.35     1
```

These are plain numbers, not formulas. In the engine each material with a finish becomes a material instance of the project's
default material with that colour, roughness and metal; a person can still put another instance in its place in the editor.
The checker refuses a finish for a material that is not listed, two finishes for one material, and a number outside 0 to 1.

### Glow and see-through (version 4)

```
[ Finish : 3 ]
{ Material:s  Color:fff          Rough:f  Metal:f  Glow:f  Opacity:f }
  "wood"      0.45 0.30 0.18     0.6      0        0       1
  "glass"     0.85 0.93 1.00     0.05     0        0       0.2
  "lamp"      1.00 0.92 0.75     0.3      0        1       1
```

- `Glow`: 0 not lit; above 0 the material is lit by itself, in its own colour (a lamp's lens, a sign, a screen). Today the
  engine shows any glow above 0 equally bright; write 1.
- `Opacity`: 1 solid; below 1 one sees through it. Window glass: about 0.2, a pale colour, `Rough` near 0.05. Not below 0.02:
  a part nobody should see is left out with `if`.
- **Not both on one material.** A see-through material's glow is dimmed by its opacity, so the checker refuses it. Make the lit
  part solid (a lens), or put a solid lit part behind clear glass (a bulb under a cover).
- A see-through part is still a part: it has its collision, it must touch what it stands on, and it counts in the size.
- A glowing part makes its surroundings a little brighter. It is not a lamp with a beam and a shadow; that is a light in
  the level, which a parts file cannot write yet.
- Two see-through parts of one model that stand behind each other (a showcase with glass on every side) may be drawn in the
  wrong order from some sides. Known, not repaired.

## Versions 1 to 5

Version 2 added the `Step` column to `Param` (2026-12-28). A file that says version 1 has no such column and its sliders stop
anywhere; it stays good and needs no change. A version 2 file without the column is refused, in
words that say so.

Version 3 added the `Size` column to `Material` (2026-12-29): the metres one repeat of that material's texture covers. Fine
wood grain may want 0.5, large paving 2. Versions 1 and 2 have no such column and mean 1. A version 3 file without the column,
or with a size that is not more than 0, is refused in words that say so.

**Write new files as version 4, or as version 5 when a material is wood** (a version 5 file is a version 4 file with the `Grain` column in `Material`). Version 4 means: with the `Step` column in `Param`, the `Size` column in `Material` (1 when in doubt) and,
when there is a `Finish` record, its `Glow` and `Opacity` columns. The garden table under "An example" is an older, version 2 file; the garden bench after it is version 4.

Version 5 added the `Grain` column to `Material` (2027-01-01): 1 for a material whose texture has a grain. Versions 1 to 4 have no such column and no material has a grain; the Arg `grain` works in every version. A version 5 file whose `Material` record has no `Grain` column is refused.

Version 4 added the `Glow` and `Opacity` columns to `Finish`. Versions 1 to 3 have no such columns: nothing glows and everything is solid. A version 4 file whose Finish lacks the
two columns, or has a number outside its range, is refused in words that say so. A file without a Finish record needs no
change.

## Textures on a part

Every part has texture coordinates, and they are in metres divided by its material's `Size`: one repeat of a texture covers
that many metres. So a texture keeps its size when a slider changes a part's size, and two parts of the same material match
where they meet.

- A flat face is textured flat, seen from the side the triangle faces (X, Y or Z).
- A round side (a `cyl`, a `lathe`, a `tube`) carries the texture round it: metres round the part and metres along it. Nothing is
  smeared, and there is one seam, where the turn begins and ends. The flat ends of a round part are textured as flat faces.
- On a cone the texture follows the narrowing, so it leans a little towards the narrow end.

### The grain of wood

Stone looks the same whichever way it lies. Wood does not: its grain runs along a board, a spoke, a handle, a post. A material
says that it has a grain with `Grain` 1 in the `Material` record (version 5):

```
[ Material : 2 ]
{ Name:s   Path:s         Size:f  Grain:d }
  "wood"   "Parts wood"   0.5     1
  "stone"  "Parts cobble" 1       0
```

The texture of such a material must have its grain along its width, as pictures of wood usually do. On every part that wears
the material the grain then runs along the part: along its longest side on a flat face, and along a round part that is longer
than it is thick. A round part that is shorter than thick (a disc, a wheel's rim) keeps the grain round it.

One part can say otherwise with the Arg `grain`: `"1"` along the part, `"2"` across it, `"0"` as the texture lies. The Arg
also gives a grain to one part of a material that has none.

A part with a grain is textured in its own directions, so a board that lies askew (a brace at 45 degrees) carries its
grain along itself, and the texture stays on the part wherever the part stands. Two boards of wood that touch do not
continue each other's pattern, as two real boards do not. A part without a grain is textured in the model's directions
as before, so stones run on from one part to the next.

## Changing a model by named edits

The model editor changes a parts file through one command, `PartsEdit`, whoever asks: a person in a panel, a script or an AI.
An edit rewrites only the lines it concerns. Your comments, your spacing and every other line stay as they are, so a
comparison of two versions shows only what was meant. Each edit is one step of Undo.

| What | Command |
|---|---|
| Set a value or a formula | `PartsEdit -Do set -Record Part -Row shelf -Column Size -Index 2 -Text "depth - 0.2"` |
| Rename a part | `PartsEdit -Do rename -Kind part -Name leg -To post` |
| Rename a slider or a formula | `PartsEdit -Do rename -Kind input -Name leg -To post_side` |
| Copy a part | `PartsEdit -Do copy -Name shelf -To shelf2` |
| Delete a part | `PartsEdit -Do delete -Name backbd` |
| Add a slider | `PartsEdit -Do input -Name slats -Value 3 -Min 2 -Max 4 -Step 1 -Help "how many boards"` |

`-Index` counts from 0: of a `Size`, `Pos` or `Rot`, 0 is X, 1 is Y, 2 is Z. A new slider is used by nothing until a formula
names it (a `set`); the checker says so as a warning meanwhile. A new Repeat line has no named edit yet: replace the whole
text for that (`PartsText`, see [model_by_command.md](model_by_command.md)).

A rename changes the name and every place that refers to it, and nothing that only looks like it: a part and a slider may
both be called `leg`, which is why `-Kind` is asked for. A part cannot be deleted while another stands on it.

Reading, without changing anything:

- `PartsEditInfo`: what the last edit did, the lines it changed, and what the checker says about the file now.
- `PartsGraph`: the file as sliders, formulas, materials and parts, and what leads where. `PartsGraph -Part shelf` shows only
  what the shelf depends on. A slider that nothing uses any more is named as a warning.
- `PartsWhy -Part shelf -Column Size -Index 2`: why the shelf is as deep as it is: its formula, and the sliders behind it.
- `PartsRevision`: a short name for the file as it is this moment.

When two take turns on one file, send the revision along: `PartsEdit ... -Rev <revision>`. If the file has changed since
that revision was read, the edit is refused and nothing is written, so nobody's change is lost without a word.
