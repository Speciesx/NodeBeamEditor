#pragma once
/* Physics test of a Rigs of Rods vehicle, after the rules of RoR
   (ActorSpawner / Actor::CalcBeams):
   - node masses: dry mass spread over the beam lengths, cargo mass on the
     load nodes ("l"), explicit load weights, minimass, wheel mass on the
     wheel nodes
   - beams: spring/damper with spring, damp, deform, break (set_beam_defaults,
     set_beam_defaults_scale), ropes ("r") pull only, support beams ("s")
     push only, plastic deformation and breaking like RoR
   - shocks (bump stop to the beam defaults), shocks2 (progressive),
     shocks3 (slow/fast damping), hydros and commands as plain beams
   - wheels: the RoR rings of 2 x rays nodes with the tyre beams
   - ground: flat, with Coulomb friction
   Time step 0.5 ms like RoR. Header only (no new compiled file). */

#include "NodeBeam.h"
#include <QVector3D>
#include <QHash>
#include <QSet>
#include <QRegularExpression>
#include "RoRSyntax.h"
#include <cmath>

struct PhysNode
{
    QVector3D P, V, F, P0;     //position, velocity, force, start position
    float M = 1.0f;
    bool Tyre = false, Rim = false, Loaded = false, Override = false, Contact = true, Fixed = false;
    float Friction = 1.0f;     //node friction_coef (RoR: node defaults, wheels2 tyres 2)
    float FixedMass = -1.0f;   //cinecam node_mass / rope end 100 kg (set after the dry mass)
    float MinMass = 50.0f;
    int Editor = -1;           //index in NodeBeam::Nodes, -1 = generated
    int Wheel = -1;            //wheel of a tyre node
    int Group = -1;            //node group of the editor (NodeBeam::NodeGroups)
    int State = 0;             //display override: 0 normal, 1 grey, 2 off
    QString Name;
    float Load = 0.0f;         //sum of the beam forces at the node (N)
    float Ground = 0.0f;       //ground reaction (N)
    float GroundAvg = 0.0f;    //ground reaction, smoothed (the contact model of RoR jitters a little)
    QVector3D VAvg;            //velocity, smoothed (for "at rest")
};

struct PhysBeam
{
    int A = 0, B = 0;
    float K = 9000000.0f, D = 12000.0f;
    float L = 1.0f, L0 = 1.0f;          //rest length, geometric start length
    float MaxPos = 400000.0f, MaxNeg = -400000.0f, Strength = 1000000.0f, Plastic = 0.0f;
    float Short = 0.0f, Long = 0.0f;
    int Type = 0;                       //0 beam, 1 rope, 2 support, 3 shock, 4 shock2, 5 shock3, 6 hydro/command, 7 wheel
    bool Deformable = false;            //BEAM_NORMAL in RoR: plastic deformation
    bool SoftBump = false;              //shocks2 option s
    bool Bounded = false;               //wheel spokes: SHOCK1 bounds
    bool Virtual = false;               //no mass, not drawn
    float P[10] = {0};                  //shock2/3 parameters
    float BumpK = 9000000.0f, BumpD = 12000.0f;
    bool Broken = false, Deformed = false;
    float Stress = 0.0f;                //force / strength, + compression, - tension
    float Force = 0.0f;                 //beam force (N) like RoR beam.stress: + compression
    int Shock = -1;
    int Editor = -1;                    //beam in NodeBeam::Beams
    int Part = 0;                       //component: see RoRPhysicsSim::PartNames
    float KMax = 1e30f, DMax = 1e30f;   //limits for a stable explicit step (from the node masses)
};

struct PhysShock
{
    int Beam = -1;
    QString Name, Kind;
    float Ratio = 0.0f;                 //used compression travel, 1 = bump stop, < 0 = extended
    float RestRatio = 0.0f, MaxRatio = 0.0f;
    int Bumps = 0;
    bool InBump = false;
    QVector<float> History;             //Ratio every 10 ms
};

/* slidenodes like RoR's SlideNode: the node is pulled onto the nearest point
   of its rail (a chain of existing beams) by a spring without damping; the
   reaction goes to the two ends of the rail beam */
struct PhysSlide
{
    int Node = -1;
    QVector<int> Rail;                  //beam index per rail segment
    int Seg = 0;                        //current segment
    bool Loop = false;                  //first rail node = last rail node
    float Ratio = 0.0f;                 //position on the segment, 0 = A, 1 = B
    QVector3D Ideal;
    float K = 9000000.0f, Break = 1e30f, Threshold = 0.0f, CurThreshold = 0.0f, Rate = 1.0f;
    bool Broken = false;
};

struct RoRPhysicsSim
{
    QVector<PhysNode> N;
    QVector<PhysBeam> B;
    QVector<PhysShock> S;
    QVector<PhysSlide> Slides;
    QVector3D Up = QVector3D(0, 0, 1), Long = QVector3D(0, 1, 0);
    float Gravity = -9.807f, Ground = 0.0f, Gap = 0.05f;      //DEFAULT_GRAVITY of RoR
    /* Ground model like ground_models.cfg: ms static, mc sliding, va adhesion
       velocity, vs stribeck velocity, t2 hydrodynamic friction; default gravel
       (RoR's default for terrain ground) */
    float GmMs = 0.85f, GmMc = 0.6f, GmVa = 3.0f, GmVs = 3.0f, GmT2 = 0.006f, GmAlpha = 2.0f, GmStrength = 1.0f;
    double Time = 0.0;
    float Dt = 0.0005f;
    bool Valid = false;
    QString Error;
    QStringList Notes;
    float DryMass = 0.0f, CargoMass = 0.0f, WheelMass = 0.0f, TotalMass = 0.0f, MinMassGlobal = 50.0f;
    int Wheels = 0;

    //view switches (set by the Physics tab)
    int HighlightBeam = -1;             //clicked in the result list: glows in the 3D view
    bool Shown = false, ShowTravel = true, ShowStress = true, ShowLoad = false, ShowGhost = false, ShowForces = false, ShowGraph = true;
    QString Status;

    //lifting: 0 none, 1 whole vehicle, 2 crane at one node
    int LiftMode = 0, CraneNode = -1;
    float LiftHeight = 0.5f, LiftNow = 0.0f, RopeK = 500000.0f, RopeLength = 0.5f;
    float LiftTarget = 0.0f, LiftSpeed = 0.5f;
    int LiftCheck = 0;   //how far the lift goes up (lowest point to LiftHeight), m/s
    QVector<QVector3D> HoldBase;
    QVector3D HookBase;
    double ReleaseTime = -1.0;

    //result since the start or the last release
    float MaxStress = 0.0f;
    int MaxStressBeam = -1, DeformedCount = 0, BrokenCount = 0;
    double QuietSince = 0.0, SettledAt = -1.0;
    int HistoryStep = 0;
    bool Unstable = false;              //exploded (NaN or > 500 m/s)

    static float Num(const QStringList &t, int i, float def = 0.0f)
    {
        if(i >= t.size()) return def;
        bool ok = false;
        const float v = t.at(i).toFloat(&ok);
        return ok ? v : def;
    }

    /* text: the RoR file as the editor would save it now; nb: for the editor
       node/beam indices and the generated wheel nodes */
    /* fileNames: the editor name of every node of the text (SaveRoRAs
       renumbers the nodes after removed ones) */
    bool Build(const NodeBeam *nb, const QString &text, const QHash<QString, QString> *fileNames = nullptr)
    {
        *this = RoRPhysicsSim();
        const bool rorAxes = (nb->RoRExtra.Info.SourceEditorMode == 1);
        auto fromFile = [rorAxes](const QVector3D &f) { return rorAxes ? QVector3D(f.z(), f.x(), f.y()) : f; };
        auto toFile = [rorAxes](const QVector3D &p) { return rorAxes ? QVector3D(p.y(), p.z(), p.x()) : p; };
        Up = fromFile(QVector3D(0, 1, 0));
        Long = fromFile(QVector3D(1, 0, 0));
        QHash<QString, int> editorNode, editorBeam;
        for(int i=0; i<nb->Nodes.size(); i++) editorNode.insert(nb->Nodes.at(i).NodeName, i);
        for(int i=0; i<nb->Beams.size(); i++)
        {
            const QString a = nb->Beams.at(i).Node1Name, b = nb->Beams.at(i).Node2Name;
            editorBeam.insert(a < b ? a + "\n" + b : b + "\n" + a, i);
        }

        QStringList lines = text.split('\n');
        for(int i=0; i<lines.size(); i++) if(lines[i].endsWith('\r')) lines[i].chop(1);
        const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
        //nodes are known by their editor names (the text may be renumbered)
        auto tn = [fileNames](QString name)
        {
            //RoR (legacy files): a negative node number is the same node ("-7" = 7)
            if(name.size() > 1 && name.at(0) == '-' && RoRSyntax::IsNumber(name.mid(1))) name.remove(0, 1);
            return fileNames ? fileNames->value(name, name) : name;
        };
        QHash<QString, int> node;
        //defaults (RoR: DEFAULT_SPRING, DEFAULT_DAMP, BEAM_DEFORM, BEAM_BREAK)
        float bSpring = 9000000.0f, bDamp = 12000.0f, bDeform = 400000.0f, bBreak = 1000000.0f, bPlastic = 0.0f;
        float sSpring = 1.0f, sDamp = 1.0f, sDeform = 1.0f, sBreak = 1.0f;
        bool advanced = false;
        float nodeLoad = -1.0f;
        QString nodeOptions;
        float nodeFriction = 1.0f, defaultMinMass = -1.0f;
        QVector<QStringList> cinecams, slidenodes;
        QSet<QString> fixes;
        QVector<QPair<float, float>> cinecamDefaults;   //deform, break at the cinecam line
        struct Pending { QStringList t; QString section; float spring, damp, deform, brk, plastic; };
        QVector<Pending> pending;     //connections, built after all nodes are known
        struct WheelDefaults { float spring, damp, deform, brk, friction; };
        QVector<WheelDefaults> wheelDefaults;   //beam and node defaults at every wheel line (file order)

        for(int li=0; li<lines.size(); li++)
        {
            const RoRSyntax::LineInfo &l = info.at(li);
            if(l.kind == RoRSyntax::Directive && l.keyword == "enable_advanced_deformation") { advanced = true; continue; }
            if(!l.data && l.kind != RoRSyntax::Directive) continue;
            QStringList t = RoRSyntax::Args(lines.at(li));
            if(t.isEmpty()) continue;
            const QString section = l.block;
            const QString first = l.kind == RoRSyntax::Directive ? l.keyword : QString();
            if(first == "set_beam_defaults")
            {
                const float s = Num(t, 1, -1), d = Num(t, 2, -1), df = Num(t, 3, -1), br = Num(t, 4, -1);
                bSpring = s < 0 ? 9000000.0f : s;
                bDamp = d < 0 ? 12000.0f : d;
                bDeform = df < 0 ? 400000.0f : df;
                if(!advanced && bDeform < 400000.0f) bDeform = 400000.0f;
                bBreak = br < 0 ? 1000000.0f : br;
                bPlastic = qMax(0.0f, Num(t, 7, 0.0f));
                //RoR: at least the creak limit (100 kN) unless a plastic coefficient is given
                if(!(t.size() > 7 && Num(t, 7, -1.0f) >= 0.0f) && bDeform < 100000.0f) bDeform = 100000.0f;
                continue;
            }
            if(first == "set_beam_defaults_scale")
            {
                sSpring = Num(t, 1, 1); sDamp = Num(t, 2, 1); sDeform = Num(t, 3, 1); sBreak = Num(t, 4, 1);
                continue;
            }
            if(first == "set_node_defaults")
            {
                nodeLoad = Num(t, 1, -1);
                nodeFriction = Num(t, 2, -1) < 0 ? 1.0f : Num(t, 2, 1);
                nodeOptions = t.size() > 5 ? t.at(5) : QString();
                continue;
            }
            if(first == "set_default_minimass") { defaultMinMass = Num(t, 1, -1.0f); continue; }
            //other directives (author, fileinfo, forset, ...) are no data of the section they are in
            if(l.kind == RoRSyntax::Directive) continue;
            if(section == "globals")
            {
                DryMass = Num(t, 0); CargoMass = Num(t, 1);
                continue;
            }
            if(section == "minimass") { MinMassGlobal = Num(t, 0, 50.0f); continue; }
            if(section == "cinecam" && t.size() >= 11) { cinecams.append(t); cinecamDefaults.append(qMakePair(bDeform*sDeform, bBreak*sBreak)); continue; }
            if(section == "slidenodes" && t.size() >= 2) { slidenodes.append(t); continue; }
            if(section == "fixes") { fixes.insert(tn(t.at(0))); continue; }
            if(section == "wheels" || section == "wheels2" || section == "meshwheels" || section == "meshwheels2" || section == "flexbodywheels")
            {
                wheelDefaults.append({ bSpring*sSpring, bDamp*sDamp, bDeform*sDeform, bBreak*sBreak, nodeFriction });
                continue;
            }
            if(section == "nodes" || section == "nodes2")
            {
                if(t.size() < 4) continue;
                PhysNode n;
                n.Name = tn(t.at(0));
                n.P = n.P0 = fromFile(QVector3D(Num(t, 1), Num(t, 2), Num(t, 3)));
                n.Editor = editorNode.value(n.Name, -1);
                if(n.Editor >= 0) n.Group = nb->Nodes.at(n.Editor).GroupID;
                n.MinMass = defaultMinMass >= 0.0f ? defaultMinMass : -1.0f;   //-1: the global minimass (set below)
                n.Friction = nodeFriction;
                const QString opt = (t.size() > 4 ? t.at(4) : QString()) + nodeOptions;
                if(nodeLoad >= 0.0f) { n.Loaded = true; n.Override = true; n.M = nodeLoad; }
                if(opt.contains('l'))
                {
                    n.Loaded = true;
                    if(t.size() > 5) { n.Override = true; n.M = Num(t, 5); }
                }
                if(opt.contains('c')) n.Contact = false;
                node.insert(n.Name, N.size());
                N.append(n);
                continue;
            }
            static const QSet<QString> links = { "beams", "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2", "ropes", "animators" };
            if(links.contains(section) && t.size() >= 2)
                pending.append({ t, section, bSpring*sSpring, bDamp*sDamp, bDeform*sDeform, bBreak*sBreak, bPlastic });
        }
        if(N.isEmpty()) { Error = "No nodes - open a Rigs of Rods vehicle first."; return false; }

        auto addBeam = [&](int a, int b, float k, float d, float deform, float brk, int type) -> int
        {
            PhysBeam pb;
            pb.A = a; pb.B = b; pb.K = k; pb.D = d; pb.Type = type;
            pb.L = pb.L0 = qMax(0.001f, (N.at(a).P - N.at(b).P).length());
            pb.MaxPos = deform; pb.MaxNeg = -deform; pb.Strength = brk;
            B.append(pb);
            return B.size() - 1;
        };
        /* cinecams: a node (no ground contact, node_mass) held by 8 beams
           (BEAM_NORMAL); its name is the number RoR gives it */
        QVector<int> cinecamNode;
        for(int c=0; c<cinecams.size(); c++)
        {
            const QStringList &t = cinecams.at(c);
            PhysNode n;
            n.Name = QString("cinecam %1").arg(c + 1);
            for(auto it = nb->RoRExtra.GeneratedNodes.constBegin(); it != nb->RoRExtra.GeneratedNodes.constEnd(); ++it)
                if(it.value().first == -1 - c) n.Name = it.key();
            n.P = n.P0 = fromFile(QVector3D(Num(t, 0), Num(t, 1), Num(t, 2)));
            n.Contact = false;
            n.FixedMass = Num(t, 13, 20.0f);
            cinecamNode << N.size();
            node.insert(n.Name, N.size());
            N.append(n);
        }

        /* Wheels like ActorSpawner (BuildWheelBeams, ProcessWheel2,
           ProcessFlexBodyWheel): the nodes at the positions the editor
           generates (rim ring first, then tyre ring), the beams like RoR */
        QHash<int, QHash<int, QString>> generated;
        for(auto it = nb->RoRExtra.GeneratedNodes.constBegin(); it != nb->RoRExtra.GeneratedNodes.constEnd(); ++it)
            if(it.value().first >= 0) generated[it.value().first].insert(it.value().second, it.key());
        auto nodePos = [&](const QString &name, QVector3D &out) -> bool
        {
            const int i = node.value(name, -1);
            if(i < 0) return false;
            out = N.at(i).P;
            return true;
        };
        const QStringList work = nb->RoRExtra.Info.WorkText.split('\n');
        for(int w=0; w<nb->RoRExtra.Wheels.size(); w++)
        {
            const RoRWheel &wh = nb->RoRExtra.Wheels.at(w);
            int a0 = node.value(tn(wh.Node1), -1), a1 = node.value(tn(wh.Node2), -1);
            if(a0 < 0 || a1 < 0 || a0 == a1 || wh.Rays <= 0 || wh.Line < 0 || wh.Line >= work.size()) continue;
            const QStringList t = RoRSyntax::Args(work.at(wh.Line));
            //beam and node defaults at the wheel line (RoR: wheel_def.beam_defaults / node_defaults)
            const WheelDefaults wd = w < wheelDefaults.size() ? wheelDefaults.at(w)
                                   : WheelDefaults{ bSpring*sSpring, bDamp*sDamp, bDeform*sDeform, bBreak*sBreak, nodeFriction };
            const QString kind = wh.Kind;
            const bool w1 = kind == "wheels", w2 = kind == "wheels2", fb = kind == "flexbodywheels";
            const bool mw2 = kind == "meshwheels2";
            const int rays = wh.Rays, ring = 2*rays;
            const float mass = Num(t, w1 ? 9 : 10);
            float tyreK = 0, tyreD = 0, rimK = 0, rimD = 0;
            if(w1) { tyreK = rimK = Num(t, 10); tyreD = rimD = Num(t, 11); }
            else if(w2) { rimK = Num(t, 11); rimD = Num(t, 12); tyreK = Num(t, 13); tyreD = Num(t, 14); }
            else if(fb) { tyreK = Num(t, 11); tyreD = Num(t, 12); rimK = Num(t, 13); rimD = Num(t, 14); }
            else { tyreK = rimK = Num(t, 11); tyreD = rimD = Num(t, 12); }                  //meshwheels(2)
            if(mw2) { rimK = wd.spring; rimD = wd.damp; }                                   //tread from set_beam_defaults
            const QString snodeName = t.value(w1 ? 5 : 6);
            const int snode = snodeName == "9999" ? -1 : node.value(tn(snodeName), -1);   //RoR: only 9999 = none
            if(toFile(N.at(a0).P).z() > toFile(N.at(a1).P).z()) qSwap(a0, a1);           //second axis node: larger z
            //the generated nodes
            const QHash<int, QString> &g = generated.value(w);
            const bool twoRings = (w2 || fb);
            if(twoRings && g.size() < 2*ring) { Notes << QString("Wheel %1: rim/tyre nodes not found, wheel left out").arg(w + 1); continue; }
            QVector<int> rim, tyre;
            bool ok = true;
            for(int j=0; j<(twoRings ? 2*ring : ring) && ok; j++)
            {
                const QString name = g.value(j);
                QVector3D p;
                if(name.isEmpty() || !nb->RoRGeneratedNodePos(name, nodePos, p)) { ok = false; break; }
                PhysNode n;
                n.Name = name;
                n.P = n.P0 = p;
                n.Wheel = w;
                n.Friction = wd.friction;                          //RoR InitNode: node defaults of the wheel line
                const bool isRim = twoRings && j < ring;
                if(isRim) { n.Rim = true; n.M = mass/(4.0f*rays); n.MinMass = MinMassGlobal; }
                else
                {
                    n.Tyre = true;
                    if(w2) n.M = ((j % 2) == 0 ? 0.67f : 0.33f)*mass/(2.0f*rays);
                    else if(fb) n.M = mass/(4.0f*rays);
                    else n.M = mass/(2.0f*rays);
                    if(w2) n.Friction = 2.0f;                      //wh_width (1 after normalise) * WHEEL_FRICTION_COEF
                }
                node.insert(name, N.size());
                (isRim ? rim : tyre).append(N.size());
                N.append(n);
            }
            if(!ok || tyre.size() != ring) { Notes << QString("Wheel %1: ring nodes not found, wheel left out").arg(w + 1); continue; }
            Wheels++;
            WheelMass += mass;
            auto wb = [&](int a, int b, float k, float d, int part, bool deformable = false) -> int   //AddWheelBeam
            {
                const int i = addBeam(a, b, k, d, wd.deform, wd.brk, deformable ? 0 : 7);
                B[i].Part = part;
                B[i].Deformable = deformable;
                return i;
            };
            auto bounded = [&](int i, float shortb, float longb) { B[i].Bounded = true; B[i].Short = shortb; B[i].Long = longb; B[i].Type = 7; };
            auto virt = [&](int i) { B[i].Virtual = true; };
            auto R = [&](const QVector<int> &v, int k) { return v.at(((k % ring) + ring) % ring); };
            if(!twoRings)
            {
                //BuildWheelBeams
                const float maxExt = mw2 ? 0.15f : 0.0f;
                bool side1 = false;
                if(snode >= 0) side1 = (N.at(snode).P - N.at(a0).P).length() < (N.at(snode).P - N.at(a1).P).length();
                for(int i=0; i<rays; i++)
                {
                    const int o = R(tyre, 2*i), in = R(tyre, 2*i + 1), no = R(tyre, 2*i + 2), ni = R(tyre, 2*i + 3);
                    bounded(wb(a0, o, tyreK, tyreD, PartSpokes), 0.66f, maxExt);
                    bounded(wb(a1, in, tyreK, tyreD, PartSpokes), 0.66f, maxExt);
                    wb(a1, o, tyreK, tyreD, PartSpokes);
                    wb(a0, in, tyreK, tyreD, PartSpokes);
                    wb(o, in, rimK, rimD, PartTyres);
                    wb(o, no, rimK, rimD, PartTyres);
                    wb(in, ni, rimK, rimD, PartTyres);
                    wb(in, no, rimK, rimD, PartTyres);
                    if(snode >= 0) virt(wb(snode, side1 ? o : in, tyreK, tyreD, PartSpokes));
                }
            }
            else if(w2)
            {
                //ProcessWheel2: all beams BEAM_NORMAL
                bool side1 = false;
                if(snode >= 0) side1 = (N.at(snode).P - N.at(a0).P).length() < (N.at(snode).P - N.at(a1).P).length();
                for(int i=0; i<rays; i++)
                {
                    const int ro = R(rim, 2*i), ri = R(rim, 2*i + 1), rno = R(rim, 2*i + 2), rni = R(rim, 2*i + 3);
                    const int to = R(tyre, 2*i), ti = R(tyre, 2*i + 1), tno = R(tyre, 2*i + 2), tni = R(tyre, 2*i + 3);
                    for(const QPair<int,int> &e : QVector<QPair<int,int>>{{a0, ro}, {a1, ri}, {a1, ro}, {a0, ri}, {a0, ro}, {ro, ri}, {ro, rno}, {ri, rni}, {ro, rni}, {ri, rno}})
                        wb(e.first, e.second, rimK, rimD, PartSpokes, true);
                    if(snode >= 0) virt(wb(snode, side1 ? ro : ri, rimK, rimD, PartSpokes, true));
                    for(const QPair<int,int> &e : QVector<QPair<int,int>>{{to, tno}, {to, tni}, {ti, tno}, {ti, tni}, {to, ro}, {to, rno}, {ti, ri}, {ti, rni},
                                                                          {to, ri}, {to, rni}, {ti, ro}, {ti, rno}, {a0, to}, {a1, ti}})
                        wb(e.first, e.second, tyreK, tyreD, PartTyres, true);
                }
            }
            else
            {
                //ProcessFlexBodyWheel
                for(int i=0; i<rays; i++)
                {
                    const int ro = R(rim, 2*i), ri = R(rim, 2*i + 1), rno = R(rim, 2*i + 2), rni = R(rim, 2*i + 3);
                    for(const QPair<int,int> &e : QVector<QPair<int,int>>{{a0, ro}, {a1, ri}, {a1, ro}, {a0, ri}, {ro, ri}, {ro, rno}, {ri, rni}, {ri, rno}})
                        wb(e.first, e.second, rimK, rimD, PartSpokes);
                }
                int closest = -1;
                if(snode >= 0) closest = (N.at(snode).P - N.at(a0).P).length() < (N.at(snode).P - N.at(a1).P).length() ? a0 : a1;
                for(int i=0; i<rays; i++)
                {
                    const int rn = R(rim, 2*i), nrn = R(rim, 2*i + 1);
                    wb(rn, R(tyre, 2*i), tyreK/2.0f, tyreD, PartTyres);
                    wb(rn, R(tyre, 2*i - 1), tyreK/2.0f, tyreD, PartTyres);
                    wb(rn, R(tyre, 2*i - 2), tyreK/2.0f, tyreD, PartTyres);
                    wb(nrn, R(tyre, 2*i), tyreK/2.0f, tyreD, PartTyres);
                    wb(nrn, R(tyre, 2*i + 1), tyreK/2.0f, tyreD, PartTyres);
                    wb(nrn, R(tyre, 2*i - 1), tyreK/2.0f, tyreD, PartTyres);
                    wb(R(tyre, 2*i), R(tyre, 2*i + 1), wd.spring, wd.damp, PartTyres);          //tread: set_beam_defaults
                    wb(R(tyre, 2*i), R(tyre, 2*i + 2), wd.spring, wd.damp, PartTyres);
                    wb(R(tyre, 2*i + 1), R(tyre, 2*i + 3), wd.spring, wd.damp, PartTyres);
                    wb(R(tyre, 2*i + 1), R(tyre, 2*i + 2), wd.spring, wd.damp, PartTyres);
                    if(closest >= 0)
                    {
                        if(closest == a0) closest = R(tyre, 2*i); else closest = R(tyre, 2*i + 1);   //like RoR (the variable is reused)
                        virt(wb(snode, closest, tyreK, tyreD, PartSpokes));
                    }
                }
                const float rimR = Num(t, 1), tyreR = Num(t, 0);
                const float sb = tyreR > 0.0f ? 1.0f - (rimR/tyreR)*0.95f : 0.66f;
                for(int i=0; i<rays; i++)
                {
                    bounded(wb(a0, R(tyre, 2*i), tyreK/2.0f, tyreD, PartSpokes), sb, 0.0f);
                    bounded(wb(a1, R(tyre, 2*i + 1), tyreK/2.0f, tyreD, PartSpokes), sb, 0.0f);
                }
            }
        }

        for(const Pending &p : pending)
        {
            const QStringList &t = p.t;
            const int a = node.value(tn(t.at(0)), -1), b = node.value(tn(t.at(1)), -1);
            if(a < 0 || b < 0 || a == b) continue;
            const int first = B.size();
            if(p.section == "beams")
            {
                const QString opt = t.size() > 2 ? t.at(2) : QString();
                const int type = opt.contains('r') ? 1 : opt.contains('s') ? 2 : 0;
                const int i = addBeam(a, b, p.spring, p.damp, p.deform, p.brk, type);
                B[i].Plastic = p.plastic;
                B[i].Deformable = true;                                  //BEAM_NORMAL
                const QString key = N.at(a).Name < N.at(b).Name ? N.at(a).Name + "\n" + N.at(b).Name : N.at(b).Name + "\n" + N.at(a).Name;
                B[i].Editor = editorBeam.value(key, -1);
            }
            else if(p.section == "ropes")
            {
                addBeam(a, b, p.spring, p.damp, p.deform, p.brk, 1);   //BEAM_HYDRO + ROPE: no deformation
                N[b].FixedMass = 100.0f;                                 //RoR: rope end node 100 kg
            }
            else if(p.section == "hydros" || p.section == "commands" || p.section == "commands2" || p.section == "animators")
                addBeam(a, b, p.spring, p.damp, p.deform, p.brk, 6);
            else
            {
                //shocks: spring, damp, short, long, precomp; shocks2/3 see RoR Parser
                const int type = p.section == "shocks" ? 3 : p.section == "shocks2" ? 4 : 5;
                const int i = addBeam(a, b, p.spring, p.damp, p.deform, p.brk*4.0f, type);
                PhysBeam &pb = B[i];
                QString opt;
                float precomp = 1.0f;
                if(type == 3)
                {
                    pb.K = Num(t, 2); pb.D = Num(t, 3); pb.Short = Num(t, 4); pb.Long = Num(t, 5); precomp = Num(t, 6, 1);
                    opt = t.value(7);
                }
                else if(type == 4)
                {
                    for(int k=0; k<8; k++) pb.P[k] = Num(t, 2 + k);   //spring_in damp_in prog_s_in prog_d_in spring_out damp_out prog_s_out prog_d_out
                    pb.K = pb.P[0]; pb.D = pb.P[1]; pb.Short = Num(t, 10); pb.Long = Num(t, 11); precomp = Num(t, 12, 1);
                    opt = t.value(13);
                }
                else
                {
                    for(int k=0; k<10; k++) pb.P[k] = Num(t, 2 + k);  //spring_in damp_in slow_in split_in fast_in spring_out damp_out slow_out split_out fast_out
                    pb.K = pb.P[0]; pb.D = pb.P[1]; pb.Short = Num(t, 12); pb.Long = Num(t, 13); precomp = Num(t, 14, 1);
                    opt = t.value(15);
                }
                if(opt.contains('M') && type == 4 && pb.L0 > 0.0f)
                {
                    pb.Short = qMin(1.0f, (pb.L0 - pb.Short)/pb.L0);
                    pb.Long = qMax(0.0f, (pb.Long - pb.L0)/pb.L0);
                }
                else if(opt.contains('m') && pb.L0 > 0.0f) { pb.Short /= pb.L0; pb.Long /= pb.L0; }
                if(type == 4 && opt.contains('s')) pb.SoftBump = true;
                if(precomp <= 0.0f) precomp = 1.0f;
                pb.L = pb.L0*precomp;
                pb.BumpK = p.spring; pb.BumpD = p.damp;
                if(type == 4) { pb.K = pb.P[0]; pb.D = pb.P[1]; }
                PhysShock s;
                s.Beam = i;
                s.Kind = p.section;
                s.Name = QString("%1 %2 - %3").arg(p.section, t.at(0), t.at(1));
                pb.Shock = S.size();
                S.append(s);
            }
            for(int i=first; i<B.size(); i++)
            {
                const int ty = B.at(i).Type;
                B[i].Part = ty == 0 ? PartChassis : ty <= 2 ? PartRopes : ty <= 5 ? PartShocks : PartHydros;
            }
        }

        for(int c=0; c<cinecams.size(); c++)
        {
            const QStringList &t = cinecams.at(c);
            const float k = Num(t, 11, 8000.0f), d = Num(t, 12, 800.0f);
            for(int j=3; j<11; j++)
            {
                const int o = node.value(tn(t.at(j)), -1);
                if(o >= 0) B[addBeam(cinecamNode.at(c), o, k, d, cinecamDefaults.at(c).first, cinecamDefaults.at(c).second, 0)].Deformable = true;
            }
        }

        //fixes: immovable nodes (ActorSpawner::ProcessFixedNode)
        for(const QString &f : fixes) { const int i = node.value(f, -1); if(i >= 0) N[i].Fixed = true; }

        /* Masses like Actor::RecalculateNodeMasses */
        int masscount = 0;
        for(const PhysNode &n : N) if(!n.Tyre && n.Loaded && !n.Override) masscount++;
        for(PhysNode &n : N)
        {
            if(n.Tyre) continue;
            if(!n.Loaded) n.M = 0.0f;
            else if(!n.Override) n.M = masscount > 0 ? CargoMass/float(masscount) : 0.0f;
        }
        double len = 0.0;
        for(const PhysBeam &b : B)
        {
            if(b.Virtual) continue;
            if(!N.at(b.A).Tyre) len += b.L*0.5;
            if(!N.at(b.B).Tyre) len += b.L*0.5;
        }
        if(len > 0.0)
            for(const PhysBeam &b : B)
            {
                if(b.Virtual) continue;
                const float half = float(b.L*DryMass/len*0.5);
                if(!N.at(b.A).Tyre) N[b.A].M += half;
                if(!N.at(b.B).Tyre) N[b.B].M += half;
            }
        for(PhysNode &n : N) if(n.FixedMass >= 0.0f) n.M = n.FixedMass;                     //ropes, cinecams
        for(PhysNode &n : N)
        {
            const float mm = n.MinMass >= 0.0f ? n.MinMass : MinMassGlobal;
            if(!n.Tyre && n.M < mm) n.M = mm;
            n.M = qMax(n.M, 0.01f);
            TotalMass += n.M;
        }

        /* slidenodes (ActorSpawner::ProcessSlidenode, Parser::ParseSlidenodes):
           node, rail nodes, then options S spring, B break force, T tolerance,
           R attach rate, D attach distance, G rail group, C constraints */
        for(const QStringList &t : slidenodes)
        {
            PhysSlide sl;
            sl.Node = node.value(tn(t.at(0)), -1);
            QVector<int> railNodes;
            bool inRail = true, group = false, ok = sl.Node >= 0;
            for(int k=1; k<t.size(); k++)
            {
                const QString a = t.at(k);
                const QChar c = a.at(0).toUpper();
                const float v = a.mid(1).toFloat();
                if(c == 'S') { sl.K = qAbs(v); inRail = false; }
                else if(c == 'B') { sl.Break = qAbs(v); inRail = false; }
                else if(c == 'T') { sl.Threshold = sl.CurThreshold = qAbs(v); inRail = false; }
                else if(c == 'R') { sl.Rate = qAbs(v); inRail = false; }
                else if(c == 'G') { group = true; inRail = false; }
                else if(c == 'D' || c == 'C') inRail = false;
                else if(inRail)
                {
                    const int r = node.value(tn(a), -1);
                    if(r < 0) ok = false;
                    railNodes.append(r);
                }
            }
            if(group) { Notes << QString("Slidenode %1: rail groups are not simulated").arg(t.at(0)); continue; }
            if(!ok || railNodes.size() < 2) { Notes << QString("Slidenode %1: node not found, left out").arg(t.at(0)); continue; }
            for(int k=0; k+1<railNodes.size() && ok; k++)        //FindBeamInRig: any beam between the two nodes
            {
                int found = -1;
                for(int j=0; j<B.size() && found < 0; j++)
                    if((B.at(j).A == railNodes.at(k) && B.at(j).B == railNodes.at(k + 1)) || (B.at(j).B == railNodes.at(k) && B.at(j).A == railNodes.at(k + 1))) found = j;
                if(found < 0) ok = false; else sl.Rail.append(found);
            }
            if(!ok) { Notes << QString("Slidenode %1: no beam along the rail, left out").arg(t.at(0)); continue; }
            sl.Loop = railNodes.first() == railNodes.last();
            Slides.append(sl);
        }
        ResetSlides();

        /* The explicit step (like RoR) needs k*dt^2/m and d*dt/m small. RoR
           vehicles are built for that; the limits only catch extremes like the
           bump stop of a light wheel node (spring 9 MN/m, damping 12 kN s/m). */
        for(PhysBeam &b : B)
        {
            const float m1 = N.at(b.A).M, m2 = N.at(b.B).M;
            const float mu = m1*m2/qMax(1e-6f, m1 + m2);
            b.KMax = 3.9f*mu/(Dt*Dt);      //beyond this the step explodes (RoR would reset the actor)
            b.DMax = 1.9f*mu/Dt;
        }

        //start just above the ground
        float low = 1e30f;
        for(const PhysNode &n : N) if(n.Contact) low = qMin(low, QVector3D::dotProduct(n.P, Up));
        Ground = low - Gap;
        for(PhysShock &s : S) s.History.reserve(1000);
        Valid = true;
        return true;
    }

    /* Hold the vehicle (1) or one node (2) and lift it to LiftHeight */
    /* Height of the lowest node above the ground */
    float LowestAboveGround() const
    {
        float lo = 1e30f;
        for(const PhysNode &n : N) lo = qMin(lo, QVector3D::dotProduct(n.P, Up));
        return N.isEmpty() ? 0.0f : lo - Ground;
    }
    void Lift(int mode, int craneNode)
    {
        LiftMode = mode;
        CraneNode = craneNode;
        LiftNow = 0.0f;
        //up until the lowest point is at LiftHeight above the ground (at least 0.5 m/s, 10 m in about 5 s)
        LiftTarget = qMax(0.0f, LiftHeight - LowestAboveGround());
        LiftSpeed = qMax(0.5f, LiftTarget/5.0f);
        HoldBase.clear();
        if(mode == 1) for(const PhysNode &n : N) HoldBase.append(n.P);
        if(mode == 2 && craneNode >= 0 && craneNode < N.size()) HookBase = N.at(craneNode).P + Up*RopeLength;   //rope hangs straight down
        if(mode == 2 && (craneNode < 0 || craneNode >= N.size())) LiftMode = 0;
    }
    void Release()
    {
        if(!LiftMode) return;
        LiftMode = 0;
        ReleaseTime = Time;
        ResetResult();
    }
    void ResetResult()
    {
        MaxStress = 0.0f; MaxStressBeam = -1; DeformedCount = 0; BrokenCount = 0;
        SettledAt = -1.0; QuietSince = Time;
        for(PhysShock &s : S) { s.MaxRatio = s.Ratio; s.Bumps = 0; s.InBump = false; }
        for(PhysBeam &b : B) b.Deformed = false;
    }
    QVector3D HookPoint() const { return HookBase + Up*LiftNow; }

    /* Hand: grab a node with the mouse and pull it (spring to the mouse point) */
    float StressScale = 0.0f;           //stress colour: full at this part of the deform limit (RoR: 1, 0 = auto)
    /* Components for the display: state 0 normal, 1 grey, 2 off (the
       simulation always computes everything) */
    enum { PartChassis, PartTyres, PartSpokes, PartShocks, PartHydros, PartRopes, PartCount };
    int PartState[PartCount] = {0, 0, 0, 0, 0, 0};
    float PartColor[PartCount][3] = {{0.2f, 0.4f, 0.33f}, {0.15f, 0.16f, 0.18f}, {0.54f, 0.58f, 0.63f},
                                     {0.88f, 0.64f, 0.33f}, {0.79f, 0.51f, 0.18f}, {0.48f, 0.37f, 0.69f}};
    QHash<int, int> GroupState;         //node group -> state
    float GreyAlpha = 0.2f;
    bool StressChassisOnly = true, GreyNoPick = true;
    static QStringList PartNames()
    {
        return QStringList() << "Chassis (beams)" << "Wheels: tyres" << "Wheels: spokes / rim"
                             << "Shocks" << "Hydros / commands" << "Ropes / support";
    }
    int NodeState(int i) const
    {
        const PhysNode &n = N.at(i);
        int st = n.State;
        if(n.Tyre) st = qMax(st, PartState[PartTyres]);
        if(n.Group >= 0) st = qMax(st, GroupState.value(n.Group, 0));
        return st;
    }
    int BeamState(const PhysBeam &b) const
    {
        int st = qMax(PartState[b.Part], qMax(N.at(b.A).State, N.at(b.B).State));
        if(N.at(b.A).Group >= 0) st = qMax(st, GroupState.value(N.at(b.A).Group, 0));
        if(N.at(b.B).Group >= 0) st = qMax(st, GroupState.value(N.at(b.B).Group, 0));
        return st;
    }
    void ResetDisplay()
    {
        for(int &st : PartState) st = 0;
        GroupState.clear();
        for(PhysNode &n : N) n.State = 0;
    }

    bool HandMode = false;
    bool PickNode = false;              //next click in the 3D view chooses a node (crane)
    int GrabNode = -1;
    QVector3D GrabTarget;

    /* Drop from LiftHeight without lifting first: the vehicle is put up in
       the air at rest and falls */
    void DropFromHeight()
    {
        //the lowest point at LiftHeight above the ground, the vehicle at rest
        const QVector3D up = Up*(LiftHeight - LowestAboveGround());
        for(PhysNode &n : N) { n.P += up; n.V = QVector3D(); n.VAvg = QVector3D(); }
        LiftMode = 0;
        ReleaseTime = Time;
        ResetResult();
    }

    float MaxSpeed() const
    {
        float m = 0.0f;
        for(const PhysNode &n : N) m = qMax(m, n.V.lengthSquared());
        return std::sqrt(m);
    }
    /* Smoothed: the ground contact of RoR lets resting nodes jitter by a few cm/s */
    float MaxSpeedAvg() const
    {
        float m = 0.0f;
        for(const PhysNode &n : N) m = qMax(m, n.VAvg.lengthSquared());
        return std::sqrt(m);
    }
    /* Rest test: mass weighted RMS of the smoothed speeds, so a light part
       that swings freely in RoR too (a hanging hook, a slidenode without
       damping) does not keep the vehicle "moving" */
    float RestSpeed() const
    {
        double mv = 0.0, m = 0.0;
        for(const PhysNode &n : N) { mv += n.M*n.VAvg.lengthSquared(); m += n.M; }
        return m > 0.0 ? float(std::sqrt(mv/m)) : 0.0f;
    }

    /* One RoR step of Dt (Actor::CalcBeams, CalcShocks2/3, CalcNodes with
       primitiveCollision) */
    static float SegmentDistance(const QVector3D &a, const QVector3D &b, const QVector3D &p)
    {
        QVector3D d = b - a;
        const float len = d.length();
        if(len > 0.0f) d /= len;
        const float t = qMax(0.0f, qMin(QVector3D::dotProduct(p - a, d), len));
        return (a + d*t - p).length();
    }
    float SlideDistance(const PhysSlide &sl, int seg) const
    {
        const PhysBeam &b = B.at(sl.Rail.at(seg));
        return SegmentDistance(N.at(b.A).P, N.at(b.B).P, N.at(sl.Node).P);
    }
    void SlidePosition(PhysSlide &sl)                    //SlideNode::UpdatePosition
    {
        int best = sl.Seg;
        float bestD = SlideDistance(sl, best);
        const int segs = sl.Rail.size();
        const bool loop = sl.Loop && segs > 1;
        const int prev = sl.Seg > 0 ? sl.Seg - 1 : (loop ? segs - 1 : -1);
        const int next = sl.Seg + 1 < segs ? sl.Seg + 1 : (loop ? 0 : -1);
        if(prev >= 0 && SlideDistance(sl, prev) < bestD) { best = prev; bestD = SlideDistance(sl, prev); }
        if(next >= 0 && SlideDistance(sl, next) < bestD) best = next;
        sl.Seg = best;
        const PhysBeam &b = B.at(sl.Rail.at(best));
        QVector3D d = N.at(b.B).P - N.at(b.A).P;
        const float len = d.length();
        if(len > 0.0f) d /= len;
        const float t = qMax(0.0f, qMin(QVector3D::dotProduct(N.at(sl.Node).P - N.at(b.A).P, d), len));
        sl.Ideal = N.at(b.A).P + d*t;
        sl.Ratio = len > 0.0f ? t/len : 0.0f;
    }
    void ResetSlides()                                   //SlideNode::ResetPositions: closest segment
    {
        for(PhysSlide &sl : Slides)
        {
            int best = 0;
            for(int k=1; k<sl.Rail.size(); k++) if(SlideDistance(sl, k) < SlideDistance(sl, best)) best = k;
            sl.Seg = best;
            sl.Broken = false;
            sl.CurThreshold = sl.Threshold;
            SlidePosition(sl);
        }
    }

    void Step()
    {
        const int nn = N.size();
        for(int i=0; i<nn; i++)
        {
            PhysNode &n = N[i];
            const float speed = n.V.length();
            n.F = Up*(Gravity*n.M) - n.V*(0.05f*speed);                     //gravity + DEFAULT_DRAG (no turbulence)
            n.Load = 0.0f;
        }
        for(int i=0; i<B.size(); i++)
        {
            PhysBeam &b = B[i];
            if(b.Broken) continue;
            PhysNode &p1 = N[b.A];
            PhysNode &p2 = N[b.B];
            const QVector3D dis = p1.P - p2.P;
            const float dislen = qMax(1e-6f, dis.length());
            const float inv = 1.0f/dislen;
            const float diff = dislen - b.L;
            const float v = QVector3D::dotProduct(p1.V - p2.V, dis)*inv;      //lengthening speed
            float k = b.K, d = b.D;
            switch(b.Type)
            {
            case 1: if(diff < 0.0f) { k = 0.0f; d *= 0.1f; } break;                  //ROPE
            case 2: if(diff > 0.0f) { k = 0.0f; d *= 0.1f; } break;                  //SUPPORTBEAM
            case 3: case 7:
                if(b.Type == 3 || b.Bounded)                                          //SHOCK1
                {
                    float interp = 0.0f;
                    if(diff > b.Long*b.L) interp = diff - b.Long*b.L;
                    else if(diff < -b.Short*b.L) interp = -diff - b.Short*b.L;
                    if(interp != 0.0f)
                    {
                        const float tk = b.Type == 3 ? b.BumpK : 9000000.0f, td = b.Type == 3 ? b.BumpD : 12000.0f;
                        k += (tk - k)*interp;
                        d += (td - d)*interp;
                    }
                }
                break;
            case 4:                                                                    //SHOCK2 (Actor::CalcShocks2)
            {
                const float L = b.L;
                auto prog = [&](bool out)
                {
                    float f = 1.0f;
                    const float bound = out ? b.Long : b.Short;
                    if(bound != 0.0f) { f = diff/(bound*L); f = qMin(f*f, 1.0f); }
                    if(out) { k = b.P[4]; d = b.P[5]; k += b.P[6]*k*f; d += b.P[7]*d*f; }
                    else { k = b.P[0]; d = b.P[1]; k += b.P[2]*k*f; d += b.P[3]*d*f; }
                };
                prog(v > 0.0f);
                if(b.SoftBump)
                {
                    const float lep = L*0.8f, longPre = b.Long*lep, shortPre = -b.Short*lep;
                    if(diff > longPre)
                    {
                        prog(true);
                        float f = 1.0f;
                        if(b.Long != 0.0f) { f = ((diff - longPre)*5.0f)/(b.Long*L); f = qMin(f*f, 1.0f); }
                        k += (k + 100.0f)*b.P[6]*f; d += (d + 100.0f)*b.P[7]*f;
                        if(v < 0.0f) { k = b.P[0]; d = b.P[1]; }
                    }
                    else if(diff < shortPre)
                    {
                        prog(false);
                        float f = 1.0f;
                        if(b.Short != 0.0f) { f = ((diff - shortPre)*5.0f)/(b.Short*L); f = qMin(f*f, 1.0f); }
                        k += (k + 100.0f)*b.P[6]*f; d += (d + 100.0f)*b.P[7]*f;
                        if(v > 0.0f) { k = b.P[4]; d = b.P[5]; }
                    }
                    if(diff > b.Long*L || diff < -b.Short*L) { k = qMax(k, b.BumpK); d = qMax(d, b.BumpD); }
                }
                else if(diff > b.Long*L || diff < -b.Short*L) { k = b.BumpK; d = b.BumpD; }
                break;
            }
            case 5:                                                                    //SHOCK3 (Actor::CalcShocks3)
            {
                const float L = b.L;
                if(diff > b.Long*L) { const float r = diff - b.Long*L; k += (b.BumpK - k)*r; d += (b.BumpD - d)*r; }
                else if(diff < -b.Short*L) { const float r = -diff - b.Short*L; k += (b.BumpK - k)*r; d += (b.BumpD - d)*r; }
                else if(v > 0.0f)
                {
                    const float vv = qBound(0.15f, qAbs(v), 20.0f);
                    k = b.P[5];
                    d = (b.P[6]*b.P[7]*qMin(vv, b.P[8]) + b.P[6]*b.P[9]*qMax(0.0f, vv - b.P[8]))/vv;
                }
                else if(v < 0.0f)
                {
                    const float vv = qBound(0.15f, qAbs(v), 20.0f);
                    k = b.P[0];
                    d = (b.P[1]*b.P[2]*qMin(vv, b.P[3]) + b.P[1]*b.P[4]*qMax(0.0f, vv - b.P[3]))/vv;
                }
                break;
            }
            default: break;
            }
            k = qMin(k, b.KMax);
            d = qMin(d, b.DMax);
            float slen = -k*diff - d*v;                                                //> 0: compression
            float len = qAbs(slen);
            //deformation (BEAM_NORMAL, not SHOCK1) and breaking, like Actor::CalcBeams
            if(len > qMin(qMin(b.MaxPos, -b.MaxNeg), b.Strength))
            {
                if(b.Deformable && !(b.Type == 7 && b.Bounded) && b.Type != 3 && k != 0.0f)
                {
                    if(slen > b.MaxPos && diff < 0.0f)
                    {
                        const float yield = b.MaxPos/k;
                        const float deform = diff + yield*(1.0f - b.Plastic);
                        const float Lold = b.L;
                        b.L = qMax(0.001f, b.L + deform);
                        slen = slen - (slen - b.MaxPos)*0.5f;
                        len = slen;
                        if(b.L > 0.0f && Lold > b.L) b.MaxPos *= Lold/b.L;
                        if(!b.Deformed) { b.Deformed = true; DeformedCount++; }
                    }
                    else if(slen < b.MaxNeg && diff > 0.0f)
                    {
                        const float yield = b.MaxNeg/k;
                        const float deform = diff + yield*(1.0f - b.Plastic);
                        const float Lold = b.L;
                        b.L += deform;
                        slen = slen - (slen - b.MaxNeg)*0.5f;
                        len = -slen;
                        if(Lold > 0.0f && b.L > Lold) b.MaxNeg *= b.L/Lold;
                        b.Strength -= deform*k;
                        if(!b.Deformed) { b.Deformed = true; DeformedCount++; }
                    }
                }
                if(len > b.Strength) { b.Broken = true; BrokenCount++; b.Force = 0.0f; continue; }
            }
            b.Force = slen;
            b.Stress = b.Strength > 0.0f ? slen/b.Strength : 0.0f;
            if(qAbs(b.Stress) > MaxStress && b.Type != 7) { MaxStress = qAbs(b.Stress); MaxStressBeam = i; }
            const QVector3D f = dis*(slen*inv);
            p1.F += f;
            p2.F -= f;
            p1.Load += len;
            p2.Load += len;
        }

        //slidenodes after the beams, like Actor::updateSlideNodeForces
        for(PhysSlide &sl : Slides)
        {
            SlidePosition(sl);
            const PhysBeam &rb = B.at(sl.Rail.at(sl.Seg));
            if(rb.Broken || sl.Broken) continue;
            if(sl.CurThreshold > sl.Threshold) sl.CurThreshold -= sl.Rate*Dt;
            QVector3D dir = sl.Ideal - N.at(sl.Node).P;
            const float dist = dir.length();
            if(dist < 1e-9f) continue;
            dir /= dist;
            const QVector3D perp = dir*(-sl.K*qMax(0.0f, dist - sl.CurThreshold));
            if(perp.length() > sl.Break) sl.Broken = true;
            N[sl.Node].F -= perp;
            N[rb.A].F += perp*(1.0f - sl.Ratio);
            N[rb.B].F += perp*sl.Ratio;
        }

        //lifting
        if(LiftMode)
        {
            //crane: the vehicle tilts first, so the hook goes on until the lowest point hangs at the height
            if(LiftMode == 2 && (++LiftCheck % 100) == 0)
            {
                const float missing = LiftHeight - LowestAboveGround();
                if(missing > 0.005f && LiftNow >= LiftTarget - 0.001f) LiftTarget = qMin(LiftNow + missing, 100.0f);
            }
            LiftNow = qMin(LiftTarget, LiftNow + LiftSpeed*Dt);
            if(LiftMode == 1)
                for(int i=0; i<nn && i<HoldBase.size(); i++)
                {
                    PhysNode &n = N[i];
                    const QVector3D target = HoldBase.at(i) + Up*LiftNow;
                    n.F += (target - n.P)*(n.M*2000.0f) - n.V*(n.M*90.0f);
                }
            else if(CraneNode >= 0)
            {
                PhysNode &n = N[CraneNode];
                const QVector3D r = HookPoint() - n.P;
                const float len = r.length();
                if(len > 1e-6f)
                {
                    const QVector3D dir = r/len;
                    //damping about half critical, and never more than the explicit step can take
                    const float c = qMin(std::sqrt(RopeK*n.M), 0.4f*n.M/Dt);
                    float f = RopeK*(len - RopeLength) - c*QVector3D::dotProduct(n.V, -dir);
                    if(f > 0.0f) n.F += dir*f;                                   //a rope only pulls
                }
            }
        }

        //hand: spring from the grabbed node to the mouse point
        if(GrabNode >= 0 && GrabNode < nn)
        {
            PhysNode &n = N[GrabNode];
            const float k = qMin(500000.0f, 0.3f*n.M/(Dt*Dt));
            const float c = qMin(std::sqrt(k*n.M), 0.4f*n.M/Dt);
            n.F += (GrabTarget - n.P)*k - n.V*c;
        }

        //ground: RoR::primitiveCollision (flat, solid), then the integration of CalcNodes
        for(int i=0; i<nn; i++)
        {
            PhysNode &n = N[i];
            n.Ground = 0.0f;
            const float penetration = Ground - QVector3D::dotProduct(n.P, Up);
            if(n.Contact && penetration >= 0.0f)
            {
                const float Vn = QVector3D::dotProduct(n.V, Up);
                const float Fn = QVector3D::dotProduct(n.F, Up);
                float Freaction = -Fn;                                                //steady force
                if(Vn < 0.0f) Freaction -= (0.8f*Vn + 0.2f*(-penetration)/Dt)*n.M/Dt; //impact
                if(Freaction > 0.0f)
                {
                    const QVector3D slipf = n.F - Up*Fn;
                    QVector3D slip = n.V - Up*Vn;
                    const float slipv = slip.length();
                    if(slipv > 1e-9f) slip /= slipv;
                    const float G = Freaction*GmStrength*n.Friction;
                    const float msG = GmMs*G;
                    if(slipv < GmVa && G > 0.0f && slipf.lengthSquared() <= msG*msG)
                    {
                        const float ff = -msG*(1.0f - std::exp(-slipv/GmVa));          //static friction, smoothed
                        n.F += Up*Freaction + slip*ff - slipf;
                    }
                    else
                    {
                        const float g = GmMc + (GmMs - GmMc)*std::exp(-std::pow(slipv/GmVs, GmAlpha));  //Stribeck
                        const float ff = -(g + qMin(GmT2*slipv, 5.0f))*G;
                        n.F += Up*Freaction + slip*ff;
                    }
                    n.Ground = Freaction;
                }
            }
            if(n.Fixed) n.V = QVector3D();                                          //fixes: immovable
            else
            {
                n.V += n.F*(Dt/n.M);
                n.P += n.V*Dt;
            }
            n.GroundAvg += (n.Ground - n.GroundAvg)*0.005f;
            n.VAvg += (n.V - n.VAvg)*0.02f;
        }

        //shocks: travel, bump stops, history
        for(PhysShock &s : S)
        {
            const PhysBeam &b = B.at(s.Beam);
            const float len = (N.at(b.A).P - N.at(b.B).P).length();
            const float comp = b.L - len;
            s.Ratio = comp >= 0.0f ? (b.Short > 0.0f ? comp/(b.Short*b.L) : 0.0f) : (b.Long > 0.0f ? comp/(b.Long*b.L) : 0.0f);
            s.MaxRatio = qMax(s.MaxRatio, s.Ratio);
            const bool bump = s.Ratio >= 1.0f;
            if(bump && !s.InBump) s.Bumps++;
            s.InBump = bump;
        }
        Time += Dt;
        if(++HistoryStep >= 20)
        {
            HistoryStep = 0;
            for(PhysShock &s : S)
            {
                s.History.append(s.Ratio);
                if(s.History.size() > 1200) s.History.remove(0, 200);
            }
        }
    }

    /* Run steps; returns true when the vehicle has come to rest */
    bool Run(int steps, float quietSpeed = 0.001f)
    {
        for(int i=0; i<steps; i++)
        {
            Step();
            if(i % 20 == 19)
            {
                const float v = MaxSpeed();
                if(!std::isfinite(v) || v > 500.0f) { Unstable = true; return true; }
                if(RestSpeed() > quietSpeed || LiftMode || GrabNode >= 0) QuietSince = Time;
                else if(Time - QuietSince > 0.25 && SettledAt < 0.0) SettledAt = Time;
            }
        }
        return SettledAt >= 0.0;
    }


    /* Ground clearance: lowest body node over the lowest tyre point
       (start = the editor geometry, now = the simulation) */
    void Clearance(float &start, float &now) const
    {
        QSet<int> axle;
        for(const PhysBeam &b : B) if(b.Type == 7) { if(!N.at(b.A).Tyre) axle.insert(b.A); if(!N.at(b.B).Tyre) axle.insert(b.B); }
        float body0 = 1e30f, tyre0 = 1e30f, body = 1e30f, tyre = 1e30f;
        for(int i=0; i<N.size(); i++)
        {
            const float h0 = QVector3D::dotProduct(N.at(i).P0, Up), h = QVector3D::dotProduct(N.at(i).P, Up);
            if(N.at(i).Tyre) { tyre0 = qMin(tyre0, h0); tyre = qMin(tyre, h); }
            else if(!axle.contains(i) && N.at(i).Contact) { body0 = qMin(body0, h0); body = qMin(body, h); }
        }
        if(tyre0 > 1e29f) tyre0 = Ground + Gap;
        start = body0 < 1e29f ? body0 - tyre0 : 0.0f;
        now = body < 1e29f ? body - (tyre < 1e29f ? tyre : Ground) : 0.0f;
    }

    QVector3D CenterOfMass() const
    {
        QVector3D c;
        float m = 0.0f;
        for(const PhysNode &n : N) { c += n.P*n.M; m += n.M; }
        return m > 0.0f ? c/m : c;
    }

    /* Load of each wheel on the ground in kg */
    QVector<float> WheelLoads(int wheels) const
    {
        QVector<float> l(wheels, 0.0f);
        for(const PhysNode &n : N) if(n.Wheel >= 0 && n.Wheel < wheels) l[n.Wheel] += n.GroundAvg/(-Gravity);
        return l;
    }
};
