# Making a model by command (for the AI a person works with)

A person can ask any AI, in that AI's own chat, for a model: "a workbench with two drawers". The AI writes the model as a
text file and puts it into xLION through the editor's command line. The person watches the model appear in the editor and
can take over at any moment with the mouse. xLION does not need a particular AI, and has none built in.

This page is all an AI needs. It assumes nothing else is known about xLION.

## What you need

- The person has the xLION editor open with their project.
- `xeditorcli.exe`, which lies next to `xLION.exe`. It sends one command line to the open editor and prints the answer:

  ```
  xeditorcli help
  ```

- An empty answer means the command was done. A command that cannot be done answers in words what is wrong.
- Some edits answer with a receipt when they are done. Its first word says how it went: `ok:` done as asked; `at_limit:` done,
  and the value now stands at an end of its range; `clamped:` done with another value than asked. Anything else that an edit
  answers means it was not done; `rejected:` is how the newer ones begin.
- `help` lists every command with one line each. `help CreateAsset` says what one command takes.
- Quotes keep spaces together: `-Name "garden table"`. The rules are in `documentation/Editors/command_line.md`.

## 1. Write the model as a parts file

A model is a text file ending in `.xparts`: its sizes as named inputs, and its parts as boxes, cylinders, tubes and so on,
each with a place. The format is in [parts_format.md](parts_format.md); read it first, it has a whole example.

Write the file anywhere, for example in the project's folder as `Assets/Parts/stool.new.xparts`.

Three things of that page a first model often misses. Something of wood: write version 5 and give the wood `Grain` 1, so
the texture runs along each board and spoke ("The grain of wood"). Something that repeats round a centre, like the spokes of
a wheel: one part and a `Repeat` record, not twelve parts. A door, a lid, a handle that turns: a `Hinge` record, no sines
of your own.

## 2. Make an empty model and open it

```
xeditorcli ListLibraries
```

answers the project's library and its folder, for example `ADEB2E3BF97B6E03  D:\Games\MyProject.lionprj  [project root]`.
Answers end without a line break. The first word is the library's id. Paths below may be full, or start at the project's folder.

A new model needs an id of its own. `xeditorcli NewId` answers one, for example `5A3C91E07B24D6F1` (16 hex digits, the
last one odd). A model's full name is its id followed by the kind's id; the kind of a model is `E5359948C52D26D1`.

```
xeditorcli CreateAsset -Library ADEB2E3BF97B6E03 -Type E5359948C52D26D1 -Asset 5A3C91E07B24D6F1E5359948C52D26D1 -Parent ADEB2E3BF97B6E03C4D90C5F0CC43021 -Name "stool"
xeditorcli OpenResourceEditor -Asset 5A3C91E07B24D6F1E5359948C52D26D1 -Library ADEB2E3BF97B6E03
xeditorcli list
```

`-Parent` is the folder the model appears in, in the Asset Browser: the library's id followed by `C4D90C5F0CC43021` is the
library's top folder. `list` names the open editors; the new one is called `stool`, and its commands are written
`stool\Command`.

## 3. Check the text, and give it to the model

```
xeditorcli stool\PartsCheck -File "Assets/Parts/stool.new.xparts"
```

answers `good` with every part's place and size, or what to correct, one thing a line:

```
PartsCheck: good: 'stool' measures 0.400 x 0.450 x 0.400 m (X Y Z; Y is up, the floor is y 0), 5 solids, 60 triangles
  leg.0  x   0.150 to   0.190   y   0.000 to   0.420   z   0.150 to   0.190   wood
  ...
  seat   x  -0.200 to   0.200   y   0.420 to   0.450   z  -0.200 to   0.200   wood
```

Read the numbers: they say whether each part is where you meant it. x is left to right, y is up from the floor, z is back
to front, in metres. Correct the file and check again until it is good. A warning does not stop the model; read it anyway.

When it is good, give it to the model:

```
xeditorcli stool\PartsText -File "Assets/Parts/stool.new.xparts" -Name stool
```

The text is checked first. A text that is not good changes nothing, and the answer says what to correct. A good text is
saved as `Assets/Parts/stool.xparts`, the model is made from it and compiled, and the person sees it. `-Name` is only for
the first time, when the model has no parts file yet.

```
xeditorcli stool\CompileStatus
xeditorcli stool\Statistics
```

`CompileStatus` says `state: queued` or `compiling`, then `success` or `failed` with the end of the log. Ask again until
it says `success` or `failed`; a small model takes less than a second. `Statistics` then lists the compiled model in
about a hundred lines; its first lines are the size. Its face count is higher than the checker's triangles, because it
adds the simpler copies made for the distance.

## 4. Look at it

In numbers:

```
xeditorcli stool\PartsDescribe
xeditorcli stool\PartsMistakes
```

`PartsDescribe` lists every part as the model stands now. `PartsMistakes` says `good`, or what the checks refuse. It also
warns about a material whose Path names no material of the project (the model is still made, in the plain colour); the
panel says the same under the sliders.
`PartsSliders` lists every slider: where it stands, what the file says, its range and what it is for.

As a picture:

```
xeditorcli stool\Picture -File "D:\Games\stool.png"
xeditorcli stool\Picture -File "D:\Games\stool_back.png" -Size 1280x720 -Yaw 210 -Pitch 10
xeditorcli stool\Picture -File "D:\Games\stool_seat.png" -Distance 0.8 -Target 0,0.45,0
xeditorcli stool\PictureInfo
```

`Picture` draws the compiled model alone into a file of its own: no panel, no camera ring, and it does not matter which
editor is in front. Without `-Size` it is 1024 x 768 (64 to 2048 each way). `-Yaw` goes round the model (30 when left out;
180 more is the other side), `-Pitch` is how many degrees the camera stands above the horizon (20 when left out). Without
`-Distance` the whole model is in the picture; with `-Distance` and `-Target x,y,z` you look at one place from near. A pitch
below 0 looks from underneath. The picture is of the model as its text and sliders stand: asked for right after `PartsText`,
`PartsEdit` or `SetPartsParameter`, it waits until the model is made again. `PictureInfo` says `written` with the file, its
size and where the camera stood, or `waiting`, or why not. The light stands beside and above the camera, so the side you look
at is the lit one in every picture; a material's `Glow` shows as a bright surface and lights nothing round it. One picture at a time for each model. What is in the picture and not of the model: the grid of the
floor and its red and blue lines (the x and z axes).

Look at the model from at least two sides, and from near where the detail is; a fault that hides behind the model in one
picture is plain in the other.

`CaptureWindow -File f -Panel Preview` is the other kind of picture: what the person sees in the editor's own view, with
its camera (`FrameSubject`, `SetCamera -Yaw -Pitch -Distance -Target`, `GetCamera`). It takes the editor that is in front,
at the panel's size, with the camera's globe in the middle. `-Panel Graph` gives the graph, no `-Panel` the whole window.

### The surface: the project's materials

A material of the file is a plain colour (its `Finish` line) unless its `Path` names one of the project's own materials;
then the model wears that material with its textures, and `Size` says how many metres one repeat of the texture covers.
The `Finish` colour of such a material is not used: a project material cannot be tinted from the file.

```
xeditorcli stool\PartsMaterials
```

lists the file's materials and what each wears now, and then every material of the project that a `Path` can name. Beside
each project material stand the picture files it is made of and the average of its colour picture, in numbers and a
word (`Parts wood   (pictures: wood_base_01_diff, wood_polished_01_spec; colour about 0.51 0.41 0.32, brown)`),
which is how to choose one without trying it blind; what it really looks like on the model, `Picture` shows. Take a
name from that list as it is written, and put it on a material of the file:

```
xeditorcli stool\PartsEdit -Do set -Record Material -Row wood -Column Path -Text "Parts wood"
```

A name the project has not is not refused: the plain colour stays, and `PartsMaterials` says so on that material's line. A name the project has twice cannot be named. When the list is empty, the project has
no material of its own yet and plain colours are all there is: make one (the next section), or say so to the person, who can make one in the editor.

### A material of your own, from three pictures

The short way is one line:

```
xeditorcli MakeMaterial -Name "Parts oak" -Color Assets/Wood/oak_colour.png -Normal Assets/Wood/oak_normal.png -ORME Assets/Wood/oak_orme.png
xeditorcli MaterialStatus -Name "Parts oak"
```

`MakeMaterial` answers at once and works on while the editor runs; `MaterialStatus` answers `working` with the step it is
at, then `done` with the material's id, or `failed` with the step and what the editor answered. Only `-Color` is needed:
without `-Normal` the surface is flat, without `-ORME` the material keeps its own roughness. `-ORME` is one picture with
occlusion, roughness and metal in its red, green and blue. The pictures must lie in the project's folder;
one outside it is refused, so copy it in first. A name the project already has is refused. `-Source` and `-Licence` write
where the pictures come from into the project's `MATERIALS.md`. If a step fails (a picture that does not read, say), `MaterialStatus` names the step, gives the editor's
answer and lists what was left in the project; those editors stay open so that it can be corrected. It is not one step of Undo: to take a material away again,
delete it and its textures ("Parts oak colour", "... normal", "... ORME") in the Asset Browser.

The long way does the same by hand, and is how to change one of them afterwards:

A parts file names a material of the project. When the project has none that fits, make one: three textures (colour, normal, and
one that holds roughness and metal), then a material that uses them. Every step is a command, and a material made this way can be
named in a parts file like any other. `NewId` answers an id each time it is asked; `<lib>` is the library's id.

1. Make the four assets, here in the library's top folder (texture type `6701D481518BD833`, material instance type `B673C5DA4A4A70AD`, folder type `C4D90C5F0CC43021`):

        CreateAsset -Library <lib> -Type 6701D481518BD833 -Asset <c>6701D481518BD833 -Parent <lib>C4D90C5F0CC43021 -Name "Brick colour"
        CreateAsset -Library <lib> -Type 6701D481518BD833 -Asset <n>6701D481518BD833 -Parent <lib>C4D90C5F0CC43021 -Name "Brick normal"
        CreateAsset -Library <lib> -Type 6701D481518BD833 -Asset <o>6701D481518BD833 -Parent <lib>C4D90C5F0CC43021 -Name "Brick ORME"
        CreateAsset -Library <lib> -Type B673C5DA4A4A70AD -Asset <m>B673C5DA4A4A70AD -Parent <lib>C4D90C5F0CC43021 -Name "Brick"

2. Open each texture (`OpenResourceEditor -Asset <c>6701D481518BD833 -Library <lib>`), say what it is and which picture it reads, and compile it. A picture is a path inside the project.

        Brick colour\SetProperty -Path Texture/Usage -Value COLOR
        Brick colour\SetProperty -Path Texture/Input/Filename -Value "Assets\Pictures\brick_diff.png"
        Brick colour\Compile

        Brick normal\SetProperty -Path Texture/Usage -Value TANGENT_NORMAL
        Brick normal\SetProperty -Path Texture/Input/Filename -Value "Assets\Pictures\brick_normal.png"
        Brick normal\Compile

        Brick ORME\SetProperty -Path Texture/Usage -Value ORME
        Brick ORME\SetProperty -Path Texture/InputType -Value ORME_INPUT
        Brick ORME\SetProperty -Path "Texture/Input/Roughness (G)/Copy From" -Value R
        Brick ORME\SetProperty -Path "Texture/Input/Roughness (G)/FileName" -Value "Assets\Pictures\brick_rough.png"
        Brick ORME\Compile

   `Copy From` is the channel of the picture that holds the roughness (R, G, B or A). The other three parts of an ORME texture
   (occlusion, metal, glow) are numbers until you give them a picture the same way: `Texture/Input/Metallic (B)/Constant` is 0 for
   stone and wood and 1 for metal. `ListProperties` shows every path.

3. Wait until each says `state: success` (`Brick colour\CompileStatus -Lines 1`), then open the material and give it the three:

        Brick\SetMaterial -Material 8D45F86DC5F2C003
        Brick\SetOverride -Id @SamplerAlbedo -Value <c>
        Brick\SetOverride -Id @SamplerNormal -Value <n>
        Brick\SetOverride -Id @SamplerORME -Value <o>
        Brick\Compile

   `8D45F86DC5F2C003` is the standard material. `Brick\ListOverrides` shows what it takes besides the three pictures: the strength
   of the normal, factors for roughness and metal, a colour that tints.

4. `Brick\CompileStatus` says `state: success`: a material of a parts file can now name it in its `Path`, and `PartsMaterials` lists it.

Say where the pictures come from and under which licence, in a note beside them: a material is only as free to use as its pictures.

### A model that shines: its lamps in a level

A parts file can name lamps (its `Light` record, see the format page). The model's own view and `Picture` show them.
`stool\PartsEdit -Do light -Name lamp` adds one, `-Do set -Record Light ...` changes it, `-Do delete -Kind light -Name lamp`
takes it away, and `PartsDescribe` says where each lamp is and how it shines. In a
level, the entity that wears the model gets them by one command of the level:

```
xeditorcli MyLevel\LightsFromParts -Scene <scene> -Id <entity>
```

The whole way from a finished model to a level, by command (`<model>` is the model's id, the 16 digits without the kind):

```
xeditorcli ListLevels                                   the levels, each with its id
xeditorcli OpenLevel -Level <level>                     from here its commands begin with the level's name
xeditorcli MyLevel\ListScenes                           <scene>: the id of the scene the model goes into
xeditorcli NewId                                        an id; its last 8 digits are the new entity's <entity>
xeditorcli MyLevel\CreateEntity -Scene <scene> -Id <entity> -Folder 0 -Components Transform,Mesh
xeditorcli MyLevel\SetProperty -Scene <scene> -Id <entity> -Component 3478FF1169E53A3D -Path Mesh/Geom -TypeGuid 30476318 -Before "0, E5359948C52D26D1" -After "<model>, E5359948C52D26D1"
xeditorcli MyLevel\LightsFromParts -Scene <scene> -Id <entity>
xeditorcli MyLevel\CollisionFromParts -Scene <scene> -Id <entity>
xeditorcli MyLevel\Save
```

`DescribeEntity -Scene <scene> -Id <entity>` lists what an entity has, each property with its path and TypeGuid, which is
where the numbers of the `SetProperty` line come from; `Translate` puts the entity in its place. Each line is one step of
the level's `Undo`. An entity that is already in the level: `ListEntities -Scene <scene>` gives their ids.

It answers `Put on 1 lamp: flame`; a model that takes lamp posts from another file (`use`) answers with each one's name,
`Put on 2 lamps: a/flame, b/flame`. The lamps are part of that entity: they move, are deleted, undone, saved and placed
again as a prefab together with it, and no lamp stands alone in the level. `-Check 1` only says what it would do.
When the model's file changes later, the level keeps the lamps it has until the command runs again: it then answers
that they differ, and `-Replace 1` takes the file's. A person sees the same in the inspector: `Update lamps` beside
"Lamps: older than the model". `CollisionFromParts` works the same way for what a player bumps into.

## 5. Change it

Three ways, each one step of the editor's Undo. Each answers with a receipt:

```
stool\SetPartsParameter -Name height -Value 2.4     ok: height = 2.4, at 0.6 (was 2.2; 1.5 to 3); edit 1
stool\SetPartsParameter -Name height -At 0.5        ok: height = 2.25, at 0.5 (was 2.4; 1.5 to 3)
stool\SetPartsParameter -Name height -Value 3       at_limit: height = 3, at 1 (was 2.25; the top of 1.5 to 3)
stool\SetPartsParameter -Name height -Value 9       rejected: nothing was changed. 9 is outside the range of 'height', 1.5 to 3; it stays at 3
stool\PartsEdit -Do set -Record Part -Row seat -Column Size -Index 1 -Text "0.04"
                                                    ok: seat.Size[1] = 0.04; line 25; checked the file: good
```

A slider has one number, its real value (metres, a count, degrees): the panel shows it, the file holds it, `-Value` takes
it. Beside it stands its place in the range, `at 0` the smallest and `at 1` the largest; `-At` takes that instead and
turns it into the real value, on the slider's steps. Use `-At` for "a little more" or "half way" without reading the range
first. A slider takes only a name the file has and a value inside its range (`PartsSliders` lists both). `PartsEdit` does what it is
asked even when the model is then not good: its receipt says `checked the file: NOT good` with the first thing to correct,
`PartsEditInfo` says all of it, and `PartsMistakes` what the checks say about the model with its sliders.

| To | Do |
|---|---|
| Move a slider (an input of the file) | `stool\SetPartsParameter -Name height -Value 0.5` |
| Change one line: a size, a formula, a name, copy or delete a part | `stool\PartsEdit ...`, see "Changing a model by named edits" in [parts_format.md](parts_format.md) |
| Replace the whole text | write the new text to a file, then `stool\PartsText -File "Assets/Parts/stool.new.xparts"` |

A slider's value is kept by the model, not in the file: after `SetPartsParameter -Name width -Value 1.8` the file still
says 1.5. It also stays when the whole text is replaced, so `PartsTextInfo` (the text by itself) and `PartsDescribe` (the
model as the sliders stand) can give different sizes. `SetPartsParameter -Name width -Value file` puts a slider back to
the file's value. `PartsSliders` shows which sliders stand away from the file.

In `PartsEdit` and `PartsWhy`, `-Index` counts from 0: of a Size, 0 is X, 1 is Y, 2 is Z.

To see why something is as it is: `stool\PartsGraph`, `stool\PartsGraph -Part seat`, `stool\PartsWhy -Part seat -Column Size -Index 1`.

## 6. Undo, and keep

```
xeditorcli stool\Undo
xeditorcli stool\Redo
xeditorcli stool\Save
```

`Undo` takes back the last step, whoever made it: you, or the person with the mouse, and names it:
`Undo: done, took back edit 1: SetPartsParameter -Name height -Value 2.4`, or `Undo: nothing to take back`. A done
edit's receipt ends with its number (`; edit 1`); `Undo -Edit 1` takes back exactly that edit, and refuses when another
edit came after it (yours or the person's), saying which. `Redo` answers the
same way. An edit that cannot be taken back says so and stays the last edit: `Undo: NOT done, edit 1 stays: the parts file
could not be written back: ... (is it open or read only?)`; remove the cause and send `Undo` again. Read the first words:
only `Undo: done` means it is back. After an undone `PartsText` the old text is back in the file. `Save` keeps the model as it is, also one the
checks refuse, and then says so: `Save: saved. The model is NOT good as it stands: ...`. `Save` writes the model and its settings to the project; a new model is on disk after its first `Save`. The global
`Unsaved` may still name the `Resource database`: that is the project's list of assets, which the person's own Save All
(`SaveAssets`) writes. It writes every changed asset of the project, so leave it to the person, or ask them. Your model
does not need it.

## What the person sees and can do meanwhile

The model in the picture, its sliders in the Description panel, its parts as boxes and wires in the Graph panel. They can
drag a slider, drag a size in the picture, click a part, and press Ctrl Z. Their steps and yours are in the same Undo list.
So ask `PartsDescribe` or read the file again before you change something: it may no longer be what you wrote.

## When something goes wrong

| Answer | What to do |
|---|---|
| `There is no command 'X'` | `help` lists them. A command of a model is written `name\Command`; `list` gives the names |
| `No open session 'stool'. Use list.` | The model's editor is closed: `OpenResourceEditor -Asset ...` |
| `A required option is missing` | `help <Command>` says what it takes |
| `PartsText: nothing was changed. The new text is not good: ...` | Correct what the lines say, and send it again |
| `Compile: 1 validation error(s)` and a line | The line says what the model lacks |
| `Picture: the picture before this one is still being written` | One picture at a time: ask `PictureInfo` until it says `written`, then send the next |
| `PartsText: this model has its parts file already` | Leave `-Name` away: it is only for a model's first text |
| `Undo: NOT done, edit N stays: ...` | Nothing was taken back. The words after the colon say why; remove the cause, then `Undo` again |
| Nothing answers | The editor is not open, or it listens on another pipe (the environment's `XEDITOR_PIPE`) |
