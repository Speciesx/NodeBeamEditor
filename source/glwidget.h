/****************************************************************************
**
** Copyright (C) 2013 Digia Plc and/or its subsidiary(-ies).
** Contact: http://www.qt-project.org/legal
**
** This file is part of the examples of the Qt Toolkit.
**
** $QT_BEGIN_LICENSE:BSD$
** You may use this file under the terms of the BSD license as follows:
**
** "Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions are
** met:
**   * Redistributions of source code must retain the above copyright
**     notice, this list of conditions and the following disclaimer.
**   * Redistributions in binary form must reproduce the above copyright
**     notice, this list of conditions and the following disclaimer in
**     the documentation and/or other materials provided with the
**     distribution.
**   * Neither the name of Digia Plc and its Subsidiary(-ies) nor the names
**     of its contributors may be used to endorse or promote products derived
**     from this software without specific prior written permission.
**
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
** "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
** LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
** A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
** OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
** OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."
**
** $QT_END_LICENSE$
**
****************************************************************************/

#pragma once

#include "GLView.h"
#include <QOpenGLFramebufferObject>
#include <QOpenGLExtraFunctions>
#include <QOpenGLContext>
#include "NodeBeam.h"
#include "WorkPlanes.h"
#include <QString>
#include <QVector4D>

#include <QOpenGLShaderProgram>
#include <QOpenGLFunctions>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLBuffer>

class GLWidgetOrtho;

class GLWidget : public GLView, protected QOpenGLFunctions
{
    Q_OBJECT

public:
    explicit GLWidget(QWidget *parent = nullptr);
    ~GLWidget();
    QSize minimumSizeHint() const;
    QSize sizeHint() const;

    bool RotationMode = false;
    bool AddingNodes = false;
    int AddingBeamsSingle = 0;
    int AddingBeamsCont = 0;
    int AddingWheels = 0;

    bool NodePicking = false;
    bool TrianglePicking = false;
    bool ShowArrows = false;
    bool BeamSuggestion = false;

    float ZoomFactor = 0;
    int PickedNode1 = 0;

    int BeamNode1 = 0;
    int BeamNode2 = 0;
    QString TextOverlay;
    int CurrentBeamGroup = 0;

    bool ShowNodeNumbers = false;
    bool ShowNodeNumbers1 = false; //Shows actual ID's, for RoR

    bool DrawTris = false;

    int MovingNodes = 0;
    int ScalingNodes = 0;
    int RotatingNodes = 0;

    bool PrintPickedNodeName = false;

    double pii = 0;

    QVector <float >backgroundcolor;
    QVector <float> gridcolor;

    float ViewOffsetX = 0;
    float ViewOffsetY = 0;
    float ViewOffsetZ = 0;

    /* 3D edit system */
    int Moving3D_Mode = 0; //0:none, 1:x, 2:y, 3:z
    bool Moving3D_ModeX = false;
    bool Moving3D_ModeY = false;
    bool Moving3D_ModeZ = false;
    float DegreeToRadiansRatio = 0;

    int Rotating3D_Mode = 0; //0:none, 1:x, 2:y, 3:z
    bool Rotating3D_ModeX = false;
    bool Rotating3D_ModeY = false;
    bool Rotating3D_ModeZ = false;

    int Scaling3D_Mode = 0;
    bool Scaling3D_ModeX = false;
    bool Scaling3D_ModeY = false;
    bool Scaling3D_ModeZ = false;

    //Calculate raytrace vector for 3D rectangle selection
    QVector4D RayTraceVector(int MouseX, int MouseY);
    QVector4D campos;
    QVector4D unitvec;
    int RectSelect = 0; //0 = RectSelect off, 1 = Waiting for user to draw a rect, 2 = Draw a rect
    QPoint RectSelect_start;
    QPoint RectSelect_end;
    QVector4D RectSel_1;
    QVector4D RectSel_2;
    QVector4D RectSel_3;
    QVector4D RectSel_4;
    bool Select_AddToSelection = false;
    bool ManipulateByStep = false;

    //New system to add any JBEAM content type that depends of nodes
    int AddingJbeam = 0;
    int AddingJbeam_id = 0;
    QVector <int> AddingJbeam_pickednoes;

    bool AddingJbeam_Enable(QString keyword);
    void AddingJbeam_Disable();
    void DisableNodePicker();
    void EnableNodePicker();

    int HighlightNode = 0;
    int HighlightBeam = 0;

    /* Pointer selection: click a node or a beam (Shift = add, Ctrl = toggle) */
    bool PointerSelect = false;
    bool PickAt(const QPoint &pos, int &node, int &beam, int &kind, int &index);
    //RoR element under the mouse (kind see RoRElementKind)
    bool PreferRoRElements = false; //picking RoR elements first (e.g. wheels for axles)
    float GridSize = 0.25f;            //fine grid in meters (Nodes tab: Grid size)
    SectionState *Sections = nullptr;
    struct RoRPhysicsSim *Physics = nullptr;  //physics test (tab "Physics"), shared
    void DrawPhysics();                       //the simulated vehicle, ground, ghost
    void DrawPhysicsOverlay();                //shock gauges, legend, travel graph
    float PhysicsGrabDepth = 0.0f;            //hand: screen depth of the grabbed node
    QPoint PhysicsRightPress;                 //right click without dragging = component menu
    bool PhysicsGrabAt(const QPoint &pos);    //hand: grab the nearest simulated node
    QVector3D PhysicsUnproject(const QPoint &pos, float depth);  //section views (tab "Section"), shared
    void SectionClip(bool on);         //clip planes of the sections on/off
    void DrawSections();               //plane, cut points, cap, ghost, handle
    void DrawSection2D();              //small 2D view of the active section
    bool SectionHandle(QPointF &base, QPointF &tip);   //handle on screen
    float HandleLength();              //length of the section handle
    QVector3D ViewDirection();         //direction the camera looks (scene axes)
    int SectionDragging = 0;
    //tab "Blueprints": dragging the selected picture
    int PrintDrag = 0;                 //1 in the plane, 2 along the axis, 3 size, 4 rotate
    QPoint PrintDragStart;
    PlaneBlueprint PrintDragFrom;
    QVector3D PrintDragHit;
    bool PrintRay(const QPoint &pos, const PlaneBlueprint &bp, int slot, QVector3D &hit);
    bool PrintPress(QMouseEvent *event);
    void PrintMove(QMouseEvent *event);
    void DrawPrintHandles();
    void DrawSupportBeams();           //RoR support beams ("s"): dashed, limit of the selected ones
    void DrawPhysicsHighlight();       //physics: the beam/shock clicked in the result list
    bool SectionClipOn = false;
    float SectionDragOffset = 0.0f;
    QPoint SectionDragStart;
    int HighlightKind = 0;
    int HighlightIndex = -1;

    float MeshOpacity = 0;
    bool LoadRefMesh(QString filename);

    /* Construction planes X/Y/Z and the rotation centre (shared, MainWindow) */
    WorkPlaneState *Planes = nullptr;
    int OverlayTop = 10;                     //top of the 2D section window (below the view bar)
    int PlaneAt(const QPoint &pos);          //visible plane under the mouse (-1: none)
    void ResetView();                        //isometric view (like Creo), centred, zoom 1 - as after loading
    enum { IsoTilt = 4884, IsoHeading = 5040 }; //305.26 and 315 degrees in 1/16 degree
    void SetViewDirection(int tilt, int heading);
    void FitView();                          //centre and zoom so the whole vehicle is seen (keeps the direction)   //fixed view (front, top, ...): angles in 1/16 degree, centred, zoom kept
    bool ProjectionDirty = false;            //zoom changed: projection before the next drawing

public slots:
    void setXRotation(int angle);
    void setYRotation(int angle);
    void setZRotation(int angle);
    void setDRotation(int angle);
    void setZoom();
    void setNBPointer(NodeBeam *NBPointer1);



signals:
    void xRotationChanged(int angle);
    void yRotationChanged(int angle);
    void zRotationChanged(int angle);
    void NodeBeamUpdated();
    void JBEAM_AddBeamO();
    void CinecamRectSelected(int index); //rect select caught a cinecam
    void RectSelectionDone();            //rect select finished: all views show the new selection
    void PhysicsGrabbed();                 //hand grabbed a node (simulation should run)
    void PhysicsNodePicked(int index);     //node of the simulation clicked (crane)
    void PhysicsContextMenu(int index, QPoint global); //right click: grey out / hide (index -1: nothing hit)
    void JBEAM_AddArrayItem(int ListType_id);
    void PrintNodePicked(int node_id);
    void Picked3D(int node, int beam, int kind, int index, int mode); //mode 0 = replace, 1 = add, 2 = toggle
    void SectionChanged();             //a section was moved with the handle
    void BlueprintChanged(bool done);  //a blueprint was dragged (done: mouse released)
    void BlueprintPicked(int slot);    //click on another blueprint in the tab "Blueprints"
    void BlueprintCalibrated(QVector3D a, QVector3D b);   //two points for "2 points" scale
    void ElementActivated(int kind, int index); //double click on a RoR element
    void ElementMoved(int kind, int index);     //a RoR element was moved with the move arrows
    void PlaneContextMenu(int axis, QPoint global); //right click on a construction plane

protected:
    void draw();
    void drawpicking();
    void drawpicking_triangle();
    void RenderTextInScene(bool names);
    void initializeGL();
    void paintGL();
    void resizeGL(int width, int height);
    void ApplyProjection();                  //viewport and perspective (device pixels)
    void BaseState();                        //OpenGL state at the start of a frame
    QOpenGLFramebufferObject *PickBuffer = nullptr;   //colour picking with antialiasing
    QOpenGLFramebufferObject *DepthBuffer = nullptr;  //depth under the mouse with antialiasing
    void mousePressEvent(QMouseEvent *event);
    void mouseMoveEvent(QMouseEvent *event);
    void mouseReleaseEvent(QMouseEvent *event);
    void mouseDoubleClickEvent(QMouseEvent *event);
    void wheelEvent(QWheelEvent * event);
    void keyPressEvent(QKeyEvent * event);
    void keyReleaseEvent(QKeyEvent * event);
    void DrawSphere(int segments, int diameter);


private:

    int xRot = 0;
    int yRot = 0;
    int zRot = 0;
    int dRot = 0;
    int xWidth = 0;
    int yHeight = 0;
    QPoint lastPos;
    QColor qtGreen;
    QColor qtPurple;
    QColor qtGrey;

    NodeBeam *NBPointer = nullptr;
    //GLWidgetOrtho *glView1;

    void MovingNodes_CalculateMove(QMouseEvent *event);
    float movement_x = 0;
    float movement_y = 0;
    QPoint RotationStartScreen;
    QPoint RotationCenterScreen;
    QPoint ScaleStartScreen;
    QPoint ScalingCenterScreen;

    void DrawAxisArrows();
    void DrawWheel(float radius, float width, int rays);
    void Draw3DCursor();
    void renderText3D(double x, double y, double z, const QString &str, const QFont &font);
    void DrawRoRVisuals();
    void BindRoRTexture(const RoRMaterialTexture &t, float alpha);
    void UnbindRoRTexture();
    GLboolean RoRTextureWasOn = GL_FALSE;
    /* Textures uploaded by this view (image cache key -> GL id). Each image
       is uploaded once; freed when the vehicle's textures change. */
    QHash<qint64, GLuint> RoRTexIds;
    quint32 RoRTexGen = 0;
    void FreeRoRTextures();
    /* construction planes, rotation centre */
    void DrawWorkPlanes();
    void DrawRotatePivot();
    bool PlaneRect(int axis, QVector3D &lo, QVector3D &hi);   //extent of a plane (vehicle + margin)
    QVector3D UnprojectAt(const QPoint &pos, float ndcDepth);
    void PickRotatePivot(const QPoint &pos);
    void RotateViewBy(int dz, int dd);                       //rotate, keeping the pivot in place
    QVector3D RotatePivot;
    bool RotatePivotValid = false, RotatePivotShow = false;
    QPoint RightPressPos;
    void Draw3DCursor_Scale();
    void DrawSlimCursor(bool rotate);   //scale/rotate cursor drawn thin like move
    void Draw3DCursor_Rotate();
    void Draw3DCursor_Picking(int Mode); //Mode 0 = move, 1 = scale, 2 = rotate
    void DrawRectSelect();
    void GetViewMatrices(QMatrix4x4 * ModelviewMatrix, QMatrix4x4 * ProjectionMatrix);
    bool ProjectToScreen(const QVector3D &p, QPointF &screen, float &depth);

    /* Dragging the move arrows along one axis (Creo style) */
    int MoveAxis = 0;                     //0 = none, 1 = X, 2 = Y, 3 = Z
    QVector3D MoveStartCenter;
    float MoveStartParam = 0;
    float MoveDelta = 0;
    QVector <QVector3D> MoveStartPos;
    QPoint MouseNow;
    bool CursorPickingPass = false;
    QVector<QPair<int, QVector3D>> MoveCinecams; //cinecams moved with the arrows, start positions
    QPoint PressPos;
    bool AxisParamAt(const QPoint &pos, int axis, float &param);
    int MoveElementKind = 0;          //RoR element moved instead of nodes (cinecam)
    int MoveElementIndex = -1;
    QVector3D GizmoCenter() const;

    /* Pick geometry of the RoR elements: points and segments */
    struct RoRPickPrim { int kind; int index; QVector3D a, b; bool point; };
    QVector <RoRPickPrim> RoRPickables;
    void BuildRoRPickables();
    void DrawRoRHighlights();
    static QVector3D AxisVector(int axis);

    //Mesh loading
    void LoadDae();
    bool LoadObj(QString filename, QVector <float> &vertices);

    //Buffer object for model
    QOpenGLBuffer mesh;

    //Reference mesh
    QOpenGLShaderProgram * ShaderProgram = nullptr;
    QMatrix4x4 m_projectionmatrix, m_worldmatrix, m_viewmatrix, m_camera;
    int m_projectionmatrixloc = 0, m_normalMatrixLoc = 0, m_lightPosLoc = 0, m_mvmatrixloc = 0, m_opacityloc = 0;

    QOpenGLVertexArrayObject VAO;
    QOpenGLBuffer buffer;
    int verts_size = 0;

};


