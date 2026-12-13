#ifndef EDITORPREFS_H
#define EDITORPREFS_H

/* Settings of the editor that the views and the file writer use (Settings
   dialog, stored in editor.ini; loaded by LoadEditorPrefs in settings.cpp) */
struct EditorPrefs
{
    //Editing
    int UndoSteps = 100;
    float MoveStep = 0.1f;            //m, moving with Ctrl
    bool ConfirmDelete = true;        //ask before deleting more than one node/beam
    //Saving
    int AutosaveMinutes = 0;          //project, 0: off
    int BackupCount = 1;              //file.truck.bak ... before overwriting, 0: none
    int NodeDecimals = 4;             //new nodes in the vehicle file
    int LineEndings = 0;              //0 as in the file, 1 Windows (CRLF), 2 Unix (LF)
    bool EditorComments = true;       //";added nodes (NodeBeam Editor)" ...
    //View
    bool RightRotates = true;         //right button rotates as well as the middle one
    bool ZoomInvert = false;
    float ZoomSpeed = 1.0f;
    bool FitView = true;              //whole vehicle on load and Isometric
    int Antialiasing = 0;             //samples of the 3D view (after a restart)
    int TextureMax = 0;               //px, 0: as large as the graphics card allows
};

inline EditorPrefs &Prefs() { static EditorPrefs p; return p; }

#endif // EDITORPREFS_H
