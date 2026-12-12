#ifndef WORKPLANES_H
#define WORKPLANES_H

/* Construction planes X, Y, Z (like Creo's datum planes) and the rotation
   centre of the 3D view. Plane a (0 = X, 1 = Y, 2 = Z) is the plane
   coordinate[a] = Offset[a] in editor coordinates. Header only. */

#include <QVector3D>
#include <QHash>
#include <QStringList>
#include "NodeBeam.h"

struct WorkPlaneState
{
    bool Show[3] = { false, false, false };
    float Offset[3] = { 0.0f, 0.0f, 0.0f };
    int Symmetric = -1;      //plane for "create symmetric" (-1: off)
    int Work = -1;           //work plane: nodes added in a view looking at it lie in it (-1: off)
    int RotateCenter = 1;    //0: origin, 1: point under the mouse
};

namespace WorkPlane
{
inline const char *Name(int a) { return a == 0 ? "X" : a == 1 ? "Y" : "Z"; }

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

inline bool HasBeam(const NodeBeam &nb, int n1, int n2)
{
    for(int i=0; i<nb.Beams.size(); i++)
    {
        const Beam &b = nb.Beams.at(i);
        if((b.Node1GlobalID == n1 && b.Node2GlobalID == n2) || (b.Node1GlobalID == n2 && b.Node2GlobalID == n1)) return true;
    }
    return false;
}

/* Add the mirror image of node i (same group and properties). Returns the
   name of the new node, empty when it lies on the plane or the mirror
   image exists already. Node indices change: work with names. */
inline QString AddMirrorNode(NodeBeam &nb, int i, int a, float offset)
{
    if(MirrorOf(nb, i, a, offset) >= 0) return QString();
    const Node &n = nb.Nodes.at(i);
    const QVector3D m = Mirror(Pos(n), a, offset);
    nb.TempNode.Properties = n.Properties;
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
    if(HasBeam(nb, m1, m2)) return false;
    nb.TempBeam.BeamGroupID = qMax(0, group);
    nb.AddBeam(m1, m2, group, true);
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
