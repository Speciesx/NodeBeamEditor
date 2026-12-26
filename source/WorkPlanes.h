#ifndef WORKPLANES_H
#define WORKPLANES_H

/* Construction planes X, Y, Z (like Creo's datum planes) and the rotation
   centre of the 3D view. Plane a (0 = X, 1 = Y, 2 = Z) is the plane
   coordinate[a] = Offset[a] in editor coordinates. Header only. */

#include <QVector3D>
#include <QHash>
#include <QStringList>
#include <QImage>
#include <QtMath>
#include "GLView.h"
#include "NodeBeam.h"

/* Picture of one side of the vehicle (side, front, top view drawing). It lies
   in a plane across the axis of its side, Depth along that axis. */
struct PlaneBlueprint
{
    QString File;
    QImage Image;
    bool Show = true;
    float Width = 4.0f;              //m, along the plane's horizontal axis
    float CenterH = 0.0f, CenterV = 0.0f;
    float Depth = 0.0f;              //m, position along the axis (0: middle of the vehicle)
    float Opacity = 0.6f;
    int Rotate = 0;                  //0, 90, 180, 270 degrees
    float Angle = 0.0f;              //fine rotation, degrees
    bool Mirror = false, MirrorV = false;
    bool Locked = false;             //not moved by dragging in the view
};

/* Blueprint slots: one per side of the vehicle. Slot s lies across axis s/2;
   the odd slot of an axis is seen from the other side (picture flipped so
   that it reads correctly from there). */
enum { BlueprintSlots = 6 };

struct WorkPlaneState
{
    bool Show[3] = { false, false, false };
    float Offset[3] = { 0.0f, 0.0f, 0.0f };
    int Symmetric = -1;      //plane for "create symmetric" (-1: off)
    int Work = -1;           //work plane: nodes added in a view looking at it lie in it (-1: off)
    int RotateCenter = 1;    //0: origin, 1: point under the mouse
    PlaneBlueprint Prints[BlueprintSlots];
    //tab "Blueprints"
    bool PrintsAll = true, Prints3D = true, PrintsOrtho = true;
    bool PrintsBehind = true;        //behind the vehicle (else drawn over it)
    bool PrintsOwnView = false;      //only when looking at the side of the picture
    float PrintsOpacity = 1.0f;      //for all, times the opacity of each picture
    bool PrintTool = false;          //tab open: handles in the 3D view
    int PrintSelected = 0;
    int PrintMode = 0;               //0 hand, 1 in the plane, 2 along the axis, 3 rotate
    int PrintCalib = 0;              //2 points scale: 1 waits for the first, 2 for the second point
    QVector3D PrintCalibP1;
};

namespace WorkPlane
{
inline const char *Name(int a) { return a == 0 ? "X" : a == 1 ? "Y" : "Z"; }

/* Horizontal and vertical axis of a plane for pictures (z is up):
   X plane: y, z; Y plane: x, z; Z plane: x, y */
inline int HAxis(int a) { return a == 0 ? 1 : 0; }
inline int VAxis(int a) { return a == 2 ? 1 : 2; }

inline int SlotAxis(int s) { return s/2; }
inline bool SlotFlipped(int s) { return s % 2 == 1; }
/* Direction from the picture towards the one who looks at it (RoR axes:
   left side +X, right -X, front -Y, back +Y, top +Z, bottom -Z) */
inline QVector3D SlotNormal(int s)
{
    QVector3D n;
    const bool neg = (s == 1 || s == 2 || s == 5);
    n[SlotAxis(s)] = neg ? -1.0f : 1.0f;
    return n;
}

/* Height of a blueprint in m (width times the aspect of the turned picture) */
inline float BlueprintHeight(const PlaneBlueprint &bp)
{
    if(bp.Image.isNull() || bp.Image.width() <= 0 || bp.Image.height() <= 0) return 0.0f;
    const bool swap = (bp.Rotate/90) % 2 == 1;
    return bp.Width*(swap ? float(bp.Image.width())/bp.Image.height() : float(bp.Image.height())/bp.Image.width());
}

/* Point of the plane of slot s at picture coordinates (h, v) relative to the centre */
inline QVector3D BlueprintPoint(const PlaneBlueprint &bp, int s, float h, float v)
{
    const int a = SlotAxis(s), H = HAxis(a), V = VAxis(a);
    const float r = bp.Angle*float(M_PI)/180.0f, cs = qCos(r), sn = qSin(r);
    QVector3D p;
    p[a] = bp.Depth;
    p[H] = bp.CenterH + h*cs - v*sn;
    p[V] = bp.CenterV + h*sn + v*cs;
    return p;
}

/* Picture coordinates (relative to the centre, unturned) of a point of the plane */
inline QPointF BlueprintLocal(const PlaneBlueprint &bp, int s, const QVector3D &p)
{
    const int a = SlotAxis(s), H = HAxis(a), V = VAxis(a);
    const float r = -bp.Angle*float(M_PI)/180.0f, cs = qCos(r), sn = qSin(r);
    const float h = p[H] - bp.CenterH, v = p[V] - bp.CenterV;
    return QPointF(h*cs - v*sn, h*sn + v*cs);
}

/* Corners of a blueprint (bottom left, bottom right, top right, top left) */
inline bool BlueprintCorners(const WorkPlaneState &P, int s, QVector3D c[4], QPointF t[4])
{
    const PlaneBlueprint &bp = P.Prints[s];
    if(bp.Image.isNull() || bp.Image.width() <= 0) return false;
    const float w = bp.Width*0.5f, h = BlueprintHeight(bp)*0.5f;
    const float dh[4] = { -w, w, w, -w }, dv[4] = { -h, -h, h, h };
    QPointF base[4] = { QPointF(0, 0), QPointF(1, 0), QPointF(1, 1), QPointF(0, 1) };
    if(bp.Mirror != SlotFlipped(s)) for(QPointF &b : base) b.setX(1.0 - b.x());
    if(bp.MirrorV) for(QPointF &b : base) b.setY(1.0 - b.y());
    const int k = (bp.Rotate/90) % 4;
    for(int i=0; i<4; i++)
    {
        c[i] = BlueprintPoint(bp, s, dh[i], dv[i]);
        t[i] = base[(i + k) % 4];
    }
    return true;
}

/* Is the blueprint of slot s drawn in a view looking along forward? */
inline bool BlueprintVisible(const WorkPlaneState &P, int s, const QVector3D &forward)
{
    const PlaneBlueprint &bp = P.Prints[s];
    if(!bp.Show || bp.Image.isNull()) return false;
    const float facing = QVector3D::dotProduct(SlotNormal(s), -forward);
    if(P.PrintsOwnView) return facing > 0.9f;
    //both sides of an axis loaded: the one facing the viewer
    const PlaneBlueprint &other = P.Prints[s ^ 1];
    if(other.Show && !other.Image.isNull() && facing < 0.0f) return false;
    return true;
}

/* Draw the blueprints: behind the vehicle (front = false, before it) or
   over it (front = true, after it), as set in the tab */
inline void DrawBlueprints(GLView *w, const WorkPlaneState *P, bool view3D, bool front)
{
    if(!P || !P->PrintsAll || (view3D ? !P->Prints3D : !P->PrintsOrtho) || front == P->PrintsBehind) return;
    GLfloat m[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    const QVector3D forward = -QVector3D(m[2], m[6], m[10]).normalized();   //view direction in world axes
    for(int a=0; a<BlueprintSlots; a++)
    {
        const PlaneBlueprint &bp = P->Prints[a];
        if(!BlueprintVisible(*P, a, forward)) continue;
        QVector3D c[4]; QPointF t[4];
        if(!BlueprintCorners(*P, a, c, t)) continue;
        const GLboolean lighting = glIsEnabled(GL_LIGHTING), cull = glIsEnabled(GL_CULL_FACE), tex = glIsEnabled(GL_TEXTURE_2D);
        const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
        glDisable(GL_LIGHTING);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        if(front) glDisable(GL_DEPTH_TEST);
        const GLuint id = w->bindTexture(bp.Image);   //cached per picture, mipmapped
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glColor4f(1.0f, 1.0f, 1.0f, bp.Opacity*P->PrintsOpacity);
        glBegin(GL_QUADS);
        for(int i=0; i<4; i++) { glTexCoord2f(float(t[i].x()), float(t[i].y())); glVertex3f(c[i].x(), c[i].y(), c[i].z()); }
        glEnd();
        glBindTexture(GL_TEXTURE_2D, 0);
        if(!tex) glDisable(GL_TEXTURE_2D);
        glDepthMask(GL_TRUE);
        if(depth) glEnable(GL_DEPTH_TEST);
        if(lighting) glEnable(GL_LIGHTING);
        if(cull) glEnable(GL_CULL_FACE);
    }
}

inline QVector3D Pos(const Node &n) { return QVector3D(n.locX, n.locY, n.locZ); }
inline void SetPos(Node &n, const QVector3D &p) { n.locX = p.x(); n.locY = p.y(); n.locZ = p.z(); }

inline QVector3D Mirror(QVector3D p, int a, float offset) { p[a] = 2.0f*offset - p[a]; return p; }
inline bool OnPlane(const QVector3D &p, int a, float offset, float tol = 0.002f) { return qAbs(p[a] - offset) <= tol; }

/* Node nearest to p within tol (-1: none) */
inline int FindNode(const NodeBeam &nb, const QVector3D &p, float tol, int except = -1)
{
    int best = -1;
    float bestD = tol;
    for(int i=0; i<nb.Nodes.size(); i++)
    {
        if(i == except) continue;
        const float d = (Pos(nb.Nodes.at(i)) - p).length();
        if(d <= bestD) { bestD = d; best = i; }
    }
    return best;
}

inline int FindName(const NodeBeam &nb, const QString &name)
{
    for(int i=0; i<nb.Nodes.size(); i++) if(nb.Nodes.at(i).NodeName == name) return i;
    return -1;
}

/* The node at the mirror image of node i (i itself when it lies on the plane, -1: none) */
inline int MirrorOf(const NodeBeam &nb, int i, int a, float offset, float tol = 0.002f)
{
    if(i < 0 || i >= nb.Nodes.size()) return -1;
    const QVector3D p = Pos(nb.Nodes.at(i));
    if(OnPlane(p, a, offset, tol)) return i;
    return FindNode(nb, Mirror(p, a, offset), tol, i);
}

/* Beam between two nodes, -1: none */
inline int FindBeam(const NodeBeam &nb, int n1, int n2)
{
    for(int i=0; i<nb.Beams.size(); i++)
    {
        const Beam &b = nb.Beams.at(i);
        if((b.Node1GlobalID == n1 && b.Node2GlobalID == n2) || (b.Node1GlobalID == n2 && b.Node2GlobalID == n1)) return i;
    }
    return -1;
}

/* Add the mirror image of node i (same group and properties). Returns the
   name of the new node, empty when it lies on the plane or the mirror
   image exists already. Node indices change: work with names. */
inline QString AddMirrorNode(NodeBeam &nb, int i, int a, float offset)
{
    if(MirrorOf(nb, i, a, offset) >= 0) return QString();
    const Node &n = nb.Nodes.at(i);
    const QVector3D m = Mirror(Pos(n), a, offset);
    nb.TempNode.Properties = nb.RoRExtra.Info.SourceText.isEmpty() ? n.Properties : nb.RoRNodeOptions(n.NodeName);
    nb.TempNode.RoRNodeType = n.RoRNodeType;
    nb.TempNode.locX = m.x(); nb.TempNode.locY = m.y(); nb.TempNode.locZ = m.z();
    const QString prefix = n.NodeName.isEmpty() ? QString("n") : QString(n.NodeName.at(0));
    nb.TempNode.NodeName = nb.NewNodeName(prefix);
    const int at = nb.AddNode(n.GroupID < 0 ? 0 : n.GroupID);
    return (at >= 0 && at < nb.Nodes.size()) ? nb.Nodes.at(at).NodeName : QString();
}

/* Add the mirror image of the beam between n1 and n2 (both mirror images
   must exist). True when a beam was added. */
inline bool AddMirrorBeam(NodeBeam &nb, int n1, int n2, int a, float offset, int group)
{
    const int m1 = MirrorOf(nb, n1, a, offset), m2 = MirrorOf(nb, n2, a, offset);
    if(m1 < 0 || m2 < 0 || m1 == m2) return false;
    if((m1 == n1 && m2 == n2) || (m1 == n2 && m2 == n1)) return false; //lies in the plane / crosses it
    const int original = FindBeam(nb, n1, n2);
    if(original < 0 || FindBeam(nb, m1, m2) >= 0) return false;
    nb.TempBeam = nb.BeamCopy(original, m1, m2);   //options and beam defaults like the original
    nb.TempBeam.BeamGroupID = qMax(0, group);
    nb.AddBeamT(true);
    return true;
}

/* Mirror the selected nodes and the beams between them. Returns the names
   of all mirror images (new and existing) */
inline QStringList MirrorSelection(NodeBeam &nb, int a, float offset, int &added, int &beams)
{
    added = beams = 0;
    QStringList names;
    for(int i : nb.SelectedNodes) if(i >= 0 && i < nb.Nodes.size()) names << nb.Nodes.at(i).NodeName;
    //beams between selected nodes, by name
    QVector<QPair<QString, QString>> sb;
    QVector<int> groups;
    for(int k=0; k<nb.Beams.size(); k++)
    {
        const Beam &b = nb.Beams.at(k);
        if(b.Node1GlobalID < 0 || b.Node2GlobalID < 0 || b.Node1GlobalID >= nb.Nodes.size() || b.Node2GlobalID >= nb.Nodes.size()) continue;
        const QString n1 = nb.Nodes.at(b.Node1GlobalID).NodeName, n2 = nb.Nodes.at(b.Node2GlobalID).NodeName;
        if(names.contains(n1) && names.contains(n2)) { sb << qMakePair(n1, n2); groups << b.BeamGroupID; }
    }
    QStringList images;
    for(const QString &n : names)
    {
        const int i = FindName(nb, n);
        if(i < 0) continue;
        if(!AddMirrorNode(nb, i, a, offset).isEmpty()) added++;
        const int m = MirrorOf(nb, FindName(nb, n), a, offset);
        if(m >= 0) images << nb.Nodes.at(m).NodeName;
    }
    for(int k=0; k<sb.size(); k++)
        if(AddMirrorBeam(nb, FindName(nb, sb.at(k).first), FindName(nb, sb.at(k).second), a, offset, groups.at(k))) beams++;
    return images;
}

/* Bring left/right pairs of the selection to exact mirror positions (the
   mean of both); a selected node without partner near its mirror image but
   close to the plane is put on it. Returns the number of nodes moved. */
inline int AlignSymmetric(NodeBeam &nb, int a, float offset, float tol = 0.1f)
{
    int moved = 0;
    QVector<int> done;
    for(int i : nb.SelectedNodes)
    {
        if(i < 0 || i >= nb.Nodes.size() || done.contains(i)) continue;
        const QVector3D p = Pos(nb.Nodes.at(i));
        if(qAbs(p[a] - offset) <= tol*0.5f)
        {
            QVector3D q = p; q[a] = offset;
            if(q != p) { SetPos(nb.Nodes[i], q); moved++; }
            done << i;
            continue;
        }
        const int j = FindNode(nb, Mirror(p, a, offset), tol, i);
        if(j < 0) continue;
        const QVector3D mj = Mirror(Pos(nb.Nodes.at(j)), a, offset);
        const QVector3D mean = (p + mj)*0.5f;
        SetPos(nb.Nodes[i], mean);
        SetPos(nb.Nodes[j], Mirror(mean, a, offset));
        moved += 2;
        done << i << j;
    }
    return moved;
}

/* Put the selected nodes into the plane */
inline int SetOnPlane(NodeBeam &nb, int a, float offset)
{
    int moved = 0;
    for(int i : nb.SelectedNodes)
    {
        if(i < 0 || i >= nb.Nodes.size()) continue;
        QVector3D p = Pos(nb.Nodes.at(i));
        if(p[a] == offset) continue;
        p[a] = offset;
        SetPos(nb.Nodes[i], p);
        moved++;
    }
    return moved;
}
}

#endif // WORKPLANES_H
