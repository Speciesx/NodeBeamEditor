NodeBeam Editor
===============

A 3D editor for the node/beam structures of **Rigs of Rods** vehicles
(.truck .car .airplane .boat .load .trailer .train .fixed) and, optionally,
BeamNG JBEAM files.

- Up to version 0.37: original editor by RORMasa – https://github.com/RORMasa/NodeBeamEditor
- From version 0.38: continued by Speciesx – https://github.com/Speciesx/NodeBeamEditor

Status: 0.38 in development (branch `dev-0.38`).

## Building

The editor is a Qt project (`source/BNEditor.pro`). It builds with
**Qt 6** (6.8 LTS recommended) and still with Qt 5.15.
Whatever the platform, the result goes to the `Build` folder next to `source`:
`Build/release` or `Build/debug` holds the program, `Build/obj` the
intermediate files. `Build` is not part of the repository.

### Windows (Visual Studio 2022)

Needed: Visual Studio 2022 with "Desktop development with C++" and Qt for
MSVC 64 bit, installed with the Qt Online Installer:
- Qt 6: "MSVC 2022 64-bit" (for example `C:\Qt\6.8.3\msvc2022_64`)
- or Qt 5.15: "MSVC 2019 64-bit" (for example `C:\Qt\5.15.2\msvc2019_64`)

Optionally the Qt VS Tools extension. Below `<Qt>` stands for that folder.

1. Open "Developer PowerShell for VS 2022" (or load the environment in a
   normal PowerShell:
   `& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64`).
2. Create the Visual Studio project from the Qt project:
   ```powershell
   cd <repo>\source
   <Qt>\bin\qmake.exe -tp vc BNEditor.pro
   ```
3. Open `source\BNEditor.sln`. Only with Qt 5.15: it writes the toolset of
   VS 2019 (v142); right click the solution > "Retarget solution" > v143
   (again whenever qmake creates the project anew).
4. Build "Release". The program is `Build\release\BNEditor.exe`.
5. Copy the Qt libraries next to it once.
   Qt 6:
   ```powershell
   <Qt>\bin\windeployqt.exe --release --no-opengl-sw --no-system-d3d-compiler --no-translations <repo>\Build\release\BNEditor.exe
   ```
   Needed are `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6OpenGL`,
   `Qt6OpenGLWidgets` and the folders `platforms` (`qwindows.dll`, the
   program does not start without it), `imageformats` (JPG, TGA, ... for
   blueprints) and `styles`.
   Qt 5.15:
   ```powershell
   <Qt>\bin\windeployqt.exe --release --no-angle --no-opengl-sw --no-svg --no-translations <repo>\Build\release\BNEditor.exe
   ```
   (`Qt5Core`, `Qt5Gui`, `Qt5Widgets`, `Qt5OpenGL` and the same folders.)
   - `--no-opengl-sw` leaves out `opengl32sw.dll` (about 20 MB, software
     OpenGL for PCs without a graphics driver): the editor needs a working
     OpenGL driver anyway.
   - `--no-system-d3d-compiler` (Qt 6) leaves out `D3Dcompiler_47.dll`, and
     `--no-angle` (Qt 5) `libEGL.dll`, `libGLESv2.dll` and
     `D3Dcompiler_47.dll`: the editor draws with desktop OpenGL, not Direct3D.
   - `--no-svg` (Qt 5) leaves out `Qt5Svg.dll`: the editor uses no SVG.

When switching between Qt 5 and Qt 6, delete `Build` (and the old Qt DLLs
next to the program) first.

Without Visual Studio's project: in the developer shell
`qmake ..\source\BNEditor.pro` and `nmake release` (or `jom`) in an empty
folder work as well.

### Linux

Needed: a C++ compiler, make, Qt 6 (base, OpenGL, OpenGL widgets) or Qt 5
(core, gui, widgets, opengl) and the OpenGL/GLU development files.

* Debian / Ubuntu, Qt 6: `sudo apt install build-essential qt6-base-dev libqt6opengl6-dev libgl-dev libglu1-mesa-dev`
* Debian / Ubuntu, Qt 5: `sudo apt install build-essential qtbase5-dev qt5-qmake libqt5opengl5-dev libglu1-mesa-dev`
* Arch / CachyOS: `sudo pacman -S base-devel qt6-base glu` (Qt 5: `qt5-base`)
* Fedora: `sudo dnf install gcc-c++ make qt6-qtbase-devel mesa-libGLU-devel` (Qt 5: `qt5-qtbase-devel`)

Then:
```sh
cd <repo>
mkdir -p tmp-build && cd tmp-build
qmake6 ../source/BNEditor.pro     # Qt 5: qmake (or qmake-qt5)
make -j$(nproc)
../Build/release/BNEditor
```

### Data next to the program

The editor keeps its settings in two files next to the program (made on the
first start):
- `editor.ini`: how the editor works and looks (RoR/BeamNG mode, colors,
  display options). It can be passed on with the editor.
- `user.ini`: what is yours: author name, game and mesh folders, recently
  opened files, last used folders. Leave it out when you pass the editor on. The folders `jbeam` and `html` are read from the program's
folder as well, `lua` (in the repository) and `arguments` from the folder the
program is started in: copy them into `Build/release` and start it there when
you need them.

## Features

### Rigs of Rods files
- Opens a vehicle with everything in it and saves it back: only what you
  changed is written, everything else of the file (comments, sections the
  editor does not know) stays as it was.
- Shows nodes, beams, the skin (cab, submesh) with textures, wheels of all
  types, meshes (props, flexbodies, OGRE .mesh, also from .zip), wings,
  propellers, turbojets, screwprops, flares, cameras, cinecams and the
  centre of gravity.
- Start page with recently opened files; drag and drop of files.

### Tabs
| Tab | What it is for |
|---|---|
| Vehicle | Name, globals, author, node defaults, options |
| Structure | Nodes and beams: select, add, delete, move, scale, rotate; RoR beam options (i, r, s with break limit) and `set_beam_defaults` blocks |
| Wheels | wheels, wheels2, meshwheels(2), flexbodywheels, axles with differential modes |
| Drivetrain | Engine, engoption, torque curve, brakes, TC/ABS, cruise control |
| Hydraulics | Shocks, hydros, commands |
| Aircraft / Boat | Wings, propellers, turbojets, fusedrag / screwprops, buoyant skin |
| Hooks & Ropes, Lights & Sounds, Cameras, Meshes | The other RoR sections as tables with picking in 3D |
| Section | Cut the vehicle like in Creo View, measure the cut |
| Blueprints | One picture per side, size and position by value or by hand |
| Physics | Drop test with the RoR rules: rest position, shock travel, beam stress, wheel loads |
| Checks | Warnings and errors of the vehicle; a click lights up the node or beam |
| Display | What the 3D view shows |

### Working
- 3D view with "rotate about" the vehicle or a picked point, views
  (front, back, left, right, top, bottom, isometric), construction planes
  X/Y/Z with symmetry and work plane.
- Orthographic and quad views.
- Undo / redo.
- Projects (`.rorproj`): the vehicle together with blueprints, sections,
  planes and reference model. Construction aids never go into the vehicle file.
- Test in Rigs of Rods (Ctrl+T): saves and starts the game with the vehicle.
- Import of Wavefront OBJ (nodes/beams or as reference model).

### BeamNG mode
Chosen in Settings > General (vehicle type). Then the JBEAM tools of the
original editor are shown: JBEAM text editor, beam groups and arguments,
hubwheels, Lua scripts, export to BeamNG.

## Settings

Settings (Edit > Settings) has the pages General, Rigs of Rods, BeamNG,
Editing, Saving, View and Colors. They are stored in `editor.ini` and
`user.ini` next to the program (see above).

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

## License

MIT, see `LICENSE` (© 2014 BeamNG, © 2026 Speciesx).
