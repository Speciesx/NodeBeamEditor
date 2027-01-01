#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QObject>
#include <QVector3D>
#include <QVector4D>
#include <QColor>
#include <QPointF>
#include <QImage>
#include <QHash>
#include <functional>

/**Node Beam Editor **/


struct Node
{
    int GlobalID = 0;
    QString NodeName;
    float locX = 0;
    float locY = 0;
    float locZ = 0;
    QString Properties;

    //The number of group in which this node belongs to
    int GroupID = 0;

    //Rigs of Rods nodes type, 0 = nodes, 1 = nodes2;
    bool RoRNodeType = false;

    //for color picking feature values between 0-255
    int green = 0;
    int blue = 0;

    //Totally unique ID, should be only calculated at node creation
    float UID = 0;
    void CalcUID();
    void clear();
};

struct NodeGroup
{
    int NodeGroupID = 0;
    int NodeAmount = 0;
    QString NodeGroupName;
    QString nameprefix;
    //Node defaults can be added later
    bool draw = false;
};

struct Beam
{
    int Node1GlobalID = 0;
    QString Node1Name;
    int Node2GlobalID = 0;
    QString Node2Name;
    QString Properties;
    int BeamGroupID = 0;
    bool draw = false;
    int RoRBlock = -1;      //set_beam_defaults block for AddBeamT (-1: the one for new beams)
    int RoRDetacher = 0;    //detacher_group

    void clear();
};

/* Triangle of a Rigs of Rods cab/submesh (outer skin), view only.
   Stored by node name so it survives added and deleted nodes. */
struct RoRCabTriangle
{
    QString Node[3];
    QString Options;   //e.g. "c" (contact), "b" (buoyant), "p", "u", ...
    bool BackMesh = false;     //submesh has "backmesh" (drawn from both sides)
    int Submesh = -1;  //index into RoRExtras::CabTexcoords (-1: before the first submesh)
};

/* Further Rigs of Rods elements, view only. All references are node names. */
struct RoRWheel
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Kind;              //wheels, wheels2, meshwheels, meshwheels2, flexbodywheels
    QString Node1, Node2, Arm; //axis nodes and arm node
    float Radius = 0, RimRadius = 0, Width = 0;
    int Braking = 0;               //0 none, 1 yes, 2/3 directional handbrake
    int Propulsion = 0;            //0 none, 1 forward, 2 backward
    int Rays = 0;              //number of rays (pairs of generated nodes per ring)
    QChar Side;                //meshwheels, flexbodywheels: 'l' or 'r'
    QString RimMesh, TireMesh; //meshwheels: rim mesh; flexbodywheels: rim and tire mesh
};

struct RoRAxle
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Wheel1[2], Wheel2[2];
};

struct RoRWing
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Node[8];
    QChar Type;                //n a b f e r ...
    float Chord = 0, MinDeflection = 0, MaxDeflection = 0;
    QString Airfoil;
};

struct RoRPropeller
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Kind;              //turboprops, turboprops2, pistonprops
    QString Ref, Back, Blade[4];
    float Power = 0;
};

struct RoRTurbojet
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Front, Back, Side;
    float DryThrust = 0, FrontDiameter = 0, BackDiameter = 0;
};

struct RoRFuseDrag
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Front, Back;
    float Width = 0;
};

struct RoRScrewprop
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Ref, Back, Top;
    float Power = 0;
};

struct RoRMeshMarker
{
    int Line = -1;             //line in RoRInfo::WorkText
    bool Flexbody = false;             //false: props, true: flexbodies
    QString Ref, X, Y;
    float OffsetX = 0, OffsetY = 0, OffsetZ = 0;
    float RotX = 0, RotY = 0, RotZ = 0;    //degrees
    QString Mesh;
};

/* Triangle mesh loaded from an OGRE .mesh file (props, flexbodies) */
struct RoRMesh
{
    bool Loaded = false;
    QString Source;            //file or zip:entry it was loaded from
    QString Error;             //why it could not be loaded
    QVector <float> Positions; //x, y, z per vertex
    QVector <float> Normals;   //x, y, z per vertex
    QVector <quint32> Indices; //triangle list
    QVector <float> UVs;       //u, v per vertex (first texture coordinates, 0 when missing)
    /* Submeshes: material and their range in Indices */
    struct Part { QString Material; int First = 0, Count = 0; };
    QVector <Part> Parts;
};

/* Texture of a material (first texture of its first pass), see RoRTexture.h */
struct RoRMaterialTexture
{
    QImage Image;              //decoded, at most 1024 pixels wide/high; shared by the materials using the same texture
    QString Texture, Source;   //texture file name, file or zip:entry it was loaded from
    bool AlphaTest = false;    //alpha_rejection: holes where alpha is low
    bool Blend = false;        //scene_blend alpha_blend: see-through
};

struct RoRFlare
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Ref, X, Y;
    float OffsetX = 0, OffsetY = 0, OffsetZ = 0;
    QChar Type;                //f head, b brake, l/r blinker, R reverse, u user, ...
};

struct RoRCamera
{
    int Line = -1;             //line in RoRInfo::WorkText
    QString Center, Back, Left;
};

struct RoRCinecam
{
    int Line = -1;             //line in RoRInfo::WorkText
    QVector3D Position;        //in editor axes
    QString Node[8];
};

/* A set_beam_defaults line of a Rigs of Rods file: the beams after it use
   its values (spring, damp, deform, break, diameter, material, plastic) */
struct RoRBeamDefaults
{
    QString Args, OrigArgs;              //values as written (OrigArgs: as in the file, empty: new)
    bool Deleted = false;
    bool operator==(const RoRBeamDefaults &o) const { return Args == o.Args && OrigArgs == o.OrigArgs && Deleted == o.Deleted; }
};

/* What RoR knows of a beam besides its nodes, by the beam's nodes */
struct RoRBeamAttr
{
    QString Props;                       //fields after the nodes: options, extension break limit
    int Block = 0;                       //set_beam_defaults block (RoRInfo::BeamDefaults)
    int Detacher = 0;                    //detacher_group: beams that break together (0: none)
    bool operator==(const RoRBeamAttr &o) const { return Props == o.Props && Block == o.Block && Detacher == o.Detacher; }
};
inline QString RoRBeamKey(const QString &a, const QString &b) { return a < b ? a + "\n" + b : b + "\n" + a; }

/* Fields of a RoR beam after the nodes: options, extension break limit */
inline QStringList RoRBeamFields(const QString &properties)
{
    QStringList f;
    for(const QString &p : properties.split(',')) f << p.trimmed();
    while(!f.isEmpty() && f.last().isEmpty()) f.removeLast();
    return f;
}

/* What belongs to the nodes, the beams and the file itself: stays when the
   elements are parsed again (ReparseRoRElements) */
struct RoRFileState
{
    QVector <RoRBeamDefaults> BeamDefaults;   //[0]: before the first set_beam_defaults (RoR defaults)
    QHash <QString, QVector<RoRBeamAttr>> BeamAttrs;   //by RoRBeamKey, in file order
    QHash <QString, QString> NodeOptions;     //options changed in the editor or of new nodes, by node name
    QStringList LoadNodes;               //nodes with option "l"
    QHash <QString, float> NodeLoadWeight; //explicit load weight per node
    float DefaultLoadWeight = -1.0f;     //set_node_defaults, -1 = not set
    QStringList NodeOrder;               //node names in file order
    QStringList SkippedBeams;            //beams with unknown nodes
    QString SourceFile;                  //imported file (meshes are searched next to it)
    QString SourceText;                  //its text, the base for Save As
    bool SourceUtf8 = true;              //false: old file in Latin-1
    QString WorkText;                    //the file as edited (RoR elements), base for Save As
};

/* General information from a Rigs of Rods file */
struct RoRInfo : RoRFileState
{
    QString FileInfo, Description, Material;
    QStringList Authors;
    float DryMass = 0.0f, CargoMass = 0.0f;
    QString Brakes, Engine, EngOption, TorqueCurveName;
    QVector <QPointF> TorqueCurve;       //rpm fraction, torque fraction
    //Other connections between two nodes: shocks, hydros, commands, ropes, ...
    QVector <QPair<QString, QString>> Connections;
    QStringList ConnectionKinds;
    QVector <int> ConnectionLines;       //line in WorkText
};

/* Kinds of Rigs of Rods elements that can be selected and edited */
enum RoRElementKind { RoRNone = 0, RoRWheelKind, RoRAxleKind, RoRWingKind, RoRPropellerKind,
                      RoRTurbojetKind, RoRFuseDragKind, RoRScrewpropKind, RoRMeshKind,
                      RoRFlareKind, RoRCameraKind, RoRCinecamKind, RoRConnectionKind };

/* Result of the Rigs of Rods checks */
struct RoRIssue
{
    int Severity = 0;              //0 info, 1 warning, 2 error
    QString Category, Text;
    QStringList Nodes;
};

struct RoRExtras
{
    QVector <RoRWheel> Wheels;
    QVector <RoRAxle> Axles;
    QVector <RoRWing> Wings;
    QVector <RoRPropeller> Propellers;
    QVector <RoRTurbojet> Turbojets;
    QVector <RoRFuseDrag> FuseDrags;
    QVector <RoRScrewprop> Screwprops;
    QVector <RoRMeshMarker> MeshMarkers;
    QVector <RoRFlare> Flares;
    QVector <RoRCamera> Cameras;
    QVector <RoRCinecam> Cinecams;
    RoRInfo Info;
    /* Nodes that RoR generates (wheels, cinecam), by their number in the
       file order of all nodes as RoR counts them (e.g. "221"). Value:
       (wheel index, node of that wheel) or (-1 - cinecam index, 0) */
    QHash <QString, QPair<int,int>> GeneratedNodes;
    /* texcoords of each submesh: node name -> u, v (cab triangles use those
       of their submesh, the texture is the material of globals) */
    QVector <QHash<QString, QPointF>> CabTexcoords;

    void clear()
    {
        Cameras.clear(); Cinecams.clear(); Info = RoRInfo(); GeneratedNodes.clear();
        Wheels.clear(); Axles.clear(); Wings.clear(); Propellers.clear();
        Turbojets.clear(); FuseDrags.clear(); Screwprops.clear();
        MeshMarkers.clear(); Flares.clear(); CabTexcoords.clear();
    }
};

/* Display options for the imported Rigs of Rods elements */
struct RoRViewOptions
{
    bool Cab = true;            float CabOpacity = 0.35f;
    bool Wheels = true;         bool WheelsSolid = true;
    bool WheelArms = true;      bool Axles = true;
    int  WheelSegments = 24;
    bool Wings = true;          bool WingControlSurfaces = true;
    bool WingDeflection = false; float WingOpacity = 0.45f;
    bool Propellers = true;     bool Turbojets = true;
    bool FuseDrag = true;       bool Screwprops = true;
    bool ThrustArrows = true;   float ArrowLength = 3.0f;
    bool PropMarkers = true;    bool FlexbodyMarkers = true;
    bool MeshLabels = false;    float MarkerSize = 0.3f;
    bool Flares = true;         float FlareSize = 10.0f;
    bool Cameras = true;        bool Cinecam = true;
    bool CenterOfGravity = true; bool HighlightIssues = true;
    bool Meshes = true;         float MeshOpacity = 1.0f;
    bool Textures = true;        //textures of the meshes and of the skin (cab)
    bool Buoyancy = false;       //skin triangles that float (boats) in green
    bool Connections = true;     //shocks, hydros, commands, ropes, ...
};

struct BeamGroup
{
    int BeamGroupID = 0;
    int BeamAmount = 0;
    QString BeamGroupName;
    //Beam defaults to be added later
    bool draw = false;
};

/* The axes of a Rigs of Rods file (x: length, y: height, z: width) and those of the editor */
inline QVector3D RoRFilePos(const QVector3D &editor) { return QVector3D(editor.y(), editor.z(), editor.x()); }
inline QVector3D RoREditorPos(const QVector3D &file) { return QVector3D(file.z(), file.x(), file.y()); }

/* Everything that undo brings back (NodeBeam::State) */
struct NodeBeamState
{
    QVector<Node> Nodes;
    QVector<Beam> Beams;
    QVector<NodeGroup> NodeGroups;
    QVector<BeamGroup> BeamGroups;
    RoRFileState File;
    int NewBeamBlock = 0;
    QString VehicleName;
    bool operator==(const NodeBeamState &o) const;
};

class NodeBeam : public QObject
{
   Q_OBJECT

public:
    /* Cab triangles from the last Rigs of Rods import (outer skin) */
    QVector <RoRCabTriangle> RoRCab;
    /* Wheels, aerodynamics, mesh markers and flares from the last RoR import */
    RoRExtras RoRExtra;
    /* Display options for the RoR elements (shared by all 3D views) */
    RoRViewOptions RoRView;
    /* Clear all imported RoR view data (not done by clear()) */
    void ClearRoRVisuals() { RoRCab.clear(); RoRExtra.clear(); RoRIssues.clear(); RoRIssueNodes.clear(); RoRMeshes.clear(); RoRTextures.clear(); RoRTexturesGen++; }
    /* Checks of the current vehicle (after a RoR import) */
    QVector <RoRIssue> RoRIssues;
    QStringList RoRIssueNodes;           //nodes of warnings/errors, highlighted in 3D
    QVector <RoRIssue> RunRoRChecks() const;
    /* Approximate center of gravity like RoR: dry mass spread over the
       nodes by attached beam length, cargo mass on the load nodes */
    bool RoRCenterOfGravity(QVector3D &cog, float &mass) const;
    void ParseRoRInfo(const QString &line, int ParsingMode);
    /* Meshes of props and flexbodies by file name (lower case). Searched
       next to the imported file and in the given folders (also in .zip). */
    QHash <QString, RoRMesh> RoRMeshes;
    /* Textures by material name (lower case), loaded with the meshes */
    QHash <QString, RoRMaterialTexture> RoRTextures;
    /* Counts up whenever RoRTextures is cleared or reloaded: the 3D views
       then free the textures they uploaded */
    quint32 RoRTexturesGen = 0;
    QString LoadRoRMeshes(const QStringList &folders);
    QString LoadRoRTextures(const QStringList &roots);
    /* Position of a node generated by RoR (see RoRExtras::GeneratedNodes);
       pos gives the positions of the real nodes */
    bool RoRGeneratedNodePos(const QString &name, const std::function<bool(const QString&, QVector3D&)> &pos, QVector3D &out) const;
    /* Short summary of the imported RoR elements */
    QString RoRVisualSummary() const;

    QVector<Node> Nodes;
    QVector<Beam> Beams;
    QVector<NodeGroup> NodeGroups;
    QVector<BeamGroup> BeamGroups;

    NodeBeam(QObject *parent  = 0);
    ~NodeBeam(void);

    int ActiveNode;
    int ActiveBeam;

    /* Clear nodebeam, deletes all contents */
    void clear();

    /*File import from Rigs of Rods */
    void ImportNBFile(const QString &fileName, const QString *text = nullptr); //text: use it instead of the file (project)
    void ParseRoRExtra(const QString &line, int ParsingMode);
    void ParseLine(QString line, int ParsingMode);
    /* Parse a whole RoR text. structure = false only rebuilds the RoR
       elements (wheels, flares, cab, ...) and keeps nodes and beams. */
    void ParseRoRText(const QString &text, bool structure);
    int CurrentRoRLine = -1;
    bool ParsingStructure = true;
    int RoRParseBlock = 0;               //set_beam_defaults block of the beams being read
    int RoRParseDetacher = 0;            //detacher_group of the beams being read
    int RoRNewBeamBlock = 0;             //block of beams added in the editor
    int RoRBeamBlock(int block) const;   //a block that exists (deleted ones: the one before)
    RoRBeamAttr *RoRAttrOf(int beam, bool create = false);   //RoR fields of a beam (nullptr: none, e.g. typed in the text)
    QVector<const RoRBeamAttr*> RoRAttrList() const;          //the same for all beams at once
    NodeBeamState State() const;         //for undo
    void SetState(const NodeBeamState &state);

    /* Editing the RoR text: each element knows its line in WorkText.
       After a change the RoR elements are parsed again. */
    QStringList RoRWorkLines() const;
    void SetRoRWorkLines(const QStringList &lines);
    void ReparseRoRElements();
    QString RoRLine(int line) const;
    bool RoRReplaceLine(int line, const QString &text, bool reparse = true);
    int RoRInsertLine(const QString &section, const QString &text, bool reparse = true);
    /* Lines that belong to a prop or flexbody (add_animation, forset, ...);
       RoRRemoveLines takes them along */
    QVector<int> RoROwnedLines(int line, const QString &keyword = QString()) const;
    int RoRInsertOwned(int line, const QString &text, bool reparse = true);
    int RoRLineDetacher(int line) const;                 //detacher_group a line is in (0: none)
    void RoRSetLineDetacher(int line, int group);
    QVector<int> RoRDirectiveLines(const QString &keyword) const;
    /* Lines like "guid ...", "AntiLockBrakes ...", "rescuer": first line with
       this first word (any letter case), -1 if none */
    int RoRFindDirective(const QString &keyword) const;
    /* Insert a directive line after the title (top) or in front of "end" */
    int RoRInsertDirective(const QString &text, bool top, bool reparse = true);
    bool RoRRemoveLine(int line, bool reparse = true);
    /* Remove lines; a section left without values goes too (header, legend) */
    bool RoRRemoveLines(const QVector<int> &lines, bool reparse = true);
    /* Turn lines into lines of other sections where they are (line -> section,
       text): headers are added and renamed as needed, so the defaults in
       front of them stay the same, and the numbers of wheels and of the nodes
       RoR makes for them follow. Refused (why) where that is not possible. */
    bool RoRConvertLines(const QMap<int, QPair<QString, QString>> &changes, QString &why, bool reparse = true);
    QString RoRSectionOfLine(int line) const;
    QStringList RoRSectionLines(const QString &section) const; //lines with data of a section
    QVector <int> RoRSectionLineNumbers(const QString &section) const;
    int RoRElementLine(int kind, int index) const;
    int RoRElementCount(int kind) const;
    QString RoRElementName(int kind, int index) const;
    QStringList RoRElementNodes(int kind, int index) const;
    //selected RoR element (shared by all views)
    int RoRSelectedKind = 0;
    int RoRSelectedIndex = -1;
    /* Element lit up in 3D (Aircraft / Boat panel row): its line and nodes */
    int RoRGlowLine = -1;
    QStringList RoRGlowNodes;
    /* How the glow nodes are drawn: 0 line (2 nodes) or outline (more),
       1 the nodes only (Checks tab: nodes at the same position, ...) */
    int RoRGlowShape = 0;
    /* Preview of an animation (Meshes tab): the prop of this line is drawn
       with this offset and rotation, see-through where the file has it */
    int RoRPreviewLine = -1;
    float RoRPreviewOffset[3] = {0, 0, 0}, RoRPreviewRotation[3] = {0, 0, 0};
    QVector<int> SelectedCinecams;   //several cinecams (rect select, select all)
    bool CinecamSelected(int i) const
    { return (RoRSelectedKind == RoRCinecamKind && RoRSelectedIndex == i) || SelectedCinecams.contains(i); }
    QVector<int> AllSelectedCinecams() const
    {
        QVector<int> r;
        for(int i=0; i<RoRExtra.Cinecams.size(); i++) if(CinecamSelected(i)) r.append(i);
        return r;
    }

    static bool WriteFile(const QString &fileName, const QByteArray &data, QString &why);

    /* The only ways to change the name or the RoR options of a node; false
       and the reason in why when RoR could not read the result */
    bool RenameNode(int id, const QString &name, QString &why);
    bool SetRoRNodeOptions(const QString &name, const QString &options, QString &why);
    QString RoRNodeOptions(const QString &name) const;       //as they would be saved
    QHash<QString, QString> RoRFileNodeOptions() const;      //as they are in the file
    QVector<RoRIssue> RoRStructureIssues() const;            //node names and options, beam options and defaults
    /* Save the imported RoR file under a new name: all sections are kept as
       they are, only nodes (positions, deleted, new) and beams (deleted, new)
       are updated. Returns false with an error text on failure. */
    /* textOnly: only build the text. fileNames: for every node of the text
       its name in the editor (numbered nodes are renumbered when nodes are
       removed or added) */
    bool SaveRoRAs(const QString &fileName, QString &summary, QString *textOnly = nullptr,
                   QHash<QString, QString> *fileNames = nullptr);

    /* File import Wavefront OBJ, places new nodes and beams in temp containers */
    bool ImportWavefrontOBJ(const QString &fileName);

    QString VehicleName;
    //For color picking, the color counters
    //Couners are incremented when new nodes are added
    //Every node must have individual color
    int green;
    int blue;

    //Temprorary values can be saved in these
    Beam TempBeam;
    QVector <Beam> TempBeams;

    Node TempNode;
    QVector <Node> TempNodes;
    NodeGroup TempNodeGroup;
    BeamGroup TempBeamGroup;

    //Currently selected nodes, by GlobalID
    QVector <int> SelectedNodes;
    QVector <int> SelectedNodes2;

    //Currently selected beams
    QVector <int> SelectedBeams;

    /* Add node functions */
    int AddNodeT(float locx, float locy, float locz, int NodeGroupID, QString NodeName);
    int AddNode();
    int AddNode(int NodeGroupID);
    void ExtrudeNodes();

    /* Delete node */
    void DeleteNode(int NodeGlobalID);

    /* Beam functions */
    void AddBeam(int Node1ID, int Node2ID);
    void AddBeamT();
    void DeleteBeam(int BeamIndex);

    /* Group functions */
    int NewBeamGroup(QString groupname); //Make new beam group
    int MoveToGroup(int NodeGlobalID, int GroupID); //Move node to group
    void DeleteNodeGroup(int NodeGroupID); //Delete node group

    /* Duplicate nodes */
    Beam BeamCopy(int original, int node1, int node2);
    void DuplicateNodes();

    /* Select nodes */
    void SelectNodesLoc(float x0, float y0, float z0, float x1, float y1, float z1); //2D Rectangle selection
    void SelectNodes3D(QVector4D RectSel_1V, QVector4D RectSel_2V, //3D Rectangle selection
                       QVector4D RectSel_3V, QVector4D RectSel_4V,
                       QVector4D CameraLocation, bool AddToSelection);

    /* Mirror selected nodes */
    void MirrorNodes(int axis);

    /* New name system */
    QVector <QString> NodeNamePrefixes;
    QVector <int> NodeNameCalculators;
    QString CurrentNamePrefix;

    void NewNodeNamePrefix(QString prefix);

    QString NewNodeName(QString prefix);

    bool CheckDoubles(QString NameSuggestion);
    int CheckPrefixExistance(QString prefix);

    /* 3D Editing */
    //Calculate the middle point of selected nodes
    bool Editing3D_CalculateSelectionCenter();

    //Center point of nodes in Selected nodes
    QVector3D SelectionCenterPos;

signals:
    void nodeCountChanged(int count);
    void beamCountChanged(int count);

};


/* Section views (tab "Section"): planes that cut the 3D view, like the
   section tool of Creo View. Shared by the 3D views (owned by MainWindow). */
struct SectionPlane
{
    QString Name;
    bool On = true;
    int Type = 0;                  //0 plane, 1 slab (two planes), 2 box
    QVector3D Normal = QVector3D(0, 0, 1);
    float Offset = 0.0f;           //plane: Normal . p = Offset
    float Thickness = 0.2f;        //slab
    bool Flip = false;             //plane: show the other side
    QVector3D BoxMin, BoxMax;      //box
    /* Boundary planes as (n, d): the visible side is n.p + d >= 0 */
    QVector<QVector4D> Bounds() const
    {
        QVector<QVector4D> b;
        if(Type == 2)
        {
            b << QVector4D(1, 0, 0, -BoxMin.x()) << QVector4D(-1, 0, 0, BoxMax.x())
              << QVector4D(0, 1, 0, -BoxMin.y()) << QVector4D(0, -1, 0, BoxMax.y())
              << QVector4D(0, 0, 1, -BoxMin.z()) << QVector4D(0, 0, -1, BoxMax.z());
        }
        else if(Type == 1)
        {
            const QVector3D n = Normal.normalized();
            b << QVector4D(n, -(Offset - Thickness*0.5f)) << QVector4D(-n, Offset + Thickness*0.5f);
        }
        else
        {
            const QVector3D n = Normal.normalized()*(Flip ? 1.0f : -1.0f);
            b << QVector4D(n, Flip ? -Offset : Offset);
        }
        return b;
    }
};

struct SectionState
{
    QVector<SectionPlane> Planes;
    int Active = -1;               //section edited with the handle
    bool ToolActive = false;       //tab "Section" open: handle and labels
    bool ShowHandle = true, Cap = true, Hatch = false, Points = true, Ghost = false, ShowPlane = true, View2D = false;
    bool CutMeshes = true, KeepWheels = false;
    QColor CapColor = QColor(232, 133, 26);
    float Step = 0.05f;
    QString MeasureText;           //result of "Measure", shown in the 3D view
    int CutMeshCount = 0;          //meshes cut (counted while drawing)
    /* All boundary planes of the sections that are on (OpenGL has 6 clip planes) */
    QVector<QVector4D> Bounds() const
    {
        QVector<QVector4D> b;
        for(int i=0; i<Planes.size(); i++) if(Planes.at(i).On) b += Planes.at(i).Bounds();
        if(b.size() > 6) b.resize(6);
        return b;
    }
    bool Visible(const QVector3D &p, float eps = 0.0f) const
    {
        const QVector<QVector4D> b = Bounds();
        for(int i=0; i<b.size(); i++) if(QVector3D::dotProduct(b.at(i).toVector3D(), p) + b.at(i).w() < -eps) return false;
        return true;
    }
};

/* Editor colors (Settings > UI). Defaults are the old fixed colors; the
   settings dialog stores them in editor.ini as color_<key> (#AARRGGBB). */
struct EditorColorDef { const char *key; const char *label; const char *def; };
inline const QVector<EditorColorDef> &EditorColorDefs()
{
    static const QVector<EditorColorDef> d = {
        {"node",          "Nodes",                       "#ff666666"},
        {"node_selected", "Selected nodes",              "#ffffff00"},
        {"node_active",   "Active node",                 "#ffff0000"},
        {"beam",          "Beams",                       "#ff006699"},
        {"selected",      "Selected beams / elements",   "#ffff8c00"},
        {"hover",         "Under the mouse",             "#ffffff00"},
        {"rect_fill",     "Selection rectangle fill",    "#2e3380ff"},
        {"rect_line",     "Selection rectangle line",    "#f20d2659"},
        {"rect_dash",     "Selection rectangle dashes",  "#f2e6f2ff"},
        {"axis_drag",     "Dragged axis",                "#ffffe61a"} };
    return d;
}
inline QHash<QString, QColor> &EditorColorTable() { static QHash<QString, QColor> t; return t; }
inline QColor EdColor(const char *key)
{
    const QHash<QString, QColor> &t = EditorColorTable();
    const auto it = t.constFind(QString::fromLatin1(key));
    if(it != t.constEnd() && it->isValid()) return *it;
    for(const EditorColorDef &d : EditorColorDefs()) if(qstrcmp(d.key, key) == 0) return QColor(QString::fromLatin1(d.def));
    return QColor(Qt::magenta);
}
