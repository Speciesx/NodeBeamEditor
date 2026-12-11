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
#include <cmath>

struct PhysNode
{
    QVector3D P, V, F, P0;     //position, velocity, force, start position
    float M = 1.0f;
    bool Tyre = false, Loaded = false, Override = false, Contact = true;
    float MinMass = 50.0f;
    int Editor = -1;           //index in NodeBeam::Nodes, -1 = generated
    int Wheel = -1;            //wheel of a tyre node
    int Group = -1;            //node group of the editor (NodeBeam::NodeGroups)
    int State = 0;             //display override: 0 normal, 1 grey, 2 off
    QString Name;
    float Load = 0.0f;         //sum of the beam forces at the node (N)
    float Ground = 0.0f;       //ground reaction (N)
};

struct PhysBeam
{
    int A = 0, B = 0;
    float K = 9000000.0f, D = 12000.0f;
    float L = 1.0f, L0 = 1.0f;          //rest length, geometric start length
    float MaxPos = 400000.0f, MaxNeg = -400000.0f, Strength = 1000000.0f, Plastic = 0.0f;
    float Short = 0.0f, Long = 0.0f;
    int Type = 0;                       //0 beam, 1 rope, 2 support, 3 shock, 4 shock2, 5 shock3, 6 hydro/command, 7 wheel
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

struct RoRPhysicsSim
{
    QVector<PhysNode> N;
    QVector<PhysBeam> B;
    QVector<PhysShock> S;
    QVector3D Up = QVector3D(0, 0, 1), Long = QVector3D(0, 1, 0);
    float Gravity = -9.81f, Ground = 0.0f, Gap = 0.05f;
    float MuStatic = 1.0f, MuKinetic = 0.8f;
    double Time = 0.0;
    float Dt = 0.0005f;
    bool Valid = false;
    QString Error;
    QStringList Notes;
    float DryMass = 0.0f, CargoMass = 0.0f, WheelMass = 0.0f, TotalMass = 0.0f, MinMassGlobal = 50.0f;
    int Wheels = 0;

    //view switches (set by the Physics tab)
    bool Shown = false, ShowTravel = true, ShowStress = true, ShowLoad = false, ShowGhost = false, ShowForces = false, ShowGraph = true;
    QString Status;

    //lifting: 0 none, 1 whole vehicle, 2 crane at one node
    int LiftMode = 0, CraneNode = -1;
    float LiftHeight = 0.5f, LiftNow = 0.0f, RopeK = 500000.0f, RopeLength = 0.5f;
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
    bool Build(const NodeBeam *nb, const QString &text)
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
        const QRegularExpression keyword("^[A-Za-z_][A-Za-z0-9_]*$");
        const QRegularExpression sep("[,\\s]+");
        QHash<QString, int> node;
        //defaults (RoR: DEFAULT_SPRING, DEFAULT_DAMP, BEAM_DEFORM, BEAM_BREAK)
        float bSpring = 9000000.0f, bDamp = 12000.0f, bDeform = 400000.0f, bBreak = 1000000.0f, bPlastic = 0.0f;
        float sSpring = 1.0f, sDamp = 1.0f, sDeform = 1.0f, sBreak = 1.0f;
        bool advanced = false;
        float nodeLoad = -1.0f;
        QString nodeOptions;
        QString section;
        bool skip = false;
        struct Pending { QStringList t; QString section; float spring, damp, deform, brk, plastic; };
        QVector<Pending> pending;     //connections, built after all nodes are known

        for(QString line : lines)
        {
            line = line.trimmed();
            if(skip) { if(line == "end_description" || line == "end_comment") skip = false; continue; }
            if(line.isEmpty() || line.startsWith(';') || line.startsWith("//")) continue;
            const int c = line.indexOf(';');
            if(c > 0) line = line.left(c).trimmed();
            if(line == "description" || line == "comment") { skip = true; continue; }
            if(keyword.match(line).hasMatch())
            {
                section = line;
                if(line == "enable_advanced_deformation") advanced = true;
                continue;
            }
            QStringList t = line.split(sep, Qt::SkipEmptyParts);
            if(t.isEmpty()) continue;
            const QString first = t.first();
            if(first == "set_beam_defaults")
            {
                const float s = Num(t, 1, -1), d = Num(t, 2, -1), df = Num(t, 3, -1), br = Num(t, 4, -1);
                bSpring = s < 0 ? 9000000.0f : s;
                bDamp = d < 0 ? 12000.0f : d;
                bDeform = df < 0 ? 400000.0f : df;
                if(!advanced && bDeform < 400000.0f) bDeform = 400000.0f;
                bBreak = br < 0 ? 1000000.0f : br;
                bPlastic = qMax(0.0f, Num(t, 7, 0.0f));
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
                nodeOptions = t.size() > 5 ? t.at(5) : QString();
                continue;
            }
            if(section == "globals")
            {
                DryMass = Num(t, 0); CargoMass = Num(t, 1);
                continue;
            }
            if(section == "minimass") { MinMassGlobal = Num(t, 0, 50.0f); continue; }
            if(section == "nodes" || section == "nodes2")
            {
                if(t.size() < 4) continue;
                PhysNode n;
                n.Name = t.at(0);
                n.P = n.P0 = fromFile(QVector3D(Num(t, 1), Num(t, 2), Num(t, 3)));
                n.Editor = editorNode.value(n.Name, -1);
                if(n.Editor >= 0) n.Group = nb->Nodes.at(n.Editor).GroupID;
                n.MinMass = MinMassGlobal;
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
            static const QSet<QString> links = { "beams", "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2", "ropes" };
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
        for(const Pending &p : pending)
        {
            const QStringList &t = p.t;
            const int a = node.value(t.at(0), -1), b = node.value(t.at(1), -1);
            if(a < 0 || b < 0 || a == b) continue;
            const int first = B.size();
            if(p.section == "beams")
            {
                const QString opt = t.size() > 2 ? t.at(2) : QString();
                const int type = opt.contains('r') ? 1 : opt.contains('s') ? 2 : 0;
                const int i = addBeam(a, b, p.spring, p.damp, p.deform, p.brk, type);
                B[i].Plastic = p.plastic;
                const QString key = N.at(a).Name < N.at(b).Name ? N.at(a).Name + "\n" + N.at(b).Name : N.at(b).Name + "\n" + N.at(a).Name;
                B[i].Editor = editorBeam.value(key, -1);
            }
            else if(p.section == "ropes")
                addBeam(a, b, p.spring, p.damp, p.deform, p.brk, 1);
            else if(p.section == "hydros" || p.section == "commands" || p.section == "commands2")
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
                if(opt.contains('m') && pb.L0 > 0.0f) { pb.Short /= pb.L0; pb.Long /= pb.L0; }
                if(precomp <= 0.0f) precomp = 1.0f;
                pb.L = pb.L0*precomp;
                pb.BumpK = p.spring; pb.BumpD = p.damp;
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

        //wheels: the generated ring nodes (positions like RoR) and the tyre beams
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
        for(int w=0; w<nb->RoRExtra.Wheels.size(); w++)
        {
            const RoRWheel &wh = nb->RoRExtra.Wheels.at(w);
            int a0 = node.value(wh.Node1, -1), a1 = node.value(wh.Node2, -1);
            if(a0 < 0 || a1 < 0 || wh.Rays <= 0 || wh.Line < 0) continue;
            //the line of the wheel: mass and tyre spring/damping
            QString wl;
            {
                const QStringList work = nb->RoRExtra.Info.WorkText.split('\n');
                if(wh.Line < work.size()) wl = work.at(wh.Line).section(';', 0, 0).trimmed();
            }
            const QStringList t = wl.split(sep, Qt::SkipEmptyParts);
            float mass = 0, k = 0, d = 0;
            if(wh.Kind == "wheels") { mass = Num(t, 9); k = Num(t, 10); d = Num(t, 11); }
            else if(wh.Kind == "wheels2") { mass = Num(t, 10); k = Num(t, 13); d = Num(t, 14); }
            else { mass = Num(t, 10); k = Num(t, 11); d = Num(t, 12); }   //meshwheels(2), flexbodywheels
            if(k <= 0) k = 800000.0f;
            const int rays = wh.Rays, ring = 2*rays;
            const QHash<int, QString> &g = generated.value(w);
            const int base = g.size() >= 2*ring ? ring : 0;            //wheels2/flexbodywheels: the tyre ring follows the rim ring
            //axis node order like RoR: outer ring at the node with the smaller file z
            if(toFile(N.at(a0).P).z() > toFile(N.at(a1).P).z()) qSwap(a0, a1);
            QVector<int> ringNodes;
            for(int j=0; j<ring; j++)
            {
                const QString name = g.value(base + j);
                QVector3D p;
                if(name.isEmpty() || !nb->RoRGeneratedNodePos(name, nodePos, p)) { ringNodes.clear(); break; }
                PhysNode n;
                n.Name = name;
                n.P = n.P0 = p;
                n.Tyre = true;
                n.Wheel = w;
                n.M = qMax(0.01f, mass/float(ring));
                node.insert(name, N.size());
                ringNodes.append(N.size());
                N.append(n);
            }
            if(ringNodes.size() != ring) { Notes << QString("Wheel %1: ring nodes not found, wheel left out").arg(w + 1); continue; }
            Wheels++;
            WheelMass += mass;
            for(int i=0; i<rays; i++)
            {
                const int o = ringNodes.at(2*i), in = ringNodes.at(2*i + 1);
                const int no = ringNodes.at((2*(i + 1)) % ring), ni = ringNodes.at((2*(i + 1) + 1) % ring);
                int s1 = addBeam(a0, o, k, d, bDeform, bBreak, 7); B[s1].Bounded = true; B[s1].Short = 0.66f;
                int s2 = addBeam(a1, in, k, d, bDeform, bBreak, 7); B[s2].Bounded = true; B[s2].Short = 0.66f;
                B[addBeam(a1, o, k, d, bDeform, bBreak, 7)].Part = PartSpokes;
                B[addBeam(a0, in, k, d, bDeform, bBreak, 7)].Part = PartSpokes;
                B[s1].Part = B[s2].Part = PartSpokes;
                B[addBeam(o, in, k, d, bDeform, bBreak, 7)].Part = PartTyres;
                B[addBeam(o, no, k, d, bDeform, bBreak, 7)].Part = PartTyres;
                B[addBeam(in, ni, k, d, bDeform, bBreak, 7)].Part = PartTyres;
                B[addBeam(in, no, k, d, bDeform, bBreak, 7)].Part = PartTyres;
            }
        }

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
        for(PhysNode &n : N)
        {
            if(!n.Tyre && n.M < MinMassGlobal) n.M = MinMassGlobal;
            n.M = qMax(n.M, 0.01f);
            TotalMass += n.M;
        }

        /* The explicit step (like RoR) needs k*dt^2/m and d*dt/m small. RoR
           vehicles are built for that; the limits only catch extremes like the
           bump stop of a light wheel node (spring 9 MN/m, damping 12 kN s/m). */
        for(PhysBeam &b : B)
        {
            const float m1 = N.at(b.A).M, m2 = N.at(b.B).M;
            const float mu = m1*m2/qMax(1e-6f, m1 + m2);
            b.KMax = 3.0f*mu/(Dt*Dt);
            b.DMax = 0.9f*mu/Dt;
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
    void Lift(int mode, int craneNode)
    {
        LiftMode = mode;
        CraneNode = craneNode;
        LiftNow = 0.0f;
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
        for(PhysNode &n : N) { n.P += Up*LiftHeight; n.V = QVector3D(); }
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

    /* One RoR step of Dt */
    void Step()
    {
        const int nn = N.size();
        for(int i=0; i<nn; i++)
        {
            PhysNode &n = N[i];
            n.F = Up*(Gravity*n.M);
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
            const float vrel = QVector3D::dotProduct(p1.V - p2.V, dis)*inv;   //lengthening speed
            float k = b.K, d = b.D;
            switch(b.Type)
            {
            case 1: if(diff < 0.0f) { k = 0.0f; d *= 0.1f; } break;          //rope
            case 2: if(diff > 0.0f) { k = 0.0f; d *= 0.1f; } break;          //support
            case 3: case 7:
                if(b.Type == 3 || b.Bounded)
                {
                    float over = 0.0f;                                           //SHOCK1: hard bump stop
                    if(diff > b.Long*b.L) over = diff - b.Long*b.L;               //wheel spokes: long bound 0 like RoR
                    else if(diff < -b.Short*b.L) over = -diff - b.Short*b.L;
                    if(over != 0.0f)
                    {
                        const float tk = b.Type == 3 ? b.BumpK : 9000000.0f, td = b.Type == 3 ? b.BumpD : 12000.0f;
                        k += (tk - k)*qMin(1.0f, over);
                        d += (td - d)*qMin(1.0f, over);
                    }
                }
                break;
            case 4:
            {
                //shocks2: progressive spring and damping, hard stop beyond the bounds
                if(diff > 0.0f)
                {
                    k = b.P[4]; d = b.P[5];
                    float f = b.Long != 0.0f ? diff/(b.Long*b.L) : 1.0f;
                    f = qMin(f*f, 1.0f);
                    k += b.P[6]*k*f; d += b.P[7]*d*f;
                }
                else
                {
                    k = b.P[0]; d = b.P[1];
                    float f = b.Short != 0.0f ? diff/(b.Short*b.L) : 1.0f;
                    f = qMin(f*f, 1.0f);
                    k += b.P[2]*k*f; d += b.P[3]*d*f;
                }
                if(diff > b.Long*b.L || diff < -b.Short*b.L) { k = b.BumpK; d = b.BumpD; }
                break;
            }
            case 5:
            {
                //shocks3: spring in/out, slow/fast damping split by speed
                if(diff > 0.0f) { k = b.P[5]; d = qAbs(vrel) < b.P[8] ? b.P[7] : b.P[9]; if(d <= 0.0f) d = b.P[6]; }
                else { k = b.P[0]; d = qAbs(vrel) < b.P[3] ? b.P[2] : b.P[4]; if(d <= 0.0f) d = b.P[1]; }
                if(diff > b.Long*b.L || diff < -b.Short*b.L) { k = b.BumpK; d = b.BumpD; }
                break;
            }
            default: break;
            }
            k = qMin(k, b.KMax);
            d = qMin(d, b.DMax);
            float slen = -k*diff - d*vrel;                                       //> 0: compression
            //plastic deformation and breaking (normal beams, like Actor::CalcBeams)
            if(b.Type <= 2)
            {
                if(slen > b.MaxPos && diff < 0.0f)
                {
                    const float yield = b.MaxPos/qMax(1.0f, k);
                    const float deform = diff + yield*(1.0f - b.Plastic);
                    const float Lold = b.L;
                    b.L = qMax(0.001f, b.L + deform);
                    slen = slen - (slen - b.MaxPos)*0.5f;
                    if(b.L > 0.0f && Lold > b.L) b.MaxPos *= Lold/b.L;
                    if(!b.Deformed) { b.Deformed = true; DeformedCount++; }
                }
                else if(slen < b.MaxNeg && diff > 0.0f)
                {
                    const float yield = b.MaxNeg/qMax(1.0f, k);
                    const float deform = diff + yield*(1.0f - b.Plastic);
                    const float Lold = b.L;
                    b.L += deform;
                    slen = slen - (slen - b.MaxNeg)*0.5f;
                    if(Lold > 0.0f && b.L > Lold) b.MaxNeg *= b.L/Lold;
                    if(!b.Deformed) { b.Deformed = true; DeformedCount++; }
                }
                if(qAbs(slen) > b.Strength) { b.Broken = true; BrokenCount++; continue; }
            }
            b.Force = slen;
            b.Stress = b.Strength > 0.0f ? slen/b.Strength : 0.0f;
            if(qAbs(b.Stress) > MaxStress && b.Type != 7) { MaxStress = qAbs(b.Stress); MaxStressBeam = i; }
            const QVector3D f = dis*(slen*inv);
            p1.F += f;
            p2.F -= f;
            const float af = qAbs(slen);
            p1.Load += af;
            p2.Load += af;
        }

        //lifting
        if(LiftMode)
        {
            LiftNow = qMin(LiftHeight, LiftNow + 0.5f*Dt);                       //0.5 m/s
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

        //ground contact with Coulomb friction, then integration
        for(int i=0; i<nn; i++)
        {
            PhysNode &n = N[i];
            n.Ground = 0.0f;
            const float h = QVector3D::dotProduct(n.P, Up) - Ground;
            if(n.Contact && h < 0.0001f)                                        //0.1 mm skin: resting nodes stay in contact
            {
                if(h < 0.0f) n.P -= Up*h;
                const float vn = QVector3D::dotProduct(n.V, Up);
                if(vn < 0.0f) n.V -= Up*vn;
                const float fn = QVector3D::dotProduct(n.F, Up);
                const float press = qMax(0.0f, -fn) + (vn < 0.0f ? -vn*n.M/Dt : 0.0f);
                n.Ground = press;
                if(fn < 0.0f) n.F -= Up*fn;
                const QVector3D vt = n.V - Up*QVector3D::dotProduct(n.V, Up);
                const QVector3D ft = n.F - Up*QVector3D::dotProduct(n.F, Up);
                const float vtl = vt.length();
                if(vtl < 0.01f && ft.length() <= MuStatic*press)
                {
                    n.F -= ft;
                    n.V -= vt;
                }
                else if(vtl > 1e-6f)
                {
                    float fr = MuKinetic*press;
                    const float stop = vtl*n.M/Dt;                               //never push it backwards
                    if(fr > stop) fr = stop;
                    n.F -= vt*(fr/vtl);
                }
            }
            n.V += n.F*(Dt/n.M);
            n.P += n.V*Dt;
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
                if(v > quietSpeed || LiftMode) QuietSince = Time;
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
        for(const PhysNode &n : N) if(n.Wheel >= 0 && n.Wheel < wheels) l[n.Wheel] += n.Ground/(-Gravity);
        return l;
    }
};
