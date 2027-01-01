NodeBeam Editor
===============

A 3D editor for the node/beam structures of **Rigs of Rods** vehicles
(.truck .car .airplane .boat .load .trailer .train .fixed): build the structure,
add wheels, drivetrain, hydraulics, lights and meshes, check the vehicle and test
its physics before you start the game.

- Up to version 0.37: original editor by RORMasa – https://github.com/RORMasa/NodeBeamEditor
- From version 0.38: continued by Speciesx – https://github.com/Speciesx/NodeBeamEditor

Status: 0.38 in development (branch `dev-0.38`).

## Building

The editor is a Qt project (`source/BNEditor.pro`). It needs
**Qt 6** (6.8 or newer) and C++17.
Whatever the platform, the result goes to the `Build` folder next to `source`:
`Build/release` or `Build/debug` holds the program, `Build/obj` the
intermediate files. `Build` is not part of the repository.

### Windows (Visual Studio 2022)

Needed: Visual Studio 2022 with "Desktop development with C++" and Qt for
MSVC 64 bit ("MSVC 2022 64-bit", for example `C:\Qt\6.10.3\msvc2022_64`).
Install Qt with the Qt Online Installer, or without a Qt account with Python:
```powershell
python -m pip install aqtinstall
python -m aqt install-qt windows desktop 6.10.3 win64_msvc2022_64 -O C:\Qt
```

Optionally the Qt VS Tools extension. Below `<Qt>` stands for that folder.

1. Open "Developer PowerShell for VS 2022" (or load the environment in a
   normal PowerShell:
   `& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64`).
2. Create the Visual Studio project from the Qt project:
   ```powershell
   cd <repo>\source
   <Qt>\bin\qmake.exe -tp vc BNEditor.pro
   ```
3. Open `source\BNEditor.sln`.
4. Build "Release". The program is `Build\release\BNEditor.exe`.
5. Copy the Qt libraries next to it once:
   ```powershell
   <Qt>\bin\windeployqt.exe --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --no-network --no-svg --skip-plugin-types generic,iconengines,networkinformation,tls --exclude-plugins qsvg,qicns,qwbmp <repo>\Build\release\BNEditor.exe
   Remove-Item <repo>\Build\release\icuuc.dll -ErrorAction SilentlyContinue
   ```
   This is all the program needs next to it: `Qt6Core`, `Qt6Gui`,
   `Qt6Widgets`, `Qt6OpenGL`, `Qt6OpenGLWidgets` and the folders `platforms`
   (`qwindows.dll`, it does not start without it), `imageformats` (JPG, TGA,
   ... for blueprints and textures) and `styles`. Left out are software
   OpenGL (`opengl32sw.dll`), the Direct3D shader compilers
   (`D3Dcompiler_47.dll`, `dxcompiler.dll`, about 22 MB), network and SVG:
   the editor uses none of them. `icuuc.dll` is a part of Windows 10 and 11.

Coming from a Qt 5 build, delete `Build` (and the old Qt DLLs next to the
program) first.

Without Visual Studio's project: in the developer shell
`qmake ..\source\BNEditor.pro` and `nmake release` (or `jom`) in an empty
folder work as well.

### Linux

Needed: a C++ compiler, make, Qt 6 (base, OpenGL, OpenGL widgets)
and the OpenGL/GLU development files.

* Debian / Ubuntu: `sudo apt install build-essential qt6-base-dev libqt6opengl6-dev libgl-dev libglu1-mesa-dev`
* Arch / CachyOS: `sudo pacman -S base-devel qt6-base glu`
* Fedora: `sudo dnf install gcc-c++ make qt6-qtbase-devel mesa-libGLU-devel`

Then:
```sh
cd <repo>
mkdir -p tmp-build && cd tmp-build
qmake6 ../source/BNEditor.pro
make -j$(nproc)
../Build/release/BNEditor
```

### Data next to the program

The editor keeps its settings in two files next to the program (made on the
first start):
- `editor.ini`: how the editor works and looks (colors, display options). It can be passed on with the editor.
- `user.ini`: what is yours: author name, game and mesh folders, recently
  opened files, last used folders. Leave it out when you pass the editor on.

## Features

### Vehicle files
- Opens and saves all vehicle types of Rigs of Rods. Only what you changed is
  written: comments, order and sections that the editor does not know stay as
  they were. An unchanged vehicle is saved byte for byte the same.
- New vehicle: choose the type (truck, trailer, boat, airplane, train, load,
  fixed); the tabs follow the type.
- Start page with the recently opened files. Files can also be dropped on the
  window or given on the command line (vehicles, `.rorproj`, `.obj`).
- Backups before a file is overwritten (`.bak`, up to 9).
- Import of Wavefront OBJ: as nodes and beams, or as a reference model.
- Test in Rigs of Rods (Ctrl+T): saves the vehicle, copies it into the mods
  folder if wanted and starts the game with it.

### Projects (`.rorproj`)
The vehicle together with blueprints, sections, construction planes and the
reference model; can be saved automatically. Construction aids never go into
the vehicle file.

### Structure
- Nodes: add, duplicate, extrude, mirror, delete, groups, names, options and
  load weight. Move, scale and rotate by hand or by value.
- Beams: single or in a chain, options (`i` invisible, `r` rope, `s` support
  with its break limit), detacher groups.
- `set_beam_defaults`: edit the blocks, make new ones and assign beams to them.
- Selecting: click, rectangle, whole detacher group.
- Align tools for the 2D views: horizontal, vertical, parallel, perpendicular,
  equal length, symmetric, midpoint, distribute, coincident, same depth.
- When nodes are deleted or renamed, all sections that use them follow.
- Undo and redo for everything (100 steps, adjustable).

### Vehicle parts
Every part is made by picking its nodes in the 3D view and edited in a table;
it lights up in the view.

| Tab | Parts |
|---|---|
| Vehicle | Name, globals, GUID, fileinfo, authors, description, node and inertia defaults, options |
| Wheels | wheels, wheels2, meshwheels, meshwheels2, flexbodywheels with all their values, axles with their differential modes, wheel detachers; turns wheels into another type (e.g. wheels into wheels2) |
| Drivetrain | Engine, engoption, turbo, torque curve, brakes, ABS, traction control, cruise control, speed limiter, interaxle differentials, transfer case |
| Hydraulics | shocks, shocks2, shocks3, hydros, commands, animators, rotators, triggers |
| Aircraft | Wings, turboprops, piston props, turbojets, airbrakes, fuselage drag |
| Boat | Screwprops, buoyant skin |
| Hooks & Ropes | Hooks, ties, ropes, ropables, slidenodes, railgroups, lockgroups, contacters, collision boxes, wheel detachers, fixes |
| Lights & Sounds | All types of flares, soft lights (flares3), material lights, beacons, exhausts, particles, sound sources |
| Cameras | Cameras, cinecams, external camera, video cameras, camera rails |
| Meshes | Props, flexbodies, dashboard, managed materials, skin (cab) |

Movement of props (`add_animation`): choose what moves the prop (game input
with its key, engine, dashboard value, ...), turn or shift, ratio and limits,
and try it out in the 3D view.

### 3D view
- Skin, wheels, wings, propellers, turbojets, lights, cameras, shocks and the
  centre of gravity.
- OGRE meshes with their textures (.dds, .png, .tga, .jpg), also from `.zip`
  files.
- Tab Display: what is shown, opacity, size of the markers.
- Orthographic view and quad view.
- Construction planes X/Y/Z: symmetric building (nodes and beams get their
  mirror image), mirror or align the selection, work plane.

### Blueprints
One picture per side of the vehicle. Scale by the vehicle or by two points of
a known length; move, turn and mirror by value or by hand, also along the axis.

### Section
Cut the vehicle with a plane (X/Y/Z, through 3 nodes, across the view), a slab
or a box. Drag, tilt, fill or hatch the cut, show it in 2D, measure distances,
select the beams that are cut.

### Physics
Test with the rules of Rigs of Rods (2000 steps per second): rest position,
lift, drop, crane, pull with the mouse. Shows shock travel, beam stress, load
of the nodes, wheel and axle loads and the mass; the results can be saved as a
report and the rest position can be used for the vehicle.

### Checks
Finds, among others, wrong node numbers, unknown nodes, beams that are double,
too short or without length, nodes without beams, reference nodes on one line
and values that Rigs of Rods would not read. A click lights up the nodes, a
double click opens the whole message.

## Settings

Edit > Settings:

| Page | |
|---|---|
| General | Author, start page or last vehicle at the start |
| Rigs of Rods | Program and user folder, search folders for meshes and textures, texture size, test in the game |
| Editing | Undo steps, step while moving, question before deleting |
| Saving | Automatic saving, backups, decimals of new nodes, line endings, comments |
| View | Mouse, zoom, antialiasing |
| Colors | Colors of the views |

They are stored in `editor.ini` and `user.ini` next to the program (see above).

## Mouse and keys

3D view

| | |
|---|---|
| Middle button | Rotate |
| Shift + middle | Pan |
| Ctrl + middle, wheel | Zoom |
| Right button | Rotate (can be turned off in Settings > View) |
| Arrow keys, A / D | Move left / right |
| W / S, + / - | Move forward / back |
| E / Q | Move up / down |

Tools

| Key | |
|---|---|
| N | Add nodes |
| V | Add beams (single) |
| B | Add beams (chain) |
| M / S / R | Move / scale / rotate |
| D | Duplicate |
| E | Extrude |
| W | Rectangle selection (Shift: add to the selection) |
| X / Y / Z | Lock the axis while moving, scaling, rotating |
| Ctrl | Steps while moving (Settings > Editing) |
| G | Snap to grid |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+A | Select all |
| Ctrl+S | Save project |
| Ctrl+T | Test in Rigs of Rods |

## Limits

- The physics test follows the RoR rules for nodes, beams, shocks and
  wheels; engine, brakes, aerodynamics and collisions between parts are not
  simulated.
- Some sections have no table yet (texcoords, forvert, guisettings,
  customdashboardinputs, scripts, assetpacks, ...). They stay in the file
  unchanged.
- The old `.beamproj` projects are no longer supported from version 0.38 on.

## License

MIT, see `LICENSE` (© 2014 BeamNG, © 2026 Speciesx).
