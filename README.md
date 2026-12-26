NodeBeam Editor
===============

A 3D editor for the node/beam structures of **Rigs of Rods** vehicles
(.truck .car .airplane .boat .load .trailer .train .fixed) and, optionally,
BeamNG JBEAM files.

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
| Hooks & Ropes, Lights & Sounds, Cameras, Meshes | The other RoR sections as tables with picking in 3D; Meshes also has the movement of the props (add_animation), which can be tried out in 3D |
| Section | Cut the vehicle like in Creo View, measure the cut |
| Blueprints | One picture per side, size and position by value or by hand |
| Physics | Drop test with the RoR rules: rest position, shock travel, beam stress, wheel loads |
| Checks | Warnings and errors of the vehicle; a click lights up the node or beam, a double click opens the whole message |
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
