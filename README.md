NodeBeam Editor
==============

NodeBeam Editor is a simple utility for building and editing BeamNG and Rigs of Rods nodebeam structures. The editor is still at very early stage of development.

## Building

The editor is a Qt 5 project (`source/BNEditor.pro`, Qt 5.15 recommended).
Whatever the platform, the result goes to the `Build` folder next to `source`:
`Build/release` or `Build/debug` holds the program, `Build/obj` the
intermediate files. `Build` is not part of the repository.

### Windows (Visual Studio 2022)

Needed: Visual Studio 2022 with "Desktop development with C++" and Qt 5.15
for MSVC 2019 64 bit (for example `C:\Qt\5.15.2\msvc2019_64`), optionally the
Qt VS Tools extension.

1. Open "Developer PowerShell for VS 2022" (or load the environment in a
   normal PowerShell:
   `& "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64`).
2. Create the Visual Studio project from the Qt project:
   ```powershell
   cd <repo>\source
   C:\Qt\5.15.2\msvc2019_64\bin\qmake.exe -tp vc BNEditor.pro
   ```
3. Open `source\BNEditor.sln`. Qt 5.15.2 writes the toolset of VS 2019
   (v142): right click the solution > "Retarget solution" > v143.
   (Needed again whenever qmake creates the project anew.)
4. Build "Release". The program is `Build\release\BNEditor.exe`.
5. Copy the Qt libraries next to it once:
   ```powershell
   C:\Qt\5.15.2\msvc2019_64\bin\windeployqt.exe --release --no-angle --no-opengl-sw --no-svg --no-translations <repo>\Build\release\BNEditor.exe
   ```
   Needed are `Qt5Core`, `Qt5Gui`, `Qt5Widgets`, `Qt5OpenGL` and the folders
   `platforms` (`qwindows.dll`, the program does not start without it),
   `imageformats` (JPG, TGA, ... for blueprints) and `styles`.
   - `--no-angle` leaves out `libEGL.dll`, `libGLESv2.dll` and
     `D3Dcompiler_47.dll`: the editor draws with desktop OpenGL, which ANGLE
     (OpenGL ES on DirectX) cannot do.
   - `--no-svg` leaves out `Qt5Svg.dll`: the editor uses no SVG.
   - `--no-opengl-sw` leaves out `opengl32sw.dll` (about 20 MB, software
     OpenGL for PCs without a graphics driver): the editor needs a working
     OpenGL driver anyway.

Without Visual Studio's project: in the developer shell
`qmake ..\source\BNEditor.pro` and `nmake release` (or `jom`) in an empty
folder work as well.

### Linux

Needed: a C++ compiler, make, Qt 5 (core, gui, widgets, opengl) and GLU.

* Debian / Ubuntu: `sudo apt install build-essential qtbase5-dev qt5-qmake libqt5opengl5-dev libglu1-mesa-dev`
* Arch / CachyOS: `sudo pacman -S base-devel qt5-base glu`
* Fedora: `sudo dnf install gcc-c++ make qt5-qtbase-devel mesa-libGLU-devel`

Then:
```sh
cd <repo>
mkdir -p tmp-build && cd tmp-build
qmake ../source/BNEditor.pro      # on some systems: qmake-qt5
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

##Current features
Currently it is possible to add nodes and beams, organize them in groups and define beam arguments. User can set blueprints to orthographic views. 

For easy testing, it is possible to specify preselected map and vehicle in editor settings and launch the game from the Test button.

###Importing nodes and beams is suppored from:
* BeamNG
* Rigs of Rods
* Wavefront OBJ

###Export is supported to
* BeamNG
* Rigs of Rods

##Future plans
* Improve the basic tools to make the editor more user friendly
* Improve Rigs of Rods import / export
* Add support to LUA scripting
* Add support for hydros and wheels
* Add tool to measure angle and distance
* Engine calculator, visually show torque and power curve.
* Beam organizer
* Generator/Calculator for RoR tracks node beam structure

##Bugs
* Hubwheels don't work properly yet and cannot be exported or deleted inside editor once added
* Rigs of rods import has trouble with set_node_defaults
* Rigs of rods importer does not import nodes2
* When selecting a lot of nodes, the treeview can be extremely slow obviously because of a Qt bug

##What it can be used for
* Making of a node beam structure
* Adding nodes and beams in a 3D editor
* Moving, scaling, rotating, extruding and duplicating nodes in a 3D editor
* Viewing of existing node beam structure
* Input values manually in JBEAM format and visualize the node beam structure
* Porting nodes and beams between Rigs of Rods and BeamNG
* Converting nodes and beams from 3D program into BeamNG, trough the OBJ format which nearly every 3D program supports

##What it cannot be used for
* Placing meshes/3D models on the nodebeam structure
* Importing DAE
* Adding wheels
* Adding hydros

##Shortcut keys
3D view movement
* Numpad 4 Move left
* Numpad 6 Move right
* Numpad 8 Move forward
* Numpad 2 Move backwards
* Numpad 7 Move up
* Numpad 1 Move down

Tools
* N  Add nodes
* B  Add beams continuously
* V  Add beams single
* M  Move
* R  Rotate
* S  Scale
* D  Duplicate
* E  Extrude
* W  Rectangle selection
* Shift Add to rectangle selection
* X, Y, Z lock axis when moving, rotating or scaling by mouse