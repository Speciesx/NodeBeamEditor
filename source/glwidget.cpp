#include <QtWidgets>
#include <QtOpenGL>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QFontMetrics>
#include <QHash>

#include <math.h>

#include "glwidget.h"
#include "EditorPrefs.h"
#include "RoRPhysics.h"
#include <QHash>
#include "NodeBeam.h"

/* glColor from the editor colors (Settings > UI) */
static inline void EdGlColor(const char *key, float alpha = -1.0f)
{
    const QColor c = EdColor(key);
    glColor4f(c.redF(), c.greenF(), c.blueF(), alpha < 0.0f ? c.alphaF() : alpha);
}



#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE  0x809D
#endif

/* SHADERS */
//For 3D mesh
static const char *vertexShaderSource =
        "attribute vec4 vertex;\n"
        "attribute vec3 normal;\n"
        "varying vec3 vert;\n"
        "varying vec3 vertNormal;\n"
        "uniform mat4 projMatrix;\n"
        "uniform mat4 mvMatrix;\n"
        "uniform mat3 normalMatrix;\n"
        "void main() {\n"
        "   vert = vertex.xyz;\n"
        "   vertNormal = normalMatrix * normal;\n"
        "   gl_Position = projMatrix * mvMatrix * vertex;\n"
        "}\n";

static const char *fragmentShaderSource =
    "varying highp vec3 vert;\n"
    "varying highp vec3 vertNormal;\n"
    "uniform highp vec3 lightPos;\n"
    "uniform float opacity;\n"
    "void main() {\n"
    "   highp vec3 L = normalize(lightPos - vert);\n"
    "   highp float NL = max(dot(normalize(vertNormal), L), 0.0);\n"
    "   highp vec3 color = vec3(0.4, 0.4, 0.4);\n"
    "   highp vec3 col = clamp(color * 0.2 + color * 0.8 * NL, 0.0, 1.0);\n"
    "   gl_FragColor = vec4(col, opacity);\n"
    "}\n";

GLWidget::GLWidget(QWidget *parent)
    : GLView(parent)
{
    SetSamples(Prefs().Antialiasing);   //Settings > View (after a restart)
    /* Isometric standard view like Creo: 35.26 degrees over the horizon,
       45 degrees from the front; the front of a RoR vehicle (-Y) points to the
       lower left, the side to the lower right */
    dRot = IsoTilt;
    zRot = IsoHeading;
    yRot = dRot*(zRot/5760);
    xRot = dRot*(1-(zRot/5760));
    NodePicking = 0;
    PickedNode1=9999;
    AddingBeamsSingle=0;
    AddingBeamsCont=0;
    AddingJbeam = -1;
    AddingWheels=0;
    CurrentBeamGroup=0;
    ZoomFactor = 1.0;
    ShowNodeNumbers = 0;
    ShowNodeNumbers1 = 0;
    BeamSuggestion = 0;
    PrintPickedNodeName = 0;

    qtGreen = QColor::fromCmykF(0.40f, 0.0, 1.0, 0.0);
    qtPurple = QColor::fromCmykF(0.39f, 0.39f, 0.0, 0.0);
    qtGrey = QColor::fromCmykF(0.25, 0.25, 0.25, 0.0);
    RotationMode = true;

    TextOverlay = "";

    setAutoFillBackground(false);
    setMouseTracking(true);

    ShowArrows = 1;
    DrawTris = 1;

    pii = 2*qAsin(1);

    backgroundcolor.resize(4);
    backgroundcolor[0] = 0.15f;
    backgroundcolor[1] = 0.15f;
    backgroundcolor[2] = 0.15f;
    backgroundcolor[3] = 0.15f;
    gridcolor.resize(4);
    gridcolor[3] = 1.0;
    MeshOpacity = 0.8f;

    //View offset in begin
    ViewOffsetX = 0;
    ViewOffsetY = 0;
    ViewOffsetZ = 0;

    //3D Edit system
    Moving3D_ModeX = 0;
    Moving3D_ModeY = 0;
    Moving3D_ModeZ = 0;
    Rotating3D_ModeX = 0;
    Scaling3D_ModeX = 0;
    Scaling3D_ModeY = 0;
    Scaling3D_ModeZ = 0;
    Rotating3D_ModeY = 0;
    Rotating3D_ModeZ = 0;
    DegreeToRadiansRatio = (2*pii)/360; //One degree is this many radians
    RectSelect = 0;
    Select_AddToSelection=0;
    PointerSelect = 0;
    HighlightBeam = -1;
    MoveAxis = 0;
    MoveStartParam = 0.0f;
    MoveDelta = 0.0f;
    CursorPickingPass = 0;

    MovingNodes=0;
    ScalingNodes=0;
    RotatingNodes=0;

    TrianglePicking=0;


}

GLWidget::~GLWidget()
{
    if(isValid())
    {
        makeCurrent();
        if(!RoRTexIds.isEmpty()) FreeRoRTextures();
        delete PickBuffer;
        delete DepthBuffer;
        PickBuffer = DepthBuffer = nullptr;
    }
    VAO.release();
    VAO.destroy();
}

QSize GLWidget::minimumSizeHint() const
{
    return QSize(50, 50);
}

QSize GLWidget::sizeHint() const
{
    return QSize(600, 600);
}

static void qNormalizeAngle(int &angle)
{
    while (angle < 0)
        angle += 360 * 16;
    while (angle > 360 * 16)
        angle -= 360 * 16;
}

void GLWidget::setXRotation(int angle)
{
    qNormalizeAngle(angle);
    if (angle != xRot) {
        xRot = angle;
        emit xRotationChanged(angle);
        updateGL();
    }
}

void GLWidget::setYRotation(int angle)
{
    qNormalizeAngle(angle);
    if (angle != yRot) {
        yRot = angle;
        emit yRotationChanged(angle);
        updateGL();
    }
}

void GLWidget::setZRotation(int angle)
{
    qNormalizeAngle(angle);
    if (angle != zRot) {
        zRot = angle;
        emit zRotationChanged(angle);
        updateGL();
    }
}

void GLWidget::setDRotation(int angle)
{
    qNormalizeAngle(angle);
    if (angle != dRot)
    {
        dRot = angle;

        //yRot = dRot*(zRot/5760);
        xRot = dRot*(1-(zRot/5760));
        //qDebug() << "kamera rotaatio " << xRot << ", " << yRot;
        updateGL();
    }
}

void GLWidget::draw()
{
    const GLfloat first_pos[4] = {0.0f, 0.0f, 50.0f, 0.0f};
    const GLfloat first_dir[4] = {0.0f, 0.0f, -1.0f, 0.0f};
    const GLfloat second_pos[4] = {0.0f, 0.0f, -50.0f, 0.0f};
    const GLfloat second_dir[4] = {0.0f, 0.0f, 1.0f, 0.0f};

    glLightfv(GL_LIGHT0, GL_POSITION, first_pos);
    glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, first_dir);
    glLightfv(GL_LIGHT1, GL_POSITION, second_pos);
    glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, second_dir);

    /* Physics test: the simulated vehicle on its own ground instead of the
       editor grid (z = 0) and geometry - one grid only */
    if(Physics && Physics->Shown && Physics->Valid) { DrawPhysics(); DrawPhysicsHighlight(); return; }

    double x_min = -10 - 0.5;
    double x_max = 10 + 0.5;
    double y_min = -10 - 0.5;
    double y_max = 10 + 0.5;

    glLineWidth(1);
    glColor4f(gridcolor[0],gridcolor[1],gridcolor[2],gridcolor[3]);
  //  qDebug() << gridcolor[0] << ", " << gridcolor[1] << ", " << gridcolor[2];
    glBegin(GL_LINES);

    for (int i = -10; i <= 10; i++) {
        if (i != 0) {
            glVertex3d(x_min, (double)i, 0.0);
            glVertex3d(x_max, (double)i, 0.0);
        }
    }
    for (int i = -10; i <= 10; i++) {
        if (i != 0) {
            glVertex3d((double)i, y_min, 0.0);
            glVertex3d((double)i, y_max, 0.0);
        }
    }

    glEnd();

    //fine grid (Grid size)
    if(GridSize > 0.001f && GridSize < 0.999f)
    {
        const int fine = int(10.0f/GridSize);
        glEnable(GL_BLEND);
        glColor4f(gridcolor[0], gridcolor[1], gridcolor[2], 0.35f*gridcolor[3]);
        glBegin(GL_LINES);
        for(int i=-fine; i<=fine; i++)
        {
            const double c = GridSize*i;
            if(qAbs(c - qRound(c)) < 1e-4) continue; //the 1 m lines are drawn already
            glVertex3d(x_min, c, 0.0); glVertex3d(x_max, c, 0.0);
            glVertex3d(c, y_min, 0.0); glVertex3d(c, y_max, 0.0);
        }
        glEnd();
    }

    glColor3f(0,1,0);
    glLineWidth(1);
    glBegin(GL_LINES);
    glVertex3d(0, y_min, 0);
    glVertex3d(0, y_max, 0);
    glColor3f(1,0,0);
    glVertex3d(x_min, 0, 0);
    glVertex3d(x_max, 0, 0);
    glColor3f(0,0,1);
    glVertex3d(0, 0, x_min);
    glVertex3d(0, 0, x_max);
    glEnd();

    /* Drawing nodes */
    const QColor cNode = EdColor("node"), cActive = EdColor("node_active"), cHover = EdColor("hover");
    glPointSize(10);
    glBegin(GL_POINTS);
    int i3 = 0;
    for(int i2=0; i2<NBPointer->NodeGroups.size();i2++)
    {
        if(NBPointer->NodeGroups.at(i2).draw)
        {
            for(int i=0; i<NBPointer->NodeGroups.at(i2).NodeAmount; i++)
            {

                    if(NBPointer->Nodes.at(i3).GlobalID == NBPointer->ActiveNode) glColor4f(cActive.redF(), cActive.greenF(), cActive.blueF(), cActive.alphaF());
                    else if(NBPointer->Nodes.at(i3).GlobalID == HighlightNode) glColor4f(cHover.redF(), cHover.greenF(), cHover.blueF(), cHover.alphaF());
                    else glColor4f(cNode.redF(), cNode.greenF(), cNode.blueF(), cNode.alphaF());

                    glVertex3f(NBPointer->Nodes.at(i3).locX, NBPointer->Nodes.at(i3).locY, NBPointer->Nodes.at(i3).locZ);

                i3++;
            }
        }
    }
    EdGlColor("node_selected");
    glEnd();
    glPointSize(15);
    glBegin(GL_POINTS);
    for(int i2=0; i2<NBPointer->SelectedNodes.size();i2++)
    {
        i3 = NBPointer->SelectedNodes.at(i2);
        glVertex3f(NBPointer->Nodes.at(i3).locX, NBPointer->Nodes.at(i3).locY, NBPointer->Nodes.at(i3).locZ);
    }
    glColor4f(0.4f,0.4f,0.4f,1.0f);
    glEnd();

    for(int i2=0; i2<NBPointer->ListTypes.size();i2++)
    {
        //Draw triangles
        if((NBPointer->ListTypes.at(i2).drawtype == 3) && DrawTris)
        {
            glEnable(GL_DEPTH_TEST);
            glBegin(GL_TRIANGLES);
            glColor3f(0.0, 1.0, 0.0);

            for(int i=0; i<NBPointer->ListTypes.at(i2).contaier.size();i++)
            {
                int nodeid = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(0));
                int nodeid1 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(1));
                int nodeid2 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(2));
                glVertex3f(NBPointer->Nodes.at(nodeid).locX,NBPointer->Nodes.at(nodeid).locY,NBPointer->Nodes.at(nodeid).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid1).locX,NBPointer->Nodes.at(nodeid1).locY,NBPointer->Nodes.at(nodeid1).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid2).locX,NBPointer->Nodes.at(nodeid2).locY,NBPointer->Nodes.at(nodeid2).locZ);
            }

            glColor3f(1.0, 0.0, 0.0);

            for(int i=0; i<NBPointer->ListTypes.at(i2).contaier.size();i++)
            {
                int nodeid = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(0));
                int nodeid1 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(1));
                int nodeid2 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(2));
                glVertex3f(NBPointer->Nodes.at(nodeid).locX,NBPointer->Nodes.at(nodeid).locY,NBPointer->Nodes.at(nodeid).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid2).locX,NBPointer->Nodes.at(nodeid2).locY,NBPointer->Nodes.at(nodeid2).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid1).locX,NBPointer->Nodes.at(nodeid1).locY,NBPointer->Nodes.at(nodeid1).locZ);
            }

            glEnd();
        }
        else if(NBPointer->ListTypes.at(i2).drawtype == 1)
        {
            glLineWidth(2);
            glBegin(GL_LINES);
            glColor3f(1.0, 0.0, 0.0);
            for(int i=0; i<NBPointer->ListTypes.at(i2).contaier.size();i++)
            {
                int nodeid = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(0));
                int nodeid1 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(1));
                glVertex3f(NBPointer->Nodes.at(nodeid).locX,NBPointer->Nodes.at(nodeid).locY,NBPointer->Nodes.at(nodeid).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid1).locX,NBPointer->Nodes.at(nodeid1).locY,NBPointer->Nodes.at(nodeid1).locZ);
            }
            glEnd();
        }
    }


    /* Drawing the imported Rigs of Rods elements: skin, wheels, wings,
       propellers, mesh markers, flares (see the RoR display options) */
    DrawRoRVisuals();

    /* Drawing beams */
    const QColor cBeam = EdColor("beam");
    glColor4f(cBeam.redF(), cBeam.greenF(), cBeam.blueF(), cBeam.alphaF());
    glLineWidth(2);
    glBegin(GL_LINES);
    i3=0;
    int NodeAmount = NBPointer->Nodes.size();

    for(int i2=0;i2<NBPointer->BeamGroups.size();i2++)
    {

        for(int i=0; i<NBPointer->BeamGroups[i2].BeamAmount; i++)
        {

            if(NBPointer->BeamGroups[i2].draw)
            {
                if(NBPointer->Beams[i3].draw)
                {
                    if(i3 == NBPointer->ActiveBeam)
                    {
                        glEnd();
                        glColor4f(0.6f,0.4f,0.0f,1.0f);
                        glLineWidth(4);
                        glBegin(GL_LINES);


                        int Bnode1 = NBPointer->Beams[i3].Node1GlobalID;
                        int Bnode2 = NBPointer->Beams[i3].Node2GlobalID;
                        if((Bnode1<NodeAmount) && (Bnode2<NodeAmount))
                        {
                            //qDebug()<<"Rendering beams 7 .... " << Bnode1 << ", " << Bnode2;
                            glVertex3f(NBPointer->Nodes[Bnode1].locX, NBPointer->Nodes[Bnode1].locY, NBPointer->Nodes[Bnode1].locZ);
                            glVertex3f(NBPointer->Nodes[Bnode2].locX, NBPointer->Nodes[Bnode2].locY, NBPointer->Nodes[Bnode2].locZ);
                            //qDebug()<<"Rendering beams 8 .... ";
                        }
                        glEnd();
                        glLineWidth(2);
                        glBegin(GL_LINES);

                    }
                    else
                    {
                        if(NBPointer->Beams[i3].HasBeamDefs)
                        {
                            float beamred = NBPointer->BeamDefaults[NBPointer->Beams[i3].BeamDefsID].RGB_Color[0]/255.0f;
                            float beamgre = NBPointer->BeamDefaults[NBPointer->Beams[i3].BeamDefsID].RGB_Color[1]/255.0f;
                            float beamblu = NBPointer->BeamDefaults[NBPointer->Beams[i3].BeamDefsID].RGB_Color[2]/255.0f;
                            glColor4f(beamred,beamgre,beamblu,1.0f);
                        }
                        else
                        {
                            glColor4f(cBeam.redF(), cBeam.greenF(), cBeam.blueF(), cBeam.alphaF());
                        }


                        int Bnode1 = NBPointer->Beams[i3].Node1GlobalID;
                        int Bnode2 = NBPointer->Beams[i3].Node2GlobalID;
                        if((Bnode1<NodeAmount) && (Bnode2<NodeAmount))
                        {
                            //qDebug()<<"Rendering beams 7 .... " << Bnode1 << ", " << Bnode2;
                            glVertex3f(NBPointer->Nodes[Bnode1].locX, NBPointer->Nodes[Bnode1].locY, NBPointer->Nodes[Bnode1].locZ);
                            glVertex3f(NBPointer->Nodes[Bnode2].locX, NBPointer->Nodes[Bnode2].locY, NBPointer->Nodes[Bnode2].locZ);
                            //qDebug()<<"Rendering beams 8 .... ";
                        }


                    }
                }
            }

            i3++;
        }


    }
    glEnd();

    /* Selected beams (orange) and the beam under the mouse (yellow) */
    if(!NBPointer->SelectedBeams.isEmpty() || HighlightBeam >= 0)
    {
        glLineWidth(4);
        glBegin(GL_LINES);
        for(int k=-1; k<NBPointer->SelectedBeams.size(); k++)
        {
            int b = k < 0 ? HighlightBeam : NBPointer->SelectedBeams.at(k);
            if(b < 0 || b >= NBPointer->Beams.size()) continue;
            if(k < 0) EdGlColor("hover");
            else EdGlColor("selected");
            int Bnode1 = NBPointer->Beams[b].Node1GlobalID;
            int Bnode2 = NBPointer->Beams[b].Node2GlobalID;
            if(Bnode1 < 0 || Bnode2 < 0 || Bnode1 >= NodeAmount || Bnode2 >= NodeAmount) continue;
            glVertex3f(NBPointer->Nodes[Bnode1].locX, NBPointer->Nodes[Bnode1].locY, NBPointer->Nodes[Bnode1].locZ);
            glVertex3f(NBPointer->Nodes[Bnode2].locX, NBPointer->Nodes[Bnode2].locY, NBPointer->Nodes[Bnode2].locZ);
        }
        glEnd();
        glLineWidth(2);
    }
    glLineWidth(5);
    glBegin(GL_LINES);
    //Suggesting beam to be placed, when node detected
    if((AddingBeamsSingle==2) || (AddingBeamsCont==2) || (BeamSuggestion))
    {
        if((BeamNode1 != PickedNode1) && (PickedNode1!=9999))
        {
            glColor4f(1.0f,0.0f,0.0f,1.0f);
            int Bnode1 = BeamNode1;
            int Bnode2 = PickedNode1;
            glVertex3f(NBPointer->Nodes[Bnode1].locX, NBPointer->Nodes[Bnode1].locY, NBPointer->Nodes[Bnode1].locZ);
            glVertex3f(NBPointer->Nodes[Bnode2].locX, NBPointer->Nodes[Bnode2].locY, NBPointer->Nodes[Bnode2].locZ);
        }
    }
    glEnd();
    glLineWidth(2);

    /* Drawing hubwheels */
    for(int i=0; i<NBPointer->Hubwheels.size(); i++)
    {
        NBPointer->CalcHubWheelRotation(i);
        glPushMatrix();
        glTranslatef(NBPointer->Nodes[NBPointer->Hubwheels[i].node1id].locX,NBPointer->Nodes[NBPointer->Hubwheels[i].node1id].locY,NBPointer->Nodes[NBPointer->Hubwheels[i].node1id].locZ);
        glPushMatrix();
        glRotatef(NBPointer->Hubwheels[i].RotationX, 1, 0, 0);
        glRotatef(NBPointer->Hubwheels[i].RotationY, 0, 1, 0);
        glRotatef(NBPointer->Hubwheels[i].RotationZ, 0, 0, 1);
        DrawWheel(NBPointer->Hubwheels[i].radius, NBPointer->Hubwheels[i].width, 16);
        glPopMatrix();
        glPopMatrix();

    }

}

void GLWidget::drawpicking()
{
    //Color picking system, every node is rendered in the buffer
    //with unique color. The buffer is not drawn on widget.
    //When mouse is clicked, the color is checked.
    //Only green and blue colors are used, allows max node amount of 65025.

    //glDisable(GL_DITHER);
    //Nodes
    // Turn off lighting
    glDisable(GL_LIGHTING);

    // Turn off antialiasing
    glDisable (GL_BLEND);
    glDisable(GL_MULTISAMPLE);

    // Turn off texturing
    glDisable(GL_TEXTURE_2D);


    PickedNode1=9999;
    glPointSize(20);
    glBegin(GL_POINTS);

    int i3 = 0;
    for(int i2=0; i2<NBPointer->NodeGroups.size();i2++)
    {
        for(int i=0; i<NBPointer->NodeGroups[i2].NodeAmount; i++)
        {
            if(NBPointer->NodeGroups[i2].draw)
            {
                glColor3f(0,NBPointer->Nodes[i3].green/255.0f,NBPointer->Nodes[i3].blue/255.0f);

                glVertex3f(NBPointer->Nodes[i3].locX, NBPointer->Nodes[i3].locY, NBPointer->Nodes[i3].locZ);
            }
            i3++;
        }
    }
    glEnd();

    GLubyte pixel[3];
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT,viewport);
    glEnable(GL_LIGHTING);
    //glReadPixels(cursorX,viewport[3]-cursorY,1,1,GL_RGB,GL_UNSIGNED_BYTE,(void *)pixel);
    // Mouse position is logical, the framebuffer is in device pixels (High-DPI)
    glReadPixels(qRound(lastPos.x()*devicePixelRatioF()), viewport[3]-qRound(lastPos.y()*devicePixelRatioF()), 1, 1, GL_RGB, GL_UNSIGNED_BYTE, (void *) pixel);
    qDebug() << pixel[0] << ", " << pixel[1] << "," << pixel[2];

    for(int i = 0; i < NBPointer->Nodes.size(); i++)
    {
        if(NBPointer->Nodes[i].blue/255.0f == pixel[2]/255.0f)
        {
            if(NBPointer->Nodes[i].green/255.0f == pixel[1]/255.0f)
            {
                PickedNode1 = NBPointer->Nodes[i].GlobalID;
                qDebug() << "Found node number: " << PickedNode1;
                HighlightNode = PickedNode1;
                break;
            }
        }
    }



    // Turn on antialiasing
    glEnable (GL_BLEND);
    glEnable(GL_MULTISAMPLE);

    // Turn on texturing
    glEnable(GL_TEXTURE_2D);

}

void GLWidget::drawpicking_triangle()
{
    glDisable(GL_LIGHTING);
    glDisable (GL_BLEND);
    glDisable(GL_MULTISAMPLE);
    glDisable(GL_TEXTURE_2D);

    for(int i2=0; i2<NBPointer->ListTypes.size();i2++)
    {
        //Draw triangles
        if((NBPointer->ListTypes.at(i2).drawtype == 3) && DrawTris)
        {
            glEnable(GL_DEPTH_TEST);
            glBegin(GL_TRIANGLES);

            float conv = 1.0f/255.0f;

            for(int i=0; i<NBPointer->ListTypes.at(i2).contaier.size();++i)
            {
                //Draw each triangle with unique color
                int red = (i & 0x0000ff);
                int green = (i & 0x00ff00) >> 8;
                //qDebug() << "varit ovat " << red << ", " << green;
                glColor3f(conv*red, conv*green, conv*i2);

                int nodeid = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(0));
                int nodeid1 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(1));
                int nodeid2 = NBPointer->ListTypes.at(i2).contaier.at(i).at(NBPointer->ListTypes.at(i2).draworder.at(2));

                glVertex3f(NBPointer->Nodes.at(nodeid).locX,NBPointer->Nodes.at(nodeid).locY,NBPointer->Nodes.at(nodeid).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid1).locX,NBPointer->Nodes.at(nodeid1).locY,NBPointer->Nodes.at(nodeid1).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid2).locX,NBPointer->Nodes.at(nodeid2).locY,NBPointer->Nodes.at(nodeid2).locZ);

                glVertex3f(NBPointer->Nodes.at(nodeid).locX,NBPointer->Nodes.at(nodeid).locY,NBPointer->Nodes.at(nodeid).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid2).locX,NBPointer->Nodes.at(nodeid2).locY,NBPointer->Nodes.at(nodeid2).locZ);
                glVertex3f(NBPointer->Nodes.at(nodeid1).locX,NBPointer->Nodes.at(nodeid1).locY,NBPointer->Nodes.at(nodeid1).locZ);
            }
            glEnd();
        }
    }


    GLubyte pixel[3];
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT,viewport);

    //glReadPixels(cursorX,viewport[3]-cursorY,1,1,GL_RGB,GL_UNSIGNED_BYTE,(void *)pixel);
    // Mouse position is logical, the framebuffer is in device pixels (High-DPI)
    glReadPixels(qRound(lastPos.x()*devicePixelRatioF()), viewport[3]-qRound(lastPos.y()*devicePixelRatioF()), 1, 1, GL_RGB, GL_UNSIGNED_BYTE, (void *) pixel);
    //qDebug() << pixel[0] << ", " << pixel[1] << "," << pixel[2];

    if(pixel[2]<NBPointer->ListTypes.size())
    {
        int green = pixel[1];
        green = green << 8;
        int color = green + pixel[0];

        if(color<NBPointer->ListTypes.at(pixel[2]).contaier.size())
        {
            qDebug() << "Selection is " << color;
        }

    }

    glEnable(GL_LIGHTING);
    glEnable (GL_BLEND);
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_TEXTURE_2D);

}

/* Rendering node names next of nodes */
void GLWidget::RenderTextInScene(bool names)
{

    if(names)
    {
        glColor4f(1.0f,1.0f,0.0f,1.0f);
        int i3 = 0;
        for(int i2=0; i2<NBPointer->NodeGroups.size();i2++)
        {
            for(int i=0; i<NBPointer->NodeGroups[i2].NodeAmount; i++)
            {
                if(NBPointer->NodeGroups[i2].draw)
                {
                    QPainter painter(this);
                    //painter.setRenderHint(QPainter::Antialiasing);
                    if(NBPointer->Nodes[i3].GlobalID == NBPointer->ActiveNode);
                    else;

                    renderText3D(NBPointer->Nodes[i3].locX, NBPointer->Nodes[i3].locY+0.02f, NBPointer->Nodes[i3].locZ, NBPointer->Nodes[i3].NodeName, QFont( "times", 10, QFont::Normal, 0 ));
                    painter.end();
                }
                i3++;
            }
        }
    }
    else
    {
        glColor4f(1.0f,1.0f,0.0f,1.0f);
        int i3 = 0;
        for(int i2=0; i2<NBPointer->NodeGroups.size();i2++)
        {
            for(int i=0; i<NBPointer->NodeGroups[i2].NodeAmount; i++)
            {
                if(NBPointer->NodeGroups[i2].draw)
                {
                    QPainter painter(this);
                    //painter.setRenderHint(QPainter::Antialiasing);
                    if(NBPointer->Nodes[i3].GlobalID == NBPointer->ActiveNode);
                    else;

                    renderText3D(NBPointer->Nodes[i3].locX, NBPointer->Nodes[i3].locY+0.02f, NBPointer->Nodes[i3].locZ, QString::number(NBPointer->Nodes[i3].GlobalID), QFont( "times", 10, QFont::Normal, 0 ));
                    painter.end();
                }
                i3++;
            }
        }
    }
}

/* Draw arrows for X, Y and Z axis */
void GLWidget::DrawAxisArrows()
{

    glBegin(GL_TRIANGLES);
    glColor3f(1.0, 0.0, 0.0);
    //X-Arrow
    glVertex3f(0.9f, -0.05f, 0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.9f, 0.05f, 0.05f);

    glVertex3f(0.9f, 0.05f, -0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.9f, -0.05f, -0.05f);

    glVertex3f(0.9f, -0.05f, -0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.9f, -0.05f, 0.05f);

    glVertex3f(0.9f, 0.05f, 0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.9f, 0.05f, -0.05f);

    glVertex3f(0.9f, 0.05f, 0.05f);
    glVertex3f(0.9f, 0.05f, -0.05f);
    glVertex3f(0.9f, -0.05f, 0.05f);
    glVertex3f(0.9f, -0.05f, 0.05f);
    glVertex3f(0.9f, 0.05f, -0.05f);
    glVertex3f(0.9f, -0.05f, -0.05f);
    glEnd();

    //Tall arrow
    glBegin(GL_TRIANGLES);
    glColor3f(1.0, 0.0, 0.0);
    glVertex3f(0.1f, -0.05f, 0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.1f, 0.05f, 0.05f);

    glVertex3f(0.1f, 0.05f, -0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.1f, -0.05f, -0.05f);

    glVertex3f(0.1f, -0.05f, -0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.1f, -0.05f, 0.05f);

    glVertex3f(0.1f, 0.05f, 0.05f);
    glVertex3f(1, 0, 0);
    glVertex3f(0.1f, 0.05f, -0.05f);

    glVertex3f(0.1f, 0.05f, 0.05f);
    glVertex3f(0.1f, 0.05f, -0.05f);
    glVertex3f(0.1f, -0.05f, 0.05f);
    glVertex3f(0.1f, -0.05f, 0.05f);
    glVertex3f(0.1f, 0.05f, -0.05f);
    glVertex3f(0.1f, -0.05f, -0.05f);

    glEnd();
    //Y-Arrow

    glBegin(GL_TRIANGLES);
    glColor3f(0.0, 1.0, 0.0);

    glVertex3f(0.05f, 0.9f, 0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(-0.05f, 0.9f, 0.05f);

    glVertex3f(-0.05f, 0.9f, -0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(0.05f,0.9f,  -0.05f);

    glVertex3f(-0.05f,0.9f,  0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(-0.05f, 0.9f, -0.05f);

    glVertex3f(0.05f, 0.9f, -0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(0.05f, 0.9f, 0.05f);

    glVertex3f(-0.05f, 0.9f, 0.05f);
    glVertex3f(0.05f, 0.9f, -0.05f);
    glVertex3f(0.05f, 0.9f, 0.05f);
    glVertex3f(-0.05f, 0.9f, -0.05f);
    glVertex3f(0.05f, 0.9f, -0.05f);
    glVertex3f(-0.05f, 0.9f, 0.05f);

    glEnd();

    //Tall arrow
    glBegin(GL_TRIANGLES);
    glColor3f(0.0, 1.0, 0.0);

    glVertex3f(0.05f, 0.1f, 0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(-0.05f, 0.1f, 0.05f);

    glVertex3f(-0.05f, 0.1f, -0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(0.05f,0.1f,  -0.05f);

    glVertex3f(-0.05f,0.1f,  0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(-0.05f, 0.1f, -0.05f);

    glVertex3f(0.05f, 0.1f, -0.05f);
    glVertex3f(0, 1, 0);
    glVertex3f(0.05f, 0.1f, 0.05f);

    glVertex3f(-0.05f, 0.1f, 0.05f);
    glVertex3f(0.05f, 0.1f, -0.05f);
    glVertex3f(0.05f, 0.1f, 0.05f);
    glVertex3f(-0.05f, 0.1f, -0.05f);
    glVertex3f(0.05f, 0.1f, -0.05f);
    glVertex3f(-0.05f, 0.1f, 0.05f);

    glEnd();

    //Z Arrow
    glBegin(GL_TRIANGLES);
    glColor3f(0.0, 0.0, 1.0);

    glVertex3f(-0.05f, 0.05f, 0.9f);
    glVertex3f(0, 0, 1);
    glVertex3f(0.05f, 0.05f, 0.9f);

    glVertex3f(0.05f, -0.05f, 0.9f);
    glVertex3f(0, 0, 1);
    glVertex3f(-0.05f, -0.05f, 0.9f);

    glVertex3f(-0.05f, -0.05f, 0.9f);
    glVertex3f(0, 0, 1);
    glVertex3f(-0.05f, 0.05f, 0.9f);

    glVertex3f(0.05f, 0.05f, 0.9f);
    glVertex3f(0, 0, 1);
    glVertex3f(0.05f, -0.05f, 0.9f);

    glVertex3f(0.05f, -0.05f, 0.9f);
    glVertex3f(-0.05f, 0.05f, 0.9f);
    glVertex3f(0.05f, 0.05f, 0.9f);
    glVertex3f(-0.05f, -0.05f, 0.9f);
    glVertex3f(-0.05f, 0.05f, 0.9f);
    glVertex3f(0.05f, -0.05f, 0.9f);

    glEnd();

    //Tall arrow
    glBegin(GL_TRIANGLES);
    glColor3f(0.0, 0.0, 1.0);

    glVertex3f(-0.05f, 0.05f, 0.1f);
    glVertex3f(0, 0, 1);
    glVertex3f(0.05f, 0.05f, 0.1f);

    glVertex3f(0.05f, -0.05f, 0.1f);
    glVertex3f(0, 0, 1);
    glVertex3f(-0.05f, -0.05f, 0.1f);

    glVertex3f(-0.05f, -0.05f, 0.1f);
    glVertex3f(0, 0, 1);
    glVertex3f(-0.05f, 0.05f, 0.1f);

    glVertex3f(0.05f, 0.05f, 0.1f);
    glVertex3f(0, 0, 1);
    glVertex3f(0.05f, -0.05f, 0.1f);

    glVertex3f(0.05f, -0.05f, 0.1f);
    glVertex3f(-0.05f, 0.05f, 0.1f);
    glVertex3f(0.05f, 0.05f, 0.1f);
    glVertex3f(-0.05f, -0.05f, 0.1f);
    glVertex3f(-0.05f, 0.05f, 0.1f);
    glVertex3f(0.05f, -0.05f, 0.1f);
    glEnd();

}

void GLWidget::initializeGL()
{
    initializeOpenGLFunctions();

    ShaderProgram = new QOpenGLShaderProgram;
    ShaderProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShaderSource);
    ShaderProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentShaderSource);
    ShaderProgram->bindAttributeLocation("vertex",0);
    ShaderProgram->bindAttributeLocation("normal",1);
    ShaderProgram->link();

    ShaderProgram->bind();
    m_projectionmatrixloc = ShaderProgram->uniformLocation("projMatrix");
    m_normalMatrixLoc = ShaderProgram->uniformLocation("normalMatrix");
    m_lightPosLoc = ShaderProgram->uniformLocation("lightPos");
    m_mvmatrixloc = ShaderProgram->uniformLocation("mvMatrix");
    m_opacityloc = ShaderProgram->uniformLocation("opacity"); //For opacity adjustment of the model

    // Light position is fixed.
    ShaderProgram->setUniformValue(m_lightPosLoc, QVector3D(0, 0, 50));

    ShaderProgram->release();

    verts_size = 0;

    BaseState();
}

/* The OpenGL state the drawing starts from (every frame: the texts are drawn
   with QPainter, which changes it) */
void GLWidget::BaseState()
{
    BeginFrame();
    glClearColor(backgroundcolor[0], backgroundcolor[1], backgroundcolor[2], backgroundcolor[3]);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_COLOR_MATERIAL);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    static GLfloat lightPosition[4] = { 0.5, 5.0, 7.0, 1.0 };
    glLightfv(GL_LIGHT0, GL_POSITION, lightPosition);
}

void GLWidget::paintGL()
{
    BaseState();
    ProjectionDirty = false;
    ApplyProjection();
    /* Set background color */
    glClearColor(backgroundcolor.at(0), backgroundcolor.at(1), backgroundcolor.at(2), backgroundcolor.at(3));

    /* Render picking colors in buffer and check what should be picked */
    if(NodePicking || TrianglePicking || (MovingNodes > 0) || (ScalingNodes > 0) || (RotatingNodes > 0))
    {
        //antialiasing: the view's buffer blends the colours and cannot be read; pick in a plain one
        const bool ownBuffer = BufferSamples() > 0;
        if(ownBuffer)
        {
            const QSize size(qMax(1, qRound(width()*devicePixelRatioF())), qMax(1, qRound(height()*devicePixelRatioF())));
            if(!PickBuffer || PickBuffer->size() != size)
            {
                delete PickBuffer;
                PickBuffer = new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil);
            }
            PickBuffer->bind();
        }
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        glTranslatef(0.0, 0.0, -10.0f*ZoomFactor);
        glRotatef(xRot / 16.0, 1.0, 0.0, 0.0);
        glRotatef(zRot / 16.0, 0.0, 0.0, 1.0);
        //glRotatef(yRot / 16.0, 0.0, 1.0, 0.0);
        glTranslatef(ViewOffsetX, ViewOffsetY, ViewOffsetZ); //Move 3D view around
        SectionClip(NodePicking || TrianglePicking);
        if(NodePicking) drawpicking(); //Draw nodes in buffer, each with individual color
        else if(TrianglePicking) drawpicking_triangle();
        else if(MovingNodes >0) Draw3DCursor_Picking(0); //Draw move 3D cursor in buffer and check
        else if(ScalingNodes >0) Draw3DCursor_Picking(1); //Draw scale 3D cursor in buffer and check
        else if(RotatingNodes > 0) Draw3DCursor_Picking(2); //Draw rotate 3D cursor in buffer and check
        SectionClip(false);
        if(ownBuffer) glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    }

    /* Render the actual scene itself */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glLoadIdentity();
    glTranslatef(0.0, 0.0, -10.0f*ZoomFactor); //Camera distance follows the zoom
    glRotatef(xRot / 16.0, 1.0, 0.0, 0.0); //Rotate 3D view
    glRotatef(zRot / 16.0, 0.0, 0.0, 1.0);
    //glRotatef(yRot / 16.0, 0.0, 1.0, 0.0);
    glTranslatef(ViewOffsetX, ViewOffsetY, ViewOffsetZ); //Move 3D view around
    glEnable(GL_MULTISAMPLE);
    SectionClip(true);
    WorkPlane::DrawBlueprints(this, Planes, true, false);   //pictures behind the vehicle
    draw(); //draw nodes, beams, wheels, lines
    SectionClip(false);
    WorkPlane::DrawBlueprints(this, Planes, true, true);    //or over it
    DrawSections();
    DrawPrintHandles();
    DrawSupportBeams();
    DrawWorkPlanes();

    //Adjust the world matrix for 3D reference mesh
    m_worldmatrix.setToIdentity();
    m_worldmatrix.translate(0,0,-10.0f*ZoomFactor);
    m_worldmatrix.rotate(xRot / 16.0f, 1, 0, 0);
    m_worldmatrix.rotate(zRot / 16.0f, 0, 0, 1);
    m_worldmatrix.translate(ViewOffsetX, ViewOffsetY, ViewOffsetZ);

    //Bind shaderprogram and vertexarray object, draw the model
    ShaderProgram->bind();
    ShaderProgram->setUniformValue(m_projectionmatrixloc, m_projectionmatrix);
    ShaderProgram->setUniformValue(m_mvmatrixloc, m_camera * m_worldmatrix);
    ShaderProgram->setUniformValue(m_opacityloc, MeshOpacity);
    QMatrix3x3 normalMatrix = m_worldmatrix.normalMatrix();
    ShaderProgram->setUniformValue(m_normalMatrixLoc, normalMatrix);

    VAO.bind();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, verts_size); //draw reference mesh
    VAO.release();

    ShaderProgram->release();

    glDisable(GL_DEPTH_TEST);

    //Draw node names, numbers, cursors
    if(MovingNodes > 0) Draw3DCursor();
    else if(ScalingNodes > 0) Draw3DCursor_Scale();
    else if(RotatingNodes > 0) Draw3DCursor_Rotate();
    else if(ShowArrows); //DrawAxisArrows();
    glColor3f(0.6f, 0.6f, 0.6f);  //Set text color
    renderText(10, yHeight-20, TextOverlay, QFont( "Arial", 14, QFont::Bold, 0 ) );

    if(MoveAxis > 0)
    {
        const char *names[] = {"", "X", "Y", "Z"};
        QString t = QString("%1 %2%3 m").arg(QString(QChar(0x0394)) + names[MoveAxis])
                    .arg(MoveDelta >= 0.0f ? "+" : "").arg(MoveDelta, 0, 'f', 3);
        const QFont font("Arial", 11, QFont::Bold);
        const int tw = QFontMetrics(font).horizontalAdvance(t);
        int tx = MouseNow.x() + 18;
        if(tx + tw > xWidth - 4) tx = MouseNow.x() - 18 - tw; //keep it inside the view
        int ty = qBound(16, MouseNow.y() + 6, yHeight - 6);
        glColor3f(1.0f, 0.95f, 0.4f);
        renderText(tx, ty, t, font);
    }

    if(ShowNodeNumbers) RenderTextInScene(1);
    else if(ShowNodeNumbers1) RenderTextInScene(0);
    if(RectSelect > 1) DrawRectSelect();
    DrawSection2D();
    if(Physics && Physics->Shown && Physics->Valid) DrawPhysicsOverlay();
    FlushText();   //renderText of this frame
}

/* Draw text at a 3D position.
   Projects the point and uses the 2D renderText, which works in logical
   pixels: right with any display scaling (150%). */
void GLWidget::renderText3D(double x, double y, double z, const QString &str, const QFont &font)
{
    GLdouble model[16], proj[16];
    GLint view[4];
    glGetDoublev(GL_MODELVIEW_MATRIX, model);
    glGetDoublev(GL_PROJECTION_MATRIX, proj);
    glGetIntegerv(GL_VIEWPORT, view);

    // OpenGL matrices are column-major, QMatrix4x4(const float*) is row-major
    float m[16], p[16];
    for(int i=0; i<16; i++) { m[i] = float(model[i]); p[i] = float(proj[i]); }
    QVector4D clip = QMatrix4x4(p).transposed() * QMatrix4x4(m).transposed() * QVector4D(float(x), float(y), float(z), 1.0f);
    if(clip.w() <= 0.0f) return; // behind the camera

    const qreal dpr = devicePixelRatioF();
    const double win_x = view[0] + (clip.x()/clip.w() + 1.0) * 0.5 * view[2];
    const double win_y = view[1] + (clip.y()/clip.w() + 1.0) * 0.5 * view[3];
    renderText(qRound(win_x / dpr), qRound(height() - win_y / dpr), str, font);
}

/* ---------- Rigs of Rods display helpers ---------- */

static inline void RoRVertex(const QVector3D &p) { glVertex3f(p.x(), p.y(), p.z()); }

/* Two unit vectors perpendicular to axis and to each other */
static void RoRBasis(const QVector3D &axis, QVector3D &u, QVector3D &v)
{
    QVector3D a = axis.normalized();
    QVector3D helper = (qAbs(a.z()) < 0.9f) ? QVector3D(0,0,1) : QVector3D(1,0,0);
    u = QVector3D::crossProduct(a, helper).normalized();
    v = QVector3D::crossProduct(a, u).normalized();
}

static void RoRCircle(const QVector3D &center, const QVector3D &axis, float radius, int segments, GLenum mode)
{
    QVector3D u, v;
    RoRBasis(axis, u, v);
    glBegin(mode);
    if(mode == GL_TRIANGLE_FAN) RoRVertex(center);
    for(int i=0; i<=segments; i++)
    {
        float a = 2.0f*3.14159265f*i/segments;
        RoRVertex(center + (u*qCos(a) + v*qSin(a))*radius);
    }
    glEnd();
}

/* Ring between two circles (tread of a wheel, jet nacelle) */
static void RoRTube(const QVector3D &c1, float r1, const QVector3D &c2, float r2, int segments)
{
    QVector3D u, v;
    RoRBasis(c2-c1, u, v);
    glBegin(GL_QUAD_STRIP);
    for(int i=0; i<=segments; i++)
    {
        float a = 2.0f*3.14159265f*i/segments;
        QVector3D d = u*qCos(a) + v*qSin(a);
        RoRVertex(c1 + d*r1);
        RoRVertex(c2 + d*r2);
    }
    glEnd();
}

static void RoRArrow(const QVector3D &from, const QVector3D &dir, float length)
{
    if(length <= 0.0f || dir.lengthSquared() < 1e-8f) return;
    QVector3D d = dir.normalized();
    QVector3D tip = from + d*length;
    QVector3D u, v;
    RoRBasis(d, u, v);
    QVector3D base = tip - d*(0.25f*length);
    float w = 0.08f*length;
    glBegin(GL_LINES);
    RoRVertex(from); RoRVertex(tip);
    RoRVertex(tip); RoRVertex(base + u*w);
    RoRVertex(tip); RoRVertex(base - u*w);
    RoRVertex(tip); RoRVertex(base + v*w);
    RoRVertex(tip); RoRVertex(base - v*w);
    glEnd();
}

/* Colors of the wing control surface types */
static QVector3D RoRWingColor(QChar type)
{
    switch(type.unicode())
    {
    case 'n': return QVector3D(0.60f, 0.62f, 0.66f); //fixed
    case 'a': case 'b': return QVector3D(1.00f, 0.60f, 0.15f); //ailerons
    case 'f': return QVector3D(0.25f, 0.60f, 1.00f); //flaps
    case 'e': return QVector3D(0.95f, 0.25f, 0.25f); //elevator
    case 'r': return QVector3D(0.80f, 0.35f, 0.95f); //rudder
    default:  return QVector3D(0.95f, 0.90f, 0.25f); //elevons, ruddervators, ...
    }
}

static QVector3D RoRFlareColor(QChar type)
{
    switch(type.unicode())
    {
    case 'f': return QVector3D(1.00f, 1.00f, 0.80f); //headlight
    case 'b': return QVector3D(1.00f, 0.15f, 0.10f); //brake light
    case 'l': case 'r': return QVector3D(1.00f, 0.60f, 0.00f); //blinker
    case 'R': return QVector3D(0.90f, 0.90f, 0.90f); //reverse light
    case 'u': return QVector3D(0.30f, 0.50f, 1.00f); //user controlled
    default:  return QVector3D(1.00f, 0.85f, 0.30f);
    }
}

/* Draw everything imported from a Rigs of Rods file (view only). Nodes are
   looked up by name because the node list is rebuilt whenever the JBEAM
   text is parsed. */
void GLWidget::DrawRoRVisuals()
{
    const RoRViewOptions &o = NBPointer->RoRView;
    const RoRExtras &e = NBPointer->RoRExtra;
    if(NBPointer->RoRCab.isEmpty() && e.Wheels.isEmpty() && e.Axles.isEmpty() && e.Wings.isEmpty()
       && e.Propellers.isEmpty() && e.Turbojets.isEmpty() && e.FuseDrags.isEmpty()
       && e.Screwprops.isEmpty() && e.MeshMarkers.isEmpty() && e.Flares.isEmpty()
       && e.Cameras.isEmpty() && e.Cinecams.isEmpty() && NBPointer->RoRIssueNodes.isEmpty()
       && NBPointer->RoRGlowNodes.isEmpty()
       && e.Info.Connections.isEmpty()
       && !(o.CenterOfGravity && (e.Info.DryMass > 0.0f || !e.Info.NodeOrder.isEmpty()))) return;

    QHash<QString, int> NodeIndex;
    NodeIndex.reserve(NBPointer->Nodes.size());
    for(int i=0; i<NBPointer->Nodes.size(); i++) NodeIndex.insert(NBPointer->Nodes.at(i).NodeName, i);
    auto nodePos = [&](const QString &name, QVector3D &out) -> bool
    {
        int i = NodeIndex.value(name, -1);
        if(i < 0) return false;
        out = QVector3D(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ);
        return true;
    };
    //also the nodes RoR generates for wheels and the cinecam (e.g. used by tire flexbodies)
    auto pos = [&](const QString &name, QVector3D &out) -> bool
    {
        return nodePos(name, out) || NBPointer->RoRGeneratedNodePos(name, nodePos, out);
    };
    //Position relative to three nodes, as used by props, flexbodies and flares
    auto relpos = [&](const QString &r, const QString &x, const QString &y,
                      float ox, float oy, float oz, QVector3D &out, QVector3D *axes = nullptr) -> bool
    {
        QVector3D pr, px, py;
        if(!pos(r, pr) || !pos(x, px) || !pos(y, py)) return false;
        QVector3D vx = px - pr, vy = py - pr;
        //same as Rigs of Rods: normal = diffY x diffX
        QVector3D normal = QVector3D::crossProduct(vy, vx).normalized();
        out = pr + vx*ox + vy*oy + normal*oz;
        if(axes) { axes[0] = vx.normalized(); axes[1] = vy.normalized(); axes[2] = normal; }
        return true;
    };
    /* Orientation of a prop/flexbody mesh as in Rigs of Rods: mesh X = refx,
       mesh Y = normal, mesh Z = refx x normal, then the rotation rz*ry*rx */
    auto meshFrame = [&](const RoRMeshMarker &m, QVector3D &origin, QVector3D *basis) -> bool
    {
        QVector3D ax[3];
        if(!relpos(m.Ref, m.X, m.Y, m.OffsetX, m.OffsetY, m.OffsetZ, origin, ax)) return false;
        const QVector3D refx = ax[0], normal = ax[2];
        const QVector3D refz = QVector3D::crossProduct(refx, normal).normalized();
        QQuaternion rot = QQuaternion::fromAxisAndAngle(0, 0, 1, m.RotZ)
                        * QQuaternion::fromAxisAndAngle(0, 1, 0, m.RotY)
                        * QQuaternion::fromAxisAndAngle(1, 0, 0, m.RotX);
        const QVector3D local[3] = { rot.rotatedVector(QVector3D(1, 0, 0)),
                                     rot.rotatedVector(QVector3D(0, 1, 0)),
                                     rot.rotatedVector(QVector3D(0, 0, 1)) };
        for(int k=0; k<3; k++) basis[k] = refx*local[k].x() + normal*local[k].y() + refz*local[k].z();
        return true;
    };

    //the prop whose animation is tried out (Meshes tab)
    auto previewed = [&](const RoRMeshMarker &m) -> bool { return !m.Flexbody && m.Line >= 0 && m.Line == NBPointer->RoRPreviewLine; };
    auto moved = [&](RoRMeshMarker m) -> RoRMeshMarker
    {
        const float *off = NBPointer->RoRPreviewOffset, *rot = NBPointer->RoRPreviewRotation;
        m.OffsetX = off[0]; m.OffsetY = off[1]; m.OffsetZ = off[2];
        m.RotX = rot[0]; m.RotY = rot[1]; m.RotZ = rot[2];
        return m;
    };

    struct Label { QVector3D p; QString text; };
    QVector<Label> labels;

    //Save the GL state we change
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    GLfloat lineWidth = 1.0f, pointSize = 1.0f;
    glGetFloatv(GL_LINE_WIDTH, &lineWidth);
    glGetFloatv(GL_POINT_SIZE, &pointSize);

    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE); //skin, wings and discs are visible from both sides
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);

    const int seg = qBound(8, o.WheelSegments, 128);

    /* Outer skin (cab triangles) */
    if(o.Cab && !NBPointer->RoRCab.isEmpty())
    {
        const QVector3D LightDir = QVector3D(0.3f, 0.5f, 0.8f).normalized();
        const float alpha = o.CabOpacity;
        //transparent: don't hide nodes and beams; opaque: a normal surface (depth decides what is in front)
        glDepthMask(alpha < 0.999f ? GL_FALSE : GL_TRUE);
        //texture: material of globals, u, v from the texcoords of the submesh
        auto tex = NBPointer->RoRTextures.constFind(e.Info.Material.trimmed().toLower());
        const bool textured = o.Textures && tex != NBPointer->RoRTextures.constEnd() && !e.CabTexcoords.isEmpty();
        if(textured) BindRoRTexture(tex.value(), alpha);
        /* Textured like in RoR: a triangle shows only its outer side (counter-
           clockwise in the file), "backmesh" submeshes both sides. Without
           texture both sides (see-through view of the shape). */
        const GLboolean cullWas = glIsEnabled(GL_CULL_FACE);
        /* backmesh (both sides) first, the outer sides last: without depth writes
           the last drawn is in front, so the inside never covers the outside */
        for(int pass=0; pass<2; pass++)
        {
            const bool culled = textured && pass == 1;
            if(culled) { glEnable(GL_CULL_FACE); glFrontFace(GL_CCW); glCullFace(GL_BACK); }
            else glDisable(GL_CULL_FACE);
        glBegin(GL_TRIANGLES);
        for(int i=0; i<NBPointer->RoRCab.size(); i++)
        {
            const RoRCabTriangle &tri = NBPointer->RoRCab.at(i);
            //untextured: one pass with everything; textured: backmesh both sides, then front sides
            if(!textured && pass == 1) break;
            if(textured && (pass == 0) != tri.BackMesh) continue;
            QVector3D v[3];
            if(!pos(tri.Node[0], v[0]) || !pos(tri.Node[1], v[1]) || !pos(tri.Node[2], v[2])) continue;

            QVector3D normal = QVector3D::crossProduct(v[1]-v[0], v[2]-v[0]).normalized();
            float shade = 0.45f + 0.55f*qAbs(QVector3D::dotProduct(normal, LightDir));

            if(textured) glColor4f(shade, shade, shade, alpha);
            else if(o.Buoyancy && (tri.Options.contains('b') || tri.Options.contains('p') || tri.Options.contains('u')))
                glColor4f(0.35f*shade, 0.85f*shade, 0.55f*shade, qMax(alpha, 0.6f));   //floats
            else if(tri.Options.contains('c')) glColor4f(0.95f*shade, 0.70f*shade, 0.35f*shade, alpha); //contact
            else if(tri.BackMesh) glColor4f(0.65f*shade, 0.70f*shade, 0.85f*shade, alpha);
            else glColor4f(0.80f*shade, 0.85f*shade, 0.90f*shade, alpha);

            const QHash<QString, QPointF> *uv = (textured && tri.Submesh >= 0 && tri.Submesh < e.CabTexcoords.size()) ? &e.CabTexcoords.at(tri.Submesh) : nullptr;
            for(int k=0; k<3; k++)
            {
                if(uv) { const QPointF t = uv->value(tri.Node[k]); glTexCoord2f(float(t.x()), float(t.y())); }
                RoRVertex(v[k]);
            }
        }
        glEnd();
        }
        if(cullWas) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        if(textured) UnbindRoRTexture();
        glDepthMask(GL_TRUE);
    }

    /* Wheels: tire, rim circles colored by brake/drive, arm node */
    const bool clipWas = SectionClipOn;
    auto keepUncut = [&](bool keep) { if(clipWas) { SectionClip(!keep); SectionClipOn = clipWas; } };
    if(o.Wheels)
    {
        keepUncut(Sections && Sections->KeepWheels);
        for(int i=0; i<e.Wheels.size(); i++)
        {
            const RoRWheel &w = e.Wheels.at(i);
            QVector3D a, b;
            if(!pos(w.Node1, a) || !pos(w.Node2, b)) continue;
            QVector3D axis = b - a;
            if(axis.lengthSquared() < 1e-8f) continue;
            QVector3D dir = axis.normalized();
            QVector3D center = (a + b)*0.5f;
            //RoR puts the two rings of wheel nodes in the planes of the axis
            //nodes; the width value is only used by the physics
            QVector3D c1 = a, c2 = b;

            //flexbodywheels with a loaded tire mesh: the mesh shows the tire
            auto tire = NBPointer->RoRMeshes.constFind(w.TireMesh.toLower());
            const bool tireMesh = o.Meshes && !w.TireMesh.isEmpty() && tire != NBPointer->RoRMeshes.constEnd() && tire.value().Loaded;
            if(o.WheelsSolid && !tireMesh)
            {
                glDepthMask(GL_FALSE);
                glColor4f(0.10f, 0.10f, 0.10f, 0.60f);
                RoRTube(c1, w.Radius, c2, w.Radius, seg);
                glColor4f(0.25f, 0.25f, 0.27f, 0.40f);
                RoRCircle(c1, dir, w.Radius, seg, GL_TRIANGLE_FAN);
                RoRCircle(c2, dir, w.Radius, seg, GL_TRIANGLE_FAN);
                glDepthMask(GL_TRUE);
            }

            bool braked = (w.Braking != 0), driven = (w.Propulsion != 0);
            if(braked && driven) glColor4f(1.00f, 0.85f, 0.20f, 1.0f);
            else if(braked) glColor4f(0.95f, 0.25f, 0.20f, 1.0f);
            else if(driven) glColor4f(0.30f, 0.90f, 0.30f, 1.0f);
            else glColor4f(0.85f, 0.85f, 0.85f, 1.0f);
            glLineWidth(2.0f);
            RoRCircle(c1, dir, w.Radius, seg, GL_LINE_STRIP);
            RoRCircle(c2, dir, w.Radius, seg, GL_LINE_STRIP);
            if(w.RimRadius > 0.0f && w.RimRadius < w.Radius)
            {
                glLineWidth(1.0f);
                RoRCircle(c1, dir, w.RimRadius, seg, GL_LINE_STRIP);
                RoRCircle(c2, dir, w.RimRadius, seg, GL_LINE_STRIP);
            }

            QVector3D arm;
            if(o.WheelArms && pos(w.Arm, arm))
            {
                glLineWidth(1.0f);
                glEnable(GL_LINE_STIPPLE);
                glLineStipple(1, 0x0F0F);
                glColor4f(0.90f, 0.80f, 0.30f, 1.0f);
                glBegin(GL_LINES); RoRVertex(center); RoRVertex(arm); glEnd();
                glDisable(GL_LINE_STIPPLE);
            }
        }
        keepUncut(false);
    }

    /* Axles: line between the centers of the two wheels */
    if(o.Axles)
    {
        glLineWidth(3.0f);
        glColor4f(1.00f, 0.55f, 0.10f, 1.0f);
        glBegin(GL_LINES);
        for(int i=0; i<e.Axles.size(); i++)
        {
            const RoRAxle &ax = e.Axles.at(i);
            QVector3D a1, a2, b1, b2;
            if(!pos(ax.Wheel1[0], a1) || !pos(ax.Wheel1[1], a2) || !pos(ax.Wheel2[0], b1) || !pos(ax.Wheel2[1], b2)) continue;
            RoRVertex((a1+a2)*0.5f); RoRVertex((b1+b2)*0.5f);
        }
        glEnd();
    }

    /* Wings: mid surface, control surface behind the hinge line, deflection */
    if(o.Wings)
    {
        for(int i=0; i<e.Wings.size(); i++)
        {
            const RoRWing &w = e.Wings.at(i);
            QVector3D n[8];
            bool ok = true;
            for(int k=0; k<8; k++) if(!pos(w.Node[k], n[k])) ok = false;
            if(!ok) continue;

            //Nodes: front/back x inner/outer x bottom/top; use the mid surface
            QVector3D A = (n[0]+n[2])*0.5f, B = (n[1]+n[3])*0.5f;  //leading edge
            QVector3D D = (n[4]+n[6])*0.5f, C = (n[5]+n[7])*0.5f;  //trailing edge
            QVector3D col = RoRWingColor(w.Type);
            bool control = (w.Type != 'n') && o.WingControlSurfaces && (w.Chord > 0.0f) && (w.Chord < 1.0f);
            QVector3D H1 = A + (D-A)*w.Chord, H2 = B + (C-B)*w.Chord; //hinge line

            glDepthMask(GL_FALSE);
            glBegin(GL_QUADS);
            if(control)
            {
                glColor4f(0.60f, 0.62f, 0.66f, o.WingOpacity);
                RoRVertex(A); RoRVertex(B); RoRVertex(H2); RoRVertex(H1);
                glColor4f(col.x(), col.y(), col.z(), qMin(1.0f, o.WingOpacity + 0.2f));
                RoRVertex(H1); RoRVertex(H2); RoRVertex(C); RoRVertex(D);
            }
            else
            {
                glColor4f(col.x(), col.y(), col.z(), o.WingOpacity);
                RoRVertex(A); RoRVertex(B); RoRVertex(C); RoRVertex(D);
            }
            glEnd();
            glDepthMask(GL_TRUE);

            glLineWidth(1.0f);
            glColor4f(col.x(), col.y(), col.z(), 1.0f);
            glBegin(GL_LINE_LOOP); RoRVertex(A); RoRVertex(B); RoRVertex(C); RoRVertex(D); glEnd();
            if(control)
            {
                glLineWidth(2.0f);
                glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
                glBegin(GL_LINES); RoRVertex(H1); RoRVertex(H2); glEnd();
            }

            if(control && o.WingDeflection && (H2-H1).lengthSquared() > 1e-8f)
            {
                QVector3D hinge = (H2-H1).normalized();
                glLineWidth(1.0f);
                glEnable(GL_LINE_STIPPLE);
                glLineStipple(1, 0x3333);
                glColor4f(col.x(), col.y(), col.z(), 1.0f);
                const float angles[2] = { w.MinDeflection, w.MaxDeflection };
                for(int k=0; k<2; k++)
                {
                    if(qAbs(angles[k]) < 0.01f) continue;
                    QQuaternion q = QQuaternion::fromAxisAndAngle(hinge, angles[k]);
                    QVector3D C2 = H2 + q.rotatedVector(C-H2), D2 = H1 + q.rotatedVector(D-H1);
                    glBegin(GL_LINE_LOOP); RoRVertex(H1); RoRVertex(H2); RoRVertex(C2); RoRVertex(D2); glEnd();
                }
                glDisable(GL_LINE_STIPPLE);
            }
        }
    }

    /* Propellers: disc from the blade nodes, blades, thrust arrow */
    if(o.Propellers)
    {
        for(int i=0; i<e.Propellers.size(); i++)
        {
            const RoRPropeller &p = e.Propellers.at(i);
            QVector3D ref, back;
            if(!pos(p.Ref, ref) || !pos(p.Back, back)) continue;
            QVector3D forward = ref - back;
            if(forward.lengthSquared() < 1e-8f) continue;
            float radius = 0.0f; int blades = 0;
            QVector3D bladePos[4];
            for(int k=0; k<4; k++)
                if(pos(p.Blade[k], bladePos[k])) { radius += (bladePos[k]-ref).length(); blades++; }
            if(blades == 0) continue;
            radius /= blades;

            glDepthMask(GL_FALSE);
            glColor4f(0.55f, 0.80f, 1.00f, 0.18f);
            RoRCircle(ref, forward, radius, seg, GL_TRIANGLE_FAN);
            glDepthMask(GL_TRUE);
            glLineWidth(1.0f);
            glColor4f(0.55f, 0.80f, 1.00f, 1.0f);
            RoRCircle(ref, forward, radius, seg, GL_LINE_STRIP);
            glLineWidth(2.0f);
            glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
            glBegin(GL_LINES);
            for(int k=0; k<4; k++) if(!p.Blade[k].isEmpty() && pos(p.Blade[k], bladePos[k])) { RoRVertex(ref); RoRVertex(bladePos[k]); }
            glEnd();

            if(o.ThrustArrows)
            {
                glColor4f(0.20f, 0.85f, 1.00f, 1.0f);
                RoRArrow(ref, forward, o.ArrowLength);
            }
            if(o.MeshLabels) labels.append({ref + forward.normalized()*(o.ArrowLength*0.5f), QString("%1 kW").arg(p.Power)});
        }
    }

    /* Turbojets: nacelle from front/back diameter, thrust arrow */
    if(o.Turbojets)
    {
        for(int i=0; i<e.Turbojets.size(); i++)
        {
            const RoRTurbojet &j = e.Turbojets.at(i);
            QVector3D front, back;
            if(!pos(j.Front, front) || !pos(j.Back, back)) continue;
            QVector3D forward = front - back;
            if(forward.lengthSquared() < 1e-8f) continue;
            float rf = j.FrontDiameter*0.5f, rb = j.BackDiameter*0.5f;
            glDepthMask(GL_FALSE);
            glColor4f(0.75f, 0.55f, 0.35f, 0.35f);
            RoRTube(back, rb, front, rf, seg);
            glDepthMask(GL_TRUE);
            glLineWidth(1.0f);
            glColor4f(0.95f, 0.70f, 0.40f, 1.0f);
            RoRCircle(front, forward, rf, seg, GL_LINE_STRIP);
            RoRCircle(back, forward, rb, seg, GL_LINE_STRIP);
            if(o.ThrustArrows)
            {
                glLineWidth(2.0f);
                glColor4f(1.00f, 0.55f, 0.20f, 1.0f);
                RoRArrow(front, forward, o.ArrowLength);
            }
            if(o.MeshLabels) labels.append({front, QString("%1 kN").arg(j.DryThrust)});
        }
    }

    /* Fuselage drag body as a wireframe spindle */
    if(o.FuseDrag)
    {
        for(int i=0; i<e.FuseDrags.size(); i++)
        {
            const RoRFuseDrag &d = e.FuseDrags.at(i);
            QVector3D front, back;
            if(!pos(d.Front, front) || !pos(d.Back, back)) continue;
            QVector3D axis = back - front;
            float len = axis.length();
            if(len < 1e-4f) continue;
            float rmax = ((d.Width > 0.0f) ? d.Width : 0.2f*len)*0.5f;
            QVector3D u, v;
            RoRBasis(axis, u, v);
            const int rings = 9, lines = 12;
            glLineWidth(1.0f);
            glColor4f(0.70f, 0.70f, 1.00f, 0.6f);
            for(int r=1; r<rings; r++)
            {
                float t = float(r)/rings;
                RoRCircle(front + axis*t, axis, rmax*qSin(3.14159265f*t), seg, GL_LINE_STRIP);
            }
            for(int l=0; l<lines; l++)
            {
                float a = 2.0f*3.14159265f*l/lines;
                QVector3D dirv = u*qCos(a) + v*qSin(a);
                glBegin(GL_LINE_STRIP);
                for(int r=0; r<=rings; r++)
                {
                    float t = float(r)/rings;
                    RoRVertex(front + axis*t + dirv*(rmax*qSin(3.14159265f*t)));
                }
                glEnd();
            }
        }
    }

    /* Boat propellers */
    if(o.Screwprops)
    {
        for(int i=0; i<e.Screwprops.size(); i++)
        {
            const RoRScrewprop &p = e.Screwprops.at(i);
            QVector3D ref, back, top;
            if(!pos(p.Ref, ref) || !pos(p.Back, back) || !pos(p.Top, top)) continue;
            QVector3D forward = ref - back;
            float radius = (top - ref).length();
            if(forward.lengthSquared() < 1e-8f) continue;
            glDepthMask(GL_FALSE);
            glColor4f(0.30f, 0.90f, 0.90f, 0.20f);
            RoRCircle(ref, forward, radius, seg, GL_TRIANGLE_FAN);
            glDepthMask(GL_TRUE);
            glLineWidth(1.0f);
            glColor4f(0.30f, 0.90f, 0.90f, 1.0f);
            RoRCircle(ref, forward, radius, seg, GL_LINE_STRIP);
            if(o.ThrustArrows) { glLineWidth(2.0f); RoRArrow(ref, forward, o.ArrowLength); }
            if(o.MeshLabels) labels.append({ref, QString("%1 kW").arg(p.Power)});
        }
    }

    /* Props and flexbodies: the loaded meshes (flexbodies undeformed),
       also the rim and tire meshes of meshwheels and flexbodywheels */
    if(o.Meshes && !NBPointer->RoRMeshes.isEmpty())
    {
        const float opacity = qBound(0.05f, o.MeshOpacity, 1.0f);
        const QVector3D LightDir = QVector3D(0.3f, 0.5f, 0.8f).normalized();
        QVector<float> verts, colors, whites;
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        keepUncut(Sections && !Sections->CutMeshes);
        const QVector<QVector4D> cutBounds = (Sections && clipWas && Sections->CutMeshes) ? Sections->Bounds() : QVector<QVector4D>();
        if(Sections && clipWas) Sections->CutMeshCount = 0;
        auto drawMesh = [&](const QString &name, const QVector3D &origin, const QVector3D *b, const QVector3D &base, float alpha)
        {
            auto it = NBPointer->RoRMeshes.constFind(name.toLower());
            if(it == NBPointer->RoRMeshes.constEnd() || !it.value().Loaded) return;
            const RoRMesh &mesh = it.value();
            glDepthMask(alpha < 0.999f ? GL_FALSE : GL_TRUE);
            //textured parts are lit white (the texture gives the colour)
            bool anyTexture = false;
            if(o.Textures)
                for(const RoRMesh::Part &part : mesh.Parts)
                    if(NBPointer->RoRTextures.contains(part.Material.toLower())) anyTexture = true;
            const int n = mesh.Positions.size()/3;
            bool anyIn = false, anyOut = false;
            verts.resize(n*3);
            colors.resize(n*4);
            if(anyTexture) whites.resize(n*4);
            for(int v=0; v<n; v++)
            {
                const float *pp = mesh.Positions.constData() + v*3;
                const float *nn = mesh.Normals.constData() + v*3;
                QVector3D wp = origin + b[0]*pp[0] + b[1]*pp[1] + b[2]*pp[2];
                QVector3D wn = (b[0]*nn[0] + b[1]*nn[1] + b[2]*nn[2]).normalized();
                float shade = 0.35f + 0.65f*qAbs(QVector3D::dotProduct(wn, LightDir)); //two-sided
                verts[v*3] = wp.x(); verts[v*3+1] = wp.y(); verts[v*3+2] = wp.z();
                if(!cutBounds.isEmpty())
                {
                    bool in = true;
                    for(int c=0; c<cutBounds.size() && in; c++) in = QVector3D::dotProduct(cutBounds.at(c).toVector3D(), wp) + cutBounds.at(c).w() >= 0.0f;
                    (in ? anyIn : anyOut) = true;
                }
                colors[v*4] = base.x()*shade; colors[v*4+1] = base.y()*shade; colors[v*4+2] = base.z()*shade; colors[v*4+3] = alpha;
                if(anyTexture) { whites[v*4] = whites[v*4+1] = whites[v*4+2] = shade; whites[v*4+3] = alpha; }
            }
            glVertexPointer(3, GL_FLOAT, 0, verts.constData());
            if(!anyTexture || mesh.Parts.isEmpty())
            {
                glColorPointer(4, GL_FLOAT, 0, colors.constData());
                glDrawElements(GL_TRIANGLES, mesh.Indices.size(), GL_UNSIGNED_INT, mesh.Indices.constData());
            }
            else
            {
                glTexCoordPointer(2, GL_FLOAT, 0, mesh.UVs.constData());
                for(const RoRMesh::Part &part : mesh.Parts)
                {
                    if(part.First < 0 || part.Count <= 0 || part.First + part.Count > mesh.Indices.size()) continue;
                    auto tex = NBPointer->RoRTextures.constFind(part.Material.toLower());
                    const bool textured = tex != NBPointer->RoRTextures.constEnd();
                    if(textured)
                    {
                        BindRoRTexture(tex.value(), alpha);
                        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
                    }
                    glColorPointer(4, GL_FLOAT, 0, textured ? whites.constData() : colors.constData());
                    glDrawElements(GL_TRIANGLES, part.Count, GL_UNSIGNED_INT, mesh.Indices.constData() + part.First);
                    if(textured)
                    {
                        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
                        UnbindRoRTexture();
                    }
                }
            }
            if(anyIn && anyOut && Sections) Sections->CutMeshCount++;
        };
        for(int i=0; i<e.MeshMarkers.size(); i++)
        {
            const RoRMeshMarker &m = e.MeshMarkers.at(i);
            QVector3D origin, b[3];
            if(!meshFrame(m, origin, b)) continue;
            QVector3D base = m.Flexbody ? QVector3D(0.72f, 0.76f, 0.86f) : QVector3D(0.80f, 0.80f, 0.76f);
            if(previewed(m))
            {
                drawMesh(m.Mesh, origin, b, base, 0.25f*opacity);      //where the file has it
                if(!meshFrame(moved(m), origin, b)) continue;
                base = QVector3D(1.0f, 0.62f, 0.25f);
            }
            //spinning propeller disc: a see-through quad in RoR
            drawMesh(m.Mesh, origin, b, base, m.Mesh.toLower() == "spinprop.mesh" ? 0.2f*opacity : opacity);
        }
        if(o.Wheels)
        {
            keepUncut(Sections && (Sections->KeepWheels || !Sections->CutMeshes));
            /* Placement like RoR (FlexMeshWheel, FlexBody): the axis nodes are
               ordered by the z value in the file, the first wheel node lies at
               Ogre's Vector3::perpendicular() of the axis. Editor axes are a
               rotation of the file axes, so cross products stay valid. */
            const bool rorAxes = NBPointer->RoRExtra.Info.SourceEditorMode == 1;
            auto toFile = [rorAxes](const QVector3D &p) { return rorAxes ? QVector3D(p.y(), p.z(), p.x()) : p; };
            auto fromFile = [rorAxes](const QVector3D &f) { return rorAxes ? QVector3D(f.z(), f.x(), f.y()) : f; };
            for(int i=0; i<e.Wheels.size(); i++)
            {
                const RoRWheel &w = e.Wheels.at(i);
                if(w.RimMesh.isEmpty() && w.TireMesh.isEmpty()) continue;
                QVector3D n0, n1;
                if(!pos(w.Node1, n0) || !pos(w.Node2, n1)) continue;
                if(toFile(n0).z() > toFile(n1).z()) qSwap(n0, n1);
                QVector3D axis = n1 - n0;
                if(axis.lengthSquared() < 1e-8f) continue;
                axis.normalize();
                QVector3D fa = toFile(axis);
                QVector3D perp = QVector3D::crossProduct(fa, QVector3D(1, 0, 0));
                if(perp.lengthSquared() < 1e-12f) perp = QVector3D::crossProduct(fa, QVector3D(0, 1, 0));
                perp = fromFile(perp.normalized());

                //rim: mesh X along the axis (reversed unless right side), centered
                QVector3D rx = (n0 - n1).normalized();
                if(w.Side != QChar('r')) rx = -rx;
                QVector3D ry = QVector3D::crossProduct(rx, perp).normalized();
                QVector3D rb[3] = { rx, ry, QVector3D::crossProduct(rx, ry) };
                drawMesh(w.RimMesh, (n0 + n1)*0.5f, rb, QVector3D(0.78f, 0.80f, 0.84f), opacity);

                //tire of flexbodywheels: flexbody on the first rim node and the axis nodes
                if(!w.TireMesh.isEmpty())
                {
                    const QVector3D ref = n0 + perp*w.RimRadius;
                    const QVector3D dx = n0 - ref, dy = n1 - ref;
                    const QVector3D normal = QVector3D::crossProduct(dy, dx).normalized();
                    const QVector3D tx = dx.normalized();
                    QVector3D tb[3] = { tx, normal, QVector3D::crossProduct(tx, normal) };
                    drawMesh(w.TireMesh, ref + dx*0.5f + dy*0.5f, tb, QVector3D(0.30f, 0.30f, 0.32f), opacity);
                }
            }
        }
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDepthMask(GL_TRUE);
        keepUncut(false);
    }

    /* Props and flexbodies: axis cross at the mesh origin (red = mesh X,
       green = mesh Y, blue = mesh Z) */
    if(o.PropMarkers || o.FlexbodyMarkers || NBPointer->RoRPreviewLine >= 0)
    {
        glLineWidth(2.0f);
        for(int i=0; i<e.MeshMarkers.size(); i++)
        {
            const RoRMeshMarker &m = e.MeshMarkers.at(i);
            const bool preview = previewed(m);
            if(!preview && (m.Flexbody ? !o.FlexbodyMarkers : !o.PropMarkers)) continue;
            QVector3D p, ax[3];
            if(!meshFrame(preview ? moved(m) : m, p, ax)) continue;
            float s = o.MarkerSize*(preview ? 2.0f : 1.0f);
            glBegin(GL_LINES);
            glColor4f(1.0f, 0.3f, 0.3f, 1.0f); RoRVertex(p); RoRVertex(p + ax[0]*s);
            glColor4f(0.3f, 1.0f, 0.3f, 1.0f); RoRVertex(p); RoRVertex(p + ax[1]*s);
            glColor4f(0.3f, 0.5f, 1.0f, 1.0f); RoRVertex(p); RoRVertex(p + ax[2]*s);
            glEnd();
            glPointSize(7.0f*devicePixelRatioF());
            if(m.Flexbody) glColor4f(1.0f, 0.3f, 1.0f, 1.0f);
            else glColor4f(0.2f, 1.0f, 1.0f, 1.0f);
            glBegin(GL_POINTS); RoRVertex(p); glEnd();
            if(o.MeshLabels) labels.append({p, m.Mesh});
        }
    }

    /* Flares: colored points by type */
    if(o.Flares)
    {
        glPointSize(o.FlareSize*devicePixelRatioF());
        glBegin(GL_POINTS);
        for(int i=0; i<e.Flares.size(); i++)
        {
            const RoRFlare &fl = e.Flares.at(i);
            QVector3D p;
            if(!relpos(fl.Ref, fl.X, fl.Y, fl.OffsetX, fl.OffsetY, fl.OffsetZ, p)) continue;
            QVector3D c = RoRFlareColor(fl.Type);
            glColor4f(c.x(), c.y(), c.z(), 1.0f);
            RoRVertex(p);
        }
        glEnd();
    }

    /* Cameras: center -> back and center -> left, forward arrow */
    if(o.Cameras)
    {
        for(int i=0; i<e.Cameras.size(); i++)
        {
            const RoRCamera &c = e.Cameras.at(i);
            QVector3D pc, pb, pl;
            if(!pos(c.Center, pc) || !pos(c.Back, pb) || !pos(c.Left, pl)) continue;
            glLineWidth(3.0f);
            glBegin(GL_LINES);
            glColor4f(1.0f, 1.0f, 1.0f, 1.0f); RoRVertex(pc); RoRVertex(pb);
            glColor4f(0.3f, 1.0f, 0.3f, 1.0f); RoRVertex(pc); RoRVertex(pl);
            glEnd();
            glLineWidth(2.0f);
            glColor4f(1.0f, 1.0f, 0.3f, 1.0f);
            RoRArrow(pc, pc - pb, o.ArrowLength*0.5f);
            if(o.MeshLabels) labels.append({pc, QString("camera %1").arg(i+1)});
        }
    }

    /* Cinecam: driver camera position, dashed lines to its 8 nodes */
    if(o.Cinecam)
    {
        for(int i=0; i<e.Cinecams.size(); i++)
        {
            const RoRCinecam &c = e.Cinecams.at(i);
            glLineWidth(1.0f);
            glEnable(GL_LINE_STIPPLE);
            glLineStipple(1, 0x0F0F);
            glColor4f(1.0f, 0.9f, 0.2f, 0.8f);
            glBegin(GL_LINES);
            for(int k=0; k<8; k++)
            {
                QVector3D p;
                if(pos(c.Node[k], p)) { RoRVertex(c.Position); RoRVertex(p); }
            }
            glEnd();
            glDisable(GL_LINE_STIPPLE);
            glPointSize(12.0f*devicePixelRatioF());
            glColor4f(1.0f, 0.9f, 0.2f, 1.0f);
            glBegin(GL_POINTS); RoRVertex(c.Position); glEnd();
            if(o.MeshLabels) labels.append({c.Position, QString("cinecam %1").arg(i+1)});
        }
    }

    /* Center of gravity (approx.) */
    if(o.CenterOfGravity)
    {
        QVector3D cog; float mass = 0.0f;
        if(NBPointer->RoRCenterOfGravity(cog, mass))
        {
            float r = qMax(0.1f, o.MarkerSize);
            glLineWidth(2.0f);
            glColor4f(1.0f, 0.2f, 0.9f, 1.0f);
            RoRCircle(cog, QVector3D(1,0,0), r, seg, GL_LINE_STRIP);
            RoRCircle(cog, QVector3D(0,1,0), r, seg, GL_LINE_STRIP);
            RoRCircle(cog, QVector3D(0,0,1), r, seg, GL_LINE_STRIP);
            glBegin(GL_LINES);
            RoRVertex(cog - QVector3D(2*r,0,0)); RoRVertex(cog + QVector3D(2*r,0,0));
            RoRVertex(cog - QVector3D(0,2*r,0)); RoRVertex(cog + QVector3D(0,2*r,0));
            RoRVertex(cog - QVector3D(0,0,2*r)); RoRVertex(cog + QVector3D(0,0,2*r));
            glEnd();
            labels.append({cog + QVector3D(0,0,2*r), mass > 0.0f ? QString("CoG %1 kg").arg(mass, 0, 'f', 0) : QString("CoG")});
        }
    }

    /* Shocks, hydros, commands, ropes, ...: dashed lines between their nodes */
    if(o.Connections && !e.Info.Connections.isEmpty())
    {
        glLineWidth(2.0f);
        glLineStipple(1, 0xF0F0);
        glEnable(GL_LINE_STIPPLE);
        glBegin(GL_LINES);
        for(int i=0; i<e.Info.Connections.size(); i++)
        {
            QVector3D a, b;
            if(!pos(e.Info.Connections.at(i).first, a) || !pos(e.Info.Connections.at(i).second, b)) continue;
            const QString kind = e.Info.ConnectionKinds.value(i);
            if(kind.startsWith("shocks")) glColor4f(0.72f, 0.55f, 1.0f, 1.0f);       //violet
            else if(kind == "hydros") glColor4f(0.3f, 0.9f, 0.9f, 1.0f);             //cyan
            else if(kind.startsWith("commands")) glColor4f(1.0f, 0.6f, 0.2f, 1.0f);  //orange
            else glColor4f(0.8f, 0.8f, 0.8f, 1.0f);
            RoRVertex(a); RoRVertex(b);
        }
        glEnd();
        glDisable(GL_LINE_STIPPLE);
    }

    /* Selected (orange) and hovered (yellow) RoR element */
    DrawRoRHighlights();

    /* Nodes with warnings/errors of the RoR checks (always on top) */
    if(o.HighlightIssues && !NBPointer->RoRIssueNodes.isEmpty())
    {
        glDisable(GL_DEPTH_TEST);
        glPointSize(14.0f*devicePixelRatioF());
        glColor4f(1.0f, 0.1f, 0.1f, 0.85f);
        glBegin(GL_POINTS);
        for(int i=0; i<NBPointer->RoRIssueNodes.size(); i++)
        {
            QVector3D p;
            if(pos(NBPointer->RoRIssueNodes.at(i), p)) RoRVertex(p);
        }
        glEnd();
        glEnable(GL_DEPTH_TEST);
    }

    /* Element lit up from the Aircraft / Boat panel or a message of the
       Checks tab: in front of everything,
       drawn last (over the problem nodes) */
    if(NBPointer->RoRGlowLine >= 0 || !NBPointer->RoRGlowNodes.isEmpty())
    {
        const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        const QVector3D glow(1.0f, 0.82f, 0.15f);
        bool surface = false;
        for(const RoRWing &w : e.Wings)
        {
            if(NBPointer->RoRGlowLine < 0 || w.Line != NBPointer->RoRGlowLine) continue;
            QVector3D n[8];
            bool ok = true;
            for(int k=0; k<8; k++) if(!pos(w.Node[k], n[k])) ok = false;
            if(!ok) break;
            const QVector3D A = (n[0]+n[2])*0.5f, B = (n[1]+n[3])*0.5f, D = (n[4]+n[6])*0.5f, C = (n[5]+n[7])*0.5f;
            glColor4f(glow.x(), glow.y(), glow.z(), 0.45f);
            glBegin(GL_QUADS); RoRVertex(A); RoRVertex(B); RoRVertex(C); RoRVertex(D); glEnd();
            glLineWidth(4.0f);
            glColor4f(glow.x(), glow.y(), glow.z(), 1.0f);
            glBegin(GL_LINE_LOOP); RoRVertex(A); RoRVertex(B); RoRVertex(C); RoRVertex(D); glEnd();
            surface = true;
        }
        QVector<QVector3D> pts;
        for(const QString &name : NBPointer->RoRGlowNodes) { QVector3D p; if(pos(name, p)) pts << p; }
        if(!surface && NBPointer->RoRGlowShape == 0 && pts.size() >= 2)
        {
            //wide: the beams are drawn after this and stay visible in the middle
            glLineWidth(8.0f*devicePixelRatioF());
            glColor4f(glow.x(), glow.y(), glow.z(), 1.0f);
            glBegin(pts.size() > 2 ? GL_LINE_LOOP : GL_LINES);
            for(const QVector3D &p : pts) RoRVertex(p);
            glEnd();
        }
        //dark rim, then the glow colour: visible on the red problem nodes too
        const float size = (NBPointer->RoRGlowShape == 1 ? 18.0f : 12.0f)*devicePixelRatioF();
        glPointSize(size + 4.0f);
        glColor4f(0.1f, 0.1f, 0.1f, 1.0f);
        glBegin(GL_POINTS);
        for(const QVector3D &p : pts) RoRVertex(p);
        glEnd();
        glPointSize(size);
        glColor4f(glow.x(), glow.y(), glow.z(), 1.0f);
        glBegin(GL_POINTS);
        for(const QVector3D &p : pts) RoRVertex(p);
        glEnd();
        glPointSize(1.0f);
        glLineWidth(1.0f);
        glDepthMask(GL_TRUE);
        if(depth) glEnable(GL_DEPTH_TEST);
    }

    //Restore the GL state
    glLineWidth(lineWidth);
    glPointSize(pointSize);
    glDepthMask(GL_TRUE);
    if(!blend) glDisable(GL_BLEND);
    if(cull) glEnable(GL_CULL_FACE);
    if(lighting) glEnable(GL_LIGHTING);

    if(!labels.isEmpty())
    {
        glColor4f(0.9f, 0.95f, 1.0f, 1.0f);
        QFont font("Arial", 8);
        for(int i=0; i<labels.size(); i++)
            renderText3D(labels.at(i).p.x(), labels.at(i).p.y(), labels.at(i).p.z(), labels.at(i).text, font);
    }
}

void GLWidget::resizeGL(int width, int height)
{
    // QOpenGLWidget passes the logical size (mouse, renderText); OpenGL
    // works in device pixels (High-DPI)
    xWidth = width;
    yHeight = height;
    ApplyProjection();
}

/* Viewport and perspective of the current zoom (every frame) */
void GLWidget::ApplyProjection()
{
    const qreal dpr = devicePixelRatioF();
    xWidth = this->width();
    yHeight = this->height();
    const int width = qMax(1, qRound(xWidth*dpr)), height = qMax(1, qRound(yHeight*dpr));
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    // Zoom moves the camera (distance 10*ZoomFactor) instead of widening the
    // field of view; near/far scale with the distance so the view at 100%
    // stays the same as before and large vehicles are not distorted
    GLfloat x = (GLfloat(width) / height)*ZoomFactor;
    glFrustum(-x, x, -ZoomFactor, ZoomFactor, 4.0*ZoomFactor, 1000.0*ZoomFactor);
    glMatrixMode(GL_MODELVIEW);

    m_projectionmatrix.setToIdentity();
    m_projectionmatrix.frustum(-x, x, -ZoomFactor, ZoomFactor, 4.0*ZoomFactor, 1000.0*ZoomFactor);
}

void GLWidget::mousePressEvent(QMouseEvent *event)
{
    if(Physics && Physics->Shown && Physics->Valid && event->button() == Qt::RightButton) PhysicsRightPress = event->pos();
    //Physics: choose a node of the simulated vehicle (crane)
    if(Physics && Physics->Shown && Physics->Valid && Physics->PickNode && (event->buttons() & Qt::LeftButton))
    {
        const int grab = Physics->GrabNode;
        if(PhysicsGrabAt(event->pos()))
        {
            const int picked = Physics->GrabNode;
            Physics->GrabNode = grab;
            Physics->PickNode = false;
            emit PhysicsNodePicked(picked);
        }
        return;
    }
    //Physics hand: grab a node of the simulated vehicle and pull it
    if(Physics && Physics->Shown && Physics->Valid && Physics->HandMode && (event->buttons() & Qt::LeftButton))
    {
        if(PhysicsGrabAt(event->pos()))
        {
            setCursor(Qt::ClosedHandCursor);
            emit PhysicsGrabbed();
            updateGL();
            return;
        }
    }
    //tab "Blueprints": pick and drag the pictures
    if(Planes && Planes->PrintTool && event->button() == Qt::LeftButton && PrintPress(event)) return;
    //Section handle: drag the active section along its normal
    if(Sections && (event->buttons() & Qt::LeftButton))
    {
        QPointF b, t;
        if(SectionHandle(b, t))
        {
            const QPointF m(event->pos());
            const QPointF d = t - b;
            const double len2 = d.x()*d.x() + d.y()*d.y();
            double u = len2 > 1.0 ? ((m.x() - b.x())*d.x() + (m.y() - b.y())*d.y())/len2 : 0.0;
            u = qBound(-1.0, u, 1.0);
            const QPointF c = b + d*u;
            if(QLineF(c, m).length() < 9.0)
            {
                SectionDragging = 1;
                SectionDragOffset = Sections->Planes.at(Sections->Active).Offset;
                SectionDragStart = event->pos();
                return;
            }
        }
    }
    if(event->button() == Qt::RightButton) RightPressPos = event->pos();
    //rotation starts: its centre (origin or the point under the mouse)
    if(event->button() == Qt::RightButton
       || (event->button() == Qt::MiddleButton && !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))))
        PickRotatePivot(event->pos());
    lastPos = event->pos();
    updateGL();
    if (event->buttons() & Qt::LeftButton) {


        if(PickedNode1!=9999)
        {
            //qDebug() << "JBEAM_Adding: " << AddingJbeam;
            //qDebug() << "JBEAM_count: " << NBPointer->ListTypes.at(AddingJbeam_id).nodeamount;
            if(AddingBeamsSingle==1)
            {
                BeamNode1=PickedNode1;
                AddingBeamsSingle++;
                PickedNode1=9999;

            }
            else if(AddingBeamsSingle==2)
            {
                if(BeamNode1 != PickedNode1)
                {
                    BeamNode2=PickedNode1;
                    PickedNode1=9999;

                    NBPointer->AddBeam(BeamNode1, BeamNode2, CurrentBeamGroup,1);

                    TextOverlay = "Beam added between nodes ";
                    TextOverlay.append(NBPointer->Nodes[BeamNode1].NodeName);
                    TextOverlay.append(" and ");
                    TextOverlay.append(NBPointer->Nodes[BeamNode2].NodeName);
                    AddingBeamsSingle=1;
                    updateGL();
                    PickedNode1=9999;
                    qDebug() << "Beam added";
                    emit NodeBeamUpdated();
                    emit JBEAM_AddBeamO();
                    //symmetric: the mirror image too (when both mirrored nodes exist)
                    if(Planes && Planes->Symmetric >= 0
                       && WorkPlane::AddMirrorBeam(*NBPointer, BeamNode1, BeamNode2, Planes->Symmetric, Planes->Offset[Planes->Symmetric], NBPointer->TempBeam.BeamGroupID))
                    {
                        TextOverlay.append(" + mirror image");
                        emit NodeBeamUpdated();
                        emit JBEAM_AddBeamO();
                        updateGL();
                    }
                }
                else
                {
                    PickedNode1=9999;
                }

            }
            if(AddingBeamsCont==1)
            {
                BeamNode1=PickedNode1;
                AddingBeamsCont++;
                PickedNode1=9999;
            }
            else if(AddingBeamsCont==2)
            {
                if(BeamNode1 != PickedNode1)
                {
                    BeamNode2=PickedNode1;
                    PickedNode1=9999;

                    NBPointer->AddBeam(BeamNode1, BeamNode2, CurrentBeamGroup,1);
                    const int added1 = BeamNode1, added2 = BeamNode2;

                    TextOverlay = "Beam added between nodes ";
                    TextOverlay.append(NBPointer->Nodes[BeamNode1].NodeName);
                    TextOverlay.append(" and ");
                    TextOverlay.append(NBPointer->Nodes[BeamNode2].NodeName);

                    updateGL();
                    PickedNode1=9999;
                    BeamNode1=BeamNode2;
                    qDebug() << "Beam added";
                    emit NodeBeamUpdated();
                    emit JBEAM_AddBeamO();
                    if(Planes && Planes->Symmetric >= 0
                       && WorkPlane::AddMirrorBeam(*NBPointer, added1, added2, Planes->Symmetric, Planes->Offset[Planes->Symmetric], NBPointer->TempBeam.BeamGroupID))
                    {
                        TextOverlay.append(" + mirror image");
                        emit NodeBeamUpdated();
                        emit JBEAM_AddBeamO();
                        updateGL();
                    }
                }
                else
                {
                    PickedNode1=9999;
                }
            }
            else if(AddingWheels==1)
            {
                NBPointer->TempHubwheel.node1id = PickedNode1;
                AddingWheels++;
                PickedNode1=9999;
                qDebug() << "wheel node 1";
                TextOverlay = "Choose 2nd wheelnode";
            }
            else if(AddingWheels==2)
            {
                NBPointer->TempHubwheel.node2id = PickedNode1;
                AddingWheels++;
                PickedNode1=9999;
                qDebug() << "wheel node 2";
                TextOverlay = "Choose arm node";
            }
            else if(AddingWheels==3)
            {
                NBPointer->TempHubwheel.nodeArmid = PickedNode1;
                AddingWheels++;
                PickedNode1=9999;
                qDebug() << "wheel node 3";
                TextOverlay = "Choose S node";
            }
            else if(AddingWheels==4)
            {
                NBPointer->TempHubwheel.nodeSid = PickedNode1;
                AddingWheels=1;
                PickedNode1=9999;
                NBPointer->AddHubWheel();
                emit NodeBeamUpdated();
                qDebug() << "wheel node 4";

            }
            else if(AddingJbeam>=0)
            {
                if(AddingJbeam == 0)
                {
                    AddingJbeam_pickednoes.clear();
                    AddingJbeam_pickednoes.append(PickedNode1);
                    BeamNode1=PickedNode1;

                    if(NBPointer->ListTypes.at(AddingJbeam_id).drawtype == NBPointer->ListTypes.at(AddingJbeam_id).BEAM)
                    {
                        BeamSuggestion = 1;
                    }

                    PickedNode1=9999;
                    TextOverlay = NBPointer->ListTypes.at(AddingJbeam_id).nodenames.at(1);
                    AddingJbeam++;
                }
                else if(AddingJbeam < (NBPointer->ListTypes.at(AddingJbeam_id).nodeamount-1))
                {
                    AddingJbeam_pickednoes.append(PickedNode1);
                    TextOverlay = NBPointer->ListTypes.at(AddingJbeam_id).nodenames.at(AddingJbeam+1);
                    PickedNode1=9999;
                    BeamSuggestion = 0;
                    AddingJbeam++;
                }
                else if(AddingJbeam == (NBPointer->ListTypes.at(AddingJbeam_id).nodeamount-1))
                {
                    AddingJbeam_pickednoes.append(PickedNode1);
                    QString test = "[";
                    test+= NBPointer->ListTypes.at(AddingJbeam_id).JBEAM_template;
                    for(int i4=0; i4<NBPointer->ListTypes.at(AddingJbeam_id).nodeamount;i4++)
                    {
                        test = test.arg(NBPointer->Nodes.at(AddingJbeam_pickednoes.at(i4)).NodeName);
                    }
                    test+="]";
                    qDebug() << test;

                    NBPointer->ListTypes[AddingJbeam_id].Add(AddingJbeam_pickednoes);
                    emit JBEAM_AddArrayItem(AddingJbeam_id);

                    AddingJbeam = 0;
                    PickedNode1=9999;
                    TextOverlay = NBPointer->ListTypes.at(AddingJbeam_id).nodenames.at(0);
                    AddingJbeam_pickednoes.clear();
                    BeamSuggestion = 0;
                    //emit JBEAM_AddItem;

                }
            }
            else if(PrintPickedNodeName)
            {
                emit PrintNodePicked(PickedNode1);
                PickedNode1=9999;
            }
        }
        PressPos = event->pos();
        MouseNow = event->pos();
        /* Move arrows: drag along the clicked axis (Creo style). Clicking
           elsewhere selects a node or beam, like the Select tool. */
        if(MovingNodes>0)
        {
            float param = 0.0f;
            const QVector<int> cams = NBPointer->AllSelectedCinecams();
            const bool cinecam = !cams.isEmpty();
            if(Moving3D_Mode >= 1 && Moving3D_Mode <= 3 && (!NBPointer->SelectedNodes.isEmpty() || cinecam))
            {
                MoveStartCenter = GizmoCenter();
                if(AxisParamAt(event->pos(), Moving3D_Mode, param))
                {
                    MoveAxis = Moving3D_Mode;
                    MoveStartParam = param;
                    MoveDelta = 0.0f;
                    MoveStartPos.clear();
                    MoveElementKind = cinecam ? RoRCinecamKind : 0;
                    MoveElementIndex = cinecam ? cams.first() : -1;
                    MoveCinecams.clear();
                    for(int c : cams) MoveCinecams.append(qMakePair(c, NBPointer->RoRExtra.Cinecams.at(c).Position));
                        for(int i=0; i<NBPointer->SelectedNodes.size(); i++)
                        {
                            const Node &n = NBPointer->Nodes.at(NBPointer->SelectedNodes.at(i));
                            MoveStartPos.append(QVector3D(n.locX, n.locY, n.locZ));
                        }
                }
                else TextOverlay = "This axis points at the camera - rotate the view to move along it";
            }
            else if(Moving3D_Mode == 0)
            {
                int node, beam, kind, index;
                PickAt(event->pos(), node, beam, kind, index);
                int mode = (event->modifiers() & Qt::ControlModifier) ? 2 : ((event->modifiers() & Qt::ShiftModifier) ? 1 : 0);
                emit Picked3D(node, beam, kind, index, mode);
            }
        }
        else if(PointerSelect)
        {
            int node, beam, kind, index;
            PickAt(event->pos(), node, beam, kind, index);
            int mode = (event->modifiers() & Qt::ControlModifier) ? 2 : ((event->modifiers() & Qt::ShiftModifier) ? 1 : 0);
            emit Picked3D(node, beam, kind, index, mode);
        }
        else if(ScalingNodes>0)
        {
            if(Scaling3D_Mode == 1)
            {
                Scaling3D_ModeX = 1;
            }
            else if(Scaling3D_Mode == 2)
            {
                Scaling3D_ModeY = 1;
            }
            else if(Scaling3D_Mode == 3)
            {
                Scaling3D_ModeZ = 1;
            }
            /* Set scaling start point */
            ScaleStartScreen.setX(event->pos().x());
            ScaleStartScreen.setY(event->pos().y());

            /* Calculate scaling center point on screen */
            /* Get modelview matrix */
            GLfloat matriisi[16];
            glGetFloatv(GL_MODELVIEW_MATRIX, matriisi);

            QVector4D row1(matriisi[0],matriisi[1],matriisi[2],matriisi[3]);
            QVector4D row2(matriisi[4],matriisi[5],matriisi[6],matriisi[7]);
            QVector4D row3(matriisi[8],matriisi[9],matriisi[10],matriisi[11]);
            QVector4D row4(matriisi[12],matriisi[13],matriisi[14],matriisi[15]);

            QMatrix4x4 modelview;
            modelview.setRow(0,row1);
            modelview.setRow(1,row2);
            modelview.setRow(2,row3);
            modelview.setRow(3,row4);

            /* Get projection matrix */
            glGetFloatv(GL_PROJECTION_MATRIX, matriisi);

            QVector4D row5(matriisi[0],matriisi[1],matriisi[2],matriisi[3]);
            QVector4D row6(matriisi[4],matriisi[5],matriisi[6],matriisi[7]);
            QVector4D row7(matriisi[8],matriisi[9],matriisi[10],matriisi[11]);
            QVector4D row8(matriisi[12],matriisi[13],matriisi[14],matriisi[15]);

            QMatrix4x4 projection;
            projection.setRow(0,row5);
            projection.setRow(1,row6);
            projection.setRow(2,row7);
            projection.setRow(3,row8);

            /* Get selection center position */
            QVector4D SelectionCenter = NBPointer->SelectionCenterPos.toVector4D();
            SelectionCenter.setW(1.0f); // set W to 1 for a point

            /* Transform center position from world coordinates to screen coordinates */
            QVector4D ScalingCenter = projection.transposed()*modelview.transposed()*SelectionCenter;

            //Only X and Y are needed
            ScalingCenterScreen.setX(((ScalingCenter.x()/ScalingCenter.w()+1)/2)*xWidth);
            ScalingCenterScreen.setY(((-ScalingCenter.y()/ScalingCenter.w()+1)/2)*yHeight);

            qDebug() << "Scaling middlepoint in screen coordinates is " << ScalingCenterScreen;

            /* Take a copy of original node coordinates of selected nodes */
            NBPointer->TempNodes.clear();
            for(int i=0; i<NBPointer->SelectedNodes.size();i++)
            {
                NBPointer->TempNodes.append(NBPointer->Nodes.at(NBPointer->SelectedNodes.at(i)));
                NBPointer->TempNodes[i].locX = NBPointer->TempNodes[i].locX - NBPointer->SelectionCenterPos.x();
                NBPointer->TempNodes[i].locY = NBPointer->TempNodes[i].locY - NBPointer->SelectionCenterPos.y();
                NBPointer->TempNodes[i].locZ = NBPointer->TempNodes[i].locZ - NBPointer->SelectionCenterPos.z();
            }
        }
        //Lock the rotating until mouse is released
        else if(RotatingNodes>0)
        {
            if(Rotating3D_Mode == 1)
            {
                Rotating3D_ModeX = 1;
            }
            else if(Rotating3D_Mode == 2)
            {
                Rotating3D_ModeY = 1;
            }
            else if(Rotating3D_Mode == 3)
            {
                Rotating3D_ModeZ = 1;
            }
            /* Set rotation start point */
            RotationStartScreen.setX(event->pos().x());
            RotationStartScreen.setY(event->pos().y());

            /* Calculate rotation center point on screen */
            /* Get modelview matrix */
            GLfloat matriisi[16];
            glGetFloatv(GL_MODELVIEW_MATRIX, matriisi);

            QVector4D row1(matriisi[0],matriisi[1],matriisi[2],matriisi[3]);
            QVector4D row2(matriisi[4],matriisi[5],matriisi[6],matriisi[7]);
            QVector4D row3(matriisi[8],matriisi[9],matriisi[10],matriisi[11]);
            QVector4D row4(matriisi[12],matriisi[13],matriisi[14],matriisi[15]);

            QMatrix4x4 modelview;
            modelview.setRow(0,row1);
            modelview.setRow(1,row2);
            modelview.setRow(2,row3);
            modelview.setRow(3,row4);

            /* Get projection matrix */
            glGetFloatv(GL_PROJECTION_MATRIX, matriisi);

            QVector4D row5(matriisi[0],matriisi[1],matriisi[2],matriisi[3]);
            QVector4D row6(matriisi[4],matriisi[5],matriisi[6],matriisi[7]);
            QVector4D row7(matriisi[8],matriisi[9],matriisi[10],matriisi[11]);
            QVector4D row8(matriisi[12],matriisi[13],matriisi[14],matriisi[15]);

            QMatrix4x4 projection;
            projection.setRow(0,row5);
            projection.setRow(1,row6);
            projection.setRow(2,row7);
            projection.setRow(3,row8);

            /* Get selection center position */
            QVector4D SelectionCenter = NBPointer->SelectionCenterPos.toVector4D();
            SelectionCenter.setW(1.0f); // set W to 1 for a point

            /* Transform center position from world coordinates to screen coordinates */
            QVector4D RotationCenter = projection.transposed()*modelview.transposed()*SelectionCenter;

            //Only X and Y are needed
            RotationCenterScreen.setX(((RotationCenter.x()/RotationCenter.w()+1)/2)*xWidth);
            RotationCenterScreen.setY(((-RotationCenter.y()/RotationCenter.w()+1)/2)*yHeight);

            qDebug() << "Rotation middlepoint in screen coordinates is " << RotationCenterScreen;

            /* Take a copy of original node coordinates of selected nodes */
            NBPointer->TempNodes.clear();
            for(int i=0; i<NBPointer->SelectedNodes.size();i++)
            {
                NBPointer->TempNodes.append(NBPointer->Nodes.at(NBPointer->SelectedNodes.at(i)));
                NBPointer->TempNodes[i].locX = NBPointer->TempNodes[i].locX - NBPointer->SelectionCenterPos.x();
                NBPointer->TempNodes[i].locY = NBPointer->TempNodes[i].locY - NBPointer->SelectionCenterPos.y();
                NBPointer->TempNodes[i].locZ = NBPointer->TempNodes[i].locZ - NBPointer->SelectionCenterPos.z();
            }

        }
        /* 3D Rectangle selection begin */
        else if(RectSelect > 0)
        {
            RectSelect = 2;
            RectSelect_start.setX(event->pos().x());
            RectSelect_start.setY(event->pos().y());
            RectSelect_end = RectSelect_start;
        }

    }
    updateGL();

    /*
    //Ray trace test
    GLfloat matriisi[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, matriisi);

    QVector4D row1(matriisi[0],matriisi[1],matriisi[2],matriisi[3]);
    QVector4D row2(matriisi[4],matriisi[5],matriisi[6],matriisi[7]);
    QVector4D row3(matriisi[8],matriisi[9],matriisi[10],matriisi[11]);
    QVector4D row4(matriisi[12],matriisi[13],matriisi[14],matriisi[15]);

    QMatrix4x4 modelview;
    modelview.setRow(0,row1);
    modelview.setRow(1,row2);
    modelview.setRow(2,row3);
    modelview.setRow(3,row4);
    modelview = modelview.transposed();
    modelview = modelview.inverted();

    //RayTrace test point
    QVector4D unitvector = RayTraceVector(lastPos.x(),lastPos.y());
    unitvec = unitvector;
    campos = modelview.column(3);
    */

}

void GLWidget::setZoom()
{
    makeCurrent();
    ProjectionDirty = true;   //applied when drawn
    updateGL();
}

void GLWidget::mouseMoveEvent(QMouseEvent *event)
{
    //Set keyboard focus to this widget, if mouse moves on the widget
    this->setFocus();
    if(Physics && Physics->GrabNode >= 0)
    {
        Physics->GrabTarget = PhysicsUnproject(event->pos(), PhysicsGrabDepth);
        lastPos = event->pos();
        updateGL();
        return;
    }
    if(Physics && Physics->Shown && Physics->Valid && Physics->HandMode) setCursor(Qt::OpenHandCursor);
    else if(cursor().shape() == Qt::OpenHandCursor || cursor().shape() == Qt::ClosedHandCursor) unsetCursor();
    if(PrintDrag && Planes)
    {
        PrintMove(event);
        return;
    }
    if(SectionDragging && Sections && Sections->Active >= 0 && Sections->Active < Sections->Planes.size())
    {
        //mouse movement along the handle on screen = movement along the normal
        QPointF b, t;
        if(SectionHandle(b, t))
        {
            SectionPlane &sp = Sections->Planes[Sections->Active];
            const QPointF d = t - b;
            const double len = qSqrt(d.x()*d.x() + d.y()*d.y());
            if(len > 1.0)
            {
                const QPointF m = QPointF(event->pos() - SectionDragStart);
                const float world = HandleLength();
                double moved = (m.x()*d.x() + m.y()*d.y())/len/len*world;
                const float step = (event->modifiers() & Qt::ControlModifier) ? 0.001f : 0.0f;
                float off = SectionDragOffset + float(moved);
                if(step > 0.0f) off = qRound(off/step)*step;
                sp.Offset = off;
            }
        }
        updateGL();
        return;
    }
    //qDebug() << "hiiri " << event->pos().x() << ", " << event->pos().y();
    HighlightNode = 99999;
    if(AddingBeamsSingle==2)
    {
        updateGL();
    }
    else if(AddingBeamsCont==2)
    {
        updateGL();
    }
    else if(AddingJbeam>-1) updateGL();
    else if(PrintPickedNodeName>0) updateGL();
    else if(AddingWheels==1)
    {
        TextOverlay = "Choose 1st wheel node";
    }
    int dx = event->pos().x() - lastPos.x();
    int dy = event->pos().y() - lastPos.y();

    MouseNow = event->pos();
    /* Hover: highlight the node/beam or the move arrow under the mouse */
    if(event->buttons() == Qt::NoButton)
    {
        if(PointerSelect || (MovingNodes > 0 && Moving3D_Mode == 0))
        {
            int node, beam, kind, index;
            PickAt(event->pos(), node, beam, kind, index);
            HighlightNode = node >= 0 ? node : 99999;
            HighlightBeam = beam;
            HighlightKind = kind;
            HighlightIndex = index;
            updateGL();
        }
        else if(MovingNodes > 0 || ScalingNodes > 0 || RotatingNodes > 0)
        {
            HighlightBeam = -1;
            lastPos = event->pos();
            updateGL(); //picking pass finds the axis under the mouse (lit up)
        }
    }

    if (event->buttons() & Qt::LeftButton) {

        if(MoveAxis > 0)
        {
            float param = 0.0f;
            if(AxisParamAt(event->pos(), MoveAxis, param))
            {
                float delta = param - MoveStartParam;
                //Ctrl: 0.1 m steps, otherwise 1 mm
                const float step = ManipulateByStep || (event->modifiers() & Qt::ControlModifier) ? Prefs().MoveStep : 0.001f;
                delta = qRound(delta/step)*step;
                MoveDelta = delta;
                const QVector3D offset = AxisVector(MoveAxis)*delta;
                for(const QPair<int, QVector3D> &c : MoveCinecams)
                    if(c.first < NBPointer->RoRExtra.Cinecams.size()) NBPointer->RoRExtra.Cinecams[c.first].Position = c.second + offset;
                for(int i=0; i<NBPointer->SelectedNodes.size() && i<MoveStartPos.size(); i++)
                {
                    Node &n = NBPointer->Nodes[NBPointer->SelectedNodes[i]];
                    n.locX = MoveStartPos.at(i).x() + offset.x();
                    n.locY = MoveStartPos.at(i).y() + offset.y();
                    n.locZ = MoveStartPos.at(i).z() + offset.z();
                }
                NBPointer->Editing3D_CalculateSelectionCenter();
                const char *names[] = {"", "X", "Y", "Z"};
                TextOverlay = QString("Move %1: %2%3 m").arg(names[MoveAxis]).arg(delta >= 0.0f ? "+" : "").arg(delta, 0, 'f', 3);
                NBPointer->TextBoxoutdated=1;
            }
            updateGL();
        }
        else if(MovingNodes==2)
        {
            MovingNodes_CalculateMove(event);

            for(int i5=0; i5<NBPointer->SelectedNodes2.size(); i5++)
            {
                NBPointer->Nodes[NBPointer->SelectedNodes2[i5]].locX += -0.010f*(movement_x);

            }
            updateGL();
            NBPointer->TextBoxoutdated=1;
        }
        else if(MovingNodes==3)
        {
            MovingNodes_CalculateMove(event);

            for(int i5=0; i5<NBPointer->SelectedNodes2.size(); i5++)
            {
                NBPointer->Nodes[NBPointer->SelectedNodes2[i5]].locY += 0.010f*(movement_y);

            }
            updateGL();
        }
        else if(MovingNodes==4)
        {
            MovingNodes_CalculateMove(event);

            for(int i5=0; i5<NBPointer->SelectedNodes2.size(); i5++)
            {
                NBPointer->Nodes[NBPointer->SelectedNodes2[i5]].locZ += -0.010f*(movement_x);

            }
            updateGL();
            NBPointer->TextBoxoutdated=1;
        }
        else if(MovingNodes>0)
        {
            if(Moving3D_ModeX)
            {
                MovingNodes_CalculateMove(event);

                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locX += -0.010f*movement_x*qCos(DegreeToRadiansRatio*(zRot/16))*ZoomFactor;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locX += 0.010f*movement_y*qSin(DegreeToRadiansRatio*(zRot/16))*ZoomFactor;
                }
                NBPointer->Editing3D_CalculateSelectionCenter();
                updateGL();
            }
            else if(Moving3D_ModeY)
            {
                MovingNodes_CalculateMove(event);

                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locY += 0.010f*movement_x*qSin(DegreeToRadiansRatio*(zRot/16));
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locY += 0.010f*movement_y*qCos(DegreeToRadiansRatio*(zRot/16));

                }
                NBPointer->Editing3D_CalculateSelectionCenter();
                updateGL();
            }
            else if(Moving3D_ModeZ)
            {
                MovingNodes_CalculateMove(event);

                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                       NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locZ += -0.010f*movement_y*qSin(DegreeToRadiansRatio*(xRot/16));

                }
                NBPointer->Editing3D_CalculateSelectionCenter();
                updateGL();
            }
            NBPointer->TextBoxoutdated=1;
        }
        else if(ScalingNodes>0)
        {
            QVector2D ScalingVectorBegin;
            ScalingVectorBegin.setX(ScaleStartScreen.x()-ScalingCenterScreen.x());
            ScalingVectorBegin.setY(ScaleStartScreen.y()-ScalingCenterScreen.y());
            QVector2D ScalingVector;
            ScalingVector.setX(event->pos().x()-ScalingCenterScreen.x());
            ScalingVector.setY(event->pos().y()-ScalingCenterScreen.y());

            float ScalingFactor = ScalingVector.length()/ScalingVectorBegin.length();
            ScalingFactor = (ScalingFactor-1)*0.5f + 1;
            qDebug()<<  "scaling vector is " << ScalingVector;
            if(Scaling3D_ModeX)
            {
                qDebug() << "Scalingx";
                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                    float XCoordinate = NBPointer->TempNodes.at(i5).locX;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locX = XCoordinate*ScalingFactor + NBPointer->SelectionCenterPos.x();

                }
                updateGL();
            }
            else if(Scaling3D_ModeY)
            {
                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                    float YCoordinate = NBPointer->TempNodes.at(i5).locY;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locY = YCoordinate*ScalingFactor + NBPointer->SelectionCenterPos.y();

                }
                updateGL();
            }
            else if(Scaling3D_ModeZ)
            {
                for(int i5=0; i5<NBPointer->SelectedNodes.size(); i5++)
                {
                    float ZCoordinate = NBPointer->TempNodes.at(i5).locZ;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i5]].locZ = ZCoordinate*ScalingFactor + NBPointer->SelectionCenterPos.z();

                }
                updateGL();
            }
            NBPointer->TextBoxoutdated=1;
        }
        else if(RotatingNodes>0)
        {
            QVector2D RotationVec;
            RotationVec.setX(event->pos().x()-RotationCenterScreen.x());
            RotationVec.setY(event->pos().y()-RotationCenterScreen.y());
            float angle = qAcos(RotationVec.x()/RotationVec.length());
            float angle2 = qAsin(RotationVec.y()/RotationVec.length());

            QVector2D BeginVec;
            BeginVec.setX(RotationStartScreen.x()-RotationCenterScreen.x());
            BeginVec.setY(RotationStartScreen.y()-RotationCenterScreen.y());
            float angle3 = qAcos(BeginVec.x()/BeginVec.length());
            float angle4 = qAsin(BeginVec.y()/BeginVec.length());

            if(angle2<0)
            {
                if(angle4<0)
                {
                    angle = angle - angle3;
                }
                else
                {
                    if((pii-angle3)<angle) angle = pii+(pii-angle)-angle3;
                    else angle = -angle-angle3;
                    angle = -angle;
                }
            }
            else
            {
                if(angle4<0)
                {
                    if((pii-angle3)<angle) angle = pii+(pii-angle)-angle3;
                    else angle = -angle-angle3;
                }
                else angle = -(angle - angle3);
            }

            if(ManipulateByStep)
            {
                //Rounding to 10 degrees resolution
                angle = angle*(360.0f/(2*pii))/10;
                QString angletemp = QString::number(angle, 'f', 0);
                angle = angletemp.toFloat();
                angle = angle*((2*pii)/360.0f)*10;
            }
            else
            {
                //Rounding to 0.1 degrees resolution
                angle = angle*(360.0f/(2*pii));
                QString angletemp = QString::number(angle, 'f', 1);
                angle = angletemp.toFloat();
                angle = angle*((2*pii)/360.0f);
            }

            if(Rotating3D_ModeX)
            {
                //Correct the rotation direction based on camera angle
                if(zRot < 2880) angle = -angle;
                if(dRot < 2880) angle = -angle;

                float a1 = qCos(angle);
                float b1 = qSin(angle);
                float a2 = qSin(angle);
                float b2 = qCos(angle);

                for(int i=0; i<NBPointer->SelectedNodes.size();i++)
                {
                    float YCoordinate = NBPointer->TempNodes.at(i).locY;
                    float ZCoordinate = NBPointer->TempNodes.at(i).locZ;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locY = a1*YCoordinate - b1*ZCoordinate + NBPointer->SelectionCenterPos.y();
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locZ = a2*YCoordinate + b2*ZCoordinate + NBPointer->SelectionCenterPos.z();
                }
                QString Message = "Rotating X: ";
                Message.append(QString::number((angle*360.0f/(2*pii))));
                TextOverlay = Message;

            }
            else if(Rotating3D_ModeY)
            {
                if((zRot > 1440) && (zRot < 4320)) angle = -angle;
                if(dRot < 2880) angle = -angle;

                float a1 = qCos(angle);
                float b1 = qSin(angle);
                float a2 = qSin(angle);
                float b2 = qCos(angle);

                for(int i=0; i<NBPointer->SelectedNodes.size();i++)
                {
                    float XCoordinate = NBPointer->TempNodes.at(i).locX;
                    float ZCoordinate = NBPointer->TempNodes.at(i).locZ;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locX = a1*XCoordinate - b1*ZCoordinate + NBPointer->SelectionCenterPos.x();
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locZ = a2*XCoordinate + b2*ZCoordinate + NBPointer->SelectionCenterPos.z();
                }

                QString Message = "Rotating Y: ";
                Message.append(QString::number((angle*360.0f/(2*pii))));
                TextOverlay = Message;

            }
            else if(Rotating3D_ModeZ)
            {
                if((dRot > 4320) || (dRot < 1440)) angle = -angle;

                float a1 = qCos(angle);
                float b1 = qSin(angle);
                float a2 = qSin(angle);
                float b2 = qCos(angle);
                for(int i=0; i<NBPointer->SelectedNodes.size();i++)
                {
                    float YCoordinate = NBPointer->TempNodes.at(i).locY;
                    float XCoordinate = NBPointer->TempNodes.at(i).locX;
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locY = a1*YCoordinate - b1*XCoordinate + NBPointer->SelectionCenterPos.y();
                    NBPointer->Nodes[NBPointer->SelectedNodes[i]].locX = a2*YCoordinate + b2*XCoordinate + NBPointer->SelectionCenterPos.x();
                }

                QString Message = "Rotating Z: ";
                Message.append(QString::number((angle*360.0f/(2*pii))));
                TextOverlay = Message;

            }
            updateGL();
            NBPointer->TextBoxoutdated=1;
        }
        else if(RectSelect > 0)
        {
            /* 3D Rectangle selection ends */
            RectSelect_end.setX(event->pos().x());
            RectSelect_end.setY(event->pos().y());
            updateGL();
            QPoint x1;
            QPoint y1;

            /*
            y1 - - - - - - end
            |               |
            |               |
            start - - - - - x1
            */

            x1.setX(RectSelect_end.x());
            x1.setY(RectSelect_start.y());

            y1.setX(RectSelect_start.x());
            y1.setY(RectSelect_end.y());

            RectSel_1 = RayTraceVector(RectSelect_start.x(), RectSelect_start.y());
            RectSel_2 = RayTraceVector(x1.x(), x1.y());
            RectSel_3 = RayTraceVector(y1.x(), y1.y());
            RectSel_4 = RayTraceVector(RectSelect_end.x(), RectSelect_end.y());
        }

    } else if ((event->buttons() & Qt::RightButton) && Prefs().RightRotates) {

        RotateViewBy(8 * dx, 8 * dy);

    } else if (event->buttons() & Qt::MiddleButton) {

        /* Creo style navigation:
           middle button = rotate, Shift = pan, Ctrl = zoom */
        if(event->modifiers() & Qt::ShiftModifier)
        {
            // Camera right/up vectors in world space: rows of the view rotation
            QMatrix4x4 rotation;
            rotation.rotate(xRot / 16.0f, 1, 0, 0);
            rotation.rotate(zRot / 16.0f, 0, 0, 1);
            QVector3D right = rotation.row(0).toVector3D();
            QVector3D up = rotation.row(1).toVector3D();

            // World units per pixel at the pivot: the view is 0.5*distance high
            float unitsPerPixel = (0.5f * 10.0f * ZoomFactor) / qMax(1, yHeight);
            QVector3D move = (right * dx - up * dy) * unitsPerPixel;

            ViewOffsetX += move.x();
            ViewOffsetY += move.y();
            ViewOffsetZ += move.z();
            updateGL();
        }
        else if(event->modifiers() & Qt::ControlModifier)
        {
            float NewZoom = ZoomFactor * (1.0f + dy * 0.005f);
            if(NewZoom > 0.05f) ZoomFactor = NewZoom;
            ProjectionDirty = true;   //applied when drawn
            updateGL();
        }
        else RotateViewBy(8 * dx, 8 * dy);
    }
    //qDebug()<< "3D view "<< event->pos();
    lastPos = event->pos();

    /*
    qDebug() << "x " << xRot/16 << "z " << zRot/16;
    qDebug() << " xr " << qSin(((2*pii)/360)*(xRot/16));
    qDebug() << " zr " << qSin(((2*pii)/360)*(zRot/16));
    float dotpr = qSin(((2*pii)/360)*(zRot/16));
    qDebug() << "X-liike " << dotpr;
    float dotpr2 = qCos(((2*pii)/360)*(zRot/16));
    qDebug() << "Y-liike " << dotpr2;
    */
}

void GLWidget::mouseReleaseEvent(QMouseEvent *event)
{
    //Physics: right click without dragging = menu for the component under the mouse
    if(Physics && Physics->Shown && Physics->Valid && event->button() == Qt::RightButton
       && (event->pos() - PhysicsRightPress).manhattanLength() < 4)
    {
        RoRPhysicsSim &s = *Physics;
        int best = -1;
        float bestD = 15.0f;
        for(int i=0; i<s.N.size(); i++)
        {
            if(s.NodeState(i) == 2) continue;
            QPointF sp; float z;
            if(!ProjectToScreen(s.N.at(i).P, sp, z) || z >= 1.0f) continue;
            const float d = QLineF(sp, QPointF(event->pos())).length();
            if(d < bestD) { bestD = d; best = i; }
        }
        emit PhysicsContextMenu(best, mapToGlobal(event->pos()));
        return;
    }
    if(RotatePivotShow && (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton))
    {
        RotatePivotShow = false;
        updateGL();
    }
    //right click without dragging on a construction plane: its menu
    if(event->button() == Qt::RightButton && (event->pos() - RightPressPos).manhattanLength() < 4)
    {
        const int axis = PlaneAt(event->pos());
        if(axis >= 0) { emit PlaneContextMenu(axis, mapToGlobal(event->pos())); return; }
    }
    if(Physics && Physics->GrabNode >= 0)
    {
        Physics->GrabNode = -1;
        setCursor(Qt::OpenHandCursor);
        updateGL();
        return;
    }
    if(PrintDrag)
    {
        PrintDrag = 0;
        emit BlueprintChanged(true);
        updateGL();
        return;
    }
    if(SectionDragging)
    {
        SectionDragging = 0;
        emit SectionChanged();
        updateGL();
        return;
    }
    if(event->button() & Qt::LeftButton)
    {
        if(MovingNodes>0)
        {
            /* User has released the mouse, => stop moving nodes */
            if(MoveAxis > 0)
            {
                const char *names[] = {"", "X", "Y", "Z"};
                TextOverlay = QString("Moved %1: %2%3 m").arg(names[MoveAxis]).arg(MoveDelta >= 0.0f ? "+" : "").arg(MoveDelta, 0, 'f', 3);
                MoveAxis = 0;
                MoveStartPos.clear();
                if(MoveElementKind && MoveDelta != 0.0f)
                    for(const QPair<int, QVector3D> &c : MoveCinecams) emit ElementMoved(RoRCinecamKind, c.first);
                MoveCinecams.clear();
                MoveElementKind = 0;
                MoveElementIndex = -1;
                updateGL();
            }
            Moving3D_ModeX = 0;
            Moving3D_ModeY = 0;
            Moving3D_ModeZ = 0;
        }
        else if(ScalingNodes>0)
        {
            Scaling3D_ModeX = 0;
            Scaling3D_ModeY = 0;
            Scaling3D_ModeZ = 0;
            NBPointer->Editing3D_CalculateSelectionCenter();
        }
        else if(RotatingNodes>0)
        {
            Rotating3D_ModeX = 0;
            Rotating3D_ModeY = 0;
            Rotating3D_ModeZ = 0;
            TextOverlay.clear();
        }
        else if(RectSelect > 1)
        {
            /* 3D Rectangle selection ends */
            RectSelect_end.setX(event->pos().x());
            RectSelect_end.setY(event->pos().y());
            QPoint x1;
            QPoint y1;

            /*
            y1 - - - - - - end
            |               |
            |               |
            start - - - - - x1
            */

            x1.setX(RectSelect_end.x());
            x1.setY(RectSelect_start.y());

            y1.setX(RectSelect_start.x());
            y1.setY(RectSelect_end.y());

            RectSel_1 = RayTraceVector(RectSelect_start.x(), RectSelect_start.y());
            RectSel_2 = RayTraceVector(x1.x(), x1.y());
            RectSel_3 = RayTraceVector(y1.x(), y1.y());
            RectSel_4 = RayTraceVector(RectSelect_end.x(), RectSelect_end.y());

            const bool addSel = Select_AddToSelection || (event->modifiers() & Qt::ShiftModifier);
            NBPointer->SelectNodes3D(RectSel_1, RectSel_2, RectSel_3, RectSel_4, campos, addSel);
            //cinecams inside the rectangle are selected too (they are no nodes)
            {
                const QRectF r = QRectF(QPointF(RectSelect_start), QPointF(RectSelect_end)).normalized();
                int cam = -1;
                if(!addSel) NBPointer->SelectedCinecams.clear();
                for(int i=0; i<NBPointer->RoRExtra.Cinecams.size(); i++)
                {
                    QPointF sp; float z;
                    if(ProjectToScreen(NBPointer->RoRExtra.Cinecams.at(i).Position, sp, z) && z < 1.0f && r.contains(sp))
                    {
                        if(cam < 0) cam = i;
                        if(!NBPointer->SelectedCinecams.contains(i)) NBPointer->SelectedCinecams.append(i);
                    }
                }
                if(cam >= 0) { NBPointer->RoRSelectedKind = RoRCinecamKind; NBPointer->RoRSelectedIndex = cam; emit CinecamRectSelected(cam); }
                else if(!addSel && NBPointer->RoRSelectedKind == RoRCinecamKind) { NBPointer->RoRSelectedKind = RoRNone; NBPointer->RoRSelectedIndex = -1; }
            }
            NBPointer->Editing3D_CalculateSelectionCenter();
            RectSelect = 1;
            updateGL();
            emit RectSelectionDone();   //the 2D views and the other 3D view draw it too
        }

        //qDebug() << "Left released";

    }

}

/* Mouse wheel Zoom */
void GLWidget::wheelEvent(QWheelEvent * event)
{
    //over the section handle: move the section by one step
    if(Sections)
    {
        QPointF b, t;
        if(SectionHandle(b, t))
        {
            const QPointF m = event->position();
            const QPointF d = t - b;
            const double len2 = d.x()*d.x() + d.y()*d.y();
            double u = len2 > 1.0 ? ((m.x() - b.x())*d.x() + (m.y() - b.y())*d.y())/len2 : 0.0;
            u = qBound(-1.0, u, 1.0);
            if(QLineF(b + d*u, m).length() < 12.0)
            {
                const float step = (event->modifiers() & Qt::ControlModifier) ? 0.001f : Sections->Step;
                Sections->Planes[Sections->Active].Offset += (event->angleDelta().y() > 0 ? step : -step);
                SectionDragOffset = 0.0f;
                emit SectionChanged();
                updateGL();
                return;
            }
        }
    }
    this->updateGL();
    const float delta = event->angleDelta().y()*0.001f*Prefs().ZoomSpeed*(Prefs().ZoomInvert ? -1.0f : 1.0f);
    float NewZoom = ZoomFactor * (1.0f - qBound(-0.9f, delta, 0.9f));
    if(NewZoom > 0.05f) ZoomFactor = NewZoom;
    ProjectionDirty = true;   //applied when drawn
    updateGL();
}

void GLWidget::MovingNodes_CalculateMove(QMouseEvent *event)
{
    movement_x = lastPos.x();
    movement_y = lastPos.y();
    movement_x  -= event->pos().x();
    movement_y  -= event->pos().y();
}

void GLWidget::setNBPointer(NodeBeam* NBPointer1)
{
    NBPointer = NBPointer1;
}

/* Draw hubwheel or wheel */
void GLWidget::DrawWheel(float radius, float width, int rays)
{
    float step = (2.0f*pii)/rays;
    glPushMatrix();
    glRotatef(90, 0, 0, 1);
    glDisable(GL_LIGHTING);
    glBegin(GL_LINES);

    glColor3f(1.0, 1.0, 0.0);
    for (int i = 0; i < rays; i++)
    {
        glVertex3d(width, (radius*qSin(i*step)),radius*(qCos(i*step)));
        glVertex3d(width, (radius*qSin((i+1)*step)),radius*(qCos((i+1)*step)));

        glVertex3d(0, (radius*qSin(i*step)),(radius*qCos(i*step)));
        glVertex3d(0, (radius*qSin((i+1)*step)),(radius*qCos((i+1)*step)));

        glVertex3d(width, (radius*qSin(i*step)),(radius*qCos(i*step)));
        glVertex3d(0, (radius*qSin(i*step)),(radius*qCos(i*step)));
    }
    glEnd();
    glEnable(GL_LIGHTING);
    glPopMatrix();
}

/* Axis look like Creo: normal, under the mouse (lit up lightly) or being
   dragged (lit up strongly). state 0/1/2 */
static void CursorAxisColor(int axis, int state, float alpha = 1.0f)
{
    float r = axis == 1 ? 0.95f : (axis == 2 ? 0.25f : 0.3f);
    float g = axis == 1 ? 0.25f : (axis == 2 ? 0.85f : 0.5f);
    float b = axis == 1 ? 0.25f : (axis == 2 ? 0.3f : 1.0f);
    if(state == 1) { r += (1.0f - r)*0.5f; g += (1.0f - g)*0.5f; b += (1.0f - b)*0.5f; }
    else if(state == 2) { const QColor c = EdColor("axis_drag"); r = c.redF(); g = c.greenF(); b = c.blueF(); }
    glColor4f(r, g, b, alpha);
}
static float CursorAxisWidth(int state) { return state == 2 ? 3.5f : (state == 1 ? 3.0f : 2.0f); }
//soft wide glow behind a lit axis; draw the same lines again afterwards
static void CursorAxisGlow(int axis, int state, float dpr)
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    CursorAxisColor(axis, state, state == 2 ? 0.45f : 0.25f);
    glLineWidth((state == 2 ? 12.0f : 8.0f)*dpr);
}

/* Draw 3D Edit cursor */
/* Draw arrows for X, Y and Z axis */
void GLWidget::Draw3DCursor()
{
    /* Move cursor: thin shafts with small cone tips. The axis under the
       mouse (or the one being dragged) is yellow. In the picking pass each
       axis is drawn as a thicker solid in a pure color, so the thin arrows
       are still easy to grab. */
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    glDisable(GL_LIGHTING);
    glPushMatrix();

    const QVector3D center = GizmoCenter();
    glTranslatef(center.x(), center.y(), center.z());
    const float s = 0.6f*ZoomFactor;
    glScalef(s, s, s);

    const int seg = 12;
    for(int axis=1; axis<=3; axis++)
    {
        const QVector3D d = AxisVector(axis);
        QVector3D u, v;
        RoRBasis(d, u, v);
        if(CursorPickingPass)
        {
            glColor3ub(axis == 1 ? 255 : 0, axis == 2 ? 255 : 0, axis == 3 ? 255 : 0);
            const float r = 0.07f;
            glBegin(GL_QUAD_STRIP);
            for(int k=0; k<=8; k++)
            {
                float a = 2.0f*float(M_PI)*k/8.0f;
                QVector3D o = (u*qCos(a) + v*qSin(a))*r;
                QVector3D p0 = d*0.06f + o, p1 = d*1.04f + o;
                glVertex3f(p0.x(), p0.y(), p0.z());
                glVertex3f(p1.x(), p1.y(), p1.z());
            }
            glEnd();
            continue;
        }
        const int state = MoveAxis > 0 ? (axis == MoveAxis ? 2 : 0) : (axis == Moving3D_Mode ? 1 : 0);
        if(state)
        {
            CursorAxisGlow(axis, state, devicePixelRatioF());
            glBegin(GL_LINES);
            glVertex3f(d.x()*0.03f, d.y()*0.03f, d.z()*0.03f);
            glVertex3f(d.x()*1.02f, d.y()*1.02f, d.z()*1.02f);
            glEnd();
        }
        CursorAxisColor(axis, state);
        glLineWidth(CursorAxisWidth(state)*devicePixelRatioF());
        glBegin(GL_LINES);
        glVertex3f(d.x()*0.06f, d.y()*0.06f, d.z()*0.06f);
        glVertex3f(d.x()*0.86f, d.y()*0.86f, d.z()*0.86f);
        glEnd();
        //cone tip
        const float r = state == 2 ? 0.05f : (state == 1 ? 0.044f : 0.035f);
        const QVector3D base = d*0.86f, tip = d*1.0f;
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(tip.x(), tip.y(), tip.z());
        for(int k=0; k<=seg; k++)
        {
            float a = 2.0f*float(M_PI)*k/seg;
            QVector3D p = base + (u*qCos(a) + v*qSin(a))*r;
            glVertex3f(p.x(), p.y(), p.z());
        }
        glEnd();
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(base.x(), base.y(), base.z());
        for(int k=0; k<=seg; k++)
        {
            float a = 2.0f*float(M_PI)*k/seg;
            QVector3D p = base + (u*qCos(a) + v*qSin(a))*r;
            glVertex3f(p.x(), p.y(), p.z());
        }
        glEnd();
    }
    if(!CursorPickingPass)
    {
        glPointSize(6.0f*devicePixelRatioF());
        glColor3f(0.95f, 0.95f, 0.95f);
        glBegin(GL_POINTS);
        glVertex3f(0, 0, 0);
        glEnd();
    }
    glPopMatrix();

    //Guide line along the dragged axis and the start position
    if(MoveAxis > 0 && !CursorPickingPass)
    {
        const QVector3D d = AxisVector(MoveAxis);
        const QVector3D a = MoveStartCenter - d*1000.0f, b = MoveStartCenter + d*1000.0f;
        glLineWidth(1.0f*devicePixelRatioF());
        glLineStipple(1, 0xCCCC);
        glEnable(GL_LINE_STIPPLE);
        EdGlColor("axis_drag", 0.7f);
        glBegin(GL_LINES);
        glVertex3f(a.x(), a.y(), a.z());
        glVertex3f(b.x(), b.y(), b.z());
        glEnd();
        glDisable(GL_LINE_STIPPLE);
        glPointSize(6.0f*devicePixelRatioF());
        glBegin(GL_POINTS);
        glVertex3f(MoveStartCenter.x(), MoveStartCenter.y(), MoveStartCenter.z());
        glEnd();
    }
    if(lighting) glEnable(GL_LIGHTING);
}

/* Scale and rotate cursors drawn like the move cursor: thin lines, the
   axis being dragged yellow. Picking still uses the solid shapes below. */
void GLWidget::DrawSlimCursor(bool rotate)
{
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    glDisable(GL_LIGHTING);
    glPushMatrix();
    const QVector3D center = NBPointer->SelectionCenterPos;
    glTranslatef(center.x(), center.y(), center.z());
    glScalef(ZoomFactor, ZoomFactor, ZoomFactor);
    //dragged axis (lit strongly), otherwise the one under the mouse (lightly)
    const int drag = rotate ? (Rotating3D_ModeX ? 1 : Rotating3D_ModeY ? 2 : Rotating3D_ModeZ ? 3 : 0)
                            : (Scaling3D_ModeX ? 1 : Scaling3D_ModeY ? 2 : Scaling3D_ModeZ ? 3 : 0);
    const int hover = rotate ? Rotating3D_Mode : Scaling3D_Mode;
    for(int axis=1; axis<=3; axis++)
    {
        const QVector3D d(axis == 1 ? 1 : 0, axis == 2 ? 1 : 0, axis == 3 ? 1 : 0);
        QVector3D u, v;
        RoRBasis(d, u, v);
        const int state = drag ? (axis == drag ? 2 : 0) : (axis == hover ? 1 : 0);
        auto shape = [&]()
        {
            if(rotate)
            {
                //circle around the axis
                glBegin(GL_LINE_LOOP);
                for(int k=0; k<48; k++)
                {
                    const float a = 2.0f*float(M_PI)*k/48.0f;
                    const QVector3D p = u*qCos(a) + v*qSin(a);
                    glVertex3f(p.x(), p.y(), p.z());
                }
                glEnd();
            }
            else
            {
                glBegin(GL_LINES);
                glVertex3f(d.x()*0.06f, d.y()*0.06f, d.z()*0.06f);
                glVertex3f(d.x()*0.94f, d.y()*0.94f, d.z()*0.94f);
                glEnd();
            }
        };
        if(state)
        {
            CursorAxisGlow(axis, state, devicePixelRatioF());
            shape();
        }
        CursorAxisColor(axis, state);
        glLineWidth(CursorAxisWidth(state)*devicePixelRatioF());
        shape();
        if(!rotate)
        {
            //small cube at the end of the shaft
            const float h = state == 2 ? 0.055f : (state == 1 ? 0.048f : 0.04f);
            const QVector3D c = d*0.97f;
            const QVector3D corner[8] = { c-u*h-v*h-d*h, c+u*h-v*h-d*h, c+u*h+v*h-d*h, c-u*h+v*h-d*h,
                                          c-u*h-v*h+d*h, c+u*h-v*h+d*h, c+u*h+v*h+d*h, c-u*h+v*h+d*h };
            static const int faces[24] = {0,1,2,3, 4,5,6,7, 0,1,5,4, 2,3,7,6, 1,2,6,5, 0,3,7,4};
            glBegin(GL_QUADS);
            for(int i=0; i<24; i++) glVertex3f(corner[faces[i]].x(), corner[faces[i]].y(), corner[faces[i]].z());
            glEnd();
        }
    }
    glPointSize(6.0f*devicePixelRatioF());
    glColor3f(0.95f, 0.95f, 0.95f);
    glBegin(GL_POINTS);
    glVertex3f(0, 0, 0);
    glEnd();
    glLineWidth(1.0f);
    glPopMatrix();
    if(lighting) glEnable(GL_LIGHTING);
}

void GLWidget::Draw3DCursor_Scale()
{
    if(!CursorPickingPass) { DrawSlimCursor(false); return; }
    glPushMatrix();

    GLfloat centerx = NBPointer->SelectionCenterPos.x();
    GLfloat centery = NBPointer->SelectionCenterPos.y();
    GLfloat centerz = NBPointer->SelectionCenterPos.z();
    glTranslatef(centerx, centery, centerz);
    glScalef(ZoomFactor,ZoomFactor,ZoomFactor);
    //Y arrow
    glBegin(GL_TRIANGLES);
    glColor3f(0.0, 1.0, 0.0);

    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(-0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 1, -0.05f);

    glVertex3f(-0.05f, 0.05f, -0.05f);
    glVertex3f(-0.05f, 1, -0.05f);
    glVertex3f(0.05f, 1, -0.05f);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, 1, 0.05f);
    glVertex3f(-0.05f, 0.05f, 0.05f);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, 1, 0.05f);
    glVertex3f(-0.05f, 1, 0.05f);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 1, 0.05f);

    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 1, -0.05f);
    glVertex3f(0.05f, 1, 0.05f);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(-0.05f, 1, 0.05f);
    glVertex3f(-0.05f, 0.05f, -0.05f);

    glVertex3f(-0.05f, 0.05f, -0.05f);
    glVertex3f(-0.05f, 1, 0.05f);
    glVertex3f(-0.05f, 1, -0.05f);

    glVertex3f(-0.05f, 1, 0.05f);
    glVertex3f(0.05f, 1, 0.05f);
    glVertex3f(-0.05f, 1, -0.05f);

    glVertex3f(-0.05f, 1, -0.05f);
    glVertex3f(0.05f, 1, 0.05f);
    glVertex3f(0.05f, 1, -0.05f);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(-0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);

    glVertex3f(-0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);


    //X-arrow
    glColor3f(1.0, 0.0, 0.0);

    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(1, 0.05f, -0.05f);
    glVertex3f(0.05f, -0.05f, -0.05f);

    glVertex3f(0.05f, -0.05f, -0.05f);
    glVertex3f(1, 0.05f, -0.05f);
    glVertex3f(1, -0.05f, -0.05f);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(1, 0.05f, 0.05f);

    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(1, -0.05f, 0.05f);
    glVertex3f(1, 0.05f, 0.05f);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(1, 0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, -0.05f);

    glVertex3f(0.05f, 0.05f, -0.05f);
    glVertex3f(1, 0.05f, 0.05f);
    glVertex3f(1, 0.05f, -0.05f);

    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, -0.05f);
    glVertex3f(1, -0.05f, 0.05f);

    glVertex3f(0.05f, -0.05f, -0.05f);
    glVertex3f(1, -0.05f, -0.05f);
    glVertex3f(1, -0.05f, 0.05f);

    glVertex3f(1, -0.05f, 0.05f);
    glVertex3f(1, -0.05f, -0.05f);
    glVertex3f(1, 0.05f, 0.05f);

    glVertex3f(1, -0.05f, -0.05f);
    glVertex3f(1, 0.05f, -0.05f);
    glVertex3f(1, 0.05f, 0.05f);

    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, -0.05f);

    glVertex3f(0.05f, -0.05f, -0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, -0.05f);

    //Z-arrow
    glColor3f(0.0, 0.0, 1.0);

    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(-0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, 1);

    glVertex3f(-0.05f, -0.05f, 0.05f);
    glVertex3f(-0.05f, -0.05f, 1);
    glVertex3f(0.05f,  -0.05f, 1);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f,  0.05f, 1);
    glVertex3f(-0.05f, 0.05f, 0.05f);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, 1);
    glVertex3f(-0.05f, 0.05f, 1);

    glVertex3f(0.05f, 0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f,  0.05f, 1);

    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f,  -0.05f, 1);
    glVertex3f(0.05f,  0.05f, 1);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(-0.05f,  0.05f, 1);
    glVertex3f(-0.05f, -0.05f, 0.05f);

    glVertex3f(-0.05f, -0.05f, 0.05f);
    glVertex3f(-0.05f,  0.05f, 1);
    glVertex3f(-0.05f,  -0.05f, 1);

    glVertex3f(-0.05f,  0.05f, 1);
    glVertex3f(0.05f, 0.05f, 1);
    glVertex3f(-0.05f, -0.05f, 1);

    glVertex3f(-0.05f, -0.05f, 1);
    glVertex3f(0.05f, 0.05f, 1);
    glVertex3f(0.05f, -0.05f, 1);

    glVertex3f(-0.05f, 0.05f, 0.05f);
    glVertex3f(-0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);

    glVertex3f(-0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, -0.05f, 0.05f);
    glVertex3f(0.05f, 0.05f, 0.05f);

    glEnd();



    glPopMatrix();

}

void GLWidget::Draw3DCursor_Rotate()
{
    if(!CursorPickingPass) { DrawSlimCursor(true); return; }
    glPushMatrix();

    GLfloat centerx = NBPointer->SelectionCenterPos.x();
    GLfloat centery = NBPointer->SelectionCenterPos.y();
    GLfloat centerz = NBPointer->SelectionCenterPos.z();
    glTranslatef(centerx, centery, centerz);
    glScalef(ZoomFactor,ZoomFactor,ZoomFactor);

    glBegin(GL_TRIANGLES);
    glColor3f(1.0, 0.0, 0.0);

    float angle = DegreeToRadiansRatio*15;

    //Draw X circle
    glColor3f(1.0, 0.0, 0.0);
    for(int i=0; i<24; i++)
    {
        glVertex3f(-0.05f, qSin(angle*i)*1.00, qCos(angle*i)*1.00);
        glVertex3f(0.0, qSin(angle*i)*1.05, qCos(angle*i)*1.05);
        glVertex3f(-0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);

        glVertex3f(-0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*i)*1.05, qCos(angle*i)*1.05);
        glVertex3f(0.0, qSin(angle*(i+1))*1.05, qCos(angle*(i+1))*1.05);

        glVertex3f(-0.05f, qSin(angle*i)*1.00, qCos(angle*i)*1.00);
        glVertex3f(-0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*i)*0.95, qCos(angle*i)*0.95);

        glVertex3f(-0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*(i+1))*0.95, qCos(angle*(i+1))*0.95);
        glVertex3f(0.0, qSin(angle*i)*0.95, qCos(angle*i)*0.95);

        glVertex3f(0.05f, qSin(angle*i)*1.00, qCos(angle*i)*1.00);
        glVertex3f(0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*i)*1.05, qCos(angle*i)*1.05);

        glVertex3f(0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*(i+1))*1.05, qCos(angle*(i+1))*1.05);
        glVertex3f(0.0, qSin(angle*i)*1.05, qCos(angle*i)*1.05);

        glVertex3f(0.05f, qSin(angle*i)*1.00, qCos(angle*i)*1.00);
        glVertex3f(0.0, qSin(angle*i)*0.95, qCos(angle*i)*0.95);
        glVertex3f(0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);

        glVertex3f(0.05f, qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00);
        glVertex3f(0.0, qSin(angle*i)*0.95, qCos(angle*i)*0.95);
        glVertex3f(0.0, qSin(angle*(i+1))*0.95, qCos(angle*(i+1))*0.95);
    }

    //Draw Y circle
    glColor3f(0.0, 1.0, 0.0);
    for(int i=0; i<24; i++)
    {
        glVertex3f(qSin(angle*i)*1.00,-0.05f, qCos(angle*i)*1.00);
        glVertex3f(qSin(angle*i)*1.05,0.0, qCos(angle*i)*1.05);
        glVertex3f(qSin(angle*(i+1))*1.00,-0.05f, qCos(angle*(i+1))*1.00);

        glVertex3f(qSin(angle*(i+1))*1.00,-0.05f, qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*i)*1.05,0.0, qCos(angle*i)*1.05);
        glVertex3f(qSin(angle*(i+1))*1.05,0.0, qCos(angle*(i+1))*1.05);

        glVertex3f(qSin(angle*i)*1.00,-0.05f, qCos(angle*i)*1.00);
        glVertex3f(qSin(angle*(i+1))*1.00,-0.05f, qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*i)*0.95,0.0, qCos(angle*i)*0.95);

        glVertex3f(qSin(angle*(i+1))*1.00,-0.05f, qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*(i+1))*0.95,0.0, qCos(angle*(i+1))*0.95);
        glVertex3f(qSin(angle*i)*0.95,0.0, qCos(angle*i)*0.95);

        glVertex3f(qSin(angle*i)*1.00, 0.05f,  qCos(angle*i)*1.00);
        glVertex3f(qSin(angle*(i+1))*1.00, 0.05f,  qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*i)*1.05 ,0.0 , qCos(angle*i)*1.05);

        glVertex3f(qSin(angle*(i+1))*1.00, 0.05f,  qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*(i+1))*1.05, 0.0,  qCos(angle*(i+1))*1.05);
        glVertex3f(qSin(angle*i)*1.05, 0.0,  qCos(angle*i)*1.05);

        glVertex3f(qSin(angle*i)*1.00, 0.05f,  qCos(angle*i)*1.00);
        glVertex3f(qSin(angle*i)*0.95, 0.0,  qCos(angle*i)*0.95);
        glVertex3f(qSin(angle*(i+1))*1.00, 0.05f,  qCos(angle*(i+1))*1.00);

        glVertex3f(qSin(angle*(i+1))*1.00, 0.05f,  qCos(angle*(i+1))*1.00);
        glVertex3f(qSin(angle*i)*0.95, 0.0,  qCos(angle*i)*0.95);
        glVertex3f(qSin(angle*(i+1))*0.95, 0.0,  qCos(angle*(i+1))*0.95);
    }
    //Draw Z circle
    glColor3f(0.0, 0.0, 1.0);
    for(int i=0; i<24; i++)
    {
        glVertex3f(qSin(angle*i)*1.00, qCos(angle*i)*1.00, -0.05f);
        glVertex3f(qSin(angle*i)*1.05, qCos(angle*i)*1.05, 0.0);
        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, -0.05f);

        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, -0.05f);
        glVertex3f(qSin(angle*i)*1.05, qCos(angle*i)*1.05, 0.0);
        glVertex3f(qSin(angle*(i+1))*1.05, qCos(angle*(i+1))*1.05, 0.0);

        glVertex3f(qSin(angle*i)*1.00, qCos(angle*i)*1.00, -0.05f);
        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, -0.05f);
        glVertex3f(qSin(angle*i)*0.95, qCos(angle*i)*0.95, 0.0);

        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, -0.05f);
        glVertex3f(qSin(angle*(i+1))*0.95, qCos(angle*(i+1))*0.95, 0.0);
        glVertex3f(qSin(angle*i)*0.95, qCos(angle*i)*0.95, 0.0);

        glVertex3f(qSin(angle*i)*1.00, qCos(angle*i)*1.00, 0.05f);
        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, 0.05f);
        glVertex3f(qSin(angle*i)*1.05, qCos(angle*i)*1.05, 0.0);

        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, 0.05f);
        glVertex3f(qSin(angle*(i+1))*1.05, qCos(angle*(i+1))*1.05, 0.0);
        glVertex3f(qSin(angle*i)*1.05, qCos(angle*i)*1.05, 0.0);

        glVertex3f(qSin(angle*i)*1.00, qCos(angle*i)*1.00, 0.05f);
        glVertex3f(qSin(angle*i)*0.95, qCos(angle*i)*0.95, 0.0);
        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, 0.05f);

        glVertex3f(qSin(angle*(i+1))*1.00, qCos(angle*(i+1))*1.00, 0.05f);
        glVertex3f(qSin(angle*i)*0.95, qCos(angle*i)*0.95, 0.0);
        glVertex3f(qSin(angle*(i+1))*0.95, qCos(angle*(i+1))*0.95, 0.0);
    }

    glEnd();

    glPopMatrix();

}


/* Draw 3D cursor picking */
void GLWidget::Draw3DCursor_Picking(int Mode)
{
    //Each 3D cursor arrow is rendered with unique color, and color is checked
    //there, where the mouse is clicked, to detect which arrow the user wants to move

    //glDisable(GL_DITHER);
    //Nodes
    // Turn off lighting
    glDisable(GL_LIGHTING);

    // Turn off antialiasing
    glDisable (GL_BLEND);
    glDisable(GL_MULTISAMPLE);

    // Turn off texturing
    glDisable(GL_TEXTURE_2D);

    GLubyte pixel[3];
    GLint viewport[4];

    //Get values of OpenGL viewport. viewport[3] will be the height of the viewport
    glGetIntegerv(GL_VIEWPORT,viewport);

    if(Mode==0)
    {
        CursorPickingPass = 1;
        Draw3DCursor();
        CursorPickingPass = 0;
    }
    else if(Mode == 1 || Mode == 2)
    {
        //the old solid shapes are only used for picking (easy to grab)
        CursorPickingPass = 1;
        if(Mode == 1) Draw3DCursor_Scale(); else Draw3DCursor_Rotate();
        CursorPickingPass = 0;
    }

    // Mouse position is logical, the framebuffer is in device pixels (High-DPI)
    glReadPixels(qRound(lastPos.x()*devicePixelRatioF()), viewport[3]-qRound(lastPos.y()*devicePixelRatioF()), 1, 1, GL_RGB, GL_UNSIGNED_BYTE, (void *) pixel);
    //qDebug() << "3D cursor picking " << pixel[0] << ", " << pixel[1] << "," << pixel[2];

    if(Mode == 0)
    {
        if(pixel[0] == 255) Moving3D_Mode = 1;
        else if(pixel[1] == 255) Moving3D_Mode = 2;
        else if(pixel[2] == 255) Moving3D_Mode = 3;
        else Moving3D_Mode = 0;
    }
    else if(Mode == 1)
    {

        if(pixel[0] == 255) Scaling3D_Mode = 1;
        else if(pixel[1] == 255) Scaling3D_Mode = 2;
        else if(pixel[2] == 255) Scaling3D_Mode = 3;
        else Scaling3D_Mode = 0;
    }
    else if(Mode == 2)
    {
        if(pixel[0] == 255) Rotating3D_Mode = 1;
        else if(pixel[1] == 255) Rotating3D_Mode = 2;
        else if(pixel[2] == 255) Rotating3D_Mode = 3;
        else Rotating3D_Mode = 0;
    }


    glEnable(GL_LIGHTING);

    // Turn on antialiasing
    glEnable (GL_BLEND);
    glEnable(GL_MULTISAMPLE);

    // Turn on texturing
    glEnable(GL_TEXTURE_2D);

}

void GLWidget::DrawSphere(int segments, int diameter)
{
    double radius = diameter/2.0;
    double angle = 180/(segments);
    double angle1=0;
    QVector<double> xcoords;
    QVector<double> ycoords;
    QVector<double> scalefactors;
    for(int i=0; i < segments; i++)
    {
        xcoords.append(radius*sin(angle1));
        ycoords.append(radius*cos(angle1));
        qDebug() << "Angle is:";
        qDebug() << angle1;
        qDebug() << xcoords[i] << ", " << ycoords[i];
        scalefactors.append(xcoords[i]/radius);
        angle1 = angle1+angle;

    }

    glColor3f(0.0f,0.0f,1.0f); //blue color
//    glBegin(GL_QUAD_STRIP);

//    for(int i=0; i<segments; i++)
//    {

//        glVertex3f(xcoords[i], ycoords[i], 0);
//        glVertex3f(xcoords[i]*scalefactors[i], ycoords[i]*scalefactors[i], 0.2);

//    }
//    glEnd;

}

/* Calculate ray trace vector from camera center position
 * to mouse position on near clipping plane */
QVector4D GLWidget::RayTraceVector(int MouseX, int MouseY)
{
    /* Get modelview matrix and projection matrix */
    QMatrix4x4 modelview;
    QMatrix4x4 projection;
    GetViewMatrices(&modelview,&projection);

    /* Inverse both matrixes */
    bool InverseOk = 0;
    QMatrix4x4 inverse_modelview = modelview.inverted(&InverseOk);
    if(!InverseOk) qDebug() << "MATRIX INVERSE FAILURE";

    InverseOk = 0;
    QMatrix4x4 inverse_projection = projection.inverted(&InverseOk);
    if(!InverseOk) qDebug() << "MATRIX INVERSE FAILURE";

    /* Camera position is 4th column of the inverse_modelview matrix */
    QVector4D CameraPos = inverse_modelview.column(3);
    campos=CameraPos;

    /* Mouse position to normalized coordinates */
    float posX = (float)MouseX;
    float posY = (float)MouseY;
    posX = (posX/xWidth)*2.0f -1.0f;
    posY = -((posY/yHeight)*2.0f - 1.0f);

    /* Point on the near plane under the mouse, back to eye coordinates
       (with perspective division) and then to scene coordinates. This works
       for any camera distance/zoom (the old code used a fixed factor that
       only matched a camera distance of 10). */
    QVector4D MousePos(posX, posY, -1.0f, 1.0f);
    MousePos = inverse_projection*MousePos;
    if(qAbs(MousePos.w()) > 1e-12f) MousePos /= MousePos.w();
    MousePos = inverse_modelview*MousePos;

    /* Calculate the ray trace vector */
    QVector4D RayTraceVector = MousePos - CameraPos;
    RayTraceVector.setW(0.0f);
    RayTraceVector.normalize();

    return RayTraceVector;

}

/* Draw box for 3D rectangle selection tool */
void GLWidget::DrawRectSelect()
{
    /* Drawn in screen space, so it is always visible (the old version drew
       it 5 m in front of the camera, which was clipped once zoomed out) */
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, xWidth, yHeight, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_CULL_FACE); //the fill has either winding, depending on the drag direction
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const float x1 = RectSelect_start.x() + 0.5f, y1 = RectSelect_start.y() + 0.5f;
    const float x2 = RectSelect_end.x() + 0.5f, y2 = RectSelect_end.y() + 0.5f;
    EdGlColor("rect_fill");
    glBegin(GL_QUADS);
    glVertex2f(x1, y1); glVertex2f(x2, y1); glVertex2f(x2, y2); glVertex2f(x1, y2);
    glEnd();
    //dark solid line under a light dashed one: visible on dark and light backgrounds
    glLineWidth(1.5f*devicePixelRatioF());
    EdGlColor("rect_line");
    glBegin(GL_LINE_LOOP);
    glVertex2f(x1, y1); glVertex2f(x2, y1); glVertex2f(x2, y2); glVertex2f(x1, y2);
    glEnd();
    glLineWidth(1.0f*devicePixelRatioF());
    glLineStipple(1, 0xF0F0);
    glEnable(GL_LINE_STIPPLE);
    EdGlColor("rect_dash");
    glBegin(GL_LINE_LOOP);
    glVertex2f(x1, y1); glVertex2f(x2, y1); glVertex2f(x2, y2); glVertex2f(x1, y2);
    glEnd();
    glDisable(GL_LINE_STIPPLE);

    if(depth) glEnable(GL_DEPTH_TEST);
    if(lighting) glEnable(GL_LIGHTING);
    if(cull) glEnable(GL_CULL_FACE);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

/* Move 3D view around */
void GLWidget::keyPressEvent(QKeyEvent * event)
{
    /* Calculate camera direction vector */
    QVector3D CameraDirection = RayTraceVector(this->width()/2, this->height()/2).toVector3D();
    CameraDirection.normalize();

    QVector3D CameraUpVector(0,0,1);

    QVector3D CameraLeft = QVector3D::crossProduct(CameraDirection,CameraUpVector);

    if(event->key() == Qt::Key_Left || event->key() == Qt::Key_A)
    {
        ViewOffsetX += CameraLeft.x()*0.2f;
        ViewOffsetY += CameraLeft.y()*0.2f;
        updateGL();
    }
    else if(event->key() == Qt::Key_Right || event->key() == Qt::Key_D)
    {
        ViewOffsetX -= CameraLeft.x()*0.2f;
        ViewOffsetY -= CameraLeft.y()*0.2f;
        updateGL();
    }
    else if(event->key() == Qt::Key_Equal || event->key() == Qt::Key_W)
    {
        ViewOffsetX -= CameraDirection.x()*0.2f;
        ViewOffsetY -= CameraDirection.y()*0.2f;
       // ViewOffsetZ -= CameraDirection.z()*0.2f;
        updateGL();
    }
    else if(event->key() == Qt::Key_Minus || event->key() == Qt::Key_S)
    {
        ViewOffsetX += CameraDirection.x()*0.2f;
        ViewOffsetY += CameraDirection.y()*0.2f;
       // ViewOffsetZ += CameraDirection.z()*0.2f;
        updateGL();
    }
    else if(event->key() == Qt::Key_Up || event->key() == Qt::Key_E)
    {
        ViewOffsetZ -= 0.1f;
        updateGL();
    }
    else if(event->key() == Qt::Key_Down || event->key() == Qt::Key_Q)
    {
        ViewOffsetZ += 0.1f;
        updateGL();
    }
    /* Move/Scale/Rotate by step */
    else if(event->key() == Qt::Key_Control)
    {
        ManipulateByStep=1;
    }
    else if(event->key() == Qt::Key_Shift)
    {
        this->Select_AddToSelection = 1;
    }
}

void GLWidget::keyReleaseEvent(QKeyEvent * event)
{
    if(event->key() == Qt::Key_Shift)
    {
            this->Select_AddToSelection = 0;
    }
    else if(event->key() == Qt::Key_Control)
    {
        ManipulateByStep=0;
    }
}

/* Get projection and model view matrix as transposed */
void GLWidget::GetViewMatrices(QMatrix4x4 * ModelviewMatrix, QMatrix4x4 * ProjectionMatrix)
{
    /* Built from the view state (same transforms as paintGL/resizeGL)
       instead of reading the OpenGL state: in mouse events the current GL
       context can belong to another view, which gave wrong selections */
    QMatrix4x4 modelview;
    modelview.translate(0.0f, 0.0f, -10.0f*ZoomFactor);
    modelview.rotate(xRot / 16.0f, 1.0f, 0.0f, 0.0f);
    modelview.rotate(zRot / 16.0f, 0.0f, 0.0f, 1.0f);
    modelview.translate(ViewOffsetX, ViewOffsetY, ViewOffsetZ);

    QMatrix4x4 projection;
    const float x = (float(xWidth) / qMax(1, yHeight))*ZoomFactor;
    projection.frustum(-x, x, -ZoomFactor, ZoomFactor, 4.0f*ZoomFactor, 1000.0f*ZoomFactor);

    *ModelviewMatrix = modelview;
    *ProjectionMatrix = projection;
}

/* Scene point to widget coordinates (logical pixels); false if behind the camera */
bool GLWidget::ProjectToScreen(const QVector3D &p, QPointF &screen, float &depth)
{
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    QVector4D v = projection*modelview*QVector4D(p, 1.0f);
    if(v.w() <= 1e-6f) return false;
    screen = QPointF((v.x()/v.w() + 1.0f)*0.5f*xWidth, (1.0f - v.y()/v.w())*0.5f*yHeight);
    depth = v.z()/v.w();
    return true;
}

/* Node or beam under the mouse. Nodes win within 8 px, beams within 5 px;
   with several candidates the nearest on screen, then the nearest to the camera */
bool GLWidget::PickAt(const QPoint &pos, int &node, int &beam, int &kind, int &index)
{
    node = -1;
    beam = -1;
    kind = 0;
    index = -1;
    if(!NBPointer) return false;
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    const QMatrix4x4 m = projection*modelview;
    const int count = NBPointer->Nodes.size();
    QVector<QPointF> sp(count);
    QVector<float> depth(count, 0.0f);
    QVector<char> ok(count, 0), visible(count, 0);
    int i3 = 0;
    for(int g=0; g<NBPointer->NodeGroups.size(); g++)
        for(int i=0; i<NBPointer->NodeGroups.at(g).NodeAmount; i++, i3++)
            if(i3 < count) visible[i3] = NBPointer->NodeGroups.at(g).draw ? 1 : 0;
    if(Sections) for(int i=0; i<count; i++)
        if(visible[i] && !Sections->Visible(QVector3D(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ), 1e-4f)) visible[i] = 0;
    for(int i=0; i<count; i++)
    {
        const Node &n = NBPointer->Nodes.at(i);
        QVector4D v = m*QVector4D(n.locX, n.locY, n.locZ, 1.0f);
        if(v.w() <= 1e-6f) continue;
        sp[i] = QPointF((v.x()/v.w() + 1.0f)*0.5f*xWidth, (1.0f - v.y()/v.w())*0.5f*yHeight);
        depth[i] = v.z()/v.w();
        ok[i] = 1;
    }
    const QPointF mp(pos);
    float best = 8.0f*8.0f, bestDepth = 2.0f;
    for(int i=0; i<count; i++)
    {
        if(!ok[i] || !visible[i]) continue;
        QPointF d = sp[i] - mp;
        float d2 = float(d.x()*d.x() + d.y()*d.y());
        if(d2 < best - 4.0f || (d2 <= best + 4.0f && depth[i] < bestDepth))
        {
            best = qMin(best, d2);
            bestDepth = depth[i];
            node = i;
        }
    }
    if(node >= 0 && !PreferRoRElements) return true;
    const int nodeFound = node;

    //RoR elements: points (cinecam, flares, props) like nodes, lines like beams
    BuildRoRPickables();
    auto project = [&](const QVector3D &p, QPointF &s, float &z) -> bool
    {
        QVector4D v = m*QVector4D(p, 1.0f);
        if(v.w() <= 1e-6f) return false;
        s = QPointF((v.x()/v.w() + 1.0f)*0.5f*xWidth, (1.0f - v.y()/v.w())*0.5f*yHeight);
        z = v.z()/v.w();
        return true;
    };
    float bestPoint = 8.0f*8.0f, bestPointDepth = 2.0f;
    for(int i=0; i<RoRPickables.size(); i++)
    {
        const RoRPickPrim &pr = RoRPickables.at(i);
        if(!pr.point) continue;
        QPointF s; float z;
        if(!project(pr.a, s, z)) continue;
        QPointF d = s - mp;
        float d2 = float(d.x()*d.x() + d.y()*d.y());
        if(d2 < bestPoint - 4.0f || (d2 <= bestPoint + 4.0f && z < bestPointDepth))
        {
            bestPoint = qMin(bestPoint, d2);
            bestPointDepth = z;
            kind = pr.kind;
            index = pr.index;
        }
    }
    if(kind) { node = -1; return true; }
    float bestElement = 5.0f*5.0f, bestElementDepth = 2.0f;
    for(int i=0; i<RoRPickables.size(); i++)
    {
        const RoRPickPrim &pr = RoRPickables.at(i);
        if(pr.point) continue;
        QPointF a, c; float za, zc;
        if(!project(pr.a, a, za) || !project(pr.b, c, zc)) continue;
        QPointF ab = c - a;
        float len2 = float(ab.x()*ab.x() + ab.y()*ab.y());
        float t = len2 > 1e-6f ? float(((mp.x()-a.x())*ab.x() + (mp.y()-a.y())*ab.y())/len2) : 0.0f;
        t = qBound(0.0f, t, 1.0f);
        QPointF d = a + ab*t - mp;
        float d2 = float(d.x()*d.x() + d.y()*d.y());
        float z = za + (zc - za)*t;
        if(d2 < bestElement - 2.0f || (d2 <= bestElement + 2.0f && z < bestElementDepth))
        {
            bestElement = qMin(bestElement, d2);
            bestElementDepth = z;
            kind = pr.kind;
            index = pr.index;
        }
    }

    best = 5.0f*5.0f;
    bestDepth = 2.0f;
    int b = 0;
    for(int g=0; g<NBPointer->BeamGroups.size(); g++)
    {
        for(int i=0; i<NBPointer->BeamGroups.at(g).BeamAmount; i++, b++)
        {
            if(b >= NBPointer->Beams.size()) break;
            if(!NBPointer->BeamGroups.at(g).draw || !NBPointer->Beams.at(b).draw) continue;
            int n1 = NBPointer->Beams.at(b).Node1GlobalID, n2 = NBPointer->Beams.at(b).Node2GlobalID;
            if(n1 < 0 || n2 < 0 || n1 >= count || n2 >= count || !ok[n1] || !ok[n2]) continue;
            QPointF a = sp[n1], ab = sp[n2] - sp[n1];
            float len2 = float(ab.x()*ab.x() + ab.y()*ab.y());
            float t = len2 > 1e-6f ? float(((mp.x()-a.x())*ab.x() + (mp.y()-a.y())*ab.y())/len2) : 0.0f;
            t = qBound(0.0f, t, 1.0f);
            QPointF c = a + ab*t, d = c - mp;
            float d2 = float(d.x()*d.x() + d.y()*d.y());
            float z = depth[n1] + (depth[n2] - depth[n1])*t;
            if(d2 < best - 2.0f || (d2 <= best + 2.0f && z < bestDepth))
            {
                best = qMin(best, d2);
                bestDepth = z;
                beam = b;
            }
        }
    }
    if(PreferRoRElements)
    {
        if(kind) { node = -1; beam = -1; return true; }
        node = nodeFound;
        if(node >= 0) { beam = -1; return true; }
    }
    //a beam wins only if it is closer than the RoR element
    if(beam >= 0 && kind && best <= bestElement) { kind = 0; index = -1; }
    else if(kind) beam = -1;
    return beam >= 0 || kind != 0;
}

/* Points and segments to pick the RoR elements with, from the same
   geometry as they are drawn (only visible elements) */
void GLWidget::BuildRoRPickables()
{
    RoRPickables.clear();
    if(!NBPointer) return;
    const RoRExtras &e = NBPointer->RoRExtra;
    const RoRViewOptions &o = NBPointer->RoRView;
    QHash<QString, int> NodeIndex;
    NodeIndex.reserve(NBPointer->Nodes.size());
    for(int i=0; i<NBPointer->Nodes.size(); i++) NodeIndex.insert(NBPointer->Nodes.at(i).NodeName, i);
    auto nodePos = [&](const QString &name, QVector3D &out) -> bool
    {
        int i = NodeIndex.value(name, -1);
        if(i < 0) return false;
        out = QVector3D(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ);
        return true;
    };
    //also the nodes RoR generates for wheels and the cinecam (e.g. used by tire flexbodies)
    auto pos = [&](const QString &name, QVector3D &out) -> bool
    {
        return nodePos(name, out) || NBPointer->RoRGeneratedNodePos(name, nodePos, out);
    };
    auto relpos = [&](const QString &r, const QString &x, const QString &y, float ox, float oy, float oz, QVector3D &out) -> bool
    {
        QVector3D pr, px, py;
        if(!pos(r, pr) || !pos(x, px) || !pos(y, py)) return false;
        QVector3D vx = px - pr, vy = py - pr;
        QVector3D normal = QVector3D::crossProduct(vy, vx).normalized();
        out = pr + vx*ox + vy*oy + normal*oz;
        return true;
    };
    auto seg = [&](int kind, int index, const QVector3D &a, const QVector3D &b) { RoRPickables.append({kind, index, a, b, false}); };
    auto pt = [&](int kind, int index, const QVector3D &a) { RoRPickables.append({kind, index, a, a, true}); };
    auto nodeSeg = [&](int kind, int index, const QString &n1, const QString &n2)
    {
        QVector3D a, b;
        if(pos(n1, a) && pos(n2, b)) seg(kind, index, a, b);
    };

    if(o.Wheels)
        for(int i=0; i<e.Wheels.size(); i++)
        {
            const RoRWheel &w = e.Wheels.at(i);
            QVector3D a, b;
            if(!pos(w.Node1, a) || !pos(w.Node2, b)) continue;
            //same circles as drawn: in the planes of the two axis nodes (as RoR builds them)
            QVector3D axis = (b - a).normalized(), u, v;
            if(axis.isNull()) continue;
            const QVector3D c1 = a, c2 = b;
            seg(RoRWheelKind, i, c1, c2);
            RoRBasis(axis, u, v);
            for(const QVector3D &c : {c1, c2})
                for(int k=0; k<16; k++)
                {
                    float a0 = 2.0f*float(M_PI)*k/16.0f, a1 = 2.0f*float(M_PI)*(k+1)/16.0f;
                    seg(RoRWheelKind, i, c + (u*qCos(a0) + v*qSin(a0))*w.Radius, c + (u*qCos(a1) + v*qSin(a1))*w.Radius);
                }
        }
    if(o.Axles)
        for(int i=0; i<e.Axles.size(); i++)
        {
            QVector3D a1, a2, b1, b2;
            if(pos(e.Axles.at(i).Wheel1[0], a1) && pos(e.Axles.at(i).Wheel1[1], a2) && pos(e.Axles.at(i).Wheel2[0], b1) && pos(e.Axles.at(i).Wheel2[1], b2))
                seg(RoRAxleKind, i, (a1 + a2)/2, (b1 + b2)/2);
        }
    if(o.Wings)
        for(int i=0; i<e.Wings.size(); i++)
        {
            const RoRWing &w = e.Wings.at(i);
            static const int edges[][2] = {{0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7}};
            for(const auto &ed : edges) nodeSeg(RoRWingKind, i, w.Node[ed[0]], w.Node[ed[1]]);
        }
    if(o.Propellers)
        for(int i=0; i<e.Propellers.size(); i++)
        {
            const RoRPropeller &p = e.Propellers.at(i);
            nodeSeg(RoRPropellerKind, i, p.Ref, p.Back);
            for(int k=0; k<4; k++) nodeSeg(RoRPropellerKind, i, p.Ref, p.Blade[k]);
        }
    if(o.Turbojets)
        for(int i=0; i<e.Turbojets.size(); i++) nodeSeg(RoRTurbojetKind, i, e.Turbojets.at(i).Front, e.Turbojets.at(i).Back);
    if(o.FuseDrag)
        for(int i=0; i<e.FuseDrags.size(); i++) nodeSeg(RoRFuseDragKind, i, e.FuseDrags.at(i).Front, e.FuseDrags.at(i).Back);
    if(o.Screwprops)
        for(int i=0; i<e.Screwprops.size(); i++)
        {
            nodeSeg(RoRScrewpropKind, i, e.Screwprops.at(i).Ref, e.Screwprops.at(i).Back);
            nodeSeg(RoRScrewpropKind, i, e.Screwprops.at(i).Ref, e.Screwprops.at(i).Top);
        }
    for(int i=0; i<e.MeshMarkers.size(); i++)
    {
        const RoRMeshMarker &m = e.MeshMarkers.at(i);
        if(!(m.Flexbody ? o.FlexbodyMarkers : o.PropMarkers) && !o.Meshes) continue;
        QVector3D p;
        if(relpos(m.Ref, m.X, m.Y, m.OffsetX, m.OffsetY, m.OffsetZ, p)) pt(RoRMeshKind, i, p);
    }
    if(o.Flares)
        for(int i=0; i<e.Flares.size(); i++)
        {
            const RoRFlare &f = e.Flares.at(i);
            QVector3D p;
            if(relpos(f.Ref, f.X, f.Y, f.OffsetX, f.OffsetY, f.OffsetZ, p)) pt(RoRFlareKind, i, p);
        }
    if(o.Cameras)
        for(int i=0; i<e.Cameras.size(); i++)
        {
            nodeSeg(RoRCameraKind, i, e.Cameras.at(i).Center, e.Cameras.at(i).Back);
            nodeSeg(RoRCameraKind, i, e.Cameras.at(i).Center, e.Cameras.at(i).Left);
        }
    if(o.Cinecam)
        for(int i=0; i<e.Cinecams.size(); i++) pt(RoRCinecamKind, i, e.Cinecams.at(i).Position);
    if(o.Connections)
        for(int i=0; i<e.Info.Connections.size(); i++)
            nodeSeg(RoRConnectionKind, i, e.Info.Connections.at(i).first, e.Info.Connections.at(i).second);
}

/* Draw the pick geometry of the selected (orange) and hovered (yellow) element */
void GLWidget::DrawRoRHighlights()
{
    const int selKind = NBPointer->RoRSelectedKind, selIndex = NBPointer->RoRSelectedIndex;
    if(!selKind && !HighlightKind && NBPointer->SelectedCinecams.isEmpty()) return;
    BuildRoRPickables();
    glDisable(GL_DEPTH_TEST);
    for(int pass=0; pass<2; pass++)
    {
        const int k = pass == 0 ? selKind : HighlightKind;
        const int idx = pass == 0 ? selIndex : HighlightIndex;
        if(!k && !(pass == 0 && !NBPointer->SelectedCinecams.isEmpty())) continue;
        if(pass == 0) EdGlColor("selected");
        else EdGlColor("hover");
        glLineWidth(4.0f*devicePixelRatioF());
        glPointSize(16.0f*devicePixelRatioF());
        for(int i=0; i<RoRPickables.size(); i++)
        {
            const RoRPickPrim &pr = RoRPickables.at(i);
            const bool cam = pass == 0 && pr.kind == RoRCinecamKind && NBPointer->CinecamSelected(pr.index);
            if(!cam && (pr.kind != k || pr.index != idx)) continue;
            if(pr.point) { glBegin(GL_POINTS); RoRVertex(pr.a); glEnd(); }
            else { glBegin(GL_LINES); RoRVertex(pr.a); RoRVertex(pr.b); glEnd(); }
        }
    }
    /* Selected camera or cinecam: arrow in the viewing direction. RoR
       cameras look from the back node to the center node; the cinecam
       looks in the direction of the first camera. */
    if(selKind == RoRCameraKind || selKind == RoRCinecamKind)
    {
        const RoRExtras &e = NBPointer->RoRExtra;
        auto pos = [this](const QString &name, QVector3D &out) -> bool
        {
            for(int i=0; i<NBPointer->Nodes.size(); i++)
                if(NBPointer->Nodes.at(i).NodeName == name)
                {
                    out = QVector3D(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ);
                    return true;
                }
            return false;
        };
        auto direction = [&](int camera, QVector3D &from, QVector3D &dir, float &len) -> bool
        {
            if(camera < 0 || camera >= e.Cameras.size()) return false;
            QVector3D c, b, l;
            if(!pos(e.Cameras.at(camera).Center, c) || !pos(e.Cameras.at(camera).Back, b)) return false;
            dir = c - b;
            if(dir.lengthSquared() < 1e-10f) return false;
            from = c;
            len = qMax(0.5f, 1.5f*dir.length());
            dir.normalize();
            return true;
        };
        QVector3D from, dir;
        float len = 1.0f;
        bool ok = false;
        if(selKind == RoRCameraKind) ok = direction(selIndex, from, dir, len);
        else if(selIndex >= 0 && selIndex < e.Cinecams.size())
        {
            QVector3D dummy;
            ok = direction(0, dummy, dir, len);
            from = e.Cinecams.at(selIndex).Position;
            len = 1.0f;
        }
        if(ok)
        {
            glColor4f(1.0f, 0.55f, 0.0f, 1.0f);
            glLineWidth(3.0f*devicePixelRatioF());
            RoRArrow(from, dir, len);
        }
    }
    glEnable(GL_DEPTH_TEST);
}

/* Center of the move arrows: the selected nodes, or the selected cinecam */
QVector3D GLWidget::GizmoCenter() const
{
    if(MoveAxis > 0) return MoveStartCenter + AxisVector(MoveAxis)*MoveDelta;
    if(NBPointer->SelectedNodes.isEmpty())
    {
        const QVector<int> cams = NBPointer->AllSelectedCinecams();
        if(!cams.isEmpty())
        {
            QVector3D c;
            for(int i : cams) c += NBPointer->RoRExtra.Cinecams.at(i).Position;
            return c/float(cams.size());
        }
    }
    return NBPointer->SelectionCenterPos;
}

/* Double click on a RoR element opens its settings */
void GLWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if(event->button() != Qt::LeftButton) return;
    int node, beam, kind, index;
    PickAt(event->pos(), node, beam, kind, index);
    if(kind) emit ElementActivated(kind, index);
}

QVector3D GLWidget::AxisVector(int axis)
{
    if(axis == 1) return QVector3D(1, 0, 0);
    if(axis == 2) return QVector3D(0, 1, 0);
    return QVector3D(0, 0, 1);
}

/* Position along the move axis (through the start center) that is closest
   to the mouse ray. False if the axis points almost straight at the camera */
bool GLWidget::AxisParamAt(const QPoint &pos, int axis, float &param)
{
    QVector3D R = RayTraceVector(pos.x(), pos.y()).toVector3D();
    QVector3D C = campos.toVector3D();
    QVector3D A = AxisVector(axis);
    QVector3D w0 = MoveStartCenter - C;
    float b = QVector3D::dotProduct(A, R);
    float c = QVector3D::dotProduct(R, R);
    float d = QVector3D::dotProduct(A, w0);
    float e = QVector3D::dotProduct(R, w0);
    float denom = c - b*b;
    if(denom < 1e-4f) return false;
    param = (b*e - c*d)/denom;
    return true;
}

void GLWidget::LoadDae()
{

}

bool GLWidget::AddingJbeam_Enable(QString keyword)
{
    bool ok=0;
    for(int i=0;i<NBPointer->ListTypes.size();i++)
    {
        if(NBPointer->ListTypes.at(i).keyword == keyword)
        {
            if(NBPointer->ListTypes.at(i).nodeamount>0)
            {
                AddingJbeam_id = i;
                AddingJbeam = 0;
                NodePicking = 1;
                TextOverlay = NBPointer->ListTypes.at(i).nodenames.at(0);
                ok=1;
            }
        }
    }
    if(!ok)
    {
        AddingJbeam = 0;

        return false;
    }
    else return true;
}

void GLWidget::AddingJbeam_Disable()
{
    AddingJbeam = -1;
    NodePicking = 0;
    BeamSuggestion = 0;
    TextOverlay.clear();
}

void GLWidget::EnableNodePicker()
{
    NodePicking = 1;
    PrintPickedNodeName = 1;
}

void GLWidget::DisableNodePicker()
{
    NodePicking = 0;
    PrintPickedNodeName = 0;
}

/* Reference model loading, create buffer object and vertex array object */
bool GLWidget::LoadRefMesh(QString filename)
{
    QVector <float> verts;

    //Load OBJ file
    if(this->LoadObj(filename, verts))
    {
        verts_size = verts.size();

        //Create buffer object
        if(buffer.size()>0) buffer.destroy();
        buffer.create();
        buffer.bind();
        buffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
        buffer.allocate(verts.constData(), verts.size()*sizeof(GLfloat));

        //Create vertex array object
        if(VAO.isCreated()) VAO.destroy();
        VAO.create();
        VAO.bind();

        QOpenGLFunctions *f = QOpenGLContext::currentContext()->functions();
        buffer.bind();
        f->glEnableVertexAttribArray(0);
        f->glEnableVertexAttribArray(1);
        f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(GLfloat), 0);
        f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(GLfloat), 0);
        buffer.release();
        VAO.release();
    }
    return true;
}

/* Load vertices, normals and faces from OBJ file and store in QVector */
bool GLWidget::LoadObj(QString filename, QVector<float> &vertices)
{
    QVector <QVector <float> > tempvertices;
    QVector <QVector <float> > tempnormals;

    QFileInfo fileinfo(filename);
    if(fileinfo.exists())
    {
        QFile file(filename);
        if(file.open(QIODevice::ReadOnly))
        {
            QString contents = file.readAll();
            file.close();

            QStringList rows = contents.split("\n");
            for(int i=0; i<rows.size(); i++)
            {
                rows[i] = rows.at(i).simplified();
                QStringList row = rows.at(i).split(QRegularExpression(" +"));
                if((row.at(0) == "v") && (row.length()>=4))
                {
                    QVector <float> vertex;
                    vertex.append(row.at(1).toFloat());
                    vertex.append(row.at(3).toFloat());
                    vertex.append(row.at(2).toFloat());
                    vertex[1] = -vertex.at(1);
                    tempvertices.append(vertex);
                }
                else if((row.at(0) == "vn") && (row.length()==4))
                {
                    QVector <float> normal;
                    normal.append(row.at(1).toFloat());
                    normal.append(row.at(3).toFloat());
                    normal.append(row.at(2).toFloat());
                    tempnormals.append(normal);
                }
            }

            for(int i=0; i<rows.size(); i++)
            {
                QStringList row = rows.at(i).split(QRegularExpression(" +"));
                if((row.at(0) == "f") && (row.length()>=4))
                {
                    QStringList tempface;
                    for(int i2=1; i2<row.length();i2++)
                    {
                        int textcoord = row.at(i2).indexOf("/");
                        if(textcoord >= 0)
                        {
                            QString temp;
                            for(int i3=0; i3<row.at(i2).length();i3++)
                            {
                                if(row.at(i2).at(i3) == '/') break;
                                else temp.append(row.at(i2).at(i3));
                            }
                            tempface.append(temp);
                        }
                        else tempface.append(row.at(i2));
                    }
                    if(tempface.size() == 3)
                    {
                        //it is a triangle
                        for(int i2=0; i2<tempface.size(); i2++)
                        {
                            int vertexloc = tempface.at(i2).toInt()-1;
                            if((vertexloc<tempvertices.size()) && (vertexloc>-1))
                            {
                                vertices.append(tempvertices.at(vertexloc).at(0));
                                vertices.append(tempvertices.at(vertexloc).at(1));
                                vertices.append(tempvertices.at(vertexloc).at(2));
                                vertices.append(1);
                                vertices.append(0);
                                vertices.append(0);
                            }
                        }
                    }
                    else if(tempface.size() >= 4)
                    {
                        //Turn quad to two triangles
                        QStringList face1, face2;
                        face1.append(tempface.at(0));
                        face1.append(tempface.at(1));
                        face1.append(tempface.at(2));
                        face2.append(tempface.at(0));
                        face2.append(tempface.at(2));
                        face2.append(tempface.at(3));

                        for(int i2=0; i2<face1.size(); i2++)
                        {
                            int vertexloc = face1.at(i2).toInt()-1;
                            if((vertexloc<tempvertices.size()) && (vertexloc>-1))
                            {
                                vertices.append(tempvertices.at(vertexloc).at(0));
                                vertices.append(tempvertices.at(vertexloc).at(1));
                                vertices.append(tempvertices.at(vertexloc).at(2));
                                vertices.append(1);
                                vertices.append(0);
                                vertices.append(0);
                            }
                        }

                        for(int i2=0; i2<face2.size(); i2++)
                        {
                            int vertexloc = face2.at(i2).toInt()-1;
                            if((vertexloc<tempvertices.size()) && (vertexloc>-1))
                            {
                                vertices.append(tempvertices.at(vertexloc).at(0));
                                vertices.append(tempvertices.at(vertexloc).at(1));
                                vertices.append(tempvertices.at(vertexloc).at(2));
                                vertices.append(1);
                                vertices.append(0);
                                vertices.append(0);
                            }
                        }
                    }
                }
            }
            return true;
        }
        else return false;
    }
    else return false;
}


/* ===== Section views ===== */

void GLWidget::SectionClip(bool on)
{
    SectionClipOn = on;
    const QVector<QVector4D> b = Sections ? Sections->Bounds() : QVector<QVector4D>();
    for(int i=0; i<6; i++)
    {
        if(on && i < b.size())
        {
            const GLdouble eq[4] = { b.at(i).x(), b.at(i).y(), b.at(i).z(), b.at(i).w() };
            glClipPlane(GL_CLIP_PLANE0 + i, eq);
            glEnable(GL_CLIP_PLANE0 + i);
        }
        else glDisable(GL_CLIP_PLANE0 + i);
    }
}

/* Length of the handle: a part of the size of the vehicle */
float GLWidget::HandleLength()
{
    if(!NBPointer || NBPointer->Nodes.isEmpty()) return 1.0f;
    QVector3D lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
    for(int i=0; i<NBPointer->Nodes.size(); i++)
    {
        const QVector3D p(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ);
        lo = QVector3D(qMin(lo.x(), p.x()), qMin(lo.y(), p.y()), qMin(lo.z(), p.z()));
        hi = QVector3D(qMax(hi.x(), p.x()), qMax(hi.y(), p.y()), qMax(hi.z(), p.z()));
    }
    return qMax(0.2f, (hi - lo).length()*0.15f);
}

/* Center of a plane section: the middle of the nodes, moved onto the plane */
static QVector3D SectionCenter(const NodeBeam *nb, const SectionPlane &sp)
{
    QVector3D c;
    if(sp.Type == 2) return (sp.BoxMin + sp.BoxMax)*0.5f;
    if(nb && !nb->Nodes.isEmpty())
    {
        for(int i=0; i<nb->Nodes.size(); i++) c += QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ);
        c /= float(nb->Nodes.size());
    }
    const QVector3D n = sp.Normal.normalized();
    return c + n*(sp.Offset - QVector3D::dotProduct(n, c));
}

bool GLWidget::SectionHandle(QPointF &base, QPointF &tip)
{
    if(!Sections || !Sections->ToolActive || !Sections->ShowHandle) return false;
    if(Sections->Active < 0 || Sections->Active >= Sections->Planes.size()) return false;
    const SectionPlane &sp = Sections->Planes.at(Sections->Active);
    if(!sp.On || sp.Type == 2) return false;
    const QVector3D c = SectionCenter(NBPointer, sp);
    float z1, z2;
    return ProjectToScreen(c, base, z1) && ProjectToScreen(c + sp.Normal.normalized()*HandleLength(), tip, z2);
}

static void SectionBasis(const QVector3D &n, QVector3D &u, QVector3D &v)
{
    u = QVector3D::crossProduct(n, qAbs(n.z()) < 0.9f ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0)).normalized();
    v = QVector3D::crossProduct(n, u).normalized();
}

/* Convex hull (monotone chain) of points in plane coordinates */
static QVector<QPointF> SectionHull(QVector<QPointF> p)
{
    std::sort(p.begin(), p.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y()); });
    if(p.size() < 3) return p;
    auto cross = [](const QPointF &o, const QPointF &a, const QPointF &b) { return (a.x()-o.x())*(b.y()-o.y()) - (a.y()-o.y())*(b.x()-o.x()); };
    QVector<QPointF> h(2*p.size());
    int k = 0;
    for(int i=0; i<p.size(); i++) { while(k >= 2 && cross(h[k-2], h[k-1], p[i]) <= 0) k--; h[k++] = p[i]; }
    for(int i=p.size()-2, t=k+1; i>=0; i--) { while(k >= t && cross(h[k-2], h[k-1], p[i]) <= 0) k--; h[k++] = p[i]; }
    h.resize(k - 1);
    return h;
}

/* Points where beams cross one boundary plane (n.p + d = 0), only those
   that are not cut away by the other planes */
static QVector<QVector3D> SectionCutPoints(const NodeBeam *nb, const SectionState &st, const QVector4D &b, QVector<int> *beams = nullptr)
{
    QVector<QVector3D> out;
    if(!nb) return out;
    const QVector3D n = b.toVector3D();
    for(int i=0; i<nb->Beams.size(); i++)
    {
        const int a = nb->Beams.at(i).Node1GlobalID, c = nb->Beams.at(i).Node2GlobalID;
        if(a < 0 || c < 0 || a >= nb->Nodes.size() || c >= nb->Nodes.size()) continue;
        const QVector3D p(nb->Nodes.at(a).locX, nb->Nodes.at(a).locY, nb->Nodes.at(a).locZ);
        const QVector3D q(nb->Nodes.at(c).locX, nb->Nodes.at(c).locY, nb->Nodes.at(c).locZ);
        const float dp = QVector3D::dotProduct(n, p) + b.w(), dq = QVector3D::dotProduct(n, q) + b.w();
        if((dp > 0.0f) == (dq > 0.0f) || dp == dq) continue;
        const QVector3D x = p + (q - p)*(dp/(dp - dq));
        if(!st.Visible(x, 1e-3f)) continue;
        out << x;
        if(beams) *beams << i;
    }
    return out;
}

void GLWidget::DrawSections()
{
    if(!Sections || !NBPointer) return;
    const QVector<QVector4D> bounds = Sections->Bounds();
    if(bounds.isEmpty()) return;
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);
    const QColor cap = Sections->CapColor;

    //Ghost: the cut away beams faint and dashed
    if(Sections->Ghost)
    {
        glLineWidth(1.0f);
        glEnable(GL_LINE_STIPPLE);
        glLineStipple(2, 0x3333);
        glColor4f(0.35f, 0.65f, 0.95f, 0.25f);
        glBegin(GL_LINES);
        for(int i=0; i<NBPointer->Beams.size(); i++)
        {
            const int a = NBPointer->Beams.at(i).Node1GlobalID, c = NBPointer->Beams.at(i).Node2GlobalID;
            if(a < 0 || c < 0 || a >= NBPointer->Nodes.size() || c >= NBPointer->Nodes.size()) continue;
            const QVector3D p(NBPointer->Nodes.at(a).locX, NBPointer->Nodes.at(a).locY, NBPointer->Nodes.at(a).locZ);
            const QVector3D q(NBPointer->Nodes.at(c).locX, NBPointer->Nodes.at(c).locY, NBPointer->Nodes.at(c).locZ);
            if(Sections->Visible(p) && Sections->Visible(q)) continue;
            glVertex3f(p.x(), p.y(), p.z()); glVertex3f(q.x(), q.y(), q.z());
        }
        glEnd();
        glDisable(GL_LINE_STIPPLE);
    }

    //per boundary plane: cap (hull of the cut points) and the cut points
    QVector3D lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
    for(int i=0; i<NBPointer->Nodes.size(); i++)
    {
        const QVector3D p(NBPointer->Nodes.at(i).locX, NBPointer->Nodes.at(i).locY, NBPointer->Nodes.at(i).locZ);
        lo = QVector3D(qMin(lo.x(), p.x()), qMin(lo.y(), p.y()), qMin(lo.z(), p.z()));
        hi = QVector3D(qMax(hi.x(), p.x()), qMax(hi.y(), p.y()), qMax(hi.z(), p.z()));
    }
    const QVector3D mid = (lo + hi)*0.5f;
    const float size = qMax(0.3f, (hi - lo).length()*0.3f);
    for(int b=0; b<bounds.size(); b++)
    {
        const QVector3D n = bounds.at(b).toVector3D();
        QVector3D u, v;
        SectionBasis(n, u, v);
        const QVector<QVector3D> pts = SectionCutPoints(NBPointer, *Sections, bounds.at(b));
        const QVector3D o = mid - n*(QVector3D::dotProduct(n, mid) + bounds.at(b).w()); //point on the plane
        if(Sections->Cap && pts.size() >= 3)
        {
            QVector<QPointF> p2;
            for(const QVector3D &p : pts) p2 << QPointF(QVector3D::dotProduct(p - o, u), QVector3D::dotProduct(p - o, v));
            const QVector<QPointF> hull = SectionHull(p2);
            static const GLubyte hatch[128] = {
                0x80,0x80,0x80,0x80, 0x40,0x40,0x40,0x40, 0x20,0x20,0x20,0x20, 0x10,0x10,0x10,0x10,
                0x08,0x08,0x08,0x08, 0x04,0x04,0x04,0x04, 0x02,0x02,0x02,0x02, 0x01,0x01,0x01,0x01,
                0x80,0x80,0x80,0x80, 0x40,0x40,0x40,0x40, 0x20,0x20,0x20,0x20, 0x10,0x10,0x10,0x10,
                0x08,0x08,0x08,0x08, 0x04,0x04,0x04,0x04, 0x02,0x02,0x02,0x02, 0x01,0x01,0x01,0x01,
                0x80,0x80,0x80,0x80, 0x40,0x40,0x40,0x40, 0x20,0x20,0x20,0x20, 0x10,0x10,0x10,0x10,
                0x08,0x08,0x08,0x08, 0x04,0x04,0x04,0x04, 0x02,0x02,0x02,0x02, 0x01,0x01,0x01,0x01,
                0x80,0x80,0x80,0x80, 0x40,0x40,0x40,0x40, 0x20,0x20,0x20,0x20, 0x10,0x10,0x10,0x10,
                0x08,0x08,0x08,0x08, 0x04,0x04,0x04,0x04, 0x02,0x02,0x02,0x02, 0x01,0x01,0x01,0x01 };
            glPolygonOffset(-1.0f, -1.0f);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glColor4f(cap.redF(), cap.greenF(), cap.blueF(), Sections->Hatch ? 0.9f : 0.35f);
            if(Sections->Hatch) { glEnable(GL_POLYGON_STIPPLE); glPolygonStipple(hatch); }
            glBegin(GL_POLYGON);
            for(const QPointF &h : hull) { const QVector3D w = o + u*h.x() + v*h.y(); glVertex3f(w.x(), w.y(), w.z()); }
            glEnd();
            glDisable(GL_POLYGON_STIPPLE);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glLineWidth(2.0f*devicePixelRatioF());
            glColor4f(cap.redF(), cap.greenF(), cap.blueF(), 1.0f);
            glBegin(GL_LINE_LOOP);
            for(const QPointF &h : hull) { const QVector3D w = o + u*h.x() + v*h.y(); glVertex3f(w.x(), w.y(), w.z()); }
            glEnd();
        }
        if(Sections->Points && !pts.isEmpty())
        {
            glPointSize(7.0f*devicePixelRatioF());
            glColor4f(cap.redF(), cap.greenF(), cap.blueF(), 1.0f);
            glDisable(GL_DEPTH_TEST);
            glBegin(GL_POINTS);
            for(const QVector3D &p : pts) glVertex3f(p.x(), p.y(), p.z());
            glEnd();
            glEnable(GL_DEPTH_TEST);
        }
        //the plane: a see-through square (not for boxes)
        bool boxPlane = false;
        int k = 0;
        for(int s=0; s<Sections->Planes.size(); s++)
        {
            if(!Sections->Planes.at(s).On) continue;
            const int nb = Sections->Planes.at(s).Bounds().size();
            if(b >= k && b < k + nb) boxPlane = Sections->Planes.at(s).Type == 2;
            k += nb;
        }
        if(Sections->ShowPlane && !boxPlane)
        {
            glDepthMask(GL_FALSE);
            glColor4f(0.5f, 0.7f, 0.9f, 0.15f);
            glBegin(GL_QUADS);
            const QVector3D c[4] = { o - u*size - v*size, o + u*size - v*size, o + u*size + v*size, o - u*size + v*size };
            for(int i=0; i<4; i++) glVertex3f(c[i].x(), c[i].y(), c[i].z());
            glEnd();
            glDepthMask(GL_TRUE);
            glLineWidth(1.0f);
            glColor4f(0.5f, 0.7f, 0.9f, 0.7f);
            glBegin(GL_LINE_LOOP);
            for(int i=0; i<4; i++) glVertex3f(c[i].x(), c[i].y(), c[i].z());
            glEnd();
        }
    }
    //boxes: their edges
    if(Sections->ShowPlane)
        for(int s=0; s<Sections->Planes.size(); s++)
        {
            const SectionPlane &sp = Sections->Planes.at(s);
            if(!sp.On || sp.Type != 2) continue;
            const QVector3D a = sp.BoxMin, z = sp.BoxMax;
            const QVector3D c[8] = { {a.x(),a.y(),a.z()}, {z.x(),a.y(),a.z()}, {z.x(),z.y(),a.z()}, {a.x(),z.y(),a.z()},
                                     {a.x(),a.y(),z.z()}, {z.x(),a.y(),z.z()}, {z.x(),z.y(),z.z()}, {a.x(),z.y(),z.z()} };
            static const int e[24] = {0,1,1,2,2,3,3,0, 4,5,5,6,6,7,7,4, 0,4,1,5,2,6,3,7};
            glLineWidth(1.5f);
            glColor4f(0.5f, 0.7f, 0.9f, 0.8f);
            glBegin(GL_LINES);
            for(int i=0; i<24; i++) glVertex3f(c[e[i]].x(), c[e[i]].y(), c[e[i]].z());
            glEnd();
        }

    //handle of the active section
    QPointF hb, ht;
    if(SectionHandle(hb, ht))
    {
        const SectionPlane &sp = Sections->Planes.at(Sections->Active);
        const QVector3D c = SectionCenter(NBPointer, sp), n = sp.Normal.normalized();
        const float len = HandleLength();
        glDisable(GL_DEPTH_TEST);
        glLineWidth(3.0f*devicePixelRatioF());
        glColor4f(0.15f, 0.45f, 0.9f, 1.0f);
        RoRArrow(c, n, len);
        glColor4f(0.15f, 0.45f, 0.9f, 0.45f);
        glBegin(GL_LINES);
        glVertex3f(c.x(), c.y(), c.z());
        const QVector3D back = c - n*len;
        glVertex3f(back.x(), back.y(), back.z());
        glEnd();
        glPointSize(10.0f*devicePixelRatioF());
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glBegin(GL_POINTS); glVertex3f(c.x(), c.y(), c.z()); glEnd();
        //label: position along the normal (axis name for X/Y/Z planes)
        QString axis = "d";
        if(qAbs(n.x()) > 0.999f) axis = "X"; else if(qAbs(n.y()) > 0.999f) axis = "Y"; else if(qAbs(n.z()) > 0.999f) axis = "Z";
        QString t = QString("%1 = %2 m").arg(axis).arg(sp.Offset, 0, 'f', 3);
        if(SectionDragging) t += QString("  (%1%2)").arg(QString(QChar(0x0394)) + " ").arg(sp.Offset - SectionDragOffset, 0, 'f', 3);
        glColor3f(0.85f, 0.92f, 1.0f);
        renderText(int(ht.x()) + 10, int(ht.y()) - 6, t, QFont("Arial", 10, QFont::Bold));
        glEnable(GL_DEPTH_TEST);
    }
    if(Sections->ToolActive && !Sections->MeasureText.isEmpty())
    {
        glColor3f(0.6f, 0.95f, 0.6f);
        renderText(10, 40, Sections->MeasureText, QFont("Arial", 11, QFont::Bold));
    }
    glLineWidth(1.0f);
    glPointSize(1.0f);
}

/* 2D section: view onto the active plane, cut points, beams in the plane, size */
void GLWidget::DrawSection2D()
{
    if(!Sections || !Sections->View2D || !NBPointer) return;
    if(Sections->Active < 0 || Sections->Active >= Sections->Planes.size()) return;
    const SectionPlane &sp = Sections->Planes.at(Sections->Active);
    if(!sp.On) return;   //cut switched off: no 2D view either
    const QVector<QVector4D> own = sp.Bounds();
    if(own.isEmpty()) return;
    const QVector4D b = own.first();
    const QVector3D n = b.toVector3D();
    /* Axes of the 2D view: like the 3D view (the camera's right and up
       projected into the plane), so it shows the cut as seen on the screen.
       Looking along the plane: up is the world's up, not mirrored. */
    QVector3D u, v;
    {
        QMatrix4x4 modelview, projection;
        GetViewMatrices(&modelview, &projection);
        const QVector3D camRight(modelview(0, 0), modelview(0, 1), modelview(0, 2));
        const QVector3D camUp(modelview(1, 0), modelview(1, 1), modelview(1, 2));
        u = camRight - n*QVector3D::dotProduct(camRight, n);
        if(u.length() > 0.25f)
        {
            u.normalize();
            v = camUp - n*QVector3D::dotProduct(camUp, n) - u*QVector3D::dotProduct(camUp, u);
            if(v.length() < 1e-3f) v = QVector3D::crossProduct(n, u);
            v.normalize();
        }
        else
        {
            const QVector3D worldUp = qAbs(n.z()) > 0.9f ? QVector3D(0, 1, 0) : QVector3D(0, 0, 1);
            v = (worldUp - n*QVector3D::dotProduct(worldUp, n)).normalized();
            u = QVector3D::crossProduct(v, n).normalized();
        }
    }
    const QVector<QVector3D> pts = SectionCutPoints(NBPointer, *Sections, b);
    //beams lying in the plane (both nodes within 1 cm)
    QVector<QPair<QVector3D,QVector3D>> inPlane;
    for(int i=0; i<NBPointer->Beams.size(); i++)
    {
        const int a = NBPointer->Beams.at(i).Node1GlobalID, c = NBPointer->Beams.at(i).Node2GlobalID;
        if(a < 0 || c < 0 || a >= NBPointer->Nodes.size() || c >= NBPointer->Nodes.size()) continue;
        const QVector3D p(NBPointer->Nodes.at(a).locX, NBPointer->Nodes.at(a).locY, NBPointer->Nodes.at(a).locZ);
        const QVector3D q(NBPointer->Nodes.at(c).locX, NBPointer->Nodes.at(c).locY, NBPointer->Nodes.at(c).locZ);
        if(qAbs(QVector3D::dotProduct(n, p) + b.w()) < 0.01f && qAbs(QVector3D::dotProduct(n, q) + b.w()) < 0.01f) inPlane << qMakePair(p, q);
    }
    QVector<QPointF> p2;
    for(const QVector3D &p : pts) p2 << QPointF(QVector3D::dotProduct(p, u), QVector3D::dotProduct(p, v));
    QVector<QPair<QPointF,QPointF>> l2;
    for(const auto &l : inPlane)
    {
        l2 << qMakePair(QPointF(QVector3D::dotProduct(l.first, u), QVector3D::dotProduct(l.first, v)),
                        QPointF(QVector3D::dotProduct(l.second, u), QVector3D::dotProduct(l.second, v)));
        p2 << l2.last().first << l2.last().second;
    }
    //window
    const int W = 250, H = 200, X = xWidth - W - 10, Y = OverlayTop;
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, xWidth, yHeight, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.1f, 0.14f, 0.16f, 0.92f);
    glBegin(GL_QUADS); glVertex2f(X, Y); glVertex2f(X+W, Y); glVertex2f(X+W, Y+H); glVertex2f(X, Y+H); glEnd();
    glColor4f(0.35f, 0.42f, 0.45f, 1.0f);
    glLineWidth(1.0f);
    glBegin(GL_LINE_LOOP); glVertex2f(X, Y); glVertex2f(X+W, Y); glVertex2f(X+W, Y+H); glVertex2f(X, Y+H); glEnd();
    QString sizeText;
    if(!p2.isEmpty())
    {
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for(const QPointF &p : p2) { x0 = qMin(x0, p.x()); x1 = qMax(x1, p.x()); y0 = qMin(y0, p.y()); y1 = qMax(y1, p.y()); }
        const double sw = qMax(1e-3, x1 - x0), sh = qMax(1e-3, y1 - y0);
        const double sc = qMin((W - 40)/sw, (H - 60)/sh);
        const double cx = X + W*0.5, cy = Y + 18 + (H - 40)*0.5;
        auto map = [&](const QPointF &p) { return QPointF(cx + (p.x() - (x0 + x1)*0.5)*sc, cy - (p.y() - (y0 + y1)*0.5)*sc); };
        glColor4f(0.8f, 0.85f, 0.88f, 1.0f);
        glBegin(GL_LINES);
        for(const auto &l : l2) { const QPointF a = map(l.first), c = map(l.second); glVertex2f(a.x(), a.y()); glVertex2f(c.x(), c.y()); }
        glEnd();
        if(pts.size() >= 3)
        {
            QVector<QPointF> hp;
            for(int i=0; i<pts.size(); i++) hp << p2.at(i);
            const QVector<QPointF> hull = SectionHull(hp);
            const QColor cap = Sections->CapColor;
            glColor4f(cap.redF(), cap.greenF(), cap.blueF(), 0.6f);
            glBegin(GL_LINE_LOOP);
            for(const QPointF &h : hull) { const QPointF m = map(h); glVertex2f(m.x(), m.y()); }
            glEnd();
        }
        glPointSize(5.0f*devicePixelRatioF());
        glColor4f(Sections->CapColor.redF(), Sections->CapColor.greenF(), Sections->CapColor.blueF(), 1.0f);
        glBegin(GL_POINTS);
        for(int i=0; i<pts.size(); i++) { const QPointF m = map(p2.at(i)); glVertex2f(m.x(), m.y()); }
        glEnd();
        glPointSize(1.0f);
        sizeText = QString("%1 x %2 m").arg(sw, 0, 'f', 3).arg(sh, 0, 'f', 3);
    }
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glColor3f(0.8f, 0.88f, 0.92f);
    QString axis = "d";
    if(qAbs(n.x()) > 0.999f) axis = "X"; else if(qAbs(n.y()) > 0.999f) axis = "Y"; else if(qAbs(n.z()) > 0.999f) axis = "Z";
    renderText(X + 8, Y + 14, tr("2D section %1 - view on %2").arg(sp.Name, axis), QFont("Arial", 9));
    glColor3f(0.56f, 0.82f, 0.56f);
    renderText(X + 8, Y + H - 8, sizeText.isEmpty() ? tr("nothing cut") : QString("%1   %2 points").arg(sizeText).arg(pts.size()), QFont("Arial", 9));
}

QVector3D GLWidget::ViewDirection()
{
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    return (modelview.inverted()*QVector4D(0, 0, -1, 0)).toVector3D().normalized();
}


/* ---------------- Physics test (tab "Physics") ---------------- */

/* Colours of the RoR debug view (GfxActor, skeleton): beams dark green,
   red for compression and blue for tension relative to the deform limit,
   hydros/shocks orange, broken beams red-orange, nodes yellow */
static void PhysRoRBeamColor(const PhysBeam &b, float scale = 1.0f, float alpha = 1.0f)
{
    float r = 0.2f, g = 0.4f, bl = 0.33f;
    if(b.Force > 0.0f && b.MaxPos > 0.0f)
    {
        const float q = b.Force/(b.MaxPos*scale);
        const float s = qMin(scale >= 0.999f ? q*q : q, 1.0f);      //RoR: squared; finer scales linear
        r = 0.2f*(1.0f + 2.0f*s); g = 0.4f*(1.0f - s);
    }
    else if(b.Force < 0.0f && b.MaxNeg < 0.0f)
    {
        const float q = b.Force/(b.MaxNeg*scale);
        const float s = qMin(scale >= 0.999f ? q*q : q, 1.0f);
        g = 0.4f*(1.0f - s); bl = 0.33f*(1.0f + s);
    }
    glColor4f(r, g, bl, alpha);
}

bool GLWidget::PhysicsGrabAt(const QPoint &pos)
{
    RoRPhysicsSim &s = *Physics;
    int best = -1;
    float bestD = 15.0f, bestZ = 0.0f;
    for(int i=0; i<s.N.size(); i++)
    {
        const int st = s.NodeState(i);
        if(st == 2 || (st == 1 && s.GreyNoPick)) continue;
        QPointF sp; float z;
        if(!ProjectToScreen(s.N.at(i).P, sp, z) || z >= 1.0f) continue;
        const float d = QLineF(sp, QPointF(pos)).length();
        if(d < bestD) { bestD = d; best = i; bestZ = z; }
    }
    if(best < 0) return false;
    s.GrabNode = best;
    s.GrabTarget = s.N.at(best).P;
    PhysicsGrabDepth = bestZ;
    return true;
}

QVector3D GLWidget::PhysicsUnproject(const QPoint &pos, float depth)
{
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    const QMatrix4x4 inv = (projection*modelview).inverted();
    const QVector4D ndc(2.0f*pos.x()/qMax(1, xWidth) - 1.0f, 1.0f - 2.0f*pos.y()/qMax(1, yHeight), depth, 1.0f);
    const QVector4D w = inv*ndc;
    return qAbs(w.w()) > 1e-9f ? w.toVector3DAffine() : Physics->GrabTarget;
}

void GLWidget::DrawPhysics()
{
    const RoRPhysicsSim &s = *Physics;
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const float dpr = devicePixelRatioF();
    auto vtx = [](const QVector3D &p) { glVertex3f(p.x(), p.y(), p.z()); };

    /* Ground: a grid patch under the vehicle */
    const QVector3D u = s.Long.normalized(), v = QVector3D::crossProduct(s.Up, s.Long).normalized();
    float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
    for(const PhysNode &n : s.N)
    {
        const float a = QVector3D::dotProduct(n.P, u), b = QVector3D::dotProduct(n.P, v);
        u0 = qMin(u0, a); u1 = qMax(u1, a); v0 = qMin(v0, b); v1 = qMax(v1, b);
    }
    u0 = std::floor(u0 - 1.5f); u1 = std::ceil(u1 + 1.5f); v0 = std::floor(v0 - 1.5f); v1 = std::ceil(v1 + 1.5f);
    const QVector3D g = s.Up*s.Ground;
    glColor4f(gridcolor[0], gridcolor[1], gridcolor[2], 0.10f);
    glBegin(GL_QUADS);
    vtx(g + u*u0 + v*v0); vtx(g + u*u1 + v*v0); vtx(g + u*u1 + v*v1); vtx(g + u*u0 + v*v1);
    glEnd();
    glLineWidth(1.0f*dpr);
    glColor4f(gridcolor[0], gridcolor[1], gridcolor[2], 0.6f);
    glBegin(GL_LINES);
    for(float a=u0; a<=u1 + 1e-3f; a+=0.5f) { vtx(g + u*a + v*v0); vtx(g + u*a + v*v1); }
    for(float b=v0; b<=v1 + 1e-3f; b+=0.5f) { vtx(g + u*u0 + v*b); vtx(g + u*u1 + v*b); }
    glEnd();

    /* Ghost: the editor geometry */
    if(s.ShowGhost)
    {
        glLineStipple(1, 0xCCCC);
        glEnable(GL_LINE_STIPPLE);
        glColor4f(0.45f, 0.5f, 0.55f, 0.35f);
        glBegin(GL_LINES);
        for(const PhysBeam &b : s.B) if(!b.Virtual) { vtx(s.N.at(b.A).P0); vtx(s.N.at(b.B).P0); }
        glEnd();
        glDisable(GL_LINE_STIPPLE);
    }

    /* Deformed beams: yellow underlay */
    glLineWidth(6.0f*dpr);
    glColor4f(1.0f, 0.82f, 0.23f, 0.55f);
    glBegin(GL_LINES);
    for(const PhysBeam &b : s.B) if(b.Deformed && !b.Broken) { vtx(s.N.at(b.A).P); vtx(s.N.at(b.B).P); }
    glEnd();

    /* Beams in the colours of the RoR debug view. Stress scale 0 = auto:
       the most loaded beam gets the full colour */
    float scale = s.StressScale;
    if(scale <= 0.0f)
    {
        scale = 1e-6f;
        for(const PhysBeam &b : s.B)
        {
            if(b.Broken || b.Virtual || (b.Type >= 3 && b.Type <= 6)) continue;
            const float lim = b.Force > 0.0f ? b.MaxPos : -b.MaxNeg;
            if(lim > 0.0f) scale = qMax(scale, qAbs(b.Force)/lim);
        }
        scale = qMin(scale, 0.998f);
    }
    //per component: greyed first (behind), then normal; tyres thick, spokes thin
    for(int pass=0; pass<2; pass++)
        for(int part=0; part<RoRPhysicsSim::PartCount; part++)
        {
            const float width = part == RoRPhysicsSim::PartTyres ? 3.5f : part == RoRPhysicsSim::PartSpokes ? 1.2f : 2.0f;
            glLineWidth(width*dpr);
            glBegin(GL_LINES);
            for(const PhysBeam &b : s.B)
            {
                if(b.Virtual || b.Broken || b.Part != part) continue;
                const int st = s.BeamState(b);
                if(st == 2 || (pass == 0) != (st == 1)) continue;
                if(st == 1) glColor4f(0.55f, 0.55f, 0.55f, s.GreyAlpha);
                else if(s.ShowStress && (part == RoRPhysicsSim::PartChassis || (!s.StressChassisOnly && part != RoRPhysicsSim::PartShocks && part != RoRPhysicsSim::PartHydros)))
                    PhysRoRBeamColor(b, scale);
                else glColor4f(s.PartColor[part][0], s.PartColor[part][1], s.PartColor[part][2], 1.0f);
                vtx(s.N.at(b.A).P); vtx(s.N.at(b.B).P);
            }
            glEnd();
        }
    glLineStipple(1, 0xF0F0);
    glEnable(GL_LINE_STIPPLE);
    glColor4f(0.87f, 0.4f, 0.27f, 1.0f);                                          //BEAM_BROKEN_COLOR
    glBegin(GL_LINES);
    for(const PhysBeam &b : s.B) if(b.Broken) { vtx(s.N.at(b.A).P); vtx(s.N.at(b.B).P); }
    glEnd();
    glDisable(GL_LINE_STIPPLE);

    /* Nodes, node load */
    glPointSize(4.0f*dpr);
    glBegin(GL_POINTS);
    for(int i=0; i<s.N.size(); i++)
    {
        const int st = s.NodeState(i);
        if(st == 2 || (s.N.at(i).Tyre && st == 0)) continue;                     //wheel nodes: the ring shows them
        if(st == 1) glColor4f(0.55f, 0.55f, 0.55f, s.GreyAlpha);
        else glColor4f(1.0f, 0.87f, 0.27f, 1.0f);                                 //NODE_COLOR of RoR
        vtx(s.N.at(i).P);
    }
    glEnd();
    if(s.ShowLoad)
    {
        float maxLoad = 1.0f;
        for(const PhysNode &n : s.N) if(!n.Tyre) maxLoad = qMax(maxLoad, n.Load);
        glColor4f(0.91f, 0.52f, 0.10f, 0.85f);
        for(int i=0; i<s.N.size(); i++)
        {
            const PhysNode &n = s.N.at(i);
            if(n.Tyre || s.NodeState(i) != 0) continue;
            const float r = std::sqrt(n.Load/maxLoad);
            if(r < 0.15f) continue;
            glPointSize((4.0f + 16.0f*r)*dpr);
            glBegin(GL_POINTS); vtx(n.P); glEnd();
        }
    }

    /* Ground reaction forces: arrows up, 3 m = total weight */
    if(s.ShowForces)
    {
        const float scale = 3.0f/qMax(1.0f, s.TotalMass*(-s.Gravity));
        glLineWidth(2.0f*dpr);
        glColor4f(0.35f, 0.85f, 0.45f, 1.0f);
        glBegin(GL_LINES);
        for(const PhysNode &n : s.N)
            if(n.GroundAvg > 1.0f) { vtx(n.P); vtx(n.P + s.Up*qMin(3.0f, n.GroundAvg*scale)); }
        glEnd();
    }

    /* Crane: rope and hook */
    if(s.LiftMode == 2 && s.CraneNode >= 0)
    {
        const QVector3D h = s.HookPoint();
        glLineWidth(2.0f*dpr);
        glColor4f(0.91f, 0.52f, 0.10f, 1.0f);
        glLineStipple(2, 0xFF0F);
        glEnable(GL_LINE_STIPPLE);
        glBegin(GL_LINES); vtx(h); vtx(h + s.Up*3.0f); glEnd();
        glDisable(GL_LINE_STIPPLE);
        glBegin(GL_LINES); vtx(h); vtx(s.N.at(s.CraneNode).P); glEnd();
        glPointSize(10.0f*dpr);
        glBegin(GL_POINTS); vtx(h); glEnd();
    }
    /* Hand: the grabbed node and the mouse point */
    if(s.GrabNode >= 0 && s.GrabNode < s.N.size())
    {
        glLineWidth(2.0f*dpr);
        glColor4f(0.1f, 0.45f, 0.95f, 1.0f);
        glBegin(GL_LINES); vtx(s.N.at(s.GrabNode).P); vtx(s.GrabTarget); glEnd();
        glPointSize(9.0f*dpr);
        glBegin(GL_POINTS); vtx(s.GrabTarget); vtx(s.N.at(s.GrabNode).P); glEnd();
    }
    glLineWidth(1.0f);
    glPointSize(1.0f);
    if(lighting) glEnable(GL_LIGHTING);
}

void GLWidget::DrawPhysicsOverlay()
{
    const RoRPhysicsSim &s = *Physics;
    //screen positions of the shocks (before the matrices change)
    QVector<QPointF> at(s.S.size());
    QVector<bool> ok(s.S.size(), false);
    for(int i=0; i<s.S.size(); i++)
    {
        const PhysBeam &b = s.B.at(s.S.at(i).Beam);
        float z;
        ok[i] = ProjectToScreen((s.N.at(b.A).P + s.N.at(b.B).P)*0.5f, at[i], z) && z < 1.0f;
    }

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, xWidth, yHeight, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean lighting = glIsEnabled(GL_LIGHTING);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    auto rect = [](float x, float y, float w, float h)
    {
        glBegin(GL_QUADS); glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h); glEnd();
    };
    const QFont fontSmall("Arial", 9), fontBold("Arial", 9, QFont::Bold);

    /* Shock gauges: fill = used compression travel, red line = bump stop */
    if(s.ShowTravel)
        for(int i=0; i<s.S.size(); i++)
        {
            if(!ok.at(i) || s.BeamState(s.B.at(s.S.at(i).Beam)) != 0) continue;      //greyed / off: no gauge
            const PhysShock &sh = s.S.at(i);
            const float x = at.at(i).x() + 10, y = at.at(i).y() - 44, h = 40;
            glColor4f(0.11f, 0.14f, 0.15f, 0.9f); rect(x, y, 9, h);
            const float r = qBound(0.0f, sh.Ratio, 1.0f);
            if(sh.Ratio >= 0.999f) glColor4f(0.88f, 0.29f, 0.23f, 1.0f);
            else if(sh.Ratio > 0.9f) glColor4f(0.95f, 0.75f, 0.2f, 1.0f);
            else glColor4f(0.25f, 0.68f, 0.35f, 1.0f);
            rect(x + 1, y + h - h*r*0.9f, 7, h*r*0.9f);
            glColor4f(0.9f, 0.2f, 0.2f, 1.0f);
            glLineWidth(2);
            glBegin(GL_LINES); glVertex2f(x - 3, y + h*0.1f); glVertex2f(x + 12, y + h*0.1f); glEnd();
            glColor4f(0.81f, 0.89f, 0.93f, 1.0f);
            renderText(int(x + 14), int(y + h - 2), QString("%1 %").arg(qRound(sh.Ratio*100.0f)), fontSmall);
        }

    /* Status line */
    glColor4f(0, 0, 0, 0.4f);
    rect(8, 8, QFontMetrics(fontBold).horizontalAdvance(s.Status) + 16, 20);
    glColor4f(0.81f, 0.89f, 0.93f, 1.0f);
    renderText(16, 23, s.Status, fontBold);

    /* Legend: stress and the colours of the components */
    {
        const float x = xWidth - 250, y = 10, w = 240;
        const int lines = 5;
        const float h = (s.ShowStress ? 50 : 22) + lines*15 + 6;
        glColor4f(0.11f, 0.14f, 0.15f, 0.85f); rect(x, y, w, h);
        float ly = y + 22;
        if(s.ShowStress)
        {
            glBegin(GL_QUAD_STRIP);
            for(int k=0; k<=20; k++)
            {
                PhysBeam b;
                b.MaxPos = 1.0f; b.MaxNeg = -1.0f;
                b.Force = -1.0f + k*0.1f;
                PhysRoRBeamColor(b);
                glVertex2f(x + 8 + k*(w - 16)/20.0f, ly); glVertex2f(x + 8 + k*(w - 16)/20.0f, ly + 10);
            }
            glEnd();
            ly += 34;
        }
        const int parts[4] = {RoRPhysicsSim::PartTyres, RoRPhysicsSim::PartSpokes, RoRPhysicsSim::PartShocks, RoRPhysicsSim::PartHydros};
        for(int k=0; k<4; k++)
        {
            const float *c = s.PartColor[parts[k]];
            glColor4f(c[0], c[1], c[2], 1.0f); rect(x + 8, ly + k*15 - 4, 18, parts[k] == RoRPhysicsSim::PartTyres ? 5 : 3);
        }
        glColor4f(0.87f, 0.4f, 0.27f, 1.0f); rect(x + 128, ly - 4, 18, 3);
        glColor4f(1.0f, 0.82f, 0.23f, 0.6f); rect(x + 128, ly + 11, 18, 4);
        glColor4f(0.55f, 0.55f, 0.55f, 0.6f); rect(x + 128, ly + 26, 18, 3);
        glColor4f(0.81f, 0.89f, 0.93f, 1.0f);
        QString title = tr("Colours like RoR");
        if(s.ShowStress)
            title = s.StressScale <= 0.0f ? tr("Beam stress - strongest beam = full") : s.StressScale >= 0.999f ? tr("Beam stress like RoR (to deform)")
                                          : tr("Beam stress - full at %1 % of deform").arg(qRound(s.StressScale*100.0f));
        renderText(int(x + 8), int(y + 16), title, fontBold);
        if(s.ShowStress)
        {
            renderText(int(x + 8), int(y + 45), tr("tension"), fontSmall);
            renderText(int(x + w/2 - 10), int(y + 45), "0", fontSmall);
            renderText(int(x + w - 8 - QFontMetrics(fontSmall).horizontalAdvance(tr("compression"))), int(y + 45), tr("compression"), fontSmall);
        }
        const QString names[4] = {tr("tyres"), tr("spokes / rim"), tr("shocks"), tr("hydros / commands")};
        for(int k=0; k<4; k++) renderText(int(x + 32), int(ly + k*15), names[k], fontSmall);
        renderText(int(x + 152), int(ly), tr("broken"), fontSmall);
        renderText(int(x + 152), int(ly + 15), tr("deformed"), fontSmall);
        renderText(int(x + 152), int(ly + 30), tr("greyed out"), fontSmall);
    }

    /* Travel over time */
    if(s.ShowGraph && !s.S.isEmpty() && !s.S.first().History.isEmpty())
    {
        const float gx = 10, gw = xWidth - 20, gh = qMin(150.0f, yHeight*0.3f), gy = yHeight - gh - 10;
        glColor4f(0.11f, 0.14f, 0.15f, 0.9f); rect(gx, gy, gw, gh);
        const float px = gx + 40, pw = gw - 50, py = gy + 20, ph = gh - 36;
        auto ymap = [&](float r) { return py + ph - (qBound(-0.25f, r, 1.1f) + 0.25f)/1.35f*ph; };
        glColor4f(0.29f, 0.12f, 0.12f, 1.0f); rect(px, ymap(1.1f), pw, ymap(1.0f) - ymap(1.1f));
        glColor4f(0.23f, 0.29f, 0.31f, 1.0f);
        glLineWidth(1);
        glBegin(GL_LINES);
        glVertex2f(px, ymap(0)); glVertex2f(px + pw, ymap(0));
        glVertex2f(px, py); glVertex2f(px, py + ph);
        glEnd();
        static const float colors[6][3] = {{0.25f,0.68f,0.35f},{0.91f,0.76f,0.23f},{0.37f,0.62f,0.95f},{0.85f,0.45f,0.85f},{0.95f,0.55f,0.25f},{0.6f,0.9f,0.9f}};
        const int samples = 600;                            //6 s
        glLineWidth(2);
        for(int i=0; i<s.S.size() && i<6; i++)
        {
            const QVector<float> &h = s.S.at(i).History;
            const int from = qMax(0, h.size() - samples);
            glColor3fv(colors[i]);
            glBegin(GL_LINE_STRIP);
            for(int k=from; k<h.size(); k++) glVertex2f(px + pw*float(k - from)/samples, ymap(h.at(k)));
            glEnd();
        }
        glColor4f(0.81f, 0.89f, 0.93f, 1.0f);
        renderText(int(gx + 8), int(gy + 14), tr("Shock travel over the last 6 s"), fontBold);
        renderText(int(gx + 4), int(ymap(1.0f) + 4), "100%", fontSmall);
        renderText(int(gx + 14), int(ymap(0.0f) + 4), "0%", fontSmall);
        int lx = int(gx + 210);
        for(int i=0; i<s.S.size() && i<6; i++)
        {
            glColor3fv(colors[i]);
            const QString t = s.S.at(i).Name;
            renderText(lx, int(gy + 14), t, fontSmall);
            lx += QFontMetrics(fontSmall).horizontalAdvance(t) + 14;
        }
    }

    if(depth) glEnable(GL_DEPTH_TEST);
    if(lighting) glEnable(GL_LIGHTING);
    if(cull) glEnable(GL_CULL_FACE);
    glLineWidth(1);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

#ifndef GL_GENERATE_MIPMAP
#define GL_GENERATE_MIPMAP 0x8191
#endif

/* Texture of a RoR material for the next triangles. Uploaded once per image
   and kept by this view (QGLWidget::bindTexture's cache holds only 64 MB:
   with many textures it dropped them and uploaded them again every frame,
   which got slower and slower until the graphics driver reset). Not flipped:
   OGRE's v = 0 is the top row of the image, like the first row uploaded. */
void GLWidget::BindRoRTexture(const RoRMaterialTexture &t, float alpha)
{
    if(NBPointer && RoRTexGen != NBPointer->RoRTexturesGen)
    {
        FreeRoRTextures();
        RoRTexGen = NBPointer->RoRTexturesGen;
    }
    GLuint id = RoRTexIds.value(t.Image.cacheKey(), 0);
    if(!id)
    {
        QImage img = t.Image.convertToFormat(QImage::Format_RGBA8888);
        GLint maxSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
        if(Prefs().TextureMax > 0 && (maxSize <= 0 || Prefs().TextureMax < maxSize)) maxSize = Prefs().TextureMax;   //Settings > Rigs of Rods
        if(maxSize > 0 && (img.width() > maxSize || img.height() > maxSize))
            img = img.scaled(maxSize, maxSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, img.constBits());
        RoRTexIds.insert(t.Image.cacheKey(), id);
    }
    RoRTextureWasOn = glIsEnabled(GL_TEXTURE_2D);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    if(t.AlphaTest)
    {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f*alpha); //the texture's alpha, times the opacity of the vertices
    }
}

/* Frees the uploaded textures (context must be current) */
void GLWidget::FreeRoRTextures()
{
    for(GLuint id : RoRTexIds) glDeleteTextures(1, &id);
    RoRTexIds.clear();
}

void GLWidget::UnbindRoRTexture()
{
    glDisable(GL_ALPHA_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    if(!RoRTextureWasOn) glDisable(GL_TEXTURE_2D);
}

/* ===== Construction planes and rotation centre ===== */

/* Extent of plane a: the vehicle's bounding box in the other two axes with
   a margin (at least 2 x 2 m) */
bool GLWidget::PlaneRect(int a, QVector3D &lo, QVector3D &hi)
{
    if(!Planes || a < 0 || a > 2) return false;
    QVector3D mn(-1, -1, -1), mx(1, 1, 1);
    if(NBPointer && !NBPointer->Nodes.isEmpty())
    {
        mn = mx = WorkPlane::Pos(NBPointer->Nodes.at(0));
        for(const Node &n : NBPointer->Nodes)
        {
            const QVector3D p = WorkPlane::Pos(n);
            for(int k=0; k<3; k++) { mn[k] = qMin(mn[k], p[k]); mx[k] = qMax(mx[k], p[k]); }
        }
    }
    for(int k=0; k<3; k++)
    {
        const float c = 0.5f*(mn[k] + mx[k]), h = qMax(1.0f, 0.5f*(mx[k] - mn[k]) + 0.4f);
        mn[k] = c - h; mx[k] = c + h;
    }
    mn[a] = mx[a] = Planes->Offset[a];
    lo = mn; hi = mx;
    return true;
}

void GLWidget::DrawWorkPlanes()
{
    if(!Planes) return;
    const GLboolean lighting = glIsEnabled(GL_LIGHTING), tex = glIsEnabled(GL_TEXTURE_2D), cull = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for(int a=0; a<3; a++)
    {
        if(!Planes->Show[a]) continue;
        QVector3D lo, hi;
        if(!PlaneRect(a, lo, hi)) continue;
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        auto corner = [&](bool cu, bool cv) { QVector3D p = lo; p[u] = cu ? hi[u] : lo[u]; p[v] = cv ? hi[v] : lo[v]; return p; };
        const QVector3D c[4] = { corner(false, false), corner(true, false), corner(true, true), corner(false, true) };
        const bool work = Planes->Work == a, sym = Planes->Symmetric == a;
        glColor4f(0.91f, 0.63f, 0.24f, work ? 0.16f : 0.11f);
        glBegin(GL_QUADS);
        for(int k=0; k<4; k++) glVertex3f(c[k].x(), c[k].y(), c[k].z());
        glEnd();
        //work plane: grid (grid size of the Nodes tab)
        if(work)
        {
            const float g = qMax(0.05f, GridSize*4.0f);
            glColor4f(0.95f, 0.72f, 0.36f, 0.28f);
            glLineWidth(1.0f);
            glBegin(GL_LINES);
            for(float t = std::ceil(lo[u]/g)*g; t <= hi[u]; t += g) { QVector3D p = lo; p[u] = t; QVector3D q = p; q[v] = hi[v]; glVertex3f(p.x(), p.y(), p.z()); glVertex3f(q.x(), q.y(), q.z()); }
            for(float t = std::ceil(lo[v]/g)*g; t <= hi[v]; t += g) { QVector3D p = lo; p[v] = t; QVector3D q = p; q[u] = hi[u]; glVertex3f(p.x(), p.y(), p.z()); glVertex3f(q.x(), q.y(), q.z()); }
            glEnd();
        }
        glColor4f(0.91f, 0.63f, 0.24f, 0.95f);
        glLineWidth(sym ? 2.5f : 1.5f);
        if(sym) { glEnable(GL_LINE_STIPPLE); glLineStipple(2, 0xF0F0); }
        glBegin(GL_LINE_LOOP);
        for(int k=0; k<4; k++) glVertex3f(c[k].x(), c[k].y(), c[k].z());
        glEnd();
        if(sym) glDisable(GL_LINE_STIPPLE);
        QString label = WorkPlane::Name(a);
        if(sym) label += " (symmetric)";
        if(work) label += " (work plane)";
        if(Planes->Offset[a] != 0.0f) label += QString(" %1 m").arg(Planes->Offset[a], 0, 'f', 3);
        glColor4f(0.96f, 0.72f, 0.38f, 1.0f);
        renderText3D(c[3].x(), c[3].y(), c[3].z(), label, QFont("Arial", 10, QFont::Bold));
    }
    glDepthMask(GL_TRUE);
    glLineWidth(1.0f);
    if(lighting) glEnable(GL_LIGHTING);
    if(tex) glEnable(GL_TEXTURE_2D);
    if(cull) glEnable(GL_CULL_FACE);
    DrawRotatePivot();
}

/* Cross at the rotation centre while rotating */
void GLWidget::DrawRotatePivot()
{
    if(!RotatePivotShow || !RotatePivotValid) return;
    QPointF sp; float depth;
    if(!ProjectToScreen(RotatePivot, sp, depth) || depth >= 1.0f) return;
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, xWidth, yHeight, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    const GLboolean dt = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST);
    glLineWidth(2.0f);
    glColor4f(0.5f, 0.88f, 1.0f, 1.0f);
    glBegin(GL_LINES);
    glVertex2f(sp.x() - 12, sp.y()); glVertex2f(sp.x() + 12, sp.y());
    glVertex2f(sp.x(), sp.y() - 12); glVertex2f(sp.x(), sp.y() + 12);
    glEnd();
    glBegin(GL_LINE_LOOP);
    for(int k=0; k<24; k++) glVertex2f(sp.x() + 7*qCos(k*M_PI/12), sp.y() + 7*qSin(k*M_PI/12));
    glEnd();
    glLineWidth(1.0f);
    if(dt) glEnable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

QVector3D GLWidget::UnprojectAt(const QPoint &pos, float ndcDepth)
{
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    const QMatrix4x4 inv = (projection*modelview).inverted();
    const QVector4D ndc(2.0f*pos.x()/qMax(1, xWidth) - 1.0f, 1.0f - 2.0f*pos.y()/qMax(1, yHeight), ndcDepth, 1.0f);
    const QVector4D w = inv*ndc;
    return qAbs(w.w()) > 1e-9f ? w.toVector3DAffine() : QVector3D();
}

/* Rotation centre for the rotation that starts: the origin, or what is drawn
   under the mouse (nodes, beams, skin, meshes; nothing: the view centre as before) */
void GLWidget::PickRotatePivot(const QPoint &pos)
{
    RotatePivotValid = false;
    RotatePivotShow = false;
    if(!Planes) return;
    if(Planes->RotateCenter == 0)
    {
        RotatePivot = QVector3D(0, 0, 0);
        RotatePivotValid = RotatePivotShow = true;
        return;
    }
    makeCurrent();
    paintGL();   //depth of the current view in the back buffer
    /* lines are thin: the drawn point nearest to the mouse within 15 px */
    const qreal dpr = devicePixelRatioF();
    const int R = qRound(15*dpr), N = 2*R + 1;
    const int px = qRound(pos.x()*dpr), py = qRound((yHeight - 1 - pos.y())*dpr);
    const int wpx = qRound(xWidth*dpr), hpx = qRound(yHeight*dpr);
    const int x0 = qBound(0, px - R, qMax(0, wpx - 1)), y0 = qBound(0, py - R, qMax(0, hpx - 1));
    const int w = qMin(N, wpx - x0), h = qMin(N, hpx - y0);
    if(w > 0 && h > 0)
    {
        QVector<GLfloat> depth(w*h, 1.0f);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        //antialiasing: the view's buffer cannot be read; copy its depth into a plain one
        const bool copy = BufferSamples() > 0 && context()->extraFunctions();
        if(copy)
        {
            const QSize size(qMax(1, wpx), qMax(1, hpx));
            if(!DepthBuffer || DepthBuffer->size() != size)
            {
                delete DepthBuffer;
                DepthBuffer = new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil);
            }
            glBindFramebuffer(GL_READ_FRAMEBUFFER, defaultFramebufferObject());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, DepthBuffer->handle());
            context()->extraFunctions()->glBlitFramebuffer(0, 0, size.width(), size.height(), 0, 0, size.width(), size.height(), GL_DEPTH_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, DepthBuffer->handle());
        }
        glReadPixels(x0, y0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        if(copy) glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        int best = -1, bestD = 1 << 30;
        for(int j=0; j<h; j++)
            for(int i=0; i<w; i++)
            {
                const GLfloat d = depth.at(j*w + i);
                if(d >= 0.99999f || d <= 0.0f) continue;
                const int dd = (x0 + i - px)*(x0 + i - px) + (y0 + j - py)*(y0 + j - py);
                if(dd < bestD) { bestD = dd; best = j*w + i; }
            }
        if(best >= 0)
        {
            const int bx = x0 + best % w, by = y0 + best / w;
            const QPoint at(qRound(bx/dpr), qRound(yHeight - 1 - by/dpr));
            RotatePivot = UnprojectAt(at, 2.0f*depth.at(best) - 1.0f);
            RotatePivotValid = RotatePivotShow = true;
            return;
        }
    }
    //nothing drawn there: the nearest node within 30 px
    if(NBPointer)
    {
        float bestD = 30.0f;
        for(const Node &n : NBPointer->Nodes)
        {
            QPointF sp; float z;
            if(!ProjectToScreen(WorkPlane::Pos(n), sp, z) || z >= 1.0f) continue;
            const float d = QLineF(sp, QPointF(pos)).length();
            if(d < bestD) { bestD = d; RotatePivot = WorkPlane::Pos(n); RotatePivotValid = RotatePivotShow = true; }
        }
    }
}

/* Rotate the view; the pivot keeps its place on the screen */
void GLWidget::RotateViewBy(int dz, int dd)
{
    QMatrix4x4 before;
    before.rotate(xRot / 16.0f, 1, 0, 0);
    before.rotate(zRot / 16.0f, 0, 0, 1);
    int z = zRot + dz, d = dRot + dd;
    qNormalizeAngle(z);
    qNormalizeAngle(d);
    zRot = z;
    dRot = d;
    xRot = dRot*(1-(zRot/5760));   //like setDRotation
    if(RotatePivotValid)
    {
        QMatrix4x4 after;
        after.rotate(xRot / 16.0f, 1, 0, 0);
        after.rotate(zRot / 16.0f, 0, 0, 1);
        const QVector3D off(ViewOffsetX, ViewOffsetY, ViewOffsetZ);
        const QVector3D q = before.map(RotatePivot + off);
        const QVector3D n = after.inverted().map(q) - RotatePivot;
        ViewOffsetX = n.x(); ViewOffsetY = n.y(); ViewOffsetZ = n.z();
    }
    emit zRotationChanged(zRot);
    updateGL();
}

/* Visible plane under the mouse (the nearest hit within its extent) */
int GLWidget::PlaneAt(const QPoint &pos)
{
    if(!Planes) return -1;
    const QVector3D a = UnprojectAt(pos, -1.0f), b = UnprojectAt(pos, 1.0f);
    const QVector3D dir = b - a;
    int best = -1;
    float bestT = 1e30f;
    for(int k=0; k<3; k++)
    {
        if(!Planes->Show[k] || qAbs(dir[k]) < 1e-9f) continue;
        const float t = (Planes->Offset[k] - a[k])/dir[k];
        if(t < 0.0f || t > 1.0f || t >= bestT) continue;
        const QVector3D h = a + dir*t;
        QVector3D lo, hi;
        if(!PlaneRect(k, lo, hi)) continue;
        bool inside = true;
        for(int m=0; m<3; m++) if(m != k && (h[m] < lo[m] || h[m] > hi[m])) inside = false;
        if(inside) { bestT = t; best = k; }
    }
    return best;
}

/* The orientation, position and zoom the view has after loading */
void GLWidget::SetViewDirection(int tilt, int heading)
{
    qNormalizeAngle(tilt);
    qNormalizeAngle(heading);
    dRot = tilt;
    zRot = heading;
    xRot = dRot;
    yRot = 0;
    ViewOffsetX = ViewOffsetY = ViewOffsetZ = 0;
    RotatePivotValid = RotatePivotShow = false;
    emit zRotationChanged(zRot);
    if(isVisible()) updateGL();
}

void GLWidget::ResetView()
{
    /* Isometric standard view like Creo: 35.26 degrees over the horizon,
       45 degrees from the front; the front of a RoR vehicle (-Y) points to the
       lower left, the side to the lower right */
    dRot = IsoTilt;
    zRot = IsoHeading;
    yRot = dRot*(zRot/5760);
    xRot = dRot*(1-(zRot/5760));
    ViewOffsetX = ViewOffsetY = ViewOffsetZ = 0;
    ZoomFactor = 1.0f;
    RotatePivotValid = RotatePivotShow = false;
    if(Prefs().FitView) FitView();   //the whole vehicle in the view (Settings > View)
    //projection with the new zoom: when drawn next (a view never shown has no GL yet)
    ProjectionDirty = true;
    emit zRotationChanged(zRot);
    if(isVisible()) updateGL();
}

/* Centre the vehicle and move the camera so that all of it is seen in the
   current direction: nodes plus the tyres around the wheel axes. The camera
   is 10*ZoomFactor away, the frustum has a half height of 1/4 at the near
   plane (see resizeGL). */
void GLWidget::FitView()
{
    if(!NBPointer || NBPointer->Nodes.isEmpty()) return;
    QVector<QVector3D> pts;
    pts.reserve(NBPointer->Nodes.size() + 16*NBPointer->RoRExtra.Wheels.size());
    QHash<QString, QVector3D> byName;
    for(const auto &n : NBPointer->Nodes)
    {
        const QVector3D p(n.locX, n.locY, n.locZ);
        pts << p;
        byName.insert(n.NodeName, p);
    }
    //tyres reach out of the nodes: their radius in every direction around both axis nodes
    for(const RoRWheel &w : NBPointer->RoRExtra.Wheels)
    {
        if(!byName.contains(w.Node1) || !byName.contains(w.Node2)) continue;
        const float r = qMax(w.Radius, w.RimRadius);
        for(const QVector3D &c : { byName.value(w.Node1), byName.value(w.Node2) })
            for(int a=0; a<3; a++)
                for(int s=-1; s<=1; s+=2)
                {
                    QVector3D d(0, 0, 0);
                    d[a] = s*r;
                    pts << c + d;
                }
    }
    QVector3D lo = pts.first(), hi = pts.first();
    for(const QVector3D &p : pts)
        for(int a=0; a<3; a++) { lo[a] = qMin(lo[a], p[a]); hi[a] = qMax(hi[a], p[a]); }
    const QVector3D centre = (lo + hi)*0.5f;
    QMatrix4x4 rot;
    rot.rotate(xRot/16.0f, 1, 0, 0);
    rot.rotate(zRot/16.0f, 0, 0, 1);
    const float aspect = height() > 0 ? float(width())/height() : 1.0f;
    const float tanV = 0.25f, tanH = 0.25f*qMax(aspect, 0.1f);
    float dist = 0.0f;   //camera distance from the centre so that every point is inside
    for(const QVector3D &p : pts)
    {
        const QVector3D q = rot.map(p - centre);
        dist = qMax(dist, q.z() + qAbs(q.y())/tanV);
        dist = qMax(dist, q.z() + qAbs(q.x())/tanH);
    }
    if(dist <= 0.0f) return;
    dist *= 1.08f;   //a small margin
    ViewOffsetX = -centre.x();
    ViewOffsetY = -centre.y();
    ViewOffsetZ = -centre.z();
    ZoomFactor = qBound(0.05f, dist/10.0f, 200.0f);
    ProjectionDirty = true;
}

/* ===== Tab "Blueprints": pick, drag and handles of the pictures ===== */

/* Where the mouse ray meets the plane of a blueprint */
bool GLWidget::PrintRay(const QPoint &pos, const PlaneBlueprint &bp, int slot, QVector3D &hit)
{
    const int a = WorkPlane::SlotAxis(slot);
    const QVector3D p0 = UnprojectAt(pos, -1.0f), p1 = UnprojectAt(pos, 1.0f);
    const QVector3D dir = p1 - p0;
    if(qAbs(dir[a]) < 1e-9f) return false;
    const float t = (bp.Depth - p0[a])/dir[a];
    if(t < 0.0f) return false;
    hit = p0 + dir*t;
    return true;
}

static bool PrintInside(const PlaneBlueprint &bp, int slot, const QVector3D &hit)
{
    const QPointF l = WorkPlane::BlueprintLocal(bp, slot, hit);
    return qAbs(l.x()) <= bp.Width*0.5f && qAbs(l.y()) <= WorkPlane::BlueprintHeight(bp)*0.5f;
}

static double PrintSegDist(const QPointF &m, const QPointF &a, const QPointF &b)
{
    const QPointF d = b - a;
    const double len2 = d.x()*d.x() + d.y()*d.y();
    const double u = len2 > 1.0 ? qBound(0.0, ((m.x() - a.x())*d.x() + (m.y() - a.y())*d.y())/len2, 1.0) : 0.0;
    return QLineF(a + d*u, m).length();
}

bool GLWidget::PrintPress(QMouseEvent *event)
{
    WorkPlaneState &P = *Planes;
    const QPoint pos = event->pos();
    const int sel = qBound(0, P.PrintSelected, int(BlueprintSlots) - 1);
    //"2 points": two clicks on the selected picture
    if(P.PrintCalib > 0)
    {
        QVector3D hit;
        if(P.Prints[sel].Image.isNull() || !PrintRay(pos, P.Prints[sel], sel, hit)) return true;
        if(P.PrintCalib == 1) { P.PrintCalibP1 = hit; P.PrintCalib = 2; }
        else { P.PrintCalib = 0; emit BlueprintCalibrated(P.PrintCalibP1, hit); }
        updateGL();
        return true;
    }
    if(!P.PrintsAll || !P.Prints3D) return false;
    QMatrix4x4 modelview, projection;
    GetViewMatrices(&modelview, &projection);
    const QVector3D forward = -modelview.row(2).toVector3D().normalized();
    auto start = [&](int mode, const QVector3D &hit)
    {
        PrintDrag = mode;
        PrintDragStart = pos;
        PrintDragFrom = P.Prints[P.PrintSelected];
        PrintDragHit = hit;
        return true;
    };
    //handles of the selected picture (hand)
    const PlaneBlueprint &sb = P.Prints[sel];
    if(!sb.Image.isNull() && sb.Show && !sb.Locked && P.PrintMode == 0)
    {
        const QVector3D c = WorkPlane::BlueprintPoint(sb, sel, 0, 0), n = WorkPlane::SlotNormal(sel);
        QPointF b, t1, t2; float z;
        if(ProjectToScreen(c, b, z) && ProjectToScreen(c + n*HandleLength(), t1, z) && ProjectToScreen(c - n*HandleLength(), t2, z)
           && (PrintSegDist(QPointF(pos), b, t1) < 9.0 || PrintSegDist(QPointF(pos), b, t2) < 9.0)
           && QLineF(b, QPointF(pos)).length() > 12.0)
            return start(2, c);
        QVector3D corners[4]; QPointF tex[4];
        if(WorkPlane::BlueprintCorners(P, sel, corners, tex))
            for(int i=0; i<4; i++)
            {
                QPointF sp;
                if(ProjectToScreen(corners[i], sp, z) && QLineF(sp, QPointF(pos)).length() < 10.0) return start(3, corners[i]);
            }
    }
    //the picture under the mouse (the selected one first)
    int best = -1;
    float bestD = 1e30f;
    QVector3D bestHit;
    const QVector3D eye = UnprojectAt(pos, -1.0f);
    for(int s=0; s<BlueprintSlots; s++)
    {
        if(!WorkPlane::BlueprintVisible(P, s, forward)) continue;
        QVector3D hit;
        if(!PrintRay(pos, P.Prints[s], s, hit) || !PrintInside(P.Prints[s], s, hit)) continue;
        const float d = (hit - eye).length() - (s == sel ? 1e6f : 0.0f);
        if(d < bestD) { bestD = d; best = s; bestHit = hit; }
    }
    if(best < 0) return false;
    if(best != P.PrintSelected) { P.PrintSelected = best; emit BlueprintPicked(best); }
    if(P.Prints[best].Locked) { updateGL(); return true; }
    static const int modes[] = { 1, 1, 2, 4 };
    return start(modes[qBound(0, P.PrintMode, 3)], bestHit);
}

void GLWidget::PrintMove(QMouseEvent *event)
{
    WorkPlaneState &P = *Planes;
    const int s = qBound(0, P.PrintSelected, int(BlueprintSlots) - 1);
    PlaneBlueprint &bp = P.Prints[s];
    const PlaneBlueprint &from = PrintDragFrom;
    const bool fine = event->modifiers() & Qt::ShiftModifier, snap = event->modifiers() & Qt::ControlModifier;
    const int a = WorkPlane::SlotAxis(s), H = WorkPlane::HAxis(a), V = WorkPlane::VAxis(a);
    auto rounded = [](float v, float step) { return qRound(v/step)*step; };
    QVector3D hit;
    if(PrintDrag == 2)
    {
        //mouse movement along the arrow on screen = movement along the axis
        const QVector3D c = WorkPlane::BlueprintPoint(from, s, 0, 0);
        QPointF b, t; float z;
        if(ProjectToScreen(c, b, z) && ProjectToScreen(c + WorkPlane::SlotNormal(s)*HandleLength(), t, z))
        {
            const QPointF d = t - b, m = QPointF(event->pos() - PrintDragStart);
            const double len2 = d.x()*d.x() + d.y()*d.y();
            if(len2 > 1.0)
            {
                float moved = float((m.x()*d.x() + m.y()*d.y())/len2)*HandleLength()*WorkPlane::SlotNormal(s)[a];
                if(fine) moved *= 0.1f;
                bp.Depth = from.Depth + moved;
                if(snap) bp.Depth = rounded(bp.Depth, 0.05f);
            }
        }
    }
    else if(PrintRay(event->pos(), from, s, hit))
    {
        if(PrintDrag == 1)
        {
            QVector3D d = hit - PrintDragHit;
            if(fine) d *= 0.1f;
            bp.CenterH = from.CenterH + d[H];
            bp.CenterV = from.CenterV + d[V];
            if(snap) { bp.CenterH = rounded(bp.CenterH, 0.01f); bp.CenterV = rounded(bp.CenterV, 0.01f); }
        }
        else if(PrintDrag == 3)
        {
            const QPointF l0 = WorkPlane::BlueprintLocal(from, s, PrintDragHit), l1 = WorkPlane::BlueprintLocal(from, s, hit);
            const double r0 = qSqrt(l0.x()*l0.x() + l0.y()*l0.y()), r1 = qSqrt(l1.x()*l1.x() + l1.y()*l1.y());
            if(r0 > 1e-6)
            {
                float f = float(r1/r0);
                if(fine) f = 1.0f + (f - 1.0f)*0.1f;
                bp.Width = qMax(0.01f, from.Width*f);
                if(snap) bp.Width = qMax(0.01f, rounded(bp.Width, 0.01f));
            }
        }
        else if(PrintDrag == 4)
        {
            const QPointF l0 = WorkPlane::BlueprintLocal(from, s, PrintDragHit), l1 = WorkPlane::BlueprintLocal(from, s, hit);
            float d = float(qRadiansToDegrees(qAtan2(l1.y(), l1.x()) - qAtan2(l0.y(), l0.x())));
            while(d > 180.0f) d -= 360.0f;
            while(d < -180.0f) d += 360.0f;
            if(fine) d *= 0.1f;
            bp.Angle = from.Angle + d;
            if(snap) bp.Angle = rounded(bp.Angle, 1.0f);
        }
    }
    emit BlueprintChanged(false);
    updateGL();
}

/* Frame, corners and arrow of the selected picture; points of "2 points" */
void GLWidget::DrawPrintHandles()
{
    if(!Planes || !Planes->PrintTool || !Planes->PrintsAll || !Planes->Prints3D) return;
    const WorkPlaneState &P = *Planes;
    const int s = qBound(0, P.PrintSelected, int(BlueprintSlots) - 1);
    const PlaneBlueprint &bp = P.Prints[s];
    QVector3D c[4]; QPointF t[4];
    if(!bp.Show || !WorkPlane::BlueprintCorners(P, s, c, t)) return;
    const float dpr = devicePixelRatioF();
    const GLboolean lighting = glIsEnabled(GL_LIGHTING), tex = glIsEnabled(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    //frame
    glLineWidth(2.0f*dpr);
    glColor4f(0.18f, 0.5f, 0.85f, 1.0f);
    glBegin(GL_LINE_LOOP);
    for(int i=0; i<4; i++) glVertex3f(c[i].x(), c[i].y(), c[i].z());
    glEnd();
    const QVector3D m = WorkPlane::BlueprintPoint(bp, s, 0, 0), n = WorkPlane::SlotNormal(s);
    const QFont font("Arial", 10, QFont::Bold);
    const int a = WorkPlane::SlotAxis(s);
    if(!bp.Locked)
    {
        //corners (size) and centre (move in the plane)
        if(P.PrintMode == 0)
        {
            glPointSize(10.0f*dpr);
            glColor4f(0.18f, 0.5f, 0.85f, 1.0f);
            glBegin(GL_POINTS); for(int i=0; i<4; i++) glVertex3f(c[i].x(), c[i].y(), c[i].z()); glEnd();
            glPointSize(6.0f*dpr);
            glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
            glBegin(GL_POINTS); for(int i=0; i<4; i++) glVertex3f(c[i].x(), c[i].y(), c[i].z()); glEnd();
        }
        const float cross = HandleLength()*0.12f;
        const int H = WorkPlane::HAxis(a), V = WorkPlane::VAxis(a);
        QVector3D dh, dv; dh[H] = cross; dv[V] = cross;
        glLineWidth(2.0f*dpr);
        glColor4f(1.0f, 1.0f, 1.0f, 0.95f);
        glBegin(GL_LINES);
        for(const QVector3D &d : { dh, dv }) { const QVector3D p = m - d, q = m + d; glVertex3f(p.x(), p.y(), p.z()); glVertex3f(q.x(), q.y(), q.z()); }
        glEnd();
        //arrow along the axis
        if(P.PrintMode == 0 || P.PrintMode == 2)
        {
            glLineWidth(3.0f*dpr);
            glColor4f(1.0f, 0.6f, 0.12f, 1.0f);
            RoRArrow(m, n, HandleLength());
            RoRArrow(m, -n, HandleLength());
        }
    }
    //label: position along the axis (while dragging: the value that changes)
    QPointF tip; float z;
    if(ProjectToScreen(m + n*HandleLength(), tip, z))
    {
        static const char *names = "XYZ";
        QString text = QString("%1 = %2 m").arg(QChar(names[a])).arg(bp.Depth, 0, 'f', 3);
        if(PrintDrag == 1) text = tr("centre %1 / %2 m").arg(bp.CenterH, 0, 'f', 3).arg(bp.CenterV, 0, 'f', 3);
        else if(PrintDrag == 3) text = tr("width %1 m").arg(bp.Width, 0, 'f', 3);
        else if(PrintDrag == 4) text = tr("angle %1").arg(bp.Angle, 0, 'f', 1) + QChar(0xB0);
        else if(PrintDrag == 2) text += QString("  (%1 %2)").arg(QChar(0x0394)).arg(bp.Depth - PrintDragFrom.Depth, 0, 'f', 3);
        if(bp.Locked) text += tr("  (locked)");
        glColor3f(1.0f, 0.85f, 0.5f);
        renderText(int(tip.x()) + 10, int(tip.y()) - 6, text, font);
    }
    //"2 points"
    if(P.PrintCalib > 0)
    {
        if(P.PrintCalib == 2)
        {
            glPointSize(10.0f*dpr);
            glColor4f(1.0f, 0.6f, 0.12f, 1.0f);
            glBegin(GL_POINTS); glVertex3f(P.PrintCalibP1.x(), P.PrintCalibP1.y(), P.PrintCalibP1.z()); glEnd();
        }
        glColor3f(1.0f, 0.85f, 0.5f);
        renderText(10, 40, P.PrintCalib == 1 ? tr("2 points: click the first point of a known length on the picture")
                                             : tr("2 points: click the second point"), QFont("Arial", 11, QFont::Bold));
    }
    glLineWidth(1.0f);
    glPointSize(1.0f);
    glEnable(GL_DEPTH_TEST);
    if(lighting) glEnable(GL_LIGHTING);
    if(tex) glEnable(GL_TEXTURE_2D);
}

/* RoR support beams: violet dashes over the beam; the selected ones show
   their extension break limit and the length at which they break */
void GLWidget::DrawSupportBeams()
{
    if(!NBPointer || NBPointer->RoRExtra.Info.BeamAttrs.isEmpty()) return;
    //Physics shows its own beams (moved): the editor positions would hang in the air
    if(Physics && Physics->Shown && Physics->Valid) return;
    const QVector<const RoRBeamAttr*> attrs = NBPointer->RoRAttrList();
    const GLboolean lighting = glIsEnabled(GL_LIGHTING), tex = glIsEnabled(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_LINE_STIPPLE);
    glLineStipple(int(qMax(1.0, devicePixelRatioF()*2)), 0x0F0F);
    glLineWidth(3.0f*devicePixelRatioF());
    glDepthFunc(GL_LEQUAL);
    glColor4f(0.78f, 0.49f, 1.0f, 1.0f);
    struct Label { QVector3D at; QString text; };
    QVector<Label> labels;
    glBegin(GL_LINES);
    for(int i=0; i<NBPointer->Beams.size() && i<attrs.size(); i++)
    {
        if(!attrs.at(i)) continue;
        const QStringList f = RoRBeamFields(attrs.at(i)->Props);
        if(f.isEmpty() || !f.first().contains('s')) continue;
        const Beam &b = NBPointer->Beams.at(i);
        if(b.Node1GlobalID < 0 || b.Node2GlobalID < 0 || b.Node1GlobalID >= NBPointer->Nodes.size() || b.Node2GlobalID >= NBPointer->Nodes.size()) continue;
        const Node &n1 = NBPointer->Nodes.at(b.Node1GlobalID), &n2 = NBPointer->Nodes.at(b.Node2GlobalID);
        const QVector3D p1(n1.locX, n1.locY, n1.locZ), p2(n2.locX, n2.locY, n2.locZ);
        glVertex3f(p1.x(), p1.y(), p1.z());
        glVertex3f(p2.x(), p2.y(), p2.z());
        if(NBPointer->SelectedBeams.contains(i))
        {
            const float limit = f.size() > 1 && f.at(1).toFloat() > 0.0f ? f.at(1).toFloat() : 4.0f;
            const QString l = f.size() > 1 && f.at(1).toFloat() > 0.0f ? f.at(1) : tr("4 (default)");
            labels.append({ (p1 + p2)*0.5f, tr("s  limit %1  (breaks at %2 m)").arg(l).arg((p2 - p1).length()*limit, 0, 'f', 2) });
        }
    }
    glEnd();
    glDisable(GL_LINE_STIPPLE);
    glDepthFunc(GL_LESS);
    glLineWidth(1.0f);
    glColor3f(0.88f, 0.72f, 1.0f);
    for(const Label &l : labels)
    {
        QPointF sp; float z;
        if(ProjectToScreen(l.at, sp, z) && z < 1.0f) renderText(int(sp.x()) + 8, int(sp.y()) - 6, l.text, QFont("Arial", 10, QFont::Bold));
    }
    if(lighting) glEnable(GL_LIGHTING);
    if(tex) glEnable(GL_TEXTURE_2D);
}


/* Physics: the shock or beam clicked in the result list glows (always on top) */
void GLWidget::DrawPhysicsHighlight()
{
    const RoRPhysicsSim &s = *Physics;
    if(s.HighlightBeam < 0 || s.HighlightBeam >= s.B.size()) return;
    const PhysBeam &b = s.B.at(s.HighlightBeam);
    if(b.A < 0 || b.B < 0 || b.A >= s.N.size() || b.B >= s.N.size()) return;
    const QVector3D p1 = s.N.at(b.A).P, p2 = s.N.at(b.B).P;
    const float dpr = devicePixelRatioF();
    const GLboolean lighting = glIsEnabled(GL_LIGHTING), depth = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const float w[3] = { 14.0f, 8.0f, 3.5f };
    const float c[3][4] = { { 1.0f, 0.85f, 0.1f, 0.25f }, { 1.0f, 0.75f, 0.1f, 0.55f }, { 1.0f, 1.0f, 0.85f, 1.0f } };
    for(int k=0; k<3; k++)
    {
        glLineWidth(w[k]*dpr);
        glColor4f(c[k][0], c[k][1], c[k][2], c[k][3]);
        glBegin(GL_LINES);
        glVertex3f(p1.x(), p1.y(), p1.z());
        glVertex3f(p2.x(), p2.y(), p2.z());
        glEnd();
    }
    glPointSize(11.0f*dpr);
    glColor4f(1.0f, 0.55f, 0.05f, 1.0f);
    glBegin(GL_POINTS);
    glVertex3f(p1.x(), p1.y(), p1.z());
    glVertex3f(p2.x(), p2.y(), p2.z());
    glEnd();
    glLineWidth(1.0f);
    glPointSize(1.0f);
    QPointF sp; float z;
    if(ProjectToScreen((p1 + p2)*0.5f, sp, z))
    {
        glColor3f(1.0f, 0.9f, 0.4f);
        renderText(int(sp.x()) + 12, int(sp.y()) - 8, QString("%1 - %2").arg(s.N.at(b.A).Name, s.N.at(b.B).Name), QFont("Arial", 11, QFont::Bold));
    }
    if(depth) glEnable(GL_DEPTH_TEST);
    if(lighting) glEnable(GL_LIGHTING);
}
