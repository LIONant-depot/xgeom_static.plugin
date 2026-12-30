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
- `help` lists every command with one line each. `help CreateAsset` says what one command takes.
- Quotes keep spaces together: `-Name "garden table"`. The rules are in `documentation/Editors/command_line.md`.

## 1. Write the model as a parts file

A model is a text file ending in `.xparts`: its sizes as named inputs, and its parts as boxes, cylinders, tubes and so on,
each with a place. The format is in [parts_format.md](parts_format.md); read it first, it has a whole example.

Write the file anywhere, for example in the project's folder as `Assets/Parts/stool.new.xparts`.

## 2. Make an empty model and open it

```
xeditorcli ListLibraries
```

answers the project's library and its folder, for example `ADEB2E3BF97B6E03  D:\Games\MyProject.lionprj  [project root]`.
The first word is the library's id. Paths below may be full, or start at the project's folder.

A new model needs an id of its own: 16 hex digits, the last one odd (1, 3, 5, 7, 9, B, D or F), for example
`5A3C91E07B24D6F1`. Take digits at random. A model's full name is its id followed by the kind's id; the kind of a model is
`E5359948C52D26D1`.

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

`CompileStatus` says `state: compiling`, then `success` or `failed` with the end of the log. Ask again until it is no
longer compiling. `Statistics` then gives the compiled model's size and counts.

## 4. Look at it

In numbers:

```
xeditorcli stool\PartsDescribe
xeditorcli stool\PartsMistakes
```

`PartsDescribe` lists every part as the model stands now. `PartsMistakes` says `good`, or what the checks refuse.

As a picture:

```
xeditorcli stool\FrameSubject
xeditorcli stool\SetCamera -Yaw 30 -Pitch -15
xeditorcli CaptureWindow -File "D:\Games\stool.png"
```

The picture is the whole editor window; the file is there a moment after the answer. A negative pitch looks down on the
model. `GetCamera` says where the camera is.

## 5. Change it

Three ways, each one step of the editor's Undo:

| To | Do |
|---|---|
| Move a slider (an input of the file) | `stool\SetPartsParameter -Name height -Value 0.5` |
| Change one line: a size, a formula, a name, copy or delete a part | `stool\PartsEdit ...`, see "Changing a model by named edits" in [parts_format.md](parts_format.md) |
| Replace the whole text | write the new text to a file, then `stool\PartsText -File "Assets/Parts/stool.new.xparts"` |

To see why something is as it is: `stool\PartsGraph`, `stool\PartsGraph -Part seat`, `stool\PartsWhy -Part seat -Column Size -Index 1`.

## 6. Undo, and keep

```
xeditorcli stool\Undo
xeditorcli stool\Redo
xeditorcli stool\Save
```

`Undo` takes back the last step, whoever made it: you, or the person with the mouse. After an undone `PartsText` the old
text is back in the file. `Save` keeps the model; until then the editor shows it as unsaved.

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
| Nothing answers | The editor is not open, or it listens on another pipe (the environment's `XEDITOR_PIPE`) |
