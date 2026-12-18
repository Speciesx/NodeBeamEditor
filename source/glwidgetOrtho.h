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
#include <QVector3D>
#include "NodeBeam.h"
#include "glwidget.h"

class GLWidgetOrtho : public GLView
{
    Q_OBJECT

public:
    WorkPlaneState *Planes = nullptr;   //construction planes (symmetric add, work plane)
    void AddViewNode();                 //add the node clicked in the view (and its mirror image)
    bool PointerSelect = false;   //Select tool: click picks a node or beam
    /* World axes of the screen directions (horizontal, vertical) of this view */
    void ViewAxes(QVector3D &horizontal, QVector3D &vertical);
    GLWidgetOrtho(QWidget *parent = nullptr);
    void ApplyProjection();   //viewport and projection (device pixels)
    void BaseState();         //OpenGL state at the start of a frame
    ~GLWidgetOrtho();
    QSize minimumSizeHint() const;
    QSize sizeHint() const;
    int WidgetID = 0; //unique id for each widget

    bool AddingNodes = false;
    double ViewHeight = 0; //in meters
    int MovingNodes = 0;
    int ScalingNodes = 0;
    int RotatingNodes = 0;
    bool SnapToGrid = false;
    bool RectSelect = false;
    float GridSize = 0;
    float Zcoordinate = 0;
    bool ShowArrows = false;

    enum viewmodes {VIEW_TOP, VIEW_RIGHT, VIEW_LEFT, VIEW_BACK, VIEW_FRONT, VIEW_BOTTOM};
    int CurrentViewMode = 0;

    int CurrentNodeGroup = 0;

    void LoadBlueprint(QString fileName);

    //Blueprints
    int textureid = 0;  //id indicating the current view/image in use
    float blueprint_scale[6] = {}; //scale factors
    QVector <QString> blueprint_file; //filenames
    float blueprint_offX[6] = {};
    float blueprint_offY[6] = {};
    float blueprint_opa[6] = {}; //Opacity of blueprint 0 - 1.0

    double pii = 0;

    QVector <float >backgroundcolor;
    QVector <float> gridcolor;

    //Measuring distance
    bool MeasuringDistance = false;
    bool SetScaleByDistance = false;
    QVector3D distance_1;
    QVector3D distance_2;

    void resizeGL(int width, int height);

    //Very simple ui, menu open / close
    bool DrawUI_MenuOpen = false;

public slots:
    void setNBPointer(NodeBeam *NBPointer1);
    void setViewTop();
    void setViewBottom();
    void setViewFront();
    void setViewBack();
    void setViewRight();
    void setViewLeft();

signals:
    void NodeBeamUpdated();
    void SelectionUpdated();
    void CinecamRectSelected(int index); //rect select caught a cinecam
    void RectSelectionDone();            //rect select finished: all views show the new selection
    void JBEAM_AddNodeO();
    void JBEAM_UpdateO();
    void AdjustBlueprint(int WidgetID);
    void Picked2D(int node, int beam, int mode); //Select tool: mode 0 = replace, 1 = add, 2 = toggle
    void Activated(int WidgetID);                //clicked: the view the Align tools use


protected:
    void draw();
    void initializeGL();
    void paintGL();
    void mousePressEvent(QMouseEvent *event);
    void mouseMoveEvent(QMouseEvent *event);
    void mouseReleaseEvent(QMouseEvent *event);
    void wheelEvent(QWheelEvent *event);

private:

    /* View rotation and sizes*/
    int xRot = 0;
    int yRot = 0;
    int zRot = 0;
    int xWidth = 0;
    int yHeight = 0; //in pixels

    /* View offset in for panning the view */
    float ViewOffsetX = 0;
    float ViewOffsetY = 0;
    float ViewOffsetZ = 0;

    double mouseRollPos = 0;
    QPoint lastPos; //Last mouse position before current position
    QColor qtGreen;
    QColor qtPurple;
    QColor qtGrey;

    NodeBeam *NBPointer = nullptr;
    //GLWidget *glView1;

    /* Rectangle selection tool */
    bool GotFirstOne = false;
    float Rx0 = 0;
    float Ry0 = 0;
    float Rz0 = 0;
    float Rx1 = 0;
    float Ry1 = 0;
    float Rz1 = 0;
    void DrawRect();

    /* Moving nodes */
    void MovingNodes_CalculateMove(QMouseEvent *event);
    float movement_x = 0;
    float movement_y = 0;
    //Snap to grid
    bool gridstep = false;
    float movement_x_calc = 0;
    float movement_y_calc = 0;

    /* Scaling tool */
    QVector <float> StartDistanceFromOrigin;
    QVector <float> OriginalLocationsX;
    QVector <float> OriginalLocationsY;
    QVector <float> OriginalLocationsZ;

    /* Screen axises */
    float * XPointer1 = nullptr;
    float * YPointer1 = nullptr;
    float * ZPointer1 = nullptr;

    //Actual axises are these
    float ** XPointer2 = nullptr;
    float ** YPointer2 = nullptr;
    float ** ZPointer2 = nullptr;

    //For different view directions, need to inverse the screencoordinates for tools sometimes
    bool inverse_X = false;
    bool inverse_Y = false;

    /* Overlay text */
    QString TextOverlay;

    float ScreenXtoSceneX(float ScreenX);

    /*Arrows indicating the axises*/
    void DrawAxisArrows();
    void DrawWheel(float radius, float width, int rays);

    /* Very simple UI - draw buttons */
    void DrawUI();
    void DrawUI_Button(QString text, int ButtonLocX, int ButtonLocY, float ScaleFactor, float width, bool drawbg);
    int ButtonWidth = 0;
    int ButtonHeight = 0;

    /* Blueprint functions */
    GLuint texture[6] = {}; //Storage for blueprint images
    void DrawBlueprint(); //drawing function
    float blueprint_h[6] = {}; //height in pixels
    float blueprint_w[6] = {}; //width in pixels
    QVector <QVector3D> blueprint_viewrot;



};


