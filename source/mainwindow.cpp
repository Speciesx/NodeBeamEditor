#include <QtWidgets>
#include <QtOpenGL>
#include <QTimerEvent>
#include <QPixmap>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QUuid>
#include <QDesktopServices>
#include <QUrl>
#include <QLabel>

#include "mainwindow.h"
#include "RoRSections.h"
#include "EditorPrefs.h"
#include <QDateTime>
#include <QMenu>
#include <QButtonGroup>
#include <QInputDialog>
#include "RoRPhysics.h"
#include <QFormLayout>
#include <QGroupBox>
#include <QCheckBox>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QComboBox>
#include <QLineEdit>
#include <QFrame>
#include <memory>
#include "colorwheeldialog.h"
#include <QFileDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QItemSelectionModel>
#include <QTreeWidgetItemIterator>
#include <QToolButton>
#include <QTabBar>
#include <QSplitter>
#include <QListWidget>
#include <QDialogButtonBox>
#include <QDialog>
#include <QStatusBar>
#include <QDir>
#include <QTimer>
#include <QImage>
#include <QMap>
#include <QBuffer>
#include <QPainter>
#include <QScrollArea>
#include <QHeaderView>
#include <QTableWidget>
#include <QSignalBlocker>
#include <QSet>
#include <QKeyEvent>
#include <QMenuBar>
#include <QSettings>
#include "ui_mainwindow.h"
#include "glwidget.h"
#include "glwidgetOrtho.h"
#include "NodeBeam.h"
#include "newprojectdialog.h"
#include "inputdialog.h"
#include "settings.h"
#include "blueprints.h"
#include "processbar.h"

/* ===== Top tabs to create RoR elements (see docs.rigsofrods.org/vehicle-creation) =====
   mode: S line in a section, O section only once, D directive line (e.g.
   "AntiLockBrakes ..."), L one line with the selected nodes, P one line per
   selected node, C cinecam, E engine with engoption and torque curve.
   tmpl: {n1}..{n10} picked nodes, {key} values of the tab, {sel} selected
   nodes, {node} one selected node, {count1} lines of the section + 1. */
struct RoRCreateSpec { QString tab, label, section; char mode; QStringList steps; QString tmpl, icon, tip; };

/* Keys of RoR command numbers (default input.map): 1-12 F1-F12, then the
   same with Ctrl, Shift, Alt, Ctrl+Shift, Ctrl+Alt, Ctrl+Shift+Alt (up to 84) */
static QString RoRCommandKey(const QString &number)
{
    bool ok = false;
    const int n = number.trimmed().toInt(&ok);
    if(!ok) return QString();
    if(n < 1 || n > 84) return QObject::tr("no key (not in input.map)");
    static const char *mods[] = {"", "Ctrl+", "Shift+", "Alt+", "Ctrl+Shift+", "Ctrl+Alt+", "Ctrl+Shift+Alt+"};
    return QString("%1F%2").arg(mods[(n - 1)/12]).arg((n - 1)%12 + 1);
}

static int ListTabIndex(const QString &tab);

struct RoRTokenLine
{
    QString lead;          //white space before the first value
    QStringList tok, sep;  //values and the separators after them
    QString comment;       //";..." at the end
};

static RoRTokenLine RoRTokenize(const QString &line)
{
    RoRTokenLine t;
    const int c = line.indexOf(';');
    const QString data = c >= 0 ? line.left(c) : line;
    t.comment = c >= 0 ? line.mid(c) : QString();
    int i = 0;
    while(i < data.size() && data.at(i).isSpace()) i++;
    t.lead = data.left(i);
    QRegularExpressionMatchIterator it = QRegularExpression("([^,\\s:|]+)([,\\s:|]*)").globalMatch(data, i);   //separators like RoR
    while(it.hasNext())
    {
        QRegularExpressionMatch m = it.next();
        t.tok << m.captured(1);
        t.sep << m.captured(2);
    }
    return t;
}

static QString RoRJoin(RoRTokenLine t)
{
    //no empty values at the end (the rest of the line stays as it was)
    bool trimmed = false;
    while(!t.tok.isEmpty() && t.tok.last().isEmpty()) { t.tok.removeLast(); t.sep.removeLast(); trimmed = true; }
    if(trimmed && !t.sep.isEmpty()) t.sep.last() = t.comment.isEmpty() ? QString() : QString(" ");
    QString s = t.lead;
    for(int i=0; i<t.tok.size(); i++) s += t.tok.at(i) + t.sep.at(i);
    return s + t.comment;
}

/* The only way values get into a line: a value RoR would read as several
   values (or as a comment) is refused, the line stays as it was */
static bool RoRSetToken(RoRTokenLine &t, int i, const QString &value)
{
    if(!RoRSyntax::IsValue(value)) { return false; }
    const bool longer = t.tok.size() <= i;
    while(t.tok.size() <= i)
    {
        if(!t.sep.isEmpty() && !t.sep.last().contains(',')) t.sep.last() = ", ";
        t.tok << QString();
        t.sep << QString();
    }
    if(longer && !t.comment.isEmpty()) { t.sep.last() = " "; }
    t.tok[i] = value;
    return true;
}

/* Section of a line, for a directive line (ABS, extcamera, ...) its keyword:
   the name RoRSections.h knows its values by */
static QString RoRLineSection(const NodeBeam *nb, int line)
{
    QString keyword;
    if(RoRSyntax::Keyword(nb->RoRLine(line), &keyword) == RoRSyntax::Directive) { return keyword; }
    return nb->RoRSectionOfLine(line);
}

/* Sections RoR splits at the commas only (animators, torquecurve, ...):
   blanks between the fields become commas */
static void RoRCommas(const QString &section, RoRTokenLine &t)
{
    const RoRSectionDef d = RoRSyntax::Section(section, t.tok);
    if(d.split != ',') { return; }
    const int end = d.rest == 'N' ? t.tok.size() : qMin(d.fields.size(), t.tok.size());
    for(int i=d.first; i<end && i<t.tok.size() - 1; i++) { if(!t.sep.at(i).contains(',')) { t.sep[i] = ", "; } }
}

/* A changed line as RoR would read it. Returns why it is refused (empty:
   fine); values left out in the middle get what RoR takes without them. */
static QString RoRLineRefused(const QString &section, const QString &before, RoRTokenLine &t)
{
    const QString missing = RoRSyntax::FillGaps(section, t.tok);
    if(!missing.isEmpty()) { return QObject::tr("fill in \"%1\" first, RoR has no empty values").arg(missing); }
    const RoRSectionDef d = RoRSyntax::Section(section, t.tok);
    if(d.complete && t.tok.size() >= d.needed)
    {
        for(int k=t.tok.size(); k<d.fields.size(); k++) { RoRSetToken(t, k, d.fields.at(k).none); }
    }
    RoRCommas(section, t);
    return RoRSyntax::NewProblems(section, before, RoRJoin(t)).join("; ");
}

/* The one way the pages change value k of a line; returns why it is refused */
static QString RoRChangeValue(NodeBeam *nb, int line, int k, const QString &value)
{
    if(value.isEmpty()) { return QObject::tr("a value is needed"); }
    if(!RoRSyntax::IsValue(value)) { return QObject::tr("blanks or , : | ; split it into several values"); }
    const QString before = nb->RoRLine(line);
    RoRTokenLine t = RoRTokenize(before);
    if(!RoRSetToken(t, k, value)) { return QObject::tr("RoR cannot read this"); }
    const QString why = RoRLineRefused(RoRLineSection(nb, line), before, t);
    if(why.isEmpty()) { nb->RoRReplaceLine(line, RoRJoin(t)); }
    return why;
}

/* Values from "from" on as one text (options of hooks and animators, node
   lists, gears): they keep their separators, RoR reads them by these */
static QString RoRRest(const RoRTokenLine &t, int from)
{
    QString s;
    for(int i=from; i<t.tok.size(); i++) { s += t.tok.at(i) + t.sep.at(i); }
    return s.trimmed();
}
static bool RoRSetRest(RoRTokenLine &t, int from, const QString &text)
{
    if(text.contains(';')) { return false; }
    while(t.tok.size() > from) { t.tok.removeLast(); t.sep.removeLast(); }
    const RoRTokenLine rest = RoRTokenize(text.trimmed());
    if(!rest.tok.isEmpty())
    {
        while(t.tok.size() < from) { t.tok << QString(); t.sep << QString(); }
        if(!t.sep.isEmpty() && t.sep.last().trimmed().isEmpty()) { t.sep.last() = ", "; }
        t.tok += rest.tok;
        t.sep += rest.sep;
    }
    if(!t.sep.isEmpty()) { t.sep.last() = t.comment.isEmpty() ? QString() : QString(" "); }
    return true;
}
static QString RoRChangeRest(NodeBeam *nb, int line, int from, const QString &text)
{
    const QString before = nb->RoRLine(line);
    RoRTokenLine t = RoRTokenize(before);
    if(!RoRSetRest(t, from, text)) { return QObject::tr("no ; here, it starts a comment"); }
    const QString why = RoRLineRefused(RoRLineSection(nb, line), before, t);
    if(why.isEmpty()) { nb->RoRReplaceLine(line, RoRJoin(t)); }
    return why;
}

/* The same for a value on its own, before a line exists */
static QString RoRValueProblem(const QString &section, int k, const QString &value, const QStringList &line = QStringList())
{
    const RoRSectionDef d = RoRSyntax::Section(section, line);
    if(k >= 0 && k < d.fields.size()) { return RoRSyntax::ValueProblem(d.fields.at(k), value); }
    return RoRSyntax::IsValue(value) ? QString() : QObject::tr("blanks or , : | ; split it into several values");
}

/* The other version of an engturbo line: 1 adds a torque, 2 has a boost
   pressure that gives 6.8 % of the engine torque per PSI and turbo. The
   fourth value is converted so that the turbo stays as strong. */
static const double RoRTorquePerPSI = 0.068;
static QString RoRTurboVersion(const QString &line, const QString &version, double engineTorque)
{
    RoRTokenLine t = RoRTokenize(line);
    const bool boost = version != "1";
    if(t.tok.size() < 4 || (t.tok.at(0) != "1") == boost) { return line; }
    const double value = t.tok.at(3).toDouble();
    const double perPSI = engineTorque * RoRTorquePerPSI * qBound(1, t.tok.at(2).toInt(), 4);
    const double other = perPSI <= 0.0 ? (boost ? 20.0 : 400.0) : boost ? value / perPSI : value * perPSI;
    //what follows the rpm exists in version 2 only
    while(t.tok.size() > 5) { t.tok.removeLast(); t.sep.removeLast(); }
    t.sep.last() = t.comment.isEmpty() ? QString() : QString(" ");
    t.tok[0] = version;
    t.tok[3] = boost ? QString::number(qMax(0.1, other), 'f', 1) : QString::number(qRound(other));
    RoRLineRefused("engturbo", line, t);     //writes all values of version 2
    return RoRJoin(t);
}

/* What the differential letters d(...) mean, in the order RoR switches
   through them, next to the field they are typed in (axles, interaxles).
   none: the modes RoR takes for a line without d(...) */
static QLabel *RoRDiffMeaning(QComboBox *letters, const QString &value, const QString &none)
{
    QLabel *meaning = new QLabel;
    meaning->setStyleSheet("color: #444;");
    auto explain = [meaning, none](const QString &text)
    {
        const QString typed = RoRDiffModes(text);
        QStringList modes;
        for(const QChar c : typed.isEmpty() ? none : typed)
        {
            switch(c.toLatin1())
            {
                case 'o': modes << QObject::tr("open"); break;
                case 'l': modes << QObject::tr("locked"); break;
                case 's': modes << QObject::tr("split (equal torque)"); break;
                case 'v': modes << QObject::tr("viscous (2020.01+)"); break;
                default: modes << QString("<span style='color:#c00'>%1 ?</span>").arg(QString(c).toHtmlEscaped());
            }
        }
        const QString all = modes.join(QString(" %1 ").arg(QChar(0x2192)));
        meaning->setText(typed.isEmpty() ? QObject::tr("RoR default: %1").arg(all) : all);
        meaning->setToolTip(QObject::tr("Letters RoR knows: o open, l locked, s split, v viscous"));
    };
    explain(value);
    QObject::connect(letters, &QComboBox::editTextChanged, meaning, explain);
    return meaning;
}

/* What a field takes, for its tooltip */
static QString RoRFieldTip(const RoRFieldDef &f)
{
    if(f.options.isEmpty()) { return f.label; }
    return f.label + (f.type == 'o' ? QObject::tr(" - letters, several possible:") : QString(":")) + "\n" + f.options.join("\n");
}

static QString RoRDetacherTip()
{
    return QObject::tr("Detacher group: when a beam of group 1, 2, ... breaks, all beams of this group break\n"
                       "and its wheels come off (Hooks & Ropes > Wheel detacher).\n"
                       "-1, -2, ...: breaks with the group but does not start it. 0 or empty: no group");
}

/* Number with at least as many decimals as the old value (min. 3) */
static QString RoRNumber(double v, const QString &old)
{
    const int dot = old.indexOf('.');
    const int decimals = qMax(3, dot >= 0 ? old.size() - dot - 1 : 0);
    return QString::number(v, 'f', qMin(decimals, 6));
}

static const QVector<RoRCreateSpec> &RoRCreateSpecs()
{
    static QVector<RoRCreateSpec> s;
    if(!s.isEmpty()) return s;
    const QStringList two = {"node 1", "node 2"};
    const QStringList three = {"the reference node", "the X node", "the Y node"};
    auto add = [](const QString &tab, const QString &label, const QString &section, char mode, const QStringList &steps,
                  const QString &tmpl, const QString &icon, const QString &tip)
    { s.append({tab, label, section, mode, steps, tmpl, icon, tip}); };
    //Hydraulics
    add("Hydraulics", "shocks", "shocks", 'S', two, "{n1}, {n2}, {spring}, {damp}, {short}, {long}, 1.0", "spring", "Shock absorber");
    add("Hydraulics", "shocks2", "shocks2", 'S', two, "{n1}, {n2}, {spring}, {damp}, 1, 1, {spring}, {damp}, 1, 1, {short}, {long}, 1.0", "spring2", "Shock with separate in/out values");
    add("Hydraulics", "shocks3", "shocks3", 'S', two, "{n1}, {n2}, {spring}, {damp}, 0.5, 1.2, 0.2, {spring}, {damp}, 0.5, 1.2, 0.2, {short}, {long}, 1.0", "spring3", "Shock with slow/fast damping");
    add("Hydraulics", "hydros", "hydros", 'S', two, "{n1}, {n2}, {factor}", "hydro", "Steering hydro: factor (negative = other direction)");
    add("Hydraulics", "commands2", "commands2", 'S', two, "{n1}, {n2}, {rate}, {rate}, {cshort}, {clong}, {keyS}, {keyL}, n", "command", "Command beam moved with keys F-keyS / F-keyL");
    add("Hydraulics", "animators", "animators", 'S', two, "{n1}, {n2}, 0.1, accel | vis", "anim", "Animator (moves with the throttle; change the option later)");
    add("Hydraulics", "rotators", "rotators", 'S', {"axis node 1", "axis node 2", "base node 1", "base node 2", "base node 3", "base node 4",
                                                    "rotating node 1", "rotating node 2", "rotating node 3", "rotating node 4"},
        "{n1}, {n2}, {n3}, {n4}, {n5}, {n6}, {n7}, {n8}, {n9}, {n10}, {rate}, {keyS}, {keyL}", "rotator", "Rotator: axis, 4 base nodes, 4 rotating nodes");
    add("Hydraulics", "triggers", "triggers", 'S', two, "{n1}, {n2}, 0.1, 0.1, {keyS}, {keyL}", "trigger", "Trigger: sends command keys when shortened/lengthened");
    //Lights & Sounds
    //blink delay: -1 blinks at the normal rate, 0 does not blink
    const QStringList flareTypes[] = { {"headlight", "f", "0"}, {"brake light", "b", "0"}, {"left blinker", "l", "-1"},
                                       {"right blinker", "r", "-1"}, {"reverse", "R", "0"} };
    for(const QStringList &f : flareTypes)
        add("Lights & Sounds", f.at(0), "flares", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, " + f.at(1) + ", -1, " + f.at(2) + ", {flaresize}", "flare", "Flare type " + f.at(1));
    //flares2: with an offset in front of the plane; the other types of light
    const QStringList moreFlares[] = { {"high beam", "h, -1, 0"}, {"fog light", "g, -1, 0"}, {"tail light", "t, -1, 0"}, {"side light", "s, -1, 0"},
                                       {"user light", "u, 1, 0"}, {"dashboard light", "d, parkingbrake, 0"} };
    for(const QStringList &f : moreFlares)
        add("Lights & Sounds", f.at(0), "flares2", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0, " + f.at(1) + ", {flaresize}", "flare", "Flare type " + f.at(1).left(1));
    add("Lights & Sounds", "soft light", "flares3", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0, f, -1, 0, {flaresize}", "flare",
        "flares3: goes on and off slowly, with the values of set_inertia_defaults (Vehicle tab)");
    add("Lights & Sounds", "material light", "materialflarebindings", 'S', {}, "0, {flarematerial}", "matflare", "A material that glows with a light (number of the light, 0 is the first)");
    add("Lights & Sounds", "no import", "flaregroups_no_import", 'S', {}, "f", "noimport", "A type of light that does not follow the coupled vehicle");
    add("Lights & Sounds", "beacon", "props", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0.1, 0, 0, 0, beacon.mesh tracks/beaconflare 1.0, 0.5, 0.0", "beacon", "Beacon light (special prop), color = last three values");
    add("Lights & Sounds", "exhaust", "exhausts", 'S', {"the reference node", "the direction node"}, "{n1}, {n2}, 1 default", "exhaust", "Exhaust smoke");
    add("Lights & Sounds", "particles", "particles", 'S', {"the source node", "the back node"}, "{n1}, {n2}, tracks/particles/water1", "particles", "Particle emitter");
    add("Lights & Sounds", "sound", "soundsources", 'S', {"the sound node"}, "{n1}, {sound}", "sound", "Sound source");
    //Hooks & Ropes
    add("Hooks & Ropes", "hook", "hooks", 'S', {"the hook node"}, "{n1}, hookrange: {hookrange}", "hook", "Hook");
    add("Hooks & Ropes", "tie", "ties", 'S', {"the tie node"}, "{n1}, {tielen}, 0.5, 0.3, 1.0", "tie", "Tie: max length, rate, short, long");
    add("Hooks & Ropes", "rope", "ropes", 'S', {"the root node", "the end node"}, "{n1}, {n2}", "rope", "Rope (root -> end)");
    add("Hooks & Ropes", "ropable", "ropables", 'S', {"the ropable node"}, "{n1}, {group}, 0", "ropable", "Node that ropes and ties can attach to");
    add("Hooks & Ropes", "slidenode", "slidenodes", 'L', {"the slide node"}, "{n1}, {sel}", "slide", "Slide node on a rail of the selected nodes (select the rail nodes first)");
    add("Hooks & Ropes", "railgroup", "railgroups", 'L', {}, "{count1}, {sel}", "rail", "Rail group of the selected nodes");
    add("Hooks & Ropes", "lockgroup", "lockgroups", 'L', {}, "{count1}, {sel}", "lock", "Lock group of the selected nodes");
    add("Hooks & Ropes", "contacter", "contacters", 'P', {}, "{node}", "contacter", "The selected nodes collide with other vehicles");
    add("Hooks & Ropes", "collision box", "collisionboxes", 'L', {}, "{sel}", "collbox", "The selected nodes get a collision box of their own");
    add("Hooks & Ropes", "wheel detacher", "wheeldetachers", 'S', {}, "{wheel}, {detacher}", "detach", "The wheel comes off when a beam of the detacher group breaks");
    add("Hooks & Ropes", "fix", "fixes", 'P', {}, "{node}", "fix", "Fix the selected nodes in place");
    //Cameras
    add("Cameras", "camera", "cameras", 'S', {"the center node", "the back node", "the left node"}, "{n1}, {n2}, {n3}", "camera", "Camera reference: center, back, left");
    add("Cameras", "cinecam", "cinecam", 'C', {}, "", "cinecam", "Cinecam at the selected nodes (or the vehicle center), bound to the 8 nearest nodes");
    add("Cameras", "extcamera", "extcamera", 'D', {}, "extcamera classic", "extcam", "External camera mode");
    add("Cameras", "videocam", "videocamera", 'S', three, "{n1}, {n2}, {n3}, -1, -1, 0, 0, 0, 0, 0, 0, 70, 256, 256, 0.1, 2500, -1, -2, vidcam", "video", "Video camera (mirror/screen), material 'vidcam'");
    add("Cameras", "camerarail", "camerarail", 'P', {}, "{node}", "camrail", "Camera rail along the selected nodes");
    //Meshes
    add("Meshes", "prop", "props", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0, 0, 0, 0, {mesh}", "prop", "Prop (static mesh)");
    add("Meshes", "flexbody", "flexbodies", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0, 0, 0, 0, {mesh}\nforset {forset}", "flexbody", "Flexbody: deformed by the selected nodes (forset)");
    add("Meshes", "dashboard", "props", 'S', three, "{n1}, {n2}, {n3}, 0.5, 0.5, 0, 0, 0, 0, dashboard.mesh dirwheel.mesh", "dash", "Dashboard with steering wheel (special prop)");
    add("Meshes", "material", "managedmaterials", 'S', {}, "{material} flexmesh_standard {texture}", "material", "Managed material");
    add("Meshes", "cab", "cab", 'S', {"triangle node 1", "triangle node 2", "triangle node 3"}, "{n1}, {n2}, {n3}, c", "cab", "Skin triangle (contact)");
    //Aircraft, Boat
    add("Aircraft", "wing", "wings", 'S', {"front left bottom", "front right bottom", "front left top", "front right top",
                                                 "back left bottom", "back right bottom", "back left top", "back right top"},
        "{n1}, {n2}, {n3}, {n4}, {n5}, {n6}, {n7}, {n8}, 0, 0, 0, 0, 0, 0, 0, 0, n, {chord}, 0, 0, {airfoil}", "wing", "Wing from 8 nodes");
    add("Aircraft", "airbrake", "airbrakes", 'S', {"the reference node", "the X node", "the Y node", "the additional node"},
        "{n1}, {n2}, {n3}, {n4}, 0.2, 0, 0, 2.0, 3.0, 60, 0, 0, 1, 1", "airbrake", "Airbrake");
    const QStringList prop6 = {"the reference node", "the back node", "blade tip 1", "blade tip 2", "blade tip 3", "blade tip 4"};
    add("Aircraft", "turboprop", "turboprops2", 'S', prop6, "{n1}, {n2}, {n3}, {n4}, {n5}, {n6}, -1, {power}, Clark-Y.afl", "turboprop", "Turboprop (kW)");
    add("Aircraft", "pistonprop", "pistonprops", 'S', prop6, "{n1}, {n2}, {n3}, {n4}, {n5}, {n6}, -1, {power}, -10, Clark-Y.afl", "piston", "Piston prop (kW)");
    add("Aircraft", "turbojet", "turbojets", 'S', {"the front node", "the back node", "the side node"}, "{n1}, {n2}, {n3}, 0, {thrust}, {thrust}, 1.2, 1.6, 0.7", "jet", "Turbojet (kN)");
    add("Aircraft", "fusedrag", "fusedrag", 'S', {"the front node", "the back node"}, "{n1}, {n2}, autocalc", "fusedrag", "Fuselage drag (autocalc)");
    add("Boat", "screwprop", "screwprops", 'S', {"the prop node", "the back node", "the top node"}, "{n1}, {n2}, {n3}, {power}", "screw", "Boat propeller");
    return s;
}


#define VERSION "0.38-dev"

/* Editor colors from editor.ini (Settings > UI), see EditorColorDefs() */
static void LoadEditorColors(EditorSettings *ini)
{
    QHash<QString, QColor> &t = EditorColorTable();
    t.clear();
    for(const EditorColorDef &d : EditorColorDefs())
    {
        const QColor c(ini->value(QString("color_") + d.key).toString());
        if(c.isValid()) t.insert(QString::fromLatin1(d.key), c);
    }
}

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    /* About box : Version and compliation time , link to GitHub */
    AboutBox = "<br><br><br><b>Version: ";
    AboutBox.append(VERSION);
    AboutBox.append("</b><br><br>Built on ");
    AboutBox.append(__DATE__);
    AboutBox.append(", ");
    AboutBox.append(__TIME__);
    //newer first: this fork from 0.38, the original up to 0.37
    AboutBox.append("<br><br><b>From version 0.38</b><br>Further development by Speciesx (Rigs of Rods)"
                    "<br><a href='https://github.com/Speciesx/NodeBeamEditor'>https://github.com/Speciesx/NodeBeamEditor</a>");
    AboutBox.append("<br><br><b>Up to version 0.37</b><br>Original by RORMasa"
                    "<br><a href='https://github.com/RORMasa/NodeBeamEditor'>https://github.com/RORMasa/NodeBeamEditor</a>");
    AboutBox.append("<br><br><span style='color:#666'>License: MIT (see LICENSE)</span>");

    ui->setupUi(this);

    /* "Select" tool (arrow) in front of Rect. Select: click a node or beam.
       The tools to the right move over by one button. */
    {
        QWidget *bar = ui->toolButton_6->parentWidget();
        const QRect r = ui->toolButton_6->geometry();
        const int w = ui->toolButton_5->width();
        const QList<QWidget*> children = bar->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        for(int i=0; i<children.size(); i++)
            if(children.at(i)->x() >= r.x()) children.at(i)->move(children.at(i)->x() + w, children.at(i)->y());
        PointerSelectButton = new QToolButton(bar);
        PointerSelectButton->setGeometry(r.x(), r.y(), w, r.height());
        PointerSelectButton->setText(tr("Select"));
        PointerSelectButton->setToolTip(tr("Select nodes and beams by clicking\nShift = add, Ctrl = toggle, click empty space = clear"));
        PointerSelectButton->setCheckable(true);
        PointerSelectButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        PointerSelectButton->setIconSize(ui->toolButton_5->iconSize());
        PointerSelectButton->setAutoRaise(ui->toolButton_5->autoRaise());
        PointerSelectButton->setFont(ui->toolButton_5->font());
        //Arrow icon drawn in the style of the other tool icons
        QPixmap pm(120, 118);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            QPolygonF arrow;
            arrow << QPointF(34, 10) << QPointF(34, 92) << QPointF(53, 74) << QPointF(66, 104)
                  << QPointF(80, 98) << QPointF(67, 68) << QPointF(94, 68);
            p.setPen(QPen(Qt::black, 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::white);
            p.drawPolygon(arrow);
            p.setPen(QPen(Qt::black, 4));
            p.setBrush(QColor(255, 170, 0));
            p.drawEllipse(QPointF(96, 22), 13, 13);
        }
        PointerSelectButton->setIcon(QIcon(pm));
        PointerSelectButton->show();
        QObject::connect(PointerSelectButton, &QToolButton::clicked, this, [this]() { PointerSelectClicked(); });
    }
    /* Rigs of Rods is the standard: only the BeamNG mode gets a marker in
       front of the menus (the file name is in the window title) */
    RoRModeChip = new QLabel(tr("BeamNG"));
    RoRModeChip->setStyleSheet("QLabel { color: #8a4b00; background: #fcefdc; border: 1px solid #e8b46c; border-radius: 8px; padding: 0px 8px; margin: 3px 6px; font-weight: bold; }");
    RoRModeChip->setToolTip(tr("BeamNG mode: menus and tabs for JBEAM vehicles"));
    ui->menuBar->setCornerWidget(RoRModeChip, Qt::TopLeftCorner);
    RoRModeChip->hide();
    BuildRoRWheelPanel();

    BeamProperties = new BeamDefaultsDialog;
    HubWheelProperties = new BeamDefaultsDialog;

    /* Create perspective views */
    GLWidget * widget1 = new GLWidget(this);   //antialiasing: Settings > View (default format, main.cpp)
    glWidgetViews[0] = widget1;
    GLWidget * widget2 = new GLWidget(widget1);
    glWidgetViews[1] = widget2;

    /* Create orthographic views */
    for(int i=0; i<4; i++)
    {
        GLWidgetOrtho * widget1 = new GLWidgetOrtho;
        glWidgetOViews[i] = widget1;
        glWidgetOViews[i]->WidgetID = i;
    }

    /* 3D perspective view */
    QVBoxLayout *vertikaali = new QVBoxLayout;
    QWidget * OpenGLView = new QWidget;
    vertikaali->addWidget(glWidgetViews[0]);
    vertikaali->addWidget(ui->spinBox);
    ui->spinBox->setMaximumWidth(100);
    ui->spinBox->setMinimumHeight(28);
    vertikaali->setContentsMargins(1, 1, 1, 1);
    OpenGLView->setLayout(vertikaali);

    /* Orthographic view */
    QVBoxLayout *vertikaali2 = new QVBoxLayout;
    QWidget * OpenGLViewO = new QWidget;
    vertikaali2->addWidget(glWidgetOViews[0]);
    vertikaali2->addWidget(ui->frame_5);
    ui->comboBox_3_views->setMaximumWidth(100);
    ui->comboBox_3_views->setMinimumHeight(28);
    vertikaali2->setContentsMargins(1, 1, 1, 1);
    OpenGLViewO->setLayout(vertikaali2);
    ui->doubleSpinBox->setValue(2.0);

    /* Quad view */
    QSplitter *splitterVertical = new QSplitter;
    splitterVertical->setOrientation(Qt::Vertical);

    QSplitter *splitter1 = new QSplitter;
    splitter1->addWidget(glWidgetOViews[1]);
    splitter1->addWidget(glWidgetOViews[2]);

    QSplitter *splitter2 = new QSplitter;
    splitter2->addWidget(glWidgetOViews[3]);
    splitter2->addWidget(glWidgetViews[1]);
    splitterVertical->addWidget(splitter1);
    splitterVertical->addWidget(splitter2);

    /* Views into tab widget */
    OpenGLViews = new QTabWidget;
    OpenGLViews->addTab(OpenGLView,tr("3D View"));
    OpenGLViews->addTab(OpenGLViewO, tr("Orthographic View"));
    OpenGLViews->addTab(splitterVertical,tr("Quad View"));
    //OpenGLViews->addTab(glWidget,tr("3D View"));
    //OpenGLViews->addTab(glWidgetO,tr("Orthographic View"));

    ui->horizontalLayout->addWidget(OpenGLViews);

    //Active working file
    CurrentNodeBeam = new NodeBeam;
    QObject::connect(CurrentNodeBeam,SIGNAL(LUA_log(QString)),this,SLOT(LUA_message(QString)));
    QObject::connect(CurrentNodeBeam,SIGNAL(LUA_getJbeamText()),this,SLOT(LUA_JBEAM_Get()));
    QObject::connect(CurrentNodeBeam,SIGNAL(LUA_setJbeamText(QString)),this,SLOT(LUA_JBEAM_Set(QString)));
    QObject::connect(CurrentNodeBeam,SIGNAL(LUA_HtmlInputDialog(QString)),this,SLOT(htmlinputdialog(QString)));
    QObject::connect(CurrentNodeBeam,SIGNAL(nodeCountChanged(int)),this,SLOT(nodeCountChanged(int)));
    QObject::connect(CurrentNodeBeam,SIGNAL(beamCountChanged(int)),this,SLOT(beamCountChanged(int)));

    //Link nodebeam to glwidgets
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->setNBPointer(CurrentNodeBeam);
    }
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->setNBPointer(CurrentNodeBeam);
    }

    BeamProperties->setNBPointer(&CurrentNodeBeam->BeamDefaults);
    BeamProperties->argumenttype = BeamProperties->BEAM_ARGUMENTS;

    HubWheelProperties->setNBPointer(&CurrentNodeBeam->HWArguments);
    HubWheelProperties->argumenttype = HubWheelProperties->HUBWHEEL_ARGUMENTS;

    EditorTitle = "NodeBEAM Editor";
    setWindowTitle(EditorTitle);

    //Settings for the application
    AppSettings = new settings;
    LoadEditorColors(AppSettings->appsett);
    QVector <float> backgroundcolor;
    backgroundcolor.append((AppSettings->readsetting("bg_color_r").toInt())/255.0f);
    backgroundcolor.append((AppSettings->readsetting("bg_color_g").toInt())/255.0f);
    backgroundcolor.append((AppSettings->readsetting("bg_color_b").toInt())/255.0f);
    backgroundcolor.append(1.0f); //Alpha to 1

    QVector <float> gridcolor;
    gridcolor.append((AppSettings->readsetting("grid_color_r").toInt())/255.0f);
    gridcolor.append((AppSettings->readsetting("grid_color_g").toInt())/255.0f);
    gridcolor.append((AppSettings->readsetting("grid_color_b").toInt())/255.0f);
    gridcolor.append(1.0f); //Alpha to 1

    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->backgroundcolor = backgroundcolor;
        glWidgetViews[i]->gridcolor = gridcolor;
    }

    //Settings to orthogonal views
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->backgroundcolor = backgroundcolor;
        glWidgetOViews[i]->gridcolor = gridcolor;
    }

    //Connect signals and slots
    QObject::connect(AppSettings, SIGNAL(SettingsUpdated()), this, SLOT(SettingsUpdated()));

    for(int i=0; i<2; i++)
    {
        QObject::connect(glWidgetViews[i], SIGNAL(NodeBeamUpdated()), this, SLOT(MainNodeBeamUpdated()));
        QObject::connect(this, SIGNAL(ZoomChanged()), glWidgetViews[i], SLOT(setZoom()));
        QObject::connect(glWidgetViews[i], SIGNAL(JBEAM_AddBeamO()), this, SLOT(JBEAM_AddBeam()));
        QObject::connect(glWidgetViews[i], SIGNAL(JBEAM_AddArrayItem(int)), this, SLOT(JBEAM_AddArrayItem(int)));
        QObject::connect(glWidgetViews[i], SIGNAL(PrintNodePicked(int)), this, SLOT(PrintNodePicked(int)));
        QObject::connect(glWidgetViews[i], SIGNAL(Picked3D(int,int,int,int,int)), this, SLOT(Picked3D(int,int,int,int,int)));
        QObject::connect(glWidgetViews[i], &GLWidget::RectSelectionDone, this, [this]()
        {
            CurrentNodeBeam->SelectedNodes2 = CurrentNodeBeam->SelectedNodes;
            RefreshGLViews();
        });
        QObject::connect(glWidgetViews[i], SIGNAL(ElementActivated(int,int)), this, SLOT(RoRElementActivated(int,int)));
        QObject::connect(glWidgetViews[i], SIGNAL(ElementMoved(int,int)), this, SLOT(RoRElementMoved(int,int)));
    }
    for(int i=0; i<4; i++)
    {
        //Select tool in the 2D views: same as a click in 3D
        QObject::connect(glWidgetOViews[i], &GLWidgetOrtho::Picked2D, this, [this](int node, int beam, int mode)
        {
            Picked3D(node, beam, RoRNone, -1, mode);
            RefreshGLViews();
        });
        QObject::connect(glWidgetOViews[i], &GLWidgetOrtho::Activated, this, [this](int id) { LastOrthoView = id; });
        QObject::connect(glWidgetOViews[i], &GLWidgetOrtho::CinecamRectSelected, this, [this](int index) { CinecamRectSelected(index); });
    }
    for(int i=0; i<2; i++)
        QObject::connect(glWidgetViews[i], &GLWidget::CinecamRectSelected, this, [this](int index) { CinecamRectSelected(index); });
    for(int i=0; i<4; i++)
    {
        QObject::connect(glWidgetOViews[i], SIGNAL(NodeBeamUpdated()), this, SLOT(MainNodeBeamUpdated()));
        QObject::connect(glWidgetOViews[i], SIGNAL(SelectionUpdated()), this, SLOT(UpdateSelection()));
        QObject::connect(glWidgetOViews[i], &GLWidgetOrtho::RectSelectionDone, this, [this]()
        {
            CurrentNodeBeam->SelectedNodes2 = CurrentNodeBeam->SelectedNodes;
            RefreshGLViews();
        });
        QObject::connect(glWidgetOViews[i], SIGNAL(JBEAM_AddNodeO()), this, SLOT(JBEAM_AddNode()));
        QObject::connect(glWidgetOViews[i], SIGNAL(JBEAM_UpdateO()), this, SLOT(JBEAM_Update()));
        QObject::connect(glWidgetOViews[i], SIGNAL(AdjustBlueprint(int)), this, SLOT(AdjustBlueprint(int)));
    }
    for(int i=0; i<2; i++)
    {
        for(int i2=0; i2<4; i2++)
        {
            QObject::connect(glWidgetOViews[i2], SIGNAL(NodeBeamUpdated()), glWidgetViews[i], SLOT(updateGL()));
            QObject::connect(glWidgetViews[i], SIGNAL(NodeBeamUpdated()), glWidgetOViews[i2], SLOT(updateGL()));
        }
    }
    for(int i=0; i<4; i++)
    {
        int i2[7] = {0,1,2,3,0,1,2};
        QObject::connect(glWidgetOViews[i], SIGNAL(NodeBeamUpdated()), glWidgetOViews[i2[i+1]], SLOT(updateGL()));
        QObject::connect(glWidgetOViews[i], SIGNAL(NodeBeamUpdated()), glWidgetOViews[i2[i+2]], SLOT(updateGL()));
        QObject::connect(glWidgetOViews[i], SIGNAL(NodeBeamUpdated()), glWidgetOViews[i2[i+3]], SLOT(updateGL()));
    }

    JBEAMtabwidget = new QTabWidget;
    QObject::connect(JBEAMtabwidget, SIGNAL(currentChanged(int)), this, SLOT(JBEAMtabwidget_tabchanged(int)));

    LeftStackWidget = new QStackedWidget;
    LeftStackWidget->addWidget(ui->JBEAM);
    LeftStackWidget->addWidget(ui->tabWidget);
    ui->verticalLayout_2->addWidget(LeftStackWidget);

    //Create JBEAM textbox with linenumbers
    NewJbeamTextWidget(tr(""));
    JBEAMtextbox = JBEAMwidgets.at(0);

    ui->verticalLayout_9->addWidget(JBEAMtabwidget);
    ui->verticalLayout_9->addWidget(ui->widget); //Add widget containing buttons N, B and refresh


    CurrentBeamGroupi=0;
    RefreshLock=0;

    //Right click menu for beams list
    ui->treeWidget_2->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(ui->treeWidget_2, SIGNAL(customContextMenuRequested(const QPoint&)), this, SLOT(ShowContextMenu_Beams(const QPoint&)));

    //Install event filter
    qApp->installEventFilter(this);

    setFocusPolicy(Qt::StrongFocus);

    //Views combobox
    ui->comboBox_3_views->addItem("Top");
    ui->comboBox_3_views->addItem("Bottom");
    ui->comboBox_3_views->addItem("Front");
    ui->comboBox_3_views->addItem("Back");
    ui->comboBox_3_views->addItem("Right");
    ui->comboBox_3_views->addItem("Left");

    //Draw triangles by default
    ui->checkBox_2->setChecked(1);

    //Change glwidget cursors to crosscursor
    QCursor cursor;
    cursor.setShape(Qt::CrossCursor);
    for(int i=0; i<2 ;i++)
    {
        glWidgetViews[i]->setCursor(cursor);
    }
    for(int i=0; i<4 ;i++)
    {
        glWidgetOViews[i]->setCursor(cursor);
    }

    autosave.start(); //Start timer for autosave

    ui->treeWidget->header()->resizeSection(0,75); //Make node ID colum narrower in nodes tree widget

    //init StatusBar
    StatusBar_nodecount = new QLabel("Nodes: 99999");
    StatusBar_nodecount->setToolTip("Number of nodes");
    StatusBar_nodecount->setMinimumSize(StatusBar_nodecount->sizeHint());
    StatusBar_nodecount->setIndent(3);
    StatusBar_nodecount->setAlignment(Qt::AlignCenter);

    StatusBar_beamcount = new QLabel("Beams : 99999");
    StatusBar_beamcount->setToolTip("Number of beams");
    StatusBar_beamcount->setMinimumSize(StatusBar_beamcount->sizeHint());
    StatusBar_beamcount->setIndent(3);
    StatusBar_beamcount->setAlignment(Qt::AlignCenter);

    StatusBar_mode = new QLabel();
    StatusBar_mode->setToolTip("Coordinate system");
    StatusBar_info = new QLabel();
    ui->statusBar->addWidget(StatusBar_mode);
    ui->statusBar->addWidget(StatusBar_nodecount);
    ui->statusBar->addWidget(StatusBar_beamcount);
    ui->statusBar->addWidget(StatusBar_info);
    nodeCountChanged(CurrentNodeBeam->Nodes.size());
    beamCountChanged(CurrentNodeBeam->Beams.size());

    //Undo / redo (Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z) for all edits
    UndoTimer = new QTimer(this);
    UndoTimer->setSingleShot(true);
    UndoTimer->setInterval(400);
    QObject::connect(UndoTimer, &QTimer::timeout, this, [this]() { UndoCheckpoint(); });
    UndoAction = new QAction(tr("Undo"), this);
    UndoAction->setShortcut(QKeySequence::Undo);
    RedoAction = new QAction(tr("Redo"), this);
    RedoAction->setShortcuts(QList<QKeySequence>() << QKeySequence(Qt::CTRL | Qt::Key_Y) << QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z));
    QObject::connect(UndoAction, &QAction::triggered, this, [this]() { Undo(); });
    QObject::connect(RedoAction, &QAction::triggered, this, [this]() { Redo(); });
    if(ui->menuEdit->actions().isEmpty())
    {
        ui->menuEdit->addAction(UndoAction);
        ui->menuEdit->addAction(RedoAction);
    }
    else
    {
        QAction *first = ui->menuEdit->actions().first();
        ui->menuEdit->insertAction(first, UndoAction);
        ui->menuEdit->insertAction(first, RedoAction);
        ui->menuEdit->insertSeparator(first);
    }
    /* Edit > Select all: every node and every cinecam */
    {
        QAction *all = new QAction(tr("Select all"), this);
        all->setShortcut(QKeySequence::SelectAll);
        all->setShortcutContext(Qt::WindowShortcut);
        ui->menuEdit->insertAction(nullptr, all);
        QObject::connect(all, &QAction::triggered, this, [this]()
        {
            //a text field keeps its own Ctrl+A
            if(qobject_cast<QLineEdit*>(QApplication::focusWidget()) || qobject_cast<QPlainTextEdit*>(QApplication::focusWidget())
               || qobject_cast<QTextEdit*>(QApplication::focusWidget()))
            {
                QMetaObject::invokeMethod(QApplication::focusWidget(), "selectAll");
                return;
            }
            NodeBeam *nb = CurrentNodeBeam;
            nb->SelectedNodes.clear();
            for(int i=0; i<nb->Nodes.size(); i++) nb->SelectedNodes.append(nb->Nodes.at(i).GlobalID);
            nb->SelectedNodes2 = nb->SelectedNodes;
            nb->SelectedCinecams.clear();
            for(int i=0; i<nb->RoRExtra.Cinecams.size(); i++) nb->SelectedCinecams.append(i);
            if(!nb->SelectedCinecams.isEmpty()) CinecamRectSelected(0);
            else { nb->RoRSelectedKind = RoRNone; nb->RoRSelectedIndex = -1; }
            nb->Editing3D_CalculateSelectionCenter();
            ui->statusBar->showMessage(tr("Selected: %1 nodes, %2 cinecams").arg(nb->SelectedNodes.size()).arg(nb->SelectedCinecams.size()));
            RefreshGLViews();
        });
    }
    QObject::connect(ui->menuBar, &QMenuBar::triggered, this, [this](QAction *a)
    {
        if(a != UndoAction && a != RedoAction) UndoTimer->start();
    });
    qApp->installEventFilter(this);
    QTimer::singleShot(0, this, [this]() { UndoReset(); });

    //Rigs of Rods display options (stored in editor.ini)
    LoadRoRViewOptions();

    //RoR tabs: Components, Checks and Info in the left tab row, the display
    //settings as "Display" in the top tool row. Visible only after a RoR import.

    //Components: category check boxes switch the display, clicking an entry selects its nodes
    RoRTree = new QTreeWidget;
    RoRTree->setColumnCount(2);
    RoRTree->setHeaderLabels(QStringList() << tr("Component") << tr("Details"));
    RoRTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    ui->tabWidget->addTab(RoRTree, tr("Components"));
    QObject::connect(RoRTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column)
    {
        if(column != 0 || item->parent()) return;
        bool *option = reinterpret_cast<bool*>(item->data(0, Qt::UserRole + 1).value<quintptr>());
        if(!option) return;
        *option = (item->checkState(0) == Qt::Checked);
        SaveRoRViewOptions();
        for(int i=0; i<RoRDisplayRefresh.size(); i++) RoRDisplayRefresh.at(i)();
        RefreshGLViews();
    });
    QObject::connect(RoRTree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int)
    {
        const int kind = item->data(0, Qt::UserRole + 3).toInt();
        if(kind) SelectRoRElement(kind, item->data(0, Qt::UserRole + 4).toInt(), true);
        else
        {
            CurrentNodeBeam->RoRSelectedKind = RoRNone;
            SelectRoRNodes(item->data(0, Qt::UserRole).toStringList());
        }
    });
    QObject::connect(RoRTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int)
    {
        const int kind = item->data(0, Qt::UserRole + 3).toInt();
        if(kind) OpenRoRElementDialog(kind, item->data(0, Qt::UserRole + 4).toInt());
    });

    //Checks: list of the messages, shown on the left while the Checks tab
    //on top is open (no tab of its own, see BuildChecksTab)
    QWidget *checksPage = new QWidget;
    RoRChecksPage = checksPage;
    QVBoxLayout *checksLayout = new QVBoxLayout(checksPage);
    checksLayout->setContentsMargins(4, 4, 4, 4);
    RoRIssueTree = new QTreeWidget;
    RoRIssueTree->setColumnCount(2);
    RoRIssueTree->setHeaderLabels(QStringList() << tr("Check") << tr("Message"));
    RoRIssueTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    RoRIssueTree->setExpandsOnDoubleClick(false);   //a double click opens the message
    checksLayout->addWidget(RoRIssueTree);
    LeftStackWidget->addWidget(checksPage);
    QObject::connect(RoRIssueTree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int)
    {
        GlowCheckItem(item == ChecksGlowItem ? nullptr : item);   //click again: off
    });
    QObject::connect(RoRIssueTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) { ShowCheckDialog(item); });

    //Drivetrain panel: engine, gears, torque curve, brakes, driving aids (no tab:
    //shown on the left while the Drivetrain tab on top is open)
    RoREngineView = new QScrollArea;
    RoREngineView->setWidgetResizable(true);
    RoREngineView->setFrameShape(QFrame::NoFrame);
    LeftStackWidget->addWidget(RoREngineView);

    //Wheels panel (RoR mode): shown while the Wheels tab on top is open
    RoRWheelsView = new QScrollArea;
    RoRWheelsView->setWidgetResizable(true);
    RoRWheelsView->setFrameShape(QFrame::NoFrame);
    LeftStackWidget->addWidget(RoRWheelsView);

    //Info: part of the Vehicle tab (overview at its end), no tab of its own
    RoRInfoView = new QTextBrowser(this);
    RoRInfoView->hide();

    //Vehicle: tab on top, the general values of the file in the panel on the left
    RoRVehicleView = new QScrollArea;
    RoRVehicleView->setWidgetResizable(true);
    RoRVehicleView->setFrameShape(QFrame::NoFrame);
    LeftStackWidget->addWidget(RoRVehicleView);
    BuildVehicleTopPage();

    //Display settings in the top tool row
    QScrollArea *displayScroll = new QScrollArea;
    displayScroll->setWidgetResizable(true);
    displayScroll->setFrameShape(QFrame::NoFrame);
    displayScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    displayScroll->setWidget(BuildRoRDisplayPage());
    RoRDisplayTab = displayScroll;
    ui->EditorTab->addTab(displayScroll, tr("Display"));
    BuildRoRCreateTabs();
    BuildSectionTabs();
    BuildViewBar();
    BuildAnimBar();
    BuildBlueprintsTab();
    BuildStartPage();
    BuildPhysicsTabs();
    BuildChecksTab();
    /* Grid size into the snap options: it was on a page of the tool stack and
       vanished while Add (and other tools) showed their own page */
    {
        QFrame *f = ui->frame_2;
        f->resize(f->width() + 120, f->height());
        ui->label_7grids->setParent(f);
        ui->label_7grids->setGeometry(305, 20, 100, 30);
        ui->spinBox_grids->setParent(f);
        ui->spinBox_grids->setGeometry(305, 58, 100, 28);
        ui->label_7grids->show();
        ui->spinBox_grids->show();
    }
    BuildStructureTab();
    BuildAlignPanel();
    SortTopTabs();
    ui->spinBox_grids->setSuffix(" cm");
    ui->spinBox_grids->setToolTip(tr("Grid size: fine grid of the views and step of Snap to grid"));
    QObject::connect(ui->spinBox_grids, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { GridSizeChanged(); });
    GridSizeChanged();

    UpdateRoRAll();

    //View menu: show a page of the left tab widget (Beams/Script had no function)
    auto showLeftTab = [this](const QString &title)
    {
        if(LeftPanelOfTop(ui->EditorTab->currentWidget())) ui->EditorTab->setCurrentIndex(0);
        LeftStackWidget->setCurrentWidget(ui->tabWidget);
        for(int i=0; i<ui->tabWidget->count(); i++)
            if(ui->tabWidget->tabText(i) == title) ui->tabWidget->setCurrentIndex(i);
    };
    QObject::connect(ui->actionBeams, &QAction::triggered, this, [showLeftTab]() { showLeftTab("Beams"); });
    QObject::connect(ui->actionScript, &QAction::triggered, this, [showLeftTab]() { showLeftTab("Script"); });
    QAction *rorTreeAction = ui->menuView->addAction(tr("RoR components"));
    QObject::connect(rorTreeAction, &QAction::triggered, this, [this]() { if(LeftPanelOfTop(ui->EditorTab->currentWidget())) ui->EditorTab->setCurrentIndex(0); ShowRoRPage(0); });
    QAction *rorChecksAction = ui->menuView->addAction(tr("RoR checks"));
    QObject::connect(rorChecksAction, &QAction::triggered, this, [this]() { ShowRoRPage(1); });
    QAction *rorViewAction = ui->menuView->addAction(tr("RoR display options"));
    QObject::connect(rorViewAction, &QAction::triggered, this, [this]() { ShowRoRViewOptions(); });
    /* No View menu: its entries only open tabs and panels, which the tabs on
       top do. The actions stay in the window, so their shortcuts still work. */
    for(QAction *a : ui->menuView->actions()) addAction(a);
    ui->menuView->menuAction()->setVisible(false);

    //Swap editor axises for RoR if necessary
    if(AppSettings->readsetting("editor_mode") != "1")   //Rigs of Rods axes unless BeamNG was chosen
    {
        EditorMode = 1;
        CurrentNodeBeam->EditorMode = 1;
        ui->lineEdit_3->move(80,90);
        ui->lineEdit_4->move(80,50);
        ui->lineEdit_5->move(80,70);
        ui->lineEdit_movex->move(20,70);
        ui->lineEdit_movey->move(20,30);
        ui->lineEdit_movez->move(20,50);
        ui->lineEdit_rotatex->move(20,70);
        ui->lineEdit_rotatey->move(20,30);
        ui->lineEdit_rotatez->move(20,50);
        StatusBar_mode->setText(" ROR ");
    }
    else
    {
        EditorMode = 0;
        CurrentNodeBeam->EditorMode = 0;
        StatusBar_mode->setText(" BeamNG ");
    }

    //Update JBEAM textbox cursor locations
    //JBEAM_UpdateCursors(JBEAMtextbox->toPlainText());
    this->JBEAMtextbox->JBEAM_UpdateCursors();

    //Change Quad view default views
    glWidgetOViews[1]->setViewFront();
    glWidgetOViews[2]->setViewLeft();

    //Accept drops
    this->setAcceptDrops(true);

    //Set font to script log
    ui->textBrowser->setFont(QFont("Courier"));

    //Add splitter between the leftside tab view, and right
    //tab view where the OpenGL views are
    QSplitter *splitter3 = new QSplitter;
    splitter3->addWidget(ui->frame);
    splitter3->addWidget(ui->frame_11);
    ui->horizontalLayout_2->addWidget(splitter3);

    //Load user defined tools on Editor tab's toolbox
    for(int i=0; i<CurrentNodeBeam->ListTypes.size();i++)
    {
        ui->listWidget_2->addItem(CurrentNodeBeam->ListTypes.at(i).keyword);
    }
    ListType_id = -1;

    this->TexboxOutdated = &CurrentNodeBeam->TextBoxoutdated;

    /* Colors of the user interface (light, as in the concept). Set again
       after the window is shown, the first set does not reach all widgets. */
    //small arrow of the combo boxes (a styled drop-down has none of its own)
    QString arrowFile = QDir::temp().filePath("nbe_combo_arrow.png");
    {
        QPixmap pm(18, 12);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(85, 85, 85));
        p.drawPolygon(QPolygonF() << QPointF(3, 3) << QPointF(15, 3) << QPointF(9, 10));
        p.end();
        if(!pm.save(arrowFile, "PNG")) arrowFile.clear();
    }
    arrowFile = QDir::fromNativeSeparators(arrowFile);
    const QString theme = QString(
        "QWidget#centralWidget { background-color: #ececec; }"
        "QToolButton { background-color: #ffffff; border: 1px solid #cfcfcf; border-radius: 4px; color: #1d1d1d; padding: 4px; }"
        "QToolButton:hover { background-color: #eef4fb; border-color: #9cc3e6; }"
        "QToolButton:checked { background-color: #dbe9f6; border: 2px solid #2f7fc1; }"
        "QToolButton:disabled { background-color: #f3f3f3; color: #9a9a9a; }"
        "QPushButton { background-color: #ffffff; border: 1px solid #b8b8b8; border-radius: 3px; color: #1d1d1d; padding: 4px 10px; }"
        "QPushButton:hover { background-color: #eef4fb; border-color: #9cc3e6; }"
        "QPushButton:pressed, QPushButton:checked { background-color: #dbe9f6; border-color: #2f7fc1; }"
        "QPushButton:disabled { background-color: #f3f3f3; color: #9a9a9a; border-color: #d0d0d0; }"
        "QTabWidget::pane { border: 1px solid #c4c4c4; background: #f7f7f7; top: -1px; }"
        "QTabWidget > QStackedWidget > QWidget { background: #f7f7f7; }"
        "QScrollArea, QScrollArea > QWidget > QWidget { background: #f7f7f7; }"
        //well visible scroll bars (wide, dark handle)
        "QScrollBar:vertical { background: #dedede; width: 15px; margin: 0; border-left: 1px solid #c4c4c4; }"
        "QScrollBar:horizontal { background: #dedede; height: 15px; margin: 0; border-top: 1px solid #c4c4c4; }"
        "QScrollBar::handle:vertical { background: #7a7a7a; min-height: 32px; border-radius: 5px; margin: 2px 3px; }"
        "QScrollBar::handle:horizontal { background: #7a7a7a; min-width: 32px; border-radius: 5px; margin: 3px 2px; }"
        "QScrollBar::handle:hover { background: #4f4f4f; }"
        "QScrollBar::handle:pressed { background: #2f7fc1; }"
        "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"
        "QTabBar::tab { background: #dadada; border: 1px solid #c4c4c4; border-bottom: none;"
        "  border-top-left-radius: 4px; border-top-right-radius: 4px; min-width: 8ex; padding: 4px 10px; margin-right: 2px; color: #1d1d1d; }"
        "QTabBar::tab:hover { background: #e8eef5; }"
        "QTabBar::tab:selected { background: #f7f7f7; border-color: #b0b0b0; }"
        "QTabBar::tab:!selected { margin-top: 2px; }"
        //own frame for line edits: the native Windows one is redrawn on hover only
        //partly (lines of the neighbouring fields went missing)
        "QLineEdit { background: #ffffff; border: 1px solid #bdbdbd; border-radius: 2px; padding: 1px 3px; color: #1d1d1d;"
        "  selection-background-color: #2f7fc1; selection-color: #ffffff; }"
        "QLineEdit:hover { border-color: #9cc3e6; }"
        "QLineEdit:focus { border-color: #2f7fc1; }"
        "QLineEdit:disabled, QLineEdit:read-only { background: #f3f3f3; color: #8a8a8a; border-color: #d4d4d4; }"
        "QComboBox QLineEdit, QAbstractSpinBox QLineEdit { border: none; background: transparent; padding: 0; }"
        //the same for combo boxes (native hover frame, same redraw problem)
        "QComboBox { background: #ffffff; border: 1px solid #bdbdbd; border-radius: 2px; padding: 1px 4px; color: #1d1d1d; }"
        "QComboBox:hover { border-color: #9cc3e6; }"
        "QComboBox:focus { border-color: #2f7fc1; }"
        "QComboBox:disabled { background: #f3f3f3; color: #8a8a8a; border-color: #d4d4d4; }"
        "QComboBox::drop-down { border: none; width: 16px; }"
        "QComboBox::down-arrow { image: url(\"" + arrowFile + "\"); width: 9px; height: 6px; }"
        "QComboBox QAbstractItemView { background: #ffffff; border: 1px solid #bdbdbd; selection-background-color: #dbe9f6; selection-color: #1d1d1d; }"
        "QGroupBox { border: 1px solid #d0d0d0; border-radius: 4px; margin-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }");
    ui->centralWidget->setStyleSheet(theme);
    QTimer::singleShot(0, this, [this, theme]()
    {
        ui->centralWidget->setStyleSheet(QString());
        ui->centralWidget->setStyleSheet(theme);
    });
    statusBar()->setStyleSheet("QStatusBar { background: #ffffff; border-top: 1px solid #cfcfcf; }");

    /* File menu: project, Open Rigs of Rods with the last vehicles */
    ui->actionOpen->setText(tr("Open project ..."));
    ui->actionSave_As->setText(tr("Save project as ..."));
    ui->actionOpen->setEnabled(true);
    ui->actionSave_As->setEnabled(true);
    SaveProjectAction = new QAction(tr("Save project"), this);
    SaveProjectAction->setShortcut(QKeySequence::Save);
    SaveProjectAction->setStatusTip(tr("Saves the project with the sections and the reference model; the RoR file stays as it is"));
    ui->menuFile->insertAction(ui->actionSave_As, SaveProjectAction);
    QObject::connect(SaveProjectAction, &QAction::triggered, this, [this]() { SaveProject(); });
    {
        //start RoR with the vehicle (Settings > Rigs of Rods)
        QAction *test = new QAction(tr("Test in Rigs of Rods"), this);
        test->setShortcut(QKeySequence("Ctrl+T"));
        test->setStatusTip(tr("Saves the vehicle and starts Rigs of Rods with it"));
        ui->menuFile->insertAction(ui->actionImport_OBJ, test);
        ui->menuFile->insertSeparator(ui->actionImport_OBJ);
        QObject::connect(test, &QAction::triggered, this, [this]() { on_toolButton_27_clicked(); });
    }
    ApplyEditorPrefs();
    BuildRoRRecentMenu();
    LastVehicleMode = AppSettings->appsett->value("vehicle_mode", "ror").toString();
    SetRoRMode(PreferRoR()); //Settings > General: start as RoR or BeamNG editor
}

bool MainWindow::PreferRoR() const
{
    return AppSettings->appsett->value("vehicle_mode", "ror").toString() != "beamng";   //Rigs of Rods is the standard
}

MainWindow::~MainWindow()
{
    for(int i=0; i<4 ; i++)
    {
        delete glWidgetOViews[i];
    }

    for(int i=0; i<2 ; i++)
    {
        delete glWidgetViews[i];
    }

    delete AppSettings;
    delete CurrentNodeBeam;
    delete BeamProperties;
    delete ui;

}

void MainWindow::ShowContextMenu_Beams(const QPoint& position)
{
    QPoint globalPos = ui->treeWidget_2->mapToGlobal(position);

    QMenu BeamsMenu;
    BeamsMenu.addAction("Find beam");

    QAction* CurrentItem = BeamsMenu.exec(globalPos);
    if (CurrentItem)
    {
        if(CurrentItem->text() == "Find beam")
        {
            InputDialog inputdialog;
            inputdialog.FindBeam();
            inputdialog.exec();
            if(!inputdialog.ValuesOk)
            {
                QMessageBox msgBox;
                msgBox.setText("You must give two nodes that form the beam.");
                msgBox.exec();
            }
            else
            {
                for(int i = 0; i< CurrentNodeBeam->Beams.size(); i++)
                {
                    if(CurrentNodeBeam->Beams[i].Node1Name == inputdialog.valuesString[0])
                    {
                        if(CurrentNodeBeam->Beams[i].Node2Name == inputdialog.valuesString[1])
                        {
                            //Found it
                            qDebug() << "This beam exists";
                        }
                    }
                    else if(CurrentNodeBeam->Beams[i].Node2Name == inputdialog.valuesString[0])
                    {
                        if(CurrentNodeBeam->Beams[i].Node1Name == inputdialog.valuesString[1])
                        {
                            //Found it
                            qDebug() << "This beam exists";
                        }
                    }
                }

            }
        }

    }
}

//======================================
//--- File menu
//======================================
/* New empty file */
void MainWindow::on_actionNew_triggered()
{
    //File > New in RoR mode: ask what kind of vehicle (that opens a new vehicle file)
    static bool asking = false;
    if(!asking && sender() == ui->actionNew && PreferRoR())
    {
        asking = true;
        AskVehicleType();
        asking = false;
        return;
    }
    if(sender() == ui->actionNew) QTimer::singleShot(0, this, [this]() { ShowStartPage(false); });
    //physics test of the old vehicle: stop it and leave the Physics tab
    if(Physics)
    {
        PhysicsRun = 0;
        if(PhysicsTimer) PhysicsTimer->stop();
        if(PhysicsTopPage && ui->EditorTab->currentWidget() == PhysicsTopPage) ui->EditorTab->setCurrentIndex(0);
        Physics->Shown = false;
        Physics->Valid = false;
        Physics->N.clear(); Physics->B.clear(); Physics->S.clear();
        if(LeftStackWidget && LeftStackWidget->currentWidget() == PhysicsLeftPage) LeftStackWidget->setCurrentWidget(ui->tabWidget);
        if(PhysicsRebuildParts) PhysicsRebuildParts();
    }
    SetRoRMode(PreferRoR()); //vehicle type from Settings > General
    ProjectFile.clear();
    RefMeshPath.clear();
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    CurrentNodeBeam->clear();
    CurrentNodeBeam->ClearRoRVisuals();
    CurrentNodeBeam->JBEAM_temp.clear();
    CurrentNodeBeam->RoRGlowLine = -1;
    CurrentNodeBeam->RoRGlowNodes.clear();
    StopAnimPreview();
    AnimProp = AnimIndex = 0;
    if(AnimBar) AnimBar->hide();
    Section.Planes.clear();
    Section.Active = -1;
    Section.MeasureText.clear();
    UpdateSectionUI();
    //construction aids of the project: planes and blueprints
    for(int s=0; s<BlueprintSlots; s++) WorkPlanes.Prints[s] = PlaneBlueprint();
    for(int a=0; a<3; a++) { WorkPlanes.Show[a] = false; WorkPlanes.Offset[a] = 0.0f; }
    WorkPlanes.Symmetric = WorkPlanes.Work = -1;
    for(auto &f : ViewBarRefresh) f();
    WorkPlanes.PrintSelected = 0;
    WorkPlanes.PrintCalib = 0;
    UpdateBlueprintsUI();
    for(int i=0; i<4; i++)
        for(QString &f : glWidgetOViews[i]->blueprint_file) f.clear();   //pictures of the old orthographic blueprint dialog
    UpdateRoRAll();
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->updateGL();
    }
    ui->treeWidget->clear();
    ui->treeWidget_2->clear();
    ui->actionReload->setEnabled(false);

    JBEAMtextbox->ResetContents();
    *TexboxOutdated = 0;
    CurrentNodeBeam->RoRSelectedKind = RoRNone;
    CurrentNodeBeam->RoRSelectedIndex = -1;
    nodeCountChanged(0);
    beamCountChanged(0);
    for(int i=0; i<2; i++) glWidgetViews[i]->TextOverlay.clear();
    RefreshGLViews();
    setWindowTitle(EditorTitle);
}

/* File menu / Import RoR NB triggered */
void MainWindow::on_actionImport_Rigs_of_Rods_triggered()
{
    //Start in the folder of the last RoR import (stored in user.ini)
    QString lastDir = AppSettings->appsett->value("last_ror_import_dir").toString();
    QString fileName = QFileDialog::getOpenFileName(this, tr("Open Rigs of Rods file"), lastDir,
        RoRFileFilters(true).join(";;"));
    if(!fileName.isEmpty()) OpenRoRFile(fileName);
}

/* Open a RoR vehicle (text: from a project instead of the file) */
void MainWindow::OpenRoRFile(const QString &fileName, const QString *text)
{
    CurrentNodeBeam->JBEAM_temp.clear();
    AppSettings->appsett->setValue("last_ror_import_dir", QFileInfo(fileName).absolutePath());
    if(!text) AddRecentFile(fileName);   //File > Open Rigs of Rods and the start page
    AppSettings->appsett->sync();
    //Open = start from an empty project (the old import mixed the file into the current one)
    on_actionNew_triggered();
    CurrentNodeBeam->JBEAM_temp.clear();
    CurrentNodeBeam->RoRGlowLine = -1;
    CurrentNodeBeam->RoRGlowNodes.clear();
    CurrentNodeBeam->ImportNBFile(fileName, text);
    setWindowTitle(EditorTitle + " - " + QFileInfo(fileName).fileName());
    LoadRoRMeshesUI();

    MainNodeBeamUpdated();
    JBEAM_AddFromTemp();
    RunRoRChecksUI();
    SetRoRMode(true);
    ShowStartPage(false);
    ShowRoRPage(0); //Components
    if(!CurrentNodeBeam->RoRExtra.Wheels.isEmpty()) FillRoRWheelPanel(0); //new wheels like the file's
    //the whole vehicle in the 3D views, once the panels have their size
    QTimer::singleShot(50, this, [this]() { for(int i=0; i<2; i++) glWidgetViews[i]->ResetView(); });
    //Widen the left panel so all RoR tabs fit without scroll buttons
    QTimer::singleShot(0, this, [this]()
    {
        QSplitter *splitter = qobject_cast<QSplitter*>(ui->frame->parentWidget());
        if(!splitter || splitter->count() < 2) return;
        QTabBar *bar = ui->tabWidget->tabBar();
        int need = 24;
        for(int i=0; i<bar->count(); i++) if(bar->isTabVisible(i)) need += bar->tabRect(i).width();
        QList<int> sizes = splitter->sizes();
        int total = sizes.at(0) + sizes.at(1);
        need = qMin(need, total*45/100);
        if(sizes.at(0) >= need) return;
        splitter->setSizes(QList<int>() << need << total - need);
    });
}

/* File > Open Rigs of Rods: "Browse ..." and the last 10 vehicles */
void MainWindow::BuildRoRRecentMenu()
{
    RoRRecentMenu = new QMenu(tr("Open Rigs of Rods"), this);
    RoRRecentMenu->setIcon(ui->actionImport_Rigs_of_Rods->icon());
    ui->menuFile->insertMenu(ui->actionImport_Rigs_of_Rods, RoRRecentMenu);
    ui->menuFile->removeAction(ui->actionImport_Rigs_of_Rods);
    ui->actionImport_Rigs_of_Rods->setText(tr("Browse ..."));
    QObject::connect(RoRRecentMenu, &QMenu::aboutToShow, this, [this]()
    {
        RoRRecentMenu->clear();
        RoRRecentMenu->addAction(ui->actionImport_Rigs_of_Rods);
        const QStringList recent = AppSettings->appsett->value("ror_recent").toStringList();
        if(!recent.isEmpty()) RoRRecentMenu->addSeparator();
        for(int i=0; i<recent.size() && i<10; i++)
        {
            const QString path = recent.at(i);
            QAction *a = RoRRecentMenu->addAction(QString("&%1  %2").arg(i + 1).arg(QFileInfo(path).fileName()));
            a->setToolTip(path);
            a->setStatusTip(path);
            a->setEnabled(QFileInfo::exists(path));
            QObject::connect(a, &QAction::triggered, this, [this, path]() { OpenRecentFile(path); });
        }
        if(!recent.isEmpty())
        {
            RoRRecentMenu->addSeparator();
            QAction *clear = RoRRecentMenu->addAction(tr("Clear list"));
            QObject::connect(clear, &QAction::triggered, this, [this]()
            {
                AppSettings->appsett->setValue("ror_recent", QStringList());
                AppSettings->appsett->sync();
            });
        }
    });
    RoRRecentMenu->setToolTipsVisible(true);
}

/* File menu / Save as BeamNG JBEAM triggered */
void MainWindow::on_actionExport_to_BeamNG_triggered()
{
    QElapsedTimer Timer;

    QString fileName = QFileDialog::getSaveFileName(this, "Export to JBeam",QDir::currentPath(),"BeamNG file (*.jbeam);;All files (*.*)",0,QFileDialog::DontUseNativeDialog);
    if (!fileName.isEmpty())
    {
        JBEAM_UpdateAllNodes();
        Timer.start();
        //CurrentNodeBeam->ExportBeamNG(fileName);

        if(CurrentNodeBeam->JBEAM_SaveAs(fileName,JBEAMtextbox->toPlainText()))
        {
            QStringList filepath = fileName.split('/');
            QString title = filepath.last() + " - " + EditorTitle;
            setWindowTitle(title);

            //JBEAM_Filepath = fileName;
            JBEAMtextbox->SetFilePath(fileName);
            ui->actionReload->setEnabled(true);
            JBEAMtabwidget->setTabText(JBEAMtabwidget->currentIndex(),JBEAMtextbox->FileName);
        }

        int result = Timer.elapsed();
        QString resultt = "File exporting finished in ";
        resultt.append(QString::number(result));
        resultt.append(" ms.");
        ui->statusBar->showMessage(resultt,10000);
    }
}

/* File menu / BeamNG quick save */
void MainWindow::on_actionSave_triggered()
{
    //QString fileName = JBEAM_Filepath;
    QString fileName = JBEAMtextbox->FullFilePath;
    if ((!fileName.isEmpty() && (ui->actionReload->isEnabled())))
    {
        JBEAM_UpdateAllNodes();
        if(CurrentNodeBeam->JBEAM_SaveAs(fileName,JBEAMtextbox->toPlainText()))
        {
            QString resultt = "JBEAM saved ";
            ui->statusBar->showMessage(resultt,10000);
        }
    }
    else on_actionExport_to_BeamNG_triggered();
}

/* File dialog filters for the Rigs of Rods file types */
QStringList MainWindow::RoRFileFilters(bool open)
{
    QStringList f;
    if(open) f << tr("All Rigs of Rods files (*.truck *.car *.airplane *.boat *.load *.trailer *.train *.fixed)");
    f << tr("Truck (*.truck)") << tr("Car (*.car)") << tr("Airplane (*.airplane)") << tr("Boat (*.boat)")
      << tr("Load (*.load)") << tr("Trailer (*.trailer)") << tr("Train (*.train)") << tr("Fixed (*.fixed)");
    if(open) f << tr("All files (*.*)");
    return f;
}

/* File menu / Save As Rigs of Rods: keeps everything of the opened file
   and only updates nodes and beams (see NodeBeam::SaveRoRAs) */
void MainWindow::on_actionExport_to_Rigs_of_Rods_triggered()
{
    const QStringList filters = RoRFileFilters(false);
    const QString source = CurrentNodeBeam->RoRExtra.Info.SourceFile;
    const bool haveSource = !CurrentNodeBeam->RoRExtra.Info.SourceText.isEmpty();

    //Start with the name and type of the opened file
    QString start = AppSettings->appsett->value("last_ror_import_dir").toString();
    QString suffix = "truck";
    if(haveSource)
    {
        start = source;
        suffix = QFileInfo(source).suffix().toLower();
    }
    QFileDialog dialog(this, tr("Save As Rigs of Rods file"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters(filters);
    for(int i=0; i<filters.size(); i++)
        if(filters.at(i).contains("*." + suffix + ")")) dialog.selectNameFilter(filters.at(i));
    dialog.setDefaultSuffix(suffix);
    QObject::connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog](const QString &filter)
    {
        QRegularExpressionMatch m = QRegularExpression("\\*\\.(\\w+)").match(filter);
        if(m.hasMatch()) dialog.setDefaultSuffix(m.captured(1));
    });
    //the folder of the loaded file (also for a new vehicle: its intended folder)
    if(QFileInfo(start).isDir()) dialog.setDirectory(start);
    else
    {
        dialog.setDirectory(QFileInfo(start).absolutePath());
        dialog.selectFile(QFileInfo(start).fileName());
    }
    if(dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    QString fileName = dialog.selectedFiles().first();

    //Add the extension of the chosen type if the name has none of the RoR types
    static const QStringList types = {"truck", "car", "airplane", "boat", "load", "trailer", "train", "fixed"};
    if(!types.contains(QFileInfo(fileName).suffix().toLower()))
    {
        QRegularExpressionMatch m = QRegularExpression("\\*\\.(\\w+)").match(dialog.selectedNameFilter());
        fileName += "." + (m.hasMatch() ? m.captured(1) : QString("truck"));
    }
    AppSettings->appsett->setValue("last_ror_import_dir", QFileInfo(fileName).absolutePath());
    AppSettings->appsett->sync();

    if(!haveSource)
    {
        //Nothing opened from RoR (e.g. a JBEAM project): only nodes and beams can be written
        QMessageBox::information(this, tr("Save As Rigs of Rods"),
            tr("No Rigs of Rods file is open, so only nodes and beams are written\n"
               "(with default globals, cameras and cinecam)."));
        CurrentNodeBeam->ExportRoR(fileName);
        ui->statusBar->showMessage(tr("Saved %1 (nodes and beams only)").arg(QFileInfo(fileName).fileName()), 8000);
        return;
    }
    QString summary;
    BackupFile(fileName);   //file.truck.bak before it is overwritten (Settings > Saving)
    if(!CurrentNodeBeam->SaveRoRAs(fileName, summary))
    {
        QMessageBox::warning(this, tr("Save As Rigs of Rods"), summary);
        return;
    }
    ui->statusBar->showMessage(summary, 20000);
    setWindowTitle(EditorTitle + " - " + QFileInfo(fileName).fileName());
    //removed nodes renumber the nodes after them (in the file and in the editor)
    MainNodeBeamUpdated();
    UpdateRoRAll();
    RefreshGLViews();
    if(summary.contains("CHECK:"))
        QMessageBox::information(this, tr("Save As Rigs of Rods"),
            tr("Some lines used removed nodes; the nearest node is used now - please check them:\n\n%1").arg(summary));
}

//Nodes in tree widget to boxes below.
void MainWindow::on_treeWidget_itemSelectionChanged()
{
    if(ui->treeWidget->currentItem()!=NULL)
    {
        if(ui->treeWidget->currentItem()->text(2) == "Group")
        {

        }
        else
        {
            if(CurrentNodeBeam->Nodes.size()>ui->treeWidget->currentItem()->text(0).toInt())
            {
                int TempNodeID = ui->treeWidget->currentItem()->text(0).toInt();
                ui->lineEdit_2->setText(RoRMode ? CurrentNodeBeam->RoRNodeOptions(CurrentNodeBeam->Nodes[TempNodeID].NodeName)
                                                : CurrentNodeBeam->Nodes[TempNodeID].Properties);
                ui->lineEdit_3->setText(QString::number(CurrentNodeBeam->Nodes[TempNodeID].locX));
                ui->lineEdit_4->setText(QString::number(CurrentNodeBeam->Nodes[TempNodeID].locY));
                ui->lineEdit_5->setText(QString::number(CurrentNodeBeam->Nodes[TempNodeID].locZ));
                ui->lineEdit_nodename->setText(CurrentNodeBeam->Nodes[TempNodeID].NodeName);
                ui->label_6nodeID->setText(QString::number(CurrentNodeBeam->Nodes[TempNodeID].GlobalID));
                CurrentNodeBeam->ActiveNode = TempNodeID;
                ui->pushButton_5->setEnabled(1);
            }
        }
    }

    if(!RefreshLock)
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->updateGL();
        }
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->updateGL();
        }


        qDebug() << "Updating SELECTION";
        CurrentNodeBeam->SelectedNodes.clear();
        for(int i=0; i<ui->treeWidget->selectedItems().size(); i++)
        {
            if(ui->treeWidget->selectedItems()[i]->text(2) != "Group")
            {
                CurrentNodeBeam->SelectedNodes.append(ui->treeWidget->selectedItems()[i]->text(0).toInt());
                qDebug() << ui->treeWidget->selectedItems()[i]->text(0);
                qDebug() << CurrentNodeBeam->SelectedNodes[i];
            }
        }
    }


}
//Beams tree widget
void MainWindow::on_treeWidget_2_itemSelectionChanged()
{
    if(!RefreshLock)
    {
    if(ui->treeWidget_2->currentItem()->text(2) == "Group")
    {

    }
    else
    {
        if(CurrentNodeBeam->Beams.size()>ui->treeWidget_2->currentItem()->text(4).toInt())
        {
        ui->lineEdit_6->setText(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node1Name);
        ui->lineEdit_7->setText(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node2Name);
        {
            const int bi = ui->treeWidget_2->currentItem()->text(4).toInt();
            const RoRBeamAttr *ra = RoRMode ? CurrentNodeBeam->RoRAttrOf(bi) : nullptr;   //RoR: options, limit
            ui->lineEdit_8->setText(ra ? ra->Props : CurrentNodeBeam->Beams[bi].Properties);
        }
        CurrentNodeBeam->ActiveBeam = ui->treeWidget_2->currentItem()->text(4).toInt();

        //For testing purposes, line where's beam information...
        if(CurrentNodeBeam->Beams[CurrentNodeBeam->ActiveBeam].draw == 1)
        {
            QString BeamIDs;
            BeamIDs.clear();
            BeamIDs.append(QString::number(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node1GlobalID));
            BeamIDs.append(", ");
            BeamIDs.append(QString::number(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node2GlobalID));
            BeamIDs.append(", ");
            if(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node1GlobalID < CurrentNodeBeam->Nodes.size())
            {
                BeamIDs.append(CurrentNodeBeam->Nodes[CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node1GlobalID].NodeName);
            }
            else
            {
                BeamIDs.append(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node1Name);
            }
            BeamIDs.append(", ");
            if(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node2GlobalID < CurrentNodeBeam->Nodes.size())
            {
                BeamIDs.append(CurrentNodeBeam->Nodes[CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node2GlobalID].NodeName);
            }
            else
            {
                BeamIDs.append(CurrentNodeBeam->Beams[ui->treeWidget_2->currentItem()->text(4).toInt()].Node2Name);
            }

            ui->label_9->setText(BeamIDs);
        }

        //qDebug()<< "Active beam is "<< CurrentNodeBeam->ActiveBeam;
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->updateGL();
        }
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->updateGL();
        }
        }
    }

    CurrentNodeBeam->SelectedBeams.clear();
    for(int i=0; i<ui->treeWidget_2->selectedItems().size(); i++)
    {
        if(ui->treeWidget_2->selectedItems()[i]->text(2) == "Group")
        {

        }
        else
        {
            if(CurrentNodeBeam->Beams[ui->treeWidget_2->selectedItems()[i]->text(4).toInt()].draw == 1)
            {
                CurrentNodeBeam->SelectedBeams.append(ui->treeWidget_2->selectedItems()[i]->text(4).toInt());
                qDebug() << CurrentNodeBeam->SelectedBeams[i];
            }
        }
    }
    if(CurrentNodeBeam->ActiveBeam < CurrentNodeBeam->Beams.size())
    {
        if(CurrentNodeBeam->Beams[CurrentNodeBeam->ActiveBeam].HasBeamDefs)
        {
            QString message = "Beam arguments are : ";
            message.append(CurrentNodeBeam->BeamDefaults[CurrentNodeBeam->Beams[CurrentNodeBeam->ActiveBeam].BeamDefsID].Name);
            ui->statusBar->showMessage(message,10000);
        }
    }

    }

}


//Apply node changes
void MainWindow::on_pushButton_5_clicked()
{
    NodeBeam *nb = CurrentNodeBeam;
    const int TempNodeID = ui->label_6nodeID->text().toInt();
    if(TempNodeID < 0 || TempNodeID >= nb->Nodes.size()) { return; }
    float xyz[3];
    QLineEdit *edits[3] = {ui->lineEdit_3, ui->lineEdit_4, ui->lineEdit_5};
    for(int i=0; i<3; i++)
    {
        bool ok = false;
        xyz[i] = edits[i]->text().trimmed().toFloat(&ok);
        if(!ok || !qIsFinite(xyz[i]))
        {
            QMessageBox::warning(this, tr("Node"), tr("'%1' is not a number (decimals with a point)").arg(edits[i]->text()));
            return;
        }
    }
    const QString old = nb->Nodes.at(TempNodeID).NodeName, name = ui->lineEdit_nodename->text().trimmed();
    QString why;
    if(RoRMode && !nb->SetRoRNodeOptions(old, ui->lineEdit_2->text().trimmed(), why))
    {
        QMessageBox::warning(this, tr("Node"), tr("Options: %1").arg(why));
        return;
    }
    if(!nb->RenameNode(TempNodeID, name, why))
    {
        QMessageBox::warning(this, tr("Node"), tr("Name: %1").arg(why));
        return;
    }
    if(name != old)
    {
        //the text of the views knows the nodes by their names
        for(JBEAM_TextBox *box : JBEAMwidgets)
        {
            QString text = box->toPlainText();
            const QString now = text.replace("\"" + old + "\"", "\"" + name + "\"");
            if(now != box->toPlainText()) { box->setPlainText(now); }
        }
        UpdateRoRAll();
    }
    nb->Nodes[TempNodeID].locX = xyz[0];
    nb->Nodes[TempNodeID].locY = xyz[1];
    nb->Nodes[TempNodeID].locZ = xyz[2];
    nb->Nodes[TempNodeID].Properties = ui->lineEdit_2->text().trimmed();
    *TexboxOutdated = 1;
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->updateGL();
    }
    MainNodeBeamUpdated();

}

//Signal from GLWidget's, to refresh GUI
void MainWindow::MainNodeBeamUpdated()
{
    int i3 = 0;
    qDebug() << "Refreshing tree widgets";
    ui->treeWidget->clear();
    for(int i2=0; i2<CurrentNodeBeam->NodeGroups.size(); i2++)
    {

        item2 = new QTreeWidgetItem();
        item2->setText(1, CurrentNodeBeam->NodeGroups[i2].NodeGroupName);
        item2->setText(2, "Group");
        item2->setText(3, QString::number(CurrentNodeBeam->NodeGroups[i2].NodeGroupID));
        //qDebug() << "lisätään node " << CurrentNodeBeam->NodeGroups[i2].NodeAmount;
        for(int i=0; i<CurrentNodeBeam->NodeGroups[i2].NodeAmount; i++)
        {
            item = new QTreeWidgetItem();
            item->setText(0, QString::number(CurrentNodeBeam->Nodes[i3].GlobalID));
            item->setText(1, CurrentNodeBeam->Nodes[i3].NodeName);
            item2->addChild(item);
            //qDebug() << CurrentNodeBeam->Nodes[i3].GlobalID << ", " << CurrentNodeBeam->Nodes[i3].NodeName;
            i3++;

        }
        ui->treeWidget->addTopLevelItem(item2);

    }

    for (int i = 0; i < ui->treeWidget->topLevelItemCount(); i++)
    {
       QTreeWidgetItem *item =  ui->treeWidget->topLevelItem ( i );
        if(CurrentNodeBeam->NodeGroups[i].draw==1) item->setExpanded(1);
    }

    /* Refresh beams tree widget */
    i3=0;
    const QVector<const RoRBeamAttr*> rorAttrs = RoRMode ? CurrentNodeBeam->RoRAttrList() : QVector<const RoRBeamAttr*>();
    ui->treeWidget_2->clear();
    for(int i2=0; i2<CurrentNodeBeam->BeamGroups.size(); i2++)
    {

        /* Type 1000 for beam Groups */
        item2 = new QTreeWidgetItem(1000);
        item2->setText(0, CurrentNodeBeam->BeamGroups[i2].BeamGroupName);
        item2->setText(2, "Group");
        item2->setText(3, QString::number(CurrentNodeBeam->BeamGroups[i2].BeamGroupID));
        for(int i=0; i<CurrentNodeBeam->BeamGroups[i2].BeamAmount; i++)
        {
            /* Type 1100 for beams */
            item = new QTreeWidgetItem(1100);
            QString CurrentLine = CurrentNodeBeam->Beams[i3].Node1Name;
            CurrentLine.append(", ");
            CurrentLine.append(CurrentNodeBeam->Beams[i3].Node2Name);
            //RoR: options, limit and beam defaults block
            if(i3 < rorAttrs.size() && rorAttrs.at(i3))
            {
                const RoRBeamAttr *a = rorAttrs.at(i3);
                if(!a->Props.isEmpty()) CurrentLine += "   [" + a->Props + "]";
                if(a->Block > 0) CurrentLine += QString("   #%1").arg(a->Block);
            }
            item->setText(0,CurrentLine);
            item->setText(3, QString::number(CurrentNodeBeam->Beams[i3].BeamGroupID));
            item->setText(4,QString::number(i3));
            item->setText(5, "Beam");
            item2->addChild(item);
            i3++;
        }
        ui->treeWidget_2->addTopLevelItem(item2);

    }

    for (int i = 0; i < ui->treeWidget_2->topLevelItemCount(); i++)
    {
        QTreeWidgetItem *item =  ui->treeWidget_2->topLevelItem ( i );
        if(CurrentNodeBeam->BeamGroups[i].draw==1) item->setExpanded(1);
    }

    /* Update node groups in Add nodes box */
    ui->comboBox_2->clear();
    for(int i=0; i<CurrentNodeBeam->NodeGroups.size(); i++)
    {
        ui->comboBox_2->addItem(CurrentNodeBeam->NodeGroups[i].NodeGroupName);
    }
    ui->comboBox_2->setCurrentIndex(CurrentNodeGroupi);

    /* Update beam groups in Add beams box */
    ui->comboBox->clear();
    for(int i=0; i<CurrentNodeBeam->BeamGroups.size(); i++)
    {
        ui->comboBox->addItem(CurrentNodeBeam->BeamGroups[i].BeamGroupName);
    }
    ui->comboBox->setCurrentIndex(CurrentBeamGroupi);

    /*
     * Auto save disabled
    if(autosave.elapsed()>60000)
    {
        CurrentNodeBeam->SaveAs("autosave.beamproj");
        ui->statusBar->showMessage("Autosave: vehicle saved", 1000);
        autosave.restart();
    }
    */

}

/* Create new node group */
void MainWindow::on_pushButton_13_clicked()
{
    bool ok;
         QString text = QInputDialog::getText(this, tr("New Nodegroup"),
                                              tr("New nodegroup name:"), QLineEdit::Normal,
                                              "New Group", &ok);
         if (ok && !text.isEmpty())
         {
             qDebug()<<"Creating new node group.";
             CurrentNodeBeam->NodeGroups.resize(CurrentNodeBeam->NodeGroups.size()+1);
             CurrentNodeBeam->NodeGroups[CurrentNodeBeam->NodeGroups.size()-1].NodeGroupName = text;
             CurrentNodeBeam->NodeGroups[CurrentNodeBeam->NodeGroups.size()-1].NodeGroupID = CurrentNodeBeam->NodeGroups.size()-1;
             CurrentNodeBeam->NodeGroups[CurrentNodeBeam->NodeGroups.size()-1].draw=1;
             MainNodeBeamUpdated();
         }
}

/* Create new beam group */
void MainWindow::on_pushButton_16_clicked()
{
    bool ok;
         QString text = QInputDialog::getText(this, tr("New Beamgroup"),
                                              tr("New beamgroup name:"), QLineEdit::Normal,
                                              "New Group", &ok);
         if (ok && !text.isEmpty())
         {
             QStringList items;
             items << tr("At the end of the beams list") << tr("Before Current beam");
             QString item = QInputDialog::getItem(this, tr("Creating a new beam group."),
                                                  tr("Where to create a new group:"), items, 0, false, &ok);
             if (ok && !item.isEmpty())
             {
                 if(item == "At the end of the beams list")
                 {
                     qDebug()<<"Creating a new beam group.";
                     CurrentNodeBeam->BeamGroups.resize(CurrentNodeBeam->BeamGroups.size()+1);
                     CurrentNodeBeam->BeamGroups[CurrentNodeBeam->BeamGroups.size()-1].BeamGroupName = text;
                     CurrentNodeBeam->BeamGroups[CurrentNodeBeam->BeamGroups.size()-1].BeamGroupID = CurrentNodeBeam->BeamGroups.size()-1;
                     CurrentNodeBeam->BeamGroups[CurrentNodeBeam->BeamGroups.size()-1].draw=1;
                     MainNodeBeamUpdated();
                 }
                 else
                 {
                    int TempBeamIndex = ui->treeWidget_2->currentItem()->text(4).toInt();
                    for(int i=TempBeamIndex; i<CurrentNodeBeam->Beams.size();i++)
                    {
                        CurrentNodeBeam->Beams[i].BeamGroupID++;
                        qDebug()<<"Increasing number to " << CurrentNodeBeam->Beams[i].BeamGroupID;
                    }

                    int TempBeamGroupIndex = CurrentNodeBeam->Beams[TempBeamIndex].BeamGroupID+1;
                    CurrentNodeBeam->TempBeamGroup.BeamGroupName = text;
                    CurrentNodeBeam->TempBeamGroup.BeamGroupID = TempBeamGroupIndex-1;
                    CurrentNodeBeam->TempBeamGroup.draw=1;
                    CurrentNodeBeam->BeamGroups.insert(TempBeamGroupIndex-1,CurrentNodeBeam->TempBeamGroup);

                    for(int i=TempBeamGroupIndex; i< CurrentNodeBeam->BeamGroups.size();i++)
                    {
                        CurrentNodeBeam->BeamGroups[i].BeamGroupID++;
                    }
                    for(int i=0; i< CurrentNodeBeam->BeamGroups.size();i++)
                    {
                        CurrentNodeBeam->BeamGroups[i].BeamAmount=0;
                    }
                    for(int i = 0; i<CurrentNodeBeam->Beams.size();i++)
                    {
                        qDebug() << "Current beam " <<CurrentNodeBeam->Beams[i].BeamGroupID << ", " << CurrentNodeBeam->Beams[i].Node1Name << ", " << CurrentNodeBeam->Beams[i].Node2Name;
                        for(int i2=0; i2<CurrentNodeBeam->BeamGroups.size();i2++)
                        {
                            qDebug()<< CurrentNodeBeam->BeamGroups[i2].BeamGroupID << " and " << CurrentNodeBeam->Beams[i].BeamGroupID ;
                            if(CurrentNodeBeam->Beams[i].BeamGroupID == CurrentNodeBeam->BeamGroups[i2].BeamGroupID)
                            {
                                CurrentNodeBeam->BeamGroups[i2].BeamAmount++;
                                break;
                            }
                        }
                    }

                    MainNodeBeamUpdated();

                 }
             }
         }

}

void MainWindow::on_treeWidget_itemCollapsed(QTreeWidgetItem *item)
{
    CurrentNodeBeam->NodeGroups[item->text(3).toInt()].draw=0;
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }

}

void MainWindow::on_treeWidget_itemExpanded(QTreeWidgetItem *item)
{
    /*
    CurrentNodeBeam->NodeGroups[item->text(3).toInt()].draw=1;
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
        qDebug() << "updating gl " << i;
    }
    */
}

/* Beams Tree Widget */
void MainWindow::on_treeWidget_2_itemCollapsed(QTreeWidgetItem *item)
{
    CurrentNodeBeam->BeamGroups[item->text(3).toInt()].draw=0;
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }
}

void MainWindow::on_treeWidget_2_itemExpanded(QTreeWidgetItem *item)
{
    if(!RefreshLock)
    {
        if(item->text(3).toInt()<CurrentNodeBeam->BeamGroups.size()) CurrentNodeBeam->BeamGroups[item->text(3).toInt()].draw=1;
    }
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }
}

//Add nodes button
void MainWindow::on_pushButton_6_clicked()
{



}
//Z coordinate
void MainWindow::on_lineEdit_zcoordinate_textChanged(const QString &arg1)
{
    bool ok=0;
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->Zcoordinate = ui->lineEdit_zcoordinate->text().toFloat(&ok);
    }
    if(!ok)
    {
        if(ui->lineEdit_zcoordinate->text()=="-");
        else
        {
            ui->lineEdit_zcoordinate->setText("0");
            for(int i=0; i<4; i++)
            {
                glWidgetOViews[i]->Zcoordinate=0;
            }
            QMessageBox msgBox;
            msgBox.setText("The Z coordinate must be a number.");
            msgBox.exec();
        }
    }
}
//Snap to grid checkbox
void MainWindow::on_checkBox_gridsnap_stateChanged(int arg1)
{
    if(ui->checkBox_gridsnap->isChecked())
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->SnapToGrid = 1;
            glWidgetOViews[i]->updateGL();
        }
    }
    else
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->SnapToGrid = 0;
            glWidgetOViews[i]->updateGL();
        }
    }
}
/* Grid size (cm): fine grid of the 3D and 2D views, step of "Snap to grid".
   Connected in the constructor with the int signal of the spin box (the
   QString signal is deprecated and may be missing in a Qt build). */
void MainWindow::GridSizeChanged()
{
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->GridSize = ui->spinBox_grids->value()*0.01;
        glWidgetOViews[i]->updateGL();
    }
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->GridSize = ui->spinBox_grids->value()*0.01f;
        glWidgetViews[i]->updateGL();
    }
}

/* Choosing beam group to add beams in */
void MainWindow::on_comboBox_currentIndexChanged(const QString &arg1)
{

}

/* Zoom the 3D view */
void MainWindow::on_spinBox_valueChanged(int arg1)
{
    float ZoomF = 1.0f;
    ZoomF = ZoomF/(arg1*0.01f);
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->ZoomFactor = ZoomF;
    }
    emit ZoomChanged();

}

/* Change beam group */
void MainWindow::on_comboBox_currentIndexChanged(int index)
{
    ui->toolButton_12->setEnabled(1);
}

void MainWindow::on_toolButton_12_clicked()
{
    CurrentBeamGroupi=ui->comboBox->currentIndex();
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->CurrentBeamGroup=ui->comboBox->currentIndex();
    }
    ui->toolButton_12->setEnabled(0);
}


/* Enable node group apply button, when combobox index has changed */
void MainWindow::on_comboBox_2_currentIndexChanged(const QString &arg1)
{
    ui->toolButton_13->setEnabled(1);
}


void MainWindow::on_pushButton_19_clicked()
{

}
/* Apply node group change button */
void MainWindow::on_toolButton_13_clicked()
{
    CurrentNodeGroupi=ui->comboBox_2->currentIndex();
    ui->toolButton_13->setEnabled(0);
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->CurrentNodeGroup=ui->comboBox_2->currentIndex();
    }
}

/* Toggle rectangle selection */
void MainWindow::on_pushButton_9_clicked()
{




}

/* Hide all / Show all nodes */
void MainWindow::on_pushButton_20_clicked()
{
    if(ui->pushButton_20->text() == "Hide all")
    {
        ui->treeWidget->collapseAll();
        ui->pushButton_20->setText("Show all");
    }
    else
    {
        //QT's Expand all function for some reason causes terrible performance issues
        //so using a loop instead that is fast
        for(int i=0; i<CurrentNodeBeam->NodeGroups.size();i++)
        {
            ui->treeWidget->topLevelItem(i)->setExpanded(1);
        }
        ui->pushButton_20->setText("Hide all");
    }
}

/* Show / hide all beams */
void MainWindow::on_pushButton_21_hidebeams_clicked()
{
    if(ui->pushButton_21_hidebeams->text() == "Hide all")
    {
        RefreshLock=1;
        ui->treeWidget_2->collapseAll();
        RefreshLock=0;
        ui->pushButton_21_hidebeams->setText("Show all");
    }
    else
    {
        RefreshLock=1;
        //ui->treeWidget_2->expandAll();

        ui->pushButton_21_hidebeams->setText("Hide all");
        for(int i=0; i<CurrentNodeBeam->BeamGroups.size();i++)
        {
            ui->treeWidget_2->topLevelItem(i)->setExpanded(1);
            CurrentNodeBeam->BeamGroups[i].draw=1;
        }
        RefreshLock=0;
    }
}


void MainWindow::on_pushButton_22_shownodenumbers_clicked()
{

}
/* Show node names button */
void MainWindow::on_checkBox_clicked()
{
    if(ui->checkBox->isChecked())
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ShowNodeNumbers = 1;
            glWidgetViews[i]->updateGL();
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ShowNodeNumbers = 0;
            glWidgetViews[i]->updateGL();
        }
    }
}
/* Show node ID's button */
void MainWindow::on_checkBox_3_clicked()
{
    if(ui->checkBox_3->isChecked())
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ShowNodeNumbers1 = 1;
            glWidgetViews[i]->updateGL();
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ShowNodeNumbers1 = 0;
            glWidgetViews[i]->updateGL();
        }
    }
}


/* Import BeamNG file triggered / Open Jbeam */
void MainWindow::on_actionImport_BeamNG_triggered()
{
    SetRoRMode(false); //BeamNG/JBEAM or empty project
    QFileDialog filedialog(this);
    QStringList fileNames = filedialog.getOpenFileNames();
    OpenJbeams(fileNames);
}

void MainWindow::OpenJbeams(QStringList fileNames)
{
    if(!fileNames.isEmpty()) ShowStartPage(false);
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    QElapsedTimer timer;
    int time1, time2, time3;

    processBar * infobar = new processBar(this);
    infobar->show();

    float step = (float)100/fileNames.size();

    for(int i=0; i<fileNames.size(); i++)
    {
        QString fileName = fileNames.at(i);
        NewJbeamTextWidget(fileName);

        //Update processbar
        QStringList filepath = fileName.split('/');
        QString info = "Loading file: " + filepath.last();
        infobar->setLabel(info);
        infobar->setBarValue((i+1)*step);
        qApp->processEvents();

        if (!fileName.isEmpty())
        {
            /*New JBEAM input system trough textbox */

            QFile file(fileName);
            if (!file.open(QFile::ReadOnly | QFile::Text)) {
                QMessageBox msgBox;
                msgBox.setText("Error opening file.");
                msgBox.exec();
            }
            else
            {

                QTextStream in(&file);

                #ifndef QT_NO_CURSOR
                    QApplication::setOverrideCursor(Qt::WaitCursor);
                #endif

                QString FileContents = in.readAll();

                #ifndef QT_NO_CURSOR
                    QApplication::restoreOverrideCursor();
                #endif
                file.close();

                //Put file contents in JBEAM TextBox
                JBEAMtextbox->setPlainText(FileContents);

                QString title = filepath.last() + " - " + EditorTitle;
                setWindowTitle(title);

                JBEAM_Filepath = fileName;
                ui->actionReload->setEnabled(true);
            }
        }
    }
    JBEAM_ParseTextEdit();
    MainNodeBeamUpdated();

    infobar->close();
    delete infobar;
}

//Reload JBEAM currently under construction
void MainWindow::on_actionReload_triggered()
{
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    if (!JBEAMtextbox->FullFilePath.isEmpty())
    {
        QFile file(JBEAMtextbox->FullFilePath);
        if (!file.open(QFile::ReadOnly | QFile::Text)) {
            QMessageBox msgBox;
            msgBox.setText("Error opening file.");
            msgBox.exec();
        }
        else
        {
            QTextStream in(&file);

            #ifndef QT_NO_CURSOR
                QApplication::setOverrideCursor(Qt::WaitCursor);
            #endif

            QString FileContents = in.readAll();


            #ifndef QT_NO_CURSOR
                QApplication::restoreOverrideCursor();
            #endif
            file.close();

            //Put file contents in JBEAM TextBox
            JBEAMtextbox->setPlainText(FileContents);
            JBEAM_ParseTextEdit();
        }
    }
    MainNodeBeamUpdated();
}

/* Open file that was passed as command line argument */
void MainWindow::OpenJBEAM_cmdargument(QString fileName)
{
    SetRoRMode(false); //BeamNG/JBEAM or empty project
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    CurrentNodeBeam->ClearRoRVisuals();
    UpdateRoRAll();
    if (!fileName.isEmpty())
    {
        QFile file(fileName);
        if (!file.open(QFile::ReadOnly | QFile::Text)) {
            QMessageBox msgBox;
            msgBox.setText("Error opening file.");
            msgBox.exec();
        }
        else
        {
            QTextStream in(&file);

            #ifndef QT_NO_CURSOR
                QApplication::setOverrideCursor(Qt::WaitCursor);
            #endif

            QString FileContents = in.readAll();


            #ifndef QT_NO_CURSOR
                QApplication::restoreOverrideCursor();
            #endif
            file.close();

            //Put file contents in JBEAM TextBox
            JBEAMtextbox->setPlainText(FileContents);
            JBEAM_ParseTextEdit();

            QStringList filepath = fileName.split('\\');
            QString title = filepath.last() + " - " + EditorTitle;
            setWindowTitle(title);
            JBEAMtabwidget->setTabText(JBEAMtabwidget->currentIndex(),filepath.last());

            JBEAM_Filepath = fileName;
            ui->actionReload->setEnabled(true);

        }
    }
    MainNodeBeamUpdated();
}

/* Nodes and beams of an OBJ file into the open vehicle, the same way as
   nodes and beams drawn in the views (names, options, beam defaults) */
void MainWindow::ImportOBJ(const QString &fileName)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(!nb->ImportWavefrontOBJ(fileName)) { return; }
    if(nb->TempNodes.isEmpty()) { ui->statusBar->showMessage(tr("No points in %1").arg(QFileInfo(fileName).fileName()), 8000); return; }
    const QVector<Node> points = nb->TempNodes;
    const QVector<Beam> edges = nb->TempBeams;
    nb->JBEAM_temp.clear();
    QStringList names;       //indices change while nodes are added
    for(const Node &p : points)
    {
        const int group = qMax(0, nb->NodeGroups.size() - 1);
        nb->TempNode.Properties.clear();
        const int at = nb->AddNodeT(p.locX, p.locY, p.locZ, group, QString());
        names << nb->Nodes.at(at).NodeName;
    }
    QHash<QString, int> index;
    for(int i=0; i<nb->Nodes.size(); i++) { index.insert(nb->Nodes.at(i).NodeName, i); }
    const int beamGroup = qMax(0, nb->BeamGroups.size() - 1);
    for(const Beam &e : edges)
    {
        nb->TempBeam.BeamGroupID = beamGroup;
        nb->AddBeam(index.value(names.at(e.Node1GlobalID)), index.value(names.at(e.Node2GlobalID)), beamGroup, true);
    }
    JBEAM_AddFromTemp();
    JBEAM_ParseTextEdit(); //Visualize JBEAM widget
    MainNodeBeamUpdated();
    UndoCheckpoint();
    ui->statusBar->showMessage(tr("Imported %1 nodes and %2 beams").arg(points.size()).arg(edges.size()), 8000);
}

/* Import nodes and beams from Wavefront OBJ file */
void MainWindow::on_actionImport_OBJ_triggered()
{
    QString fileName = QFileDialog::getOpenFileName(this);
    if (!fileName.isEmpty())
    {
        ImportOBJ(fileName);
    }
}

/* Move selected nodes to group */
void MainWindow::on_pushButton_14_clicked()
{
    bool ok;
    int NodeGroupID = -1;
    QStringList items;
    for(int i=0; i<CurrentNodeBeam->NodeGroups.size();i++)
    {
        items << CurrentNodeBeam->NodeGroups[i].NodeGroupName;
    }

    QString item = QInputDialog::getItem(this, tr("Moving node to group"),
                                             tr("Nove node to group:"), items, 0, false, &ok);
    if (ok && !item.isEmpty())
    {
        for(int i=0; i<CurrentNodeBeam->NodeGroups.size();i++)
        {
            if(item == CurrentNodeBeam->NodeGroups[i].NodeGroupName)
            {
                NodeGroupID = i;
            }
        }
    }
    if(NodeGroupID < 0) return; //cancelled or no group chosen
    int newindex;
    for(int i=0; i<CurrentNodeBeam->SelectedNodes.size();i++)
    {
        newindex = CurrentNodeBeam->MoveToGroup(CurrentNodeBeam->SelectedNodes[i],NodeGroupID);
        qDebug() << "Moving node " << CurrentNodeBeam->SelectedNodes[i] << " to group " << NodeGroupID;
        for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
        {
            if(newindex >= CurrentNodeBeam->SelectedNodes[i2])
            {
                CurrentNodeBeam->SelectedNodes[i2]--;
            }
        }

    }
    MainNodeBeamUpdated();
}

/* Parse JBEAM widget */
void MainWindow::on_pushButton_DeleteNode_clicked()
{
    //Text from text browser to QByteArray
    QByteArray JBeamInputText;
    JBeamInputText.append(JBEAMtextbox->toPlainText().toUtf8());


}

/* File->Exit */
void MainWindow::on_actionExit_triggered()
{
    QApplication::quit();
}

/* Choose arguments for selected beams */
void MainWindow::on_pushButton_21_clicked()
{
    if(BeamProperties->firstload == 0)
    {
        BeamProperties->LoadAll();
        BeamProperties->firstload = 1;
    }

    bool ok;
    QStringList items;
    for(int i=0; i<CurrentNodeBeam->BeamDefaults.size();i++)
    {
        items.append(CurrentNodeBeam->BeamDefaults[i].Name);
    }
    QString item = QInputDialog::getItem(this, tr("Choose arguments for selected beams"),
                                         tr("Arguments:"), items, 0, false, &ok);
    int index = 0;
    if (ok && !item.isEmpty())
    {
        for(int i=0; i<CurrentNodeBeam->BeamDefaults.size();i++)
        {
            if(item == CurrentNodeBeam->BeamDefaults[i].Name)
            {
                index = i;
                break;
            }
        }
        for(int i=0; i<CurrentNodeBeam->SelectedBeams.size();i++)
        {
            CurrentNodeBeam->Beams[CurrentNodeBeam->SelectedBeams[i]].HasBeamDefs = 1;
            CurrentNodeBeam->Beams[CurrentNodeBeam->SelectedBeams[i]].BeamDefsID = index;
        }
    }
}

/* Open an editor project: RoR project (.rorproj: vehicle text, sections,
   reference model) or the old XML project (.beamproj) */
void MainWindow::on_actionOpen_triggered()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open project"), AppSettings->appsett->value("last_project_dir").toString(),
        tr("Editor projects (*.rorproj *.beamproj);;RoR project (*.rorproj);;BeamNG project (*.beamproj);;All files (*.*)"));
    if(fileName.isEmpty()) return;
    AppSettings->appsett->setValue("last_project_dir", QFileInfo(fileName).absolutePath());
    if(fileName.endsWith(".rorproj", Qt::CaseInsensitive)) { OpenRoRProject(fileName); return; }

    SetRoRMode(false); //BeamNG/JBEAM project
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    CurrentNodeBeam->ClearRoRVisuals();
    UpdateRoRAll();
    CurrentNodeBeam->OpenProject(fileName);
    ProjectFile = fileName;
    ShowStartPage(false);
    MainNodeBeamUpdated();
}

/* File > Save project: everything incl. the construction aids */
void MainWindow::SaveProject()
{
    if(ProjectFile.isEmpty()) { on_actionSave_As_triggered(); return; }
    if(ProjectFile.endsWith(".rorproj", Qt::CaseInsensitive)) SaveRoRProject(ProjectFile);
    else
    {
        CurrentNodeBeam->SaveAs(ProjectFile);
        ui->statusBar->showMessage(tr("Project saved: %1").arg(QFileInfo(ProjectFile).fileName()), 10000);
    }
}

/* File > Save project as: RoR project when a RoR vehicle is open */
void MainWindow::on_actionSave_As_triggered()
{
    const bool ror = !CurrentNodeBeam->RoRExtra.Info.SourceText.isEmpty();
    //the folder of the loaded project, else of the loaded vehicle, else the last one
    QString start = AppSettings->appsett->value("last_project_dir").toString();
    if(!ProjectFile.isEmpty()) start = QFileInfo(ProjectFile).absolutePath();
    else if(ror && !CurrentNodeBeam->RoRExtra.Info.SourceFile.isEmpty()) start = QFileInfo(CurrentNodeBeam->RoRExtra.Info.SourceFile).absolutePath();
    if(!ProjectFile.isEmpty()) start += "/" + QFileInfo(ProjectFile).fileName();
    else if(ror && !CurrentNodeBeam->RoRExtra.Info.SourceFile.isEmpty())
        start += "/" + QFileInfo(CurrentNodeBeam->RoRExtra.Info.SourceFile).completeBaseName() + ".rorproj";
    QString fileName = QFileDialog::getSaveFileName(this, tr("Save project as"), start,
        ror ? tr("RoR project (*.rorproj)") : tr("Editor file (*.beamproj);;All files (*.*)"));
    if(fileName.isEmpty()) return;
    AppSettings->appsett->setValue("last_project_dir", QFileInfo(fileName).absolutePath());
    if(ror)
    {
        if(!fileName.endsWith(".rorproj", Qt::CaseInsensitive)) fileName += ".rorproj";
        ProjectFile = fileName;
        SaveRoRProject(fileName);
    }
    else
    {
        CurrentNodeBeam->SaveAs(fileName);
        ProjectFile = fileName.endsWith(".beamproj", Qt::CaseInsensitive) ? fileName : fileName + ".beamproj";
        ui->statusBar->showMessage(tr("Project saved: %1").arg(QFileInfo(ProjectFile).fileName()), 10000);
    }
}

/* RoR project (JSON): the vehicle as it is in the editor (like Save As
   Rigs of Rods would write it), its file name, the sections and the
   reference model. The RoR file itself is not touched. */
void MainWindow::SaveRoRProject(const QString &fileName)
{
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    QString text, summary;
    if(!CurrentNodeBeam->SaveRoRAs(QString(), summary, &text))
    {
        QMessageBox::warning(this, tr("Save project"), summary);
        return;
    }
    const RoRInfo &info = CurrentNodeBeam->RoRExtra.Info;
    QJsonObject o;
    o["format"] = "NodeBeam Editor RoR project";
    o["version"] = 1;
    o["source_file"] = info.SourceFile;
    o["vehicle"] = text;
    QJsonArray planes;
    for(const SectionPlane &sp : Section.Planes)
    {
        QJsonObject p;
        p["name"] = sp.Name; p["on"] = sp.On; p["type"] = sp.Type;
        p["normal"] = QJsonArray({sp.Normal.x(), sp.Normal.y(), sp.Normal.z()});
        p["offset"] = sp.Offset; p["thickness"] = sp.Thickness; p["flip"] = sp.Flip;
        p["box_min"] = QJsonArray({sp.BoxMin.x(), sp.BoxMin.y(), sp.BoxMin.z()});
        p["box_max"] = QJsonArray({sp.BoxMax.x(), sp.BoxMax.y(), sp.BoxMax.z()});
        planes.append(p);
    }
    QJsonObject sec;
    sec["planes"] = planes;
    sec["active"] = Section.Active;
    sec["handle"] = Section.ShowHandle; sec["cap"] = Section.Cap; sec["hatch"] = Section.Hatch;
    sec["points"] = Section.Points; sec["ghost"] = Section.Ghost; sec["plane"] = Section.ShowPlane; sec["view2d"] = Section.View2D;
    sec["cut_meshes"] = Section.CutMeshes; sec["keep_wheels"] = Section.KeepWheels;
    sec["cap_color"] = Section.CapColor.name(); sec["step"] = Section.Step; sec["measure"] = Section.MeasureText;
    o["sections"] = sec;
    if(!RefMeshPath.isEmpty()) o["reference_model"] = RefMeshPath;
    o["construction"] = ConstructionToJson(fileName);   //planes and blueprints
    QSaveFile f(fileName);
    if(!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit())
    {
        QMessageBox::warning(this, tr("Save project"), tr("Cannot write %1").arg(fileName));
        return;
    }
    ui->statusBar->showMessage(tr("Project saved: %1 (vehicle, %2 sections%3)").arg(QFileInfo(fileName).fileName())
        .arg(Section.Planes.size()).arg(RefMeshPath.isEmpty() ? QString() : tr(", reference model")), 10000);
}

void MainWindow::OpenRoRProject(const QString &fileName)
{
    QFile f(fileName);
    if(!f.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, tr("Open project"), tr("Cannot read %1").arg(fileName)); return; }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if(o.value("format").toString() != "NodeBeam Editor RoR project" || o.value("vehicle").toString().isEmpty())
    {
        QMessageBox::warning(this, tr("Open project"), tr("%1 is not a RoR project of the editor").arg(QFileInfo(fileName).fileName()));
        return;
    }
    QString source = o.value("source_file").toString();
    if(source.isEmpty()) source = QFileInfo(fileName).absolutePath() + "/" + QFileInfo(fileName).completeBaseName() + ".truck";
    const QString text = o.value("vehicle").toString();
    OpenRoRFile(source, &text);
    ProjectFile = fileName;
    AddRecentFile(fileName);
    auto vec = [](const QJsonValue &v) { const QJsonArray a = v.toArray(); return QVector3D(a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()); };
    const QJsonObject sec = o.value("sections").toObject();
    Section.Planes.clear();
    for(const QJsonValue &v : sec.value("planes").toArray())
    {
        const QJsonObject p = v.toObject();
        SectionPlane sp;
        sp.Name = p.value("name").toString(); sp.On = p.value("on").toBool(true); sp.Type = p.value("type").toInt();
        sp.Normal = vec(p.value("normal")); sp.Offset = float(p.value("offset").toDouble());
        sp.Thickness = float(p.value("thickness").toDouble(0.2)); sp.Flip = p.value("flip").toBool();
        sp.BoxMin = vec(p.value("box_min")); sp.BoxMax = vec(p.value("box_max"));
        if(sp.Normal.isNull()) sp.Normal = QVector3D(0, 0, 1);
        Section.Planes.append(sp);
    }
    Section.Active = qMin(sec.value("active").toInt(-1), Section.Planes.size() - 1);
    Section.ShowHandle = sec.value("handle").toBool(true); Section.Cap = sec.value("cap").toBool(true);
    Section.Hatch = sec.value("hatch").toBool(); Section.Points = sec.value("points").toBool(true);
    Section.Ghost = sec.value("ghost").toBool(); Section.ShowPlane = sec.value("plane").toBool(true);
    Section.View2D = sec.value("view2d").toBool(); Section.CutMeshes = sec.value("cut_meshes").toBool(true);
    Section.KeepWheels = sec.value("keep_wheels").toBool();
    if(QColor(sec.value("cap_color").toString()).isValid()) Section.CapColor = QColor(sec.value("cap_color").toString());
    Section.Step = float(sec.value("step").toDouble(0.05));
    Section.MeasureText = sec.value("measure").toString();
    const char *keys[] = {"drag", "cap", "hatch", "points", "ghost", "plane", "view2d"};
    const bool vals[] = {Section.ShowHandle, Section.Cap, Section.Hatch, Section.Points, Section.Ghost, Section.ShowPlane, Section.View2D};
    for(int i=0; i<7; i++) if(SectionButtons.contains(keys[i])) { QSignalBlocker b(SectionButtons[keys[i]]); SectionButtons[keys[i]]->setChecked(vals[i]); }
    const QString ref = o.value("reference_model").toString();
    if(!ref.isEmpty() && QFileInfo::exists(ref))
    {
        RefMeshPath = ref;
        glWidgetViews[0]->LoadRefMesh(ref);
    }
    const QString missing = ConstructionFromJson(o.value("construction").toObject(), fileName);
    setWindowTitle(EditorTitle + " - " + QFileInfo(fileName).fileName());
    UpdateSectionUI();
    RefreshGLViews();
    if(!missing.isEmpty()) QMessageBox::warning(this, tr("Open project"), tr("Blueprint pictures not found: %1").arg(missing));
    ui->statusBar->showMessage(tr("Project opened: %1").arg(QFileInfo(fileName).fileName()), 10000);
}

/* Add nodes */
void MainWindow::on_toolButton_clicked()
{
    ButtsUp(0);
    if(glWidgetOViews[0]->AddingNodes==0)
    {
        if(OpenGLViews->currentIndex()==0) OpenGLViews->setCurrentIndex(1);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->AddingNodes=1;
        }
        ui->stackedWidget->setCurrentIndex(1);
    }
    else
    {
        ui->stackedWidget->setCurrentIndex(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->AddingNodes=0;
        }
    }

}

/* Move nodes */
void MainWindow::on_toolButton_2_clicked()
{
    ButtsUp(1);
    if(ui->toolButton_2->isChecked())
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->MovingNodes = 1;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->MovingNodes = 1;
            glWidgetViews[i]->updateGL();
        }
        ui->stackedWidget->setCurrentIndex(2);
    }
    else
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->MovingNodes = 0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->MovingNodes = 0;
        }
        ui->stackedWidget->setCurrentIndex(0);
    }
}

/* Move by typing distance, button clicked from top toolbar*/
void MainWindow::on_toolButton_21_clicked()
{
    bool NumberTest = 1;
    float MoveDistX;
    float MoveDistY;
    float MoveDistZ;
    if(ui->lineEdit_movex->text() == "") MoveDistX = 0;
    else MoveDistX = ui->lineEdit_movex->text().toFloat(&NumberTest);
    if(NumberTest)
    {
        if(ui->lineEdit_movey->text() == "") MoveDistY = 0;
        else MoveDistY = ui->lineEdit_movey->text().toFloat(&NumberTest);
        if(NumberTest)
        {
            if(ui->lineEdit_movez->text() == "") MoveDistZ = 0;
            else MoveDistZ = ui->lineEdit_movez->text().toFloat(&NumberTest);
        }
    }
    if(!NumberTest)
    {
        QMessageBox msgBox;
        msgBox.setText("The moving distance must be a number.");
        msgBox.exec();
    }
    else
    {
        for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
        {
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX + MoveDistX;
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY + MoveDistY;
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ + MoveDistZ;

        }
    }
    this->RefreshGLViews();
    *TexboxOutdated = 1;
}

/* Move - reset values in text boxes */
void MainWindow::on_toolButton_22_clicked()
{
    ui->lineEdit_movex->clear();
    ui->lineEdit_movey->clear();
    ui->lineEdit_movez->clear();
}

/* Scale by typing scaling factor, button clicked from top toolbar*/
void MainWindow::on_toolButton_28_clicked()
{
    bool NumberTest = 1;
    float ScaleFactorX;
    float ScaleFactorY;
    float ScaleFactorZ;
    if(ui->lineEdit_scalex->text() == "") ScaleFactorX = 1;
    else ScaleFactorX = ui->lineEdit_scalex->text().toFloat(&NumberTest);
    if(NumberTest)
    {
        if(ui->lineEdit_scaley->text() == "") ScaleFactorY = 1;
        else ScaleFactorY = ui->lineEdit_scaley->text().toFloat(&NumberTest);
        if(NumberTest)
        {
            if(ui->lineEdit_scalez->text() == "") ScaleFactorZ = 1;
            else ScaleFactorZ = ui->lineEdit_scalez->text().toFloat(&NumberTest);
        }
    }
    if(!NumberTest)
    {
        QMessageBox msgBox;
        msgBox.setText("The scaling factor must be a number.");
        msgBox.exec();
    }
    else
    {
        for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
        {
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX = ScaleFactorX*(CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX);
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY = ScaleFactorY*(CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY);
            CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ = ScaleFactorZ*(CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ);

        }
    }
    this->RefreshGLViews();
    *TexboxOutdated = 1;
}


/* Scale - reset values in text boxes */
void MainWindow::on_toolButton_29_clicked()
{
    ui->lineEdit_scalex->clear();
    ui->lineEdit_scaley->clear();
    ui->lineEdit_scalez->clear();
}

/* Scale nodes */
void MainWindow::on_toolButton_3_clicked()
{
    ButtsUp(2);
    if(ui->toolButton_3->isChecked())
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->ScalingNodes = 1;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ScalingNodes = 1;
            glWidgetViews[i]->updateGL();
        }

        ui->statusBar->showMessage("Press X, Y or Z to choose lock scaling axis");
        ui->stackedWidget->setCurrentIndex(3);
    }

    else
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->ScalingNodes = 0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ScalingNodes = 0;
            glWidgetViews[i]->updateGL();
        }
        ui->statusBar->clearMessage();
        ui->stackedWidget->setCurrentIndex(0);
    }

}

/* Rotate nodes */
void MainWindow::on_toolButton_4_clicked()
{
    ButtsUp(3);
    if(ui->toolButton_4->isChecked())
    {
        enum viewmodes {VIEW_TOP, VIEW_RIGHT, VIEW_LEFT, VIEW_BACK, VIEW_FRONT, VIEW_BOTTOM};
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i];
            if((glWidgetOViews[i]->CurrentViewMode == VIEW_TOP) || (glWidgetOViews[i]->CurrentViewMode == VIEW_BOTTOM))
            {
                glWidgetOViews[i]->RotatingNodes = 3;
            }
            else if((glWidgetOViews[i]->CurrentViewMode == VIEW_FRONT) || (glWidgetOViews[i]->CurrentViewMode == VIEW_BACK))
            {
                glWidgetOViews[i]->RotatingNodes = 2;
            }
            else if((glWidgetOViews[i]->CurrentViewMode == VIEW_RIGHT) || (glWidgetOViews[i]->CurrentViewMode == VIEW_LEFT))
            {
                glWidgetOViews[i]->RotatingNodes = 1;
            }
        }

        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RotatingNodes = 1;
            glWidgetViews[i]->updateGL();
        }
        ui->statusBar->showMessage("Hold CTRL to rotate in 10 degree steps.",5000);
        ui->stackedWidget->setCurrentIndex(4);
    }

    else
    {
        for(int i=0; i<4 ;i++)
        {
            glWidgetOViews[i]->RotatingNodes = 0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RotatingNodes = 0;
            glWidgetViews[i]->updateGL();
        }
        ui->statusBar->clearMessage();
        ui->stackedWidget->setCurrentIndex(0);    
    }
}

/* Rotate buttons */
void MainWindow::on_toolButton_26_clicked()
{
    bool NumberTest = 1;
    float RotateAngX;
    float RotateAngY;
    float RotateAngZ;
    if(ui->lineEdit_rotatex->text() == "") RotateAngX = 0;
    else RotateAngX = ui->lineEdit_rotatex->text().toFloat(&NumberTest);
    if(NumberTest)
    {
        if(ui->lineEdit_rotatey->text() == "") RotateAngY = 0;
        else RotateAngY = ui->lineEdit_rotatey->text().toFloat(&NumberTest);
        if(NumberTest)
        {
            if(ui->lineEdit_rotatez->text() == "") RotateAngZ = 0;
            else RotateAngZ = ui->lineEdit_rotatez->text().toFloat(&NumberTest);
        }
    }
    if(!NumberTest)
    {
        QMessageBox msgBox;
        msgBox.setText("The rotating angle must be in degrees.");
        msgBox.exec();
    }
    else
    {
        float a1, b1, a2, b2;

        if(RotateAngX!=0)
        {
            //X-Rotation
            //Calculating rotation matrix
            // cos a1 | -sin b1
            // sin a2 |  cos b2
            a1 = qCos(qDegreesToRadians(RotateAngX));
            b1 = qSin(qDegreesToRadians(RotateAngX));
            a2 = qSin(qDegreesToRadians(RotateAngX));
            b2 = qCos(qDegreesToRadians(RotateAngX));

            for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
            {
                float XCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY;
                float YCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY = a1*XCoordinate - b1*YCoordinate;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ = a2*XCoordinate + b2*YCoordinate;
            }
        }
        if(RotateAngY!=0)
        {
            //Y-Rotation
            //Calculating rotation matrix
            // cos a1 | -sin b1
            // sin a2 |  cos b2
            a1 = qCos(qDegreesToRadians(RotateAngY));
            b1 = qSin(qDegreesToRadians(RotateAngY));
            a2 = qSin(qDegreesToRadians(RotateAngY));
            b2 = qCos(qDegreesToRadians(RotateAngY));

            for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
            {
                float XCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX;
                float YCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX = a1*XCoordinate - b1*YCoordinate;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locZ = a2*XCoordinate + b2*YCoordinate;
            }
        }
        if(RotateAngZ!=0)
        {
            //Z-Rotation
            //Calculating rotation matrix
            // cos a1 | -sin b1
            // sin a2 |  cos b2
            a1 = qCos(qDegreesToRadians(RotateAngZ));
            b1 = qSin(qDegreesToRadians(RotateAngZ));
            a2 = qSin(qDegreesToRadians(RotateAngZ));
            b2 = qCos(qDegreesToRadians(RotateAngZ));

            for(int i2=0; i2<CurrentNodeBeam->SelectedNodes.size();i2++)
            {
                float XCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX;
                float YCoordinate = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locX = a1*XCoordinate - b1*YCoordinate;
                CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes[i2]].locY = a2*XCoordinate + b2*YCoordinate;
            }
        }
    }
    this->RefreshGLViews();
    *TexboxOutdated = 1;

}
//Rotate - clear text boxes
void MainWindow::on_toolButton_25_clicked()
{
    ui->lineEdit_rotatex->clear();
    ui->lineEdit_rotatey->clear();
    ui->lineEdit_rotatez->clear();
}

/* Key press events */
void MainWindow::keyPressEvent(QKeyEvent * eventti)
{
    /* Add nodes */
    if(eventti->key() == Qt::Key_N)
    {
        if(!ui->toolButton->isChecked())
        {
            ui->toolButton->setChecked(1);
        }
        else
        {
            ui->toolButton->setChecked(0);
        }
        on_toolButton_clicked();
    }
    /* Add beams single */
    if(eventti->key() == Qt::Key_V)
    {
        if(!ui->toolButton_8->isChecked())
        {
            ui->toolButton_8->setChecked(1);
        }
        else
        {
            ui->toolButton_8->setChecked(0);
        }
        on_toolButton_8_clicked();
    }
    /* Add beams cont */
    if(eventti->key() == Qt::Key_B)
    {
        if(!ui->toolButton_9->isChecked())
        {
            ui->toolButton_9->setChecked(1);
        }
        else
        {
            ui->toolButton_9->setChecked(0);
        }
        on_toolButton_9_clicked();
    }
    /* Move */
    else if(eventti->key() == Qt::Key_M)
    {
        if(!ui->toolButton_2->isChecked())
        {
            ui->toolButton_2->setChecked(1);
        }
        else
        {
            ui->toolButton_2->setChecked(0);
        }
        on_toolButton_2_clicked();
    }
    /* Scale */
    else if(eventti->key() == Qt::Key_S)
    {
        if(!ui->toolButton_3->isChecked())
        {
            ui->toolButton_3->setChecked(1);
        }
        else
        {
            ui->toolButton_3->setChecked(0);
        }
        on_toolButton_3_clicked();
    }
    /* Rotate */
    else if(eventti->key() == Qt::Key_R)
    {
        if(!ui->toolButton_4->isChecked())
        {
            ui->toolButton_4->setChecked(1);
        }
        else
        {
            ui->toolButton_4->setChecked(0);
        }
        on_toolButton_4_clicked();
    }
    /* Duplicate */
    else if(eventti->key() == Qt::Key_D)
    {
        on_toolButton_5_clicked();
    }
    /* RectSelect */
    else if(eventti->key() == Qt::Key_W)
    {
        if(!ui->toolButton_6->isChecked())
        {
            ui->toolButton_6->setChecked(1);
        }
        else
        {
            ui->toolButton_6->setChecked(0);
        }
        on_toolButton_6_clicked();
    }
    /* Extrude */
    else if(eventti->key() == Qt::Key_E)
    {
        on_toolButton_14_clicked();
    }
    /* Snap to grid */
    else if(eventti->key() == Qt::Key_G)
    {
        if(!ui->checkBox_gridsnap->isChecked())
        {
            ui->checkBox_gridsnap->setChecked(1);
        }
        else
        {
            ui->checkBox_gridsnap->setChecked(0);
        }
        on_checkBox_gridsnap_stateChanged(1);
    }
    /* Choose X-axis */
    else if(eventti->key() == Qt::Key_X)
    {
        if(glWidgetOViews[0]->ScalingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=3;
                }
                ui->statusBar->showMessage("Scaling X",10000);
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=2;
                }
                ui->statusBar->showMessage("Scaling X",10000);
            }
        }
        else if(glWidgetOViews[0]->MovingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=3;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=3;
                }
                ui->statusBar->showMessage("Moving X",10000);
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=2;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=2;
                }
                ui->statusBar->showMessage("Moving X",10000);
            }
        }
        else if(glWidgetOViews[0]->RotatingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=2;
                }
                ui->statusBar->showMessage("Rotating X",10000);
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=1;
                }
                ui->statusBar->showMessage("Rotating X",10000);
            }
        }
    }
    /* Choose Y-axis */
    else if(eventti->key() == Qt::Key_Y)
    {
        if(glWidgetOViews[0]->ScalingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=4;
                }
                ui->statusBar->showMessage("Scaling Y");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=3;
                }
                ui->statusBar->showMessage("Scaling Y");
            }
        }
        else if(glWidgetOViews[0]->MovingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=4;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=4;
                }
                ui->statusBar->showMessage("Moving Y");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=3;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=3;
                }
                ui->statusBar->showMessage("Moving Y");
            }
        }
        else if(glWidgetOViews[0]->RotatingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=3;
                }
                ui->statusBar->showMessage("Rotating Y");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=2;
                }
                ui->statusBar->showMessage("Rotating Y");
            }
        }
    }
    /* Choose Z-axis */
    else if(eventti->key() == Qt::Key_Z)
    {
        if(glWidgetOViews[0]->ScalingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=2;
                }
                ui->statusBar->showMessage("Scaling Z");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->ScalingNodes=4;
                }
                ui->statusBar->showMessage("Scaling Z");
            }
        }
        else if(glWidgetOViews[0]->MovingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=2;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=2;
                }
                ui->statusBar->showMessage("Moving Z");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->MovingNodes=4;
                }
                for(int i=0; i<2; i++)
                {
                    glWidgetViews[i]->MovingNodes=4;
                }
                ui->statusBar->showMessage("Moving Z");
            }
        }
        else if(glWidgetOViews[0]->RotatingNodes>0)
        {
            if(EditorMode == 1)
            {
                //RoR axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=1;
                }
                ui->statusBar->showMessage("Rotating Z");
            }
            else
            {
                //BeamNG axises
                for(int i=0; i<4 ;i++)
                {
                    glWidgetOViews[i]->RotatingNodes=3;
                }
                ui->statusBar->showMessage("Rotating Z");
            }
        }
    }
    /* Add to rectangle selection */
    else if(eventti->key() == Qt::Key_Shift)
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->Select_AddToSelection=1;
        }
    }
}

void MainWindow::keyReleaseEvent(QKeyEvent *eventti)
{
    if(eventti->key() == Qt::Key_Shift)
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->Select_AddToSelection=0;
        }
    }
    /* Move/Scale/Rotate by step */
    else if(eventti->key() == Qt::Key_Control)
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ManipulateByStep=0;
        }
    }

}

/* Delete nodes */
void MainWindow::on_toolButton_7_clicked()
{
    const int count = CurrentNodeBeam->SelectedNodes.size();
    if(Prefs().ConfirmDelete && count > 1
       && QMessageBox::question(this, tr("Delete"), tr("Delete %1 nodes with their beams?").arg(count)) != QMessageBox::Yes) return;
    for(int i=0; i<CurrentNodeBeam->SelectedNodes.size(); i++)
    {
        qDebug() << "Deleting Node " << CurrentNodeBeam->SelectedNodes[i];
        CurrentNodeBeam->DeleteNode(CurrentNodeBeam->SelectedNodes[i]);
        for(int i2=i; i2<CurrentNodeBeam->SelectedNodes.size(); i2++)
        {
            CurrentNodeBeam->SelectedNodes[i2] = CurrentNodeBeam->SelectedNodes[i2]-1;
        }
    }
    CurrentNodeBeam->SelectedNodes.clear();
    JBEAM_DeleteNodes();
    JBEAM_DeleteBeams();
    CurrentNodeBeam->JBEAM_temp.clear();
    /*
    if(ui->treeWidget->currentItem()->text(2) == "Group")
    {
        CurrentNodeBeam->DeleteNodeGroup(ui->treeWidget->currentItem()->text(3).toInt());
    }*/
    MainNodeBeamUpdated();
    this->RefreshGLViews();
}

/* Rectangle select */
void MainWindow::on_toolButton_6_clicked()
{
    ButtsUp(5);
    if(ui->toolButton_6->isChecked())
    {
        //if(OpenGLViews->currentIndex()!=1) OpenGLViews->setCurrentIndex(1);
        for(int i=0; i<4 ;i++)
        {
            glWidgetOViews[i]->RectSelect=1;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RectSelect=1;
        }
    }
    else
    {
        for(int i=0; i<4 ;i++)
        {
            glWidgetOViews[i]->RectSelect=0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RectSelect=0;
        }
    }
    ui->stackedWidget->setCurrentIndex(0);
}

/* Turn all tools off except buttoni */
void MainWindow::ButtsUp(int buttoni)
{
    //50: a beam tool was switched on; every other tool ends adding beams
    if(buttoni != 50)
        for(QToolButton *bt : { ui->toolButton_8, ui->toolButton_9 })
            if(bt->isChecked())
            {
                bt->setChecked(false);
                if(bt == ui->toolButton_8) on_toolButton_8_clicked(); else on_toolButton_9_clicked();
            }
    if(buttoni != 7 && PointerSelectButton)
    {
        PointerSelectButton->setChecked(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->PointerSelect = 0;
            glWidgetViews[i]->HighlightBeam = -1;
        }
        for(int i=0; i<4; i++) glWidgetOViews[i]->PointerSelect = false;
    }
    if(buttoni != 0)
    {
        ui->toolButton->setChecked(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->AddingNodes=0;
        }
    }
    if(buttoni != 1)
    {
        ui->toolButton_2->setChecked(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->MovingNodes=0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->MovingNodes=0;
        }
    }
    if(buttoni != 2)
    {
        ui->toolButton_3->setChecked(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->ScalingNodes=0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->ScalingNodes=0;
        }
        ui->statusBar->clearMessage();
    }
    if(buttoni != 3)
    {
        ui->toolButton_4->setChecked(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->RotatingNodes=0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RotatingNodes=0;
        }
        ui->statusBar->clearMessage();
    }
    if(buttoni != 5)
    {
        ui->toolButton_6->setChecked(0);
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->RectSelect=0;
        }
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->RectSelect=0;
        }
    }
    if(buttoni != 6)
    {
        ui->toolButton_19->setChecked(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->AddingWheels=0;
        }
    }

}

/* Select tool button */
void MainWindow::PointerSelectClicked()
{
    ButtsUp(7);
    const bool on = PointerSelectButton->isChecked();
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->PointerSelect = on;
        glWidgetViews[i]->HighlightBeam = -1;
        glWidgetViews[i]->updateGL();
    }
    for(int i=0; i<4; i++) glWidgetOViews[i]->PointerSelect = on; //2D views too
    ui->stackedWidget->setCurrentIndex(0);
    if(on) ui->statusBar->showMessage(tr("Click a node or beam to select it. Shift = add, Ctrl = toggle, empty space = clear."), 8000);
    else ui->statusBar->clearMessage();
}

/* A node or beam was clicked in the 3D view (Select tool or Move tool).
   mode 0 = replace the selection, 1 = add, 2 = toggle. A beam also selects
   its two nodes, so it can be moved with the move arrows right away. */
/* Item of a node (column 0) or beam (column 4) in the lists, not a group row */
static QTreeWidgetItem *findTreeItem(QTreeWidget *tree, int column, int id)
{
    for(QTreeWidgetItemIterator it(tree); *it; ++it)
        if((*it)->text(2) != "Group" && (*it)->text(column).toInt() == id && !(*it)->text(column).isEmpty()) return *it;
    return nullptr;
}

void MainWindow::Picked3D(int node, int beam, int kind, int index, int mode)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(SectionPicked(node)) return;
    //A dialog waits for a node: fill it in
    if(RoRPendingNodeField)
    {
        if(node >= 0 && node < nb->Nodes.size()) RoRPendingNodeField->setText(nb->Nodes.at(node).NodeName);
        RoRPendingNodeField = nullptr;
        for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = RoRPendingPointerWas;
        SetViewsOverlay(QString());
        return;
    }
    //Adding a RoR wheel/axle: collect the picks
    if(!RoRAddSection.isEmpty())
    {
        if(RoRAddSection == "axles")
        {
            //a click on an axle node counts as a click on its wheel
            if(kind != RoRWheelKind && node >= 0 && node < nb->Nodes.size())
                for(int w=0; w<nb->RoRExtra.Wheels.size(); w++)
                    if(nb->RoRExtra.Wheels.at(w).Node1 == nb->Nodes.at(node).NodeName || nb->RoRExtra.Wheels.at(w).Node2 == nb->Nodes.at(node).NodeName)
                    { kind = RoRWheelKind; index = w; break; }
            if(kind == RoRWheelKind && !RoRAddPicks.contains(QString::number(index))) RoRAddPicks << QString::number(index);
            if(RoRAddPicks.size() >= 2) FinishRoRAdd(); else RoRAddPrompt();
        }
        else
        {
            if(node >= 0 && node < nb->Nodes.size() && !RoRAddPicks.contains(nb->Nodes.at(node).NodeName))
                RoRAddPicks << nb->Nodes.at(node).NodeName;
            const int need = RoRAddSpec >= 0 ? RoRCreateSpecs().value(RoRAddSpec).steps.size() : 3;
            if(RoRAddPicks.size() >= need) { if(RoRAddSpec >= 0) FinishRoRCreate(); else FinishRoRAdd(); }
            else RoRAddPrompt();
        }
        return;
    }
    //A RoR element
    if(kind && node < 0)
    {
        SelectRoRElement(kind, index, false);
        return;
    }
    nb->RoRSelectedKind = RoRNone;
    nb->RoRSelectedIndex = -1;
    auto showPage = [this](QWidget *w)
    {
        for(int i=0; i<ui->tabWidget->count(); i++)
            if(ui->tabWidget->widget(i)->isAncestorOf(w))
            {
                if(LeftStackWidget) LeftStackWidget->setCurrentWidget(ui->tabWidget);
                ui->tabWidget->setCurrentIndex(i);
                return;
            }
    };
    auto findItem = [](QTreeWidget *tree, int column, int id) -> QTreeWidgetItem*
    {
        for(QTreeWidgetItemIterator it(tree); *it; ++it)
            if((*it)->text(2) != "Group" && (*it)->text(column).toInt() == id && !(*it)->text(column).isEmpty()) return *it;
        return nullptr;
    };
    auto applyNode = [nb, mode](int id, bool first)
    {
        const int at = nb->SelectedNodes.indexOf(id);
        if(mode == 2 && first) { if(at >= 0) nb->SelectedNodes.remove(at); else nb->SelectedNodes.append(id); }
        else if(at < 0) nb->SelectedNodes.append(id);
    };

    if(mode == 0)
    {
        nb->SelectedNodes.clear();
        nb->SelectedBeams.clear();
        nb->SelectedCinecams.clear();
    }

    if(node >= 0 && node < nb->Nodes.size())
    {
        applyNode(node, true);
        nb->ActiveNode = node;
        //Show the node in the node list and its properties (the list only drives the panel here)
        if(QTreeWidgetItem *item = findItem(ui->treeWidget, 0, node))
        {
            RefreshLock = 1;
            ui->treeWidget->setCurrentItem(item, 0, QItemSelectionModel::ClearAndSelect);
            RefreshLock = 0;
        }
        showPage(ui->treeWidget);
        //the list may just have been shown: scroll and repaint once it has its size
        QTimer::singleShot(0, this, [this, node]()
        {
            if(QTreeWidgetItem *item = findTreeItem(ui->treeWidget, 0, node)) ui->treeWidget->scrollToItem(item);
            ui->treeWidget->viewport()->update();
        });
        ui->statusBar->showMessage(tr("Node %1").arg(nb->Nodes.at(node).NodeName), 4000);
    }
    else if(beam >= 0 && beam < nb->Beams.size())
    {
        const int at = nb->SelectedBeams.indexOf(beam);
        const bool remove = (mode == 2 && at >= 0);
        if(remove) nb->SelectedBeams.remove(at);
        else if(at < 0) nb->SelectedBeams.append(beam);
        const int n1 = nb->Beams.at(beam).Node1GlobalID, n2 = nb->Beams.at(beam).Node2GlobalID;
        for(int n : {n1, n2})
        {
            if(n < 0 || n >= nb->Nodes.size()) continue;
            const int idx = nb->SelectedNodes.indexOf(n);
            if(remove) { if(idx >= 0) nb->SelectedNodes.remove(idx); }
            else if(idx < 0) nb->SelectedNodes.append(n);
        }
        nb->ActiveBeam = beam;
        if(QTreeWidgetItem *item = findItem(ui->treeWidget_2, 4, beam))
        {
            const QList<int> keep = nb->SelectedBeams.toList();
            ui->treeWidget_2->setCurrentItem(item, 0, QItemSelectionModel::ClearAndSelect);
            nb->SelectedBeams = QVector<int>::fromList(keep); //the list handler only knows the clicked beam
            nb->ActiveBeam = beam;
        }
        showPage(ui->treeWidget_2);
        QTimer::singleShot(0, this, [this, beam]()
        {
            if(QTreeWidgetItem *item = findTreeItem(ui->treeWidget_2, 4, beam)) ui->treeWidget_2->scrollToItem(item);
            ui->treeWidget_2->viewport()->update();
        });
        QString n1Name = (n1 >= 0 && n1 < nb->Nodes.size()) ? nb->Nodes.at(n1).NodeName : nb->Beams.at(beam).Node1Name;
        QString n2Name = (n2 >= 0 && n2 < nb->Nodes.size()) ? nb->Nodes.at(n2).NodeName : nb->Beams.at(beam).Node2Name;
        ui->statusBar->showMessage(tr("Beam %1 - %2").arg(n1Name, n2Name), 4000);
    }
    else if(mode == 0)
    {
        RefreshLock = 1;
        ui->treeWidget->clearSelection();
        ui->treeWidget_2->clearSelection();
        RefreshLock = 0;
        nb->ActiveBeam = 0x7fffffff; //no active beam
    }

    nb->SelectedNodes2 = nb->SelectedNodes;
    nb->Editing3D_CalculateSelectionCenter();
    RefreshGLViews();
    //and once more after the panel on the left has switched (else the views showed it only after scrolling)
    QTimer::singleShot(0, this, [this]() { RefreshGLViews(); });
}

/* Get's called when rectangle selection is used and the selected
 nodes must be highlighted in the tree widget */
void MainWindow::UpdateSelection()
{
    CurrentNodeBeam->SelectedNodes.clear();
    CurrentNodeBeam->SelectedNodes = CurrentNodeBeam->SelectedNodes2;


//    for(int i3=0; i3<CurrentNodeBeam->SelectedNodes2.size(); i3++)
//    {
//        QTreeWidgetItemIterator iterator(ui->treeWidget);
//        qDebug()<< "hmmdssss";
//        while(*iterator)
//        {
//            if((*iterator)->text(2) != "Group")
//            {
//                if((*iterator)->text(1).toInt() == CurrentNodeBeam->SelectedNodes2[i3])
//                {
//                    (*iterator)->setSelected(1);
//                    //(*iterator)->setCheckState(0,Qt::Checked);
//                }

//            }
//        ++iterator;
//        }
//    }

/* This system has performance issues.
        int i3=0;
        int selectionsize = CurrentNodeBeam->SelectedNodes2.size();
        QTreeWidgetItemIterator iterator(ui->treeWidget);

        qDebug()<< "Updating treewidget selected items";
        ui->treeWidget->setUpdatesEnabled(false);
        ui->treeWidget->clearSelection();
        RefreshLock=1;

        QElapsedTimer myTimer;
        myTimer.start();

        if(selectionsize>0)
        {
            while(*iterator)
            {
                if((*iterator)->text(2) != "Group")
                {
                    if((*iterator)->text(0).toInt() == CurrentNodeBeam->SelectedNodes2[i3])
                    {
                        (*iterator)->setSelected(1);
                        //(*iterator)->setCheckState(0,Qt::Checked);
                        i3++;
                        if(i3==selectionsize) break;
                    }
                    ui->statusBar->showMessage(QString::number(myTimer.elapsed()),10000);

                }
                ++iterator;
            }
        }
        ui->treeWidget->setUpdatesEnabled(true);
        RefreshLock=0;
        qDebug() << "iterating took " << myTimer.elapsed() << " ms";
*/


}

/* Duplicate nodes */
void MainWindow::on_toolButton_5_clicked()
{
    CurrentNodeBeam->JBEAM_temp.clear();

    CurrentNodeBeam->DuplicateNodes();
    MainNodeBeamUpdated();
    UpdateSelection();

    JBEAM_AddFromTemp();

    /*
    for(int i=0; i< CurrentNodeBeam->SelectedNodes2.size();i++)
    {
        CurrentNodeBeam->TempNode = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes2[i]];
        JBEAM_AddNode();
    }
    for(int i=0; i< CurrentNodeBeam->TempBeams.size();i++)
    {
        CurrentNodeBeam->TempBeam = CurrentNodeBeam->TempBeams[i];
        JBEAM_AddBeam();
    }
    */
}



void MainWindow::on_pushButton_17_clicked()
{

}

/* Add single beam */
void MainWindow::on_toolButton_8_clicked()
{
    if(ui->toolButton_8->isChecked())
    {
        if(OpenGLViews->currentIndex()==1) OpenGLViews->setCurrentIndex(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->NodePicking = 1;
            glWidgetViews[i]->AddingBeamsSingle = 1;
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->NodePicking = 0;
            glWidgetViews[i]->AddingBeamsSingle = 0;
        }
    }
    if(ui->toolButton_9->isChecked())
    {
        ui->toolButton_9->setChecked(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->AddingBeamsCont=0;
        }
    }
}

/* Add continuously */
void MainWindow::on_toolButton_9_clicked()
{
    if(ui->toolButton_9->isChecked())
    {
        if(OpenGLViews->currentIndex()!=0) OpenGLViews->setCurrentIndex(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->NodePicking=1;
            glWidgetViews[i]->AddingBeamsCont=1;
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->NodePicking=0;
            glWidgetViews[i]->AddingBeamsCont=0;
        }
    }
    if(ui->toolButton_8->isChecked())
    {
        ui->toolButton_8->setChecked(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->AddingBeamsSingle=0;
        }
    }
}

/* Open beam arguments editor */
void MainWindow::on_toolButton_11_clicked()
{
    if(BeamProperties->firstload == 0)
    {
        BeamProperties->LoadAll();
        BeamProperties->firstload = 1;
    }
    BeamProperties->exec();
}

/* Delete beams */
void MainWindow::on_toolButton_10_clicked()
{
    const int count = CurrentNodeBeam->SelectedBeams.size();
    if(Prefs().ConfirmDelete && count > 1
       && QMessageBox::question(this, tr("Delete"), tr("Delete %1 beams?").arg(count)) != QMessageBox::Yes) return;
    CurrentNodeBeam->JBEAM_temp.clear();
    for(int i=0; i<CurrentNodeBeam->SelectedBeams.size(); i++)
    {
        qDebug() << "Deleting Beam " << CurrentNodeBeam->SelectedBeams[i];
        CurrentNodeBeam->DeleteBeam(CurrentNodeBeam->SelectedBeams[i]);
        for(int i2=i; i2<CurrentNodeBeam->SelectedBeams.size(); i2++)
        {
            CurrentNodeBeam->SelectedBeams[i2] = CurrentNodeBeam->SelectedBeams[i2]-1;
        }
    }
    JBEAM_DeleteBeams();
    MainNodeBeamUpdated();
}

/* Extrude node beam from selected nodes */
void MainWindow::on_toolButton_14_clicked()
{
    CurrentNodeBeam->JBEAM_temp.clear();

    CurrentNodeBeam->ExtrudeNodes();
    MainNodeBeamUpdated();
    UpdateSelection();
    JBEAM_AddFromTemp();
    /*
    for(int i=0; i< CurrentNodeBeam->SelectedNodes2.size();i++)
    {
        CurrentNodeBeam->TempNode = CurrentNodeBeam->Nodes[CurrentNodeBeam->SelectedNodes2[i]];
        JBEAM_AddNode();
    }

    for(int i2=0; i2< CurrentNodeBeam->TempBeamsL.size(); i2++)
    {
        for(int i=0; i< CurrentNodeBeam->TempBeamsL.at(i2).size();i++)
        {
            CurrentNodeBeam->TempBeam = CurrentNodeBeam->TempBeamsL[i2][i];
            JBEAM_AddBeam();
        }
    }
    */



}

void MainWindow::on_lineEdit_editingFinished()
{

}

void MainWindow::on_lineEdit_textChanged(const QString &arg1)
{
    CurrentNodeBeam->CurrentNamePrefix = ui->lineEdit->text();
}

//Change orthographic view direction
void MainWindow::on_comboBox_3_views_activated(int index)
{

    if(index == 0)
    {
        //top
        glWidgetOViews[0]->setViewTop();
        glWidgetOViews[0]->textureid = 0;
    }
    else if(index == 1)
    {
        //bottom
        glWidgetOViews[0]->setViewBottom();
        glWidgetOViews[0]->textureid = 1;
    }
    else if(index == 2)
    {
        //front
        glWidgetOViews[0]->setViewFront();
        glWidgetOViews[0]->textureid = 2;
    }
    else if(index == 3)
    {
        //back
        glWidgetOViews[0]->setViewBack();
        glWidgetOViews[0]->textureid = 3;
    }
    else if(index == 4)
    {
        //right
        glWidgetOViews[0]->setViewRight();
        glWidgetOViews[0]->textureid = 4;
    }
    else if(index == 5)
    {
        //left
        glWidgetOViews[0]->setViewLeft();
        glWidgetOViews[0]->textureid = 5;
    }

    glWidgetOViews[0]->updateGL();


}

/* show arrows */
void MainWindow::on_checkBox_2_clicked()
{
    if(ui->checkBox_2->isChecked())
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->DrawTris = 1;
        }
        for(int i=0; i<4 ;i++)
        {
            glWidgetOViews[i]->ShowArrows=1;
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->DrawTris = 0;
        }
        for(int i=0; i<4 ;i++)
        {
            glWidgetOViews[i]->ShowArrows=0;
        }
    }
}

//change blueprint scaling
void MainWindow::on_lineEdit_bluep_scale_textEdited(const QString &arg1)
{
    /*
    glWidgetO->blueprint_scale[glWidgetO->textureid] = arg1.toFloat();
    glWidgetO->updateGL();*/
}

void MainWindow::on_lineEdit_9_bpoffY_textEdited(const QString &arg1)
{
    /*
    glWidgetO->blueprint_offY[glWidgetO->textureid] = arg1.toFloat();
    glWidgetO->updateGL();
    */
}

void MainWindow::on_lineEdit_9_bpoffX_textEdited(const QString &arg1)
{
    /*
    glWidgetO->blueprint_offX[glWidgetO->textureid] = arg1.toFloat();
    glWidgetO->updateGL();
    */
}

//Launch beamng
void MainWindow::on_toolButton_18_clicked()
{
    QString program = AppSettings->readsetting("beamnglocation");
    QProcess *myProcess = new QProcess(this);
    QString arguments = "-level ";
    arguments.append(AppSettings->readsetting("currentlevel"));
    arguments.append(" -vehicle ");
    arguments.append(AppSettings->readsetting("currentvehicle"));
#ifdef Q_OS_WIN
    myProcess->setNativeArguments(arguments);
#endif
    myProcess->start(program, QStringList());   //the path as it is (blanks), arguments native

}

void MainWindow::on_actionSettings_triggered()
{
    AppSettings->exec();
}

/* Add hubwheels */
void MainWindow::on_toolButton_19_clicked()
{
    ButtsUp(6);
    if(ui->toolButton_19->isChecked())
    {
        if(OpenGLViews->currentIndex()!=0) OpenGLViews->setCurrentIndex(0);
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->AddingWheels=1;
            glWidgetViews[i]->NodePicking=1;
        }
    }
    else
    {
        for(int i=0; i<2; i++)
        {
            glWidgetViews[i]->AddingWheels=0;
            glWidgetViews[i]->NodePicking=0;
            glWidgetViews[i]->TextOverlay.clear();
        }
    }
}


/* Update hubwheel to boxes below */
void MainWindow::on_listWidget_activated(const QModelIndex &index)
{
    /*
    for(int i=0; i<CurrentNodeBeam->Hubwheels.size(); i++)
    {
        if(CurrentNodeBeam->Hubwheels[i].name == ui->listWidget->currentItem()->text())
        {
            ui->lineEdit_hubwheel->setText(CurrentNodeBeam->Hubwheels[i].name);
            ui->lineEdit_hubwheel_2->setText(CurrentNodeBeam->Hubwheels[i].node1);
            ui->lineEdit_hubwheel_3->setText(CurrentNodeBeam->Hubwheels[i].node2);
            ui->lineEdit_hubwheel_4->setText(CurrentNodeBeam->Hubwheels[i].nodeArm);
            ui->lineEdit_hubwheel_5->setText(CurrentNodeBeam->Hubwheels[i].nodeS);
            ui->lineEdit_hubwheel_6->setText(QString::number(CurrentNodeBeam->Hubwheels[i].wheelDir));
        }
    }
    */

}

void MainWindow::on_pushButton_clicked()
{
    /*
    for(int i=0; i<CurrentNodeBeam->Hubwheels.size(); i++)
    {
        if(CurrentNodeBeam->Hubwheels[i].name == ui->listWidget->currentItem()->text())
        {
            CurrentNodeBeam->Hubwheels[i].name = ui->lineEdit_hubwheel->text();
            CurrentNodeBeam->Hubwheels[i].node1id = CurrentNodeBeam->FindBeamNodeByName(ui->lineEdit_hubwheel_2->text());
            CurrentNodeBeam->Hubwheels[i].node1 = ui->lineEdit_hubwheel_2->text();
            CurrentNodeBeam->Hubwheels[i].node2id = CurrentNodeBeam->FindBeamNodeByName(ui->lineEdit_hubwheel_3->text());
            CurrentNodeBeam->Hubwheels[i].node2 = ui->lineEdit_hubwheel_3->text();
            CurrentNodeBeam->Hubwheels[i].nodeArmid = CurrentNodeBeam->FindBeamNodeByName(ui->lineEdit_hubwheel_4->text());
            CurrentNodeBeam->Hubwheels[i].nodeArm = ui->lineEdit_hubwheel_4->text();
            CurrentNodeBeam->Hubwheels[i].nodeSid = CurrentNodeBeam->FindBeamNodeByName(ui->lineEdit_hubwheel_5->text());
            CurrentNodeBeam->Hubwheels[i].nodeS = ui->lineEdit_hubwheel_5->text();
            CurrentNodeBeam->Hubwheels[i].wheelDir = ui->lineEdit_hubwheel_6->text().toInt();

        }
    }
    */
 }

//Set hubwheel properties
void MainWindow::on_pushButton_2_clicked()
{
    /*
    HubWheelProperties->setWindowTitle("Hubwheel Arguments");
    if(HubWheelProperties->firstload == 0)
    {
        HubWheelProperties->LoadAll();
        HubWheelProperties->firstload = 1;
    }

    HubWheelProperties->selecting=1;
    HubWheelProperties->exec();
    if(HubWheelProperties->selected > -1)
    {
        //Something has been selected
        if((ui->listWidget->currentRow()>-1) && (ui->listWidget->currentRow()<CurrentNodeBeam->Hubwheels.size()))
        {
            CurrentNodeBeam->Hubwheels[ui->listWidget->currentRow()].arguments = HubWheelProperties->selected;
        }
    }

    HubWheelProperties->selecting = 0;
    HubWheelProperties->selected = -1;
    */
}

void MainWindow::SettingsUpdated()
{
    ApplyEditorPrefs();
    //Settings > Rigs of Rods: textures on/off (also in the Display tab)
    CurrentNodeBeam->RoRView.Textures = AppSettings->appsett->value("ror_view/Textures", CurrentNodeBeam->RoRView.Textures).toBool();
    for(auto &f : RoRDisplayRefresh) f();
    //Settings > General: vehicle type changed -> RoR or BeamNG menus and tabs
    if(AppSettings->appsett->value("vehicle_mode", "ror").toString() != LastVehicleMode)
    {
        LastVehicleMode = AppSettings->appsett->value("vehicle_mode", "ror").toString();
        SetRoRMode(PreferRoR());
    }
    LoadEditorColors(AppSettings->appsett);
    QVector <float> backgroundcolor;
    backgroundcolor.append((AppSettings->readsetting("bg_color_r").toInt())/255.0f);
    backgroundcolor.append((AppSettings->readsetting("bg_color_g").toInt())/255.0f);
    backgroundcolor.append((AppSettings->readsetting("bg_color_b").toInt())/255.0f);
    backgroundcolor.append(1.0f);

    QVector <float> gridcolor;
    gridcolor.append((AppSettings->readsetting("grid_color_r").toInt())/255.0f);
    gridcolor.append((AppSettings->readsetting("grid_color_g").toInt())/255.0f);
    gridcolor.append((AppSettings->readsetting("grid_color_b").toInt())/255.0f);
    gridcolor.append(1.0f);

    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->backgroundcolor = backgroundcolor;
        glWidgetViews[i]->gridcolor = gridcolor;
    }
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->backgroundcolor = backgroundcolor;
        glWidgetOViews[i]->gridcolor = gridcolor;
    }
    CurrentNodeBeam->VehicleAuthors[0] = AppSettings->readsetting("author");
    RefreshGLViews();
}

/* Reference mesh opacity adjust */
void MainWindow::on_horizontalSlider_sliderMoved(int position)
{
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->MeshOpacity = (float)position/100;
        glWidgetViews[i]->updateGL();
    }
}

//Set scale by measuring distance
void MainWindow::on_toolButton_20_clicked()
{
    if(ui->toolButton_20->isChecked())
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->MeasuringDistance=1;
            glWidgetOViews[i]->SetScaleByDistance=1;
        }
    }
    else
    {
        for(int i=0; i<4; i++)
        {
            glWidgetOViews[i]->MeasuringDistance=0;
            glWidgetOViews[i]->SetScaleByDistance=0;
        }
    }

}

void MainWindow::on_actionAbout_triggered()
{
    QMessageBox* about = new QMessageBox;
    about->setText(AboutBox);
    about->setWindowTitle("About NodeBEAM Editor");
    about->setStyleSheet("QMessageBox {background-color: qlineargradient(spread:pad, x1:0, y1:1, x2:0, y2:0, stop:0 rgba(201, 201, 201, 255), stop:1 rgba(227, 227, 227, 255));}");
    about->setIconPixmap(QPixmap(":/images/images/logo.png"));
    about->setWindowIcon(QPixmap(":/icons/icons/windowicon.png"));
    about->setTextFormat(Qt::RichText);
    about->setTextInteractionFlags(Qt::TextBrowserInteraction);   //the links open in the browser
    about->setAttribute(Qt::WA_DeleteOnClose);
    about->show();
}

/* Change orthographic view zoom */
void MainWindow::on_doubleSpinBox_editingFinished()
{

}

void MainWindow::on_doubleSpinBox_valueChanged(double arg1)
{

    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->ViewHeight = arg1;
        glWidgetOViews[i]->updateGL();
    }

}


/* Create duplicating array */
void MainWindow::on_toolButton_16_clicked()
{
    if(ui->toolButton_16->isEnabled())
    {
        ui->stackedWidget->setCurrentIndex(5);
    }
    else
    {
        ui->stackedWidget->setCurrentIndex(0);
    }
}


/* Launch Rigs of Rods with command line parameters */
void MainWindow::on_toolButton_27_clicked()
{
    EditorSettings *ini = AppSettings->appsett;
    const QString program = ini->value("rorlocation").toString();
    if(program.isEmpty() || !QFileInfo::exists(program))
    {
        QMessageBox::information(this, tr("Test in Rigs of Rods"), tr("Set RoR.exe first: Settings > Rigs of Rods."));
        return;
    }
    const QString source = CurrentNodeBeam->RoRExtra.Info.SourceFile;
    //save the vehicle first (Settings > Rigs of Rods)
    if(ini->value("ror_test_save", true).toBool() && !source.isEmpty() && !CurrentNodeBeam->RoRExtra.Info.SourceText.isEmpty())
    {
        QString summary;
        BackupFile(source);
        if(!CurrentNodeBeam->SaveRoRAs(source, summary)) { QMessageBox::warning(this, tr("Test in Rigs of Rods"), summary); return; }
    }
    //copy the vehicle's folder into the mods folder of the RoR user folder
    const QString user = ini->value("ror_user_folder").toString();
    if(ini->value("ror_test_copy_mods", false).toBool() && !source.isEmpty() && !user.isEmpty())
    {
        const QDir from = QFileInfo(source).absoluteDir();
        const QString mods = QDir(user).filePath("mods");
        if(!QFileInfo(from.absolutePath()).absoluteFilePath().startsWith(QFileInfo(user).absoluteFilePath(), Qt::CaseInsensitive))
        {
            const QString to = QDir(mods).filePath(from.dirName());
            QDir().mkpath(to);
            int copied = 0;
            for(const QFileInfo &f : from.entryInfoList(QDir::Files))
            {
                const QString target = QDir(to).filePath(f.fileName());
                QFile::remove(target);
                if(QFile::copy(f.absoluteFilePath(), target)) copied++;
            }
            statusBar()->showMessage(tr("%1 files copied to %2").arg(copied).arg(to), 8000);
        }
    }
    //command line: %map% and %truck% are replaced
    QString vehicle = ini->value("rorveh").toString();
    if(vehicle.isEmpty() && !source.isEmpty()) vehicle = QFileInfo(source).fileName();   //the current vehicle
    QString arguments = ini->value("ror_test_args", "-map %map% -truck %truck%").toString();
    arguments.replace("%map%", ini->value("rormap").toString()).replace("%truck%", vehicle);
    QProcess *process = new QProcess(this);
    process->setWorkingDirectory(QFileInfo(program).absolutePath());
#ifdef Q_OS_WIN
    process->setNativeArguments(arguments);
    process->start(program, QStringList());   //the path as it is (blanks), arguments native
#else
    process->start(program, QProcess::splitCommand(arguments));
#endif
    QObject::connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), process, &QObject::deleteLater);
}

/* file.truck.bak (newest) ... file.truck.bakN before a file is overwritten (Settings > Saving) */
void MainWindow::BackupFile(const QString &fileName)
{
    const int keep = qBound(0, Prefs().BackupCount, 9);
    if(keep <= 0 || !QFileInfo::exists(fileName)) return;
    auto name = [&fileName](int k) { return fileName + (k == 1 ? QString(".bak") : QString(".bak%1").arg(k)); };
    QFile::remove(name(keep));
    for(int k=keep-1; k>=1; k--) if(QFileInfo::exists(name(k))) QFile::rename(name(k), name(k + 1));
    QFile::copy(fileName, name(1));
}

int MainWindow::RecentMax() const
{
    return qBound(5, AppSettings->appsett->value("recent_max", 10).toInt(), 30);
}

/* After Settings: the parts that the editor takes over at once */
void MainWindow::ApplyEditorPrefs()
{
    if(!AutosaveTimer)
    {
        AutosaveTimer = new QTimer(this);
        QObject::connect(AutosaveTimer, &QTimer::timeout, this, [this]()
        {
            //only a RoR project that was saved once (it has a file)
            if(ProjectFile.endsWith(".rorproj", Qt::CaseInsensitive) && !CurrentNodeBeam->RoRExtra.Info.SourceText.isEmpty())
            {
                SaveRoRProject(ProjectFile);
                statusBar()->showMessage(tr("Project saved automatically: %1").arg(QFileInfo(ProjectFile).fileName()), 5000);
            }
        });
    }
    if(Prefs().AutosaveMinutes > 0) AutosaveTimer->start(Prefs().AutosaveMinutes*60*1000);
    else AutosaveTimer->stop();
    RefreshGLViews();
}

void MainWindow::on_actionRigs_of_Rods_Wiki_triggered()
{
    QString wiki = "https://docs.rigsofrods.org";
    QDesktopServices::openUrl(QUrl(wiki));
}

void MainWindow::on_actionBeamNG_Wiki_triggered()
{
    QString wiki = "http://wiki.beamng.com/";
    QDesktopServices::openUrl(QUrl(wiki));
}


/* === Lua script === */
// Run Lua script
void MainWindow::on_actionRun_triggered()
{
    QDir luafolder;
    luafolder.current();
    luafolder.cd(tr("lua"));

    CurrentNodeBeam->JBEAM_temp.clear();   
    QString fileName = QFileDialog::getOpenFileName(this, tr("Run Lua script"),
                                              luafolder.path(),
                                              tr("Lua script (*.lua *.*)"));
    if (!fileName.isEmpty())
    {
        CurrentNodeBeam->RunLUAScript(fileName);
        LastScript=fileName;
    }
    JBEAM_AddFromTemp();
    MainNodeBeamUpdated();
    JBEAM_ParseTextEdit();
}
//Run Lua script again
void MainWindow::on_actionRun_again_triggered()
{
    if(LastScript.size()>0)
    {
        CurrentNodeBeam->JBEAM_temp.clear();
        CurrentNodeBeam->RunLUAScript(LastScript);
        JBEAM_AddFromTemp();
        MainNodeBeamUpdated();
        JBEAM_ParseTextEdit();
    }
}
//Lua message to script log
void MainWindow::LUA_message(QString msg)
{
    ui->textBrowser->append(msg);
}


/* === JBEAM Text Edits ===*/

/* Parse JBEAM widget refresh button clicked */
void MainWindow::on_pushButton_3_clicked()
{
    if(*TexboxOutdated) JBEAM_UpdateAllNodes();
    JBEAM_ParseTextEdit();
    this->RefreshGLViews();
    *TexboxOutdated = 0;
}

/* Parse JBEAM widget */
void MainWindow::JBEAM_ParseTextEdit()
{
    CurrentNodeBeam->clear();
    bool ParsingFailed=0;
    CurrentNodeBeam->JbeamParsingTemp.clear();
    StatusBar_info->clear();

    QJsonParseError ParseError;
    for(int i=0; i<JBEAMwidgets.size();i++)
    {
        ParseError = CurrentNodeBeam->ParseJBEAM_TextEditP1(JBEAMwidgets.at(i)->toPlainText());

        if(ParseError.offset>0)
        {
            //Error message
            QString errormsg = "JBEAM read error: ";
            errormsg+= ParseError.errorString();
            errormsg+= ", on line: " + QString::number(CurrentNodeBeam->JbeamErrorLine);
            StatusBar_info->setText(errormsg);

            //Move cursor near error position
            QTextCursor cursor = JBEAMtextbox->textCursor();
            cursor.setPosition(ParseError.offset);
            JBEAMwidgets.at(i)->setTextCursor(cursor);

            JBEAMtabwidget->setCurrentIndex(i);
            ParsingFailed=1;
            break;
        }
    }
    if(!ParsingFailed)
    {
        CurrentNodeBeam->ParseJBEAM_TextEditP2();
        CurrentNodeBeam->JbeamParsingTemp.clear();
    }

    MainNodeBeamUpdated();
}

/* Toggle add nodes in the JBEAM edit widget at text cursor position on/off */
void MainWindow::on_checkBox_5_clicked()
{

}

/* Add node in JBEAM edit widget at text cursor position */
void MainWindow::JBEAM_AddNode()
{
    this->JBEAMtextbox->JBEAM_AddNode();
}

/* Add beam, in JBEAM edit widget at text cursor position */
void MainWindow::JBEAM_AddBeam()
{
    this->JBEAMtextbox->JBEAM_AddBeam();
}

void MainWindow::JBEAM_AddArrayItem(int ListType_id)
{
    this->JBEAMtextbox->JBEAM_AddArrayItem(ListType_id);
}

/* Add beams and nodes from temp */
void MainWindow::JBEAM_AddFromTemp()
{
    this->JBEAMtextbox->JBEAM_AddFromTemp();
}

//Write picked node in JBEAM widget
void MainWindow::PrintNodePicked(int node_id)
{
    this->JBEAMtextbox->PrintNodePicked(node_id);
}

int MainWindow::JBEAM_AddComment(int CursorPos, QString Comment)
{
    return this->JBEAMtextbox->JBEAM_AddComment(CursorPos, Comment);
}

/* Update selected nodes in JBEAM edit widget */
void MainWindow::JBEAM_UpdateSelectedNodes()
{
    for(int i=0; i<JBEAMwidgets.size();i++)
    {
        JBEAMwidgets.at(i)->JBEAM_UpdateSelectedNodes();
    }
}

/* Update all nodes */
void MainWindow::JBEAM_UpdateAllNodes()
{
    QVector<bool> updated(CurrentNodeBeam->Nodes.size(), false);

    for(int i=0; i<JBEAMwidgets.size();i++)
    {
        JBEAMwidgets.at(i)->JBEAM_UpdateAllNodes(updated.data());
    }
}

void MainWindow::JBEAM_DeleteNodes()
{
    for(int i=0; i<JBEAMwidgets.size();i++)
    {
        JBEAMwidgets.at(i)->JBEAM_DeleteNodes();
    }
}

//Delete beams
void MainWindow::JBEAM_DeleteBeams()
{
    for(int i=0; i<JBEAMwidgets.size();i++)
    {
        JBEAMwidgets.at(i)->JBEAM_DeleteBeams();
    }
}

/* Place new nodes at current text cursor location */
void MainWindow::on_pushButton_SetNodeCursor_clicked()
{
    this->JBEAMtextbox->PlaceNodeCursor();

}
/* Place new beams at current text cursor location */
void MainWindow::on_pushButton_SetBeamCursor_clicked()
{
    this->JBEAMtextbox->PlaceBeamCursor();
}

/* JBEAM text edit box Text changed event */
void MainWindow::on_JBEAM_textChanged()
{
    //JBEAM_UpdateCursors(JBEAMtextbox->toPlainText());
    //this->JBEAMtextbox->JBEAM_UpdateCursors();


    /* testing
    int begin, end, length = 0;
    QString text = JBEAMtextbox->toPlainText();
    length = text.length();
    JBEAM_FindOtherContainer(text,tr("triangles"),begin, end);
    text = text.left(length-(length-end));
    text = text.right(text.length()-begin);
    qDebug() << text;
    */
}

/*
bool MainWindow::FindListTypeContainer(QString JBEAM_box, QString beam, int &Begin, int &End, bool FindComma,int &RealEnd)
{

}
*/



/* Signal from OpenGL view to update JBEAM */
void MainWindow::JBEAM_Update()
{
    /*
    QVector <int> tempselected = CurrentNodeBeam->SelectedNodes;
    JBEAM_ParseTextEdit();
    CurrentNodeBeam->SelectedNodes = tempselected;
    */
}

/* Open blueprint adjustment widget for ortographic view */
void MainWindow::AdjustBlueprint(int WidgetID)
{
    Q_UNUSED(WidgetID);
    OpenBlueprintsTab(WorkPlanes.PrintSelected);   //everything about blueprints is in the tab
}

/* Open files dragged and dropped on the window */
void MainWindow::dropEvent(QDropEvent * dropevent)
{
    QStringList jbeams;

    qDebug() << "File dropped on window " << dropevent->mimeData()->urls();
    QList <QUrl> urls = dropevent->mimeData()->urls();
    for(int i=0; i<urls.size(); i++)
    {
        QString url = urls.at(i).url();
        QString fileName = url;
        fileName.replace("file:///","");

        QStringList suffix = url.split(".");
        QString suf = "jbeam";
        QString suf2 = "lua";
        const QString ext = QFileInfo(urls.at(i).toLocalFile()).suffix().toLower();
        static const QStringList rorExt = {"truck", "car", "boat", "airplane", "trailer", "train", "load", "fixed"};
        if(rorExt.contains(ext)) { OpenRoRFile(urls.at(i).toLocalFile()); continue; }
        if(ext == "rorproj") { OpenRoRProject(urls.at(i).toLocalFile()); continue; }
        if(suf.compare(suffix.last(),Qt::CaseInsensitive) == 0)
        {
            jbeams.append(fileName);
        }
        else if(suf2.compare(suffix.last(),Qt::CaseInsensitive) == 0)
        {
            //Run Lua script
            CurrentNodeBeam->JBEAM_temp.clear();
            if (!fileName.isEmpty())
            {
                CurrentNodeBeam->RunLUAScript(fileName);
                LastScript=fileName;
            }
            JBEAM_AddFromTemp();
            MainNodeBeamUpdated();
            JBEAM_ParseTextEdit();
        }
    }
    OpenJbeams(jbeams);
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    //User drags a file on the widget
    QList <QUrl> urls = event->mimeData()->urls();
    if(urls.size()>0)
    {
        QString url = urls.at(0).url();
        QStringList suffix = url.split(".");
        QString suf = "jbeam";
        QString suf2 = "lua";
        if(suf.compare(suffix.last(),Qt::CaseInsensitive) == 0)
        {
            event->acceptProposedAction();
        }
        else if(suf2.compare(suffix.last(),Qt::CaseInsensitive) == 0)
        {
            event->acceptProposedAction();
        }
    }
}


//Add collision triangles
void MainWindow::on_toolButton_17_clicked()
{
    if(ui->toolButton_17->isChecked())
    {
        if(glWidgetViews[0]->AddingJbeam_Enable("triangles"));
        else ui->toolButton_17->setChecked(0);
    }
    else glWidgetViews[0]->AddingJbeam_Disable();
}
//Flip collision triangles
void MainWindow::on_toolButton_35_clicked()
{
    if(ui->toolButton_35->isChecked())
    {

    }
    else
    {

    }
}

//User has selected tool from custom toolbox
void MainWindow::on_listWidget_2_itemActivated(QListWidgetItem *item)
{

}

void MainWindow::on_toolButton_30_clicked()
{
    if(ui->toolButton_30->isChecked())
    {
        if((ListType_id>-1) && (ListType_id<CurrentNodeBeam->ListTypes.size()))
        {
            if(glWidgetViews[0]->AddingJbeam_Enable(CurrentNodeBeam->ListTypes.at(ListType_id).keyword));
            else ui->toolButton_17->setChecked(0);
        }
    }
    else glWidgetViews[0]->AddingJbeam_Disable();
}

void MainWindow::on_listWidget_2_currentItemChanged(QListWidgetItem *current, QListWidgetItem *previous)
{
    ListType_id = -1;
    for(int i=0; i< CurrentNodeBeam->ListTypes.size();i++)
    {
        if(CurrentNodeBeam->ListTypes.at(i).keyword == current->text())
        {
            ListType_id = i;
        }
    }
    if((ui->toolButton_30->isChecked()) && (ListType_id>-1))
    {
        if(glWidgetViews[0]->AddingJbeam_id != ListType_id)
        {
            glWidgetViews[0]->AddingJbeam_Disable();
            if(glWidgetViews[0]->AddingJbeam_Enable(current->text()))
            {
                ui->label_21->setText(current->text());
            }
            else ui->toolButton_17->setChecked(0);
        }
    }
}

void MainWindow::on_toolButton_31_clicked()
{
    if(ui->toolButton_31->isChecked())
    {
        glWidgetViews[0]->EnableNodePicker();
    }
    else glWidgetViews[0]->DisableNodePicker();
}

/* Enable Mirror tool */
void MainWindow::on_toolButton_15_clicked()
{
    if(ui->toolButton_15->isChecked())
    {
        ui->stackedWidget->setCurrentIndex(6);
        ui->checkBox_mirrorx->setChecked(0);
        ui->checkBox_mirrory->setChecked(0);
        ui->checkBox_mirrorz->setChecked(0);

    }
    else
    {
        ui->stackedWidget->setCurrentIndex(0);
    }

}

/* Mirror selected nodes */
void MainWindow::on_toolButton_32_clicked()
{
    if(ui->checkBox_mirrorx->isChecked())
    {
        CurrentNodeBeam->MirrorNodes(0);
    }
    if(ui->checkBox_mirrory->isChecked())
    {
        CurrentNodeBeam->MirrorNodes(1);
    }
    if(ui->checkBox_mirrorz->isChecked())
    {
        CurrentNodeBeam->MirrorNodes(2);
    }
    this->RefreshGLViews();
    *TexboxOutdated = 1;
}

/* Refresh all open gl views */
/* Fill the "RoR" tab with the imported Rigs of Rods components */
void MainWindow::UpdateRoRTree()
{
    if(!RoRTree) return;
    const RoRExtras &e = CurrentNodeBeam->RoRExtra;
    RoRViewOptions &o = CurrentNodeBeam->RoRView;

    //Remember which categories were expanded
    QSet<QString> expanded;
    for(int i=0; i<RoRTree->topLevelItemCount(); i++)
        if(RoRTree->topLevelItem(i)->isExpanded()) expanded.insert(RoRTree->topLevelItem(i)->data(0, Qt::UserRole + 2).toString());

    QSignalBlocker blocker(RoRTree);
    RoRTree->clear();

    auto category = [&](const QString &key, const QString &title, int count, bool *option) -> QTreeWidgetItem*
    {
        if(count == 0) return nullptr;
        QTreeWidgetItem *cat = new QTreeWidgetItem(RoRTree);
        cat->setText(0, QString("%1 (%2)").arg(title).arg(count));
        cat->setData(0, Qt::UserRole + 2, key);
        if(option)
        {
            cat->setFlags(cat->flags() | Qt::ItemIsUserCheckable);
            cat->setCheckState(0, *option ? Qt::Checked : Qt::Unchecked);
            cat->setData(0, Qt::UserRole + 1, QVariant::fromValue(reinterpret_cast<quintptr>(option)));
        }
        cat->setExpanded(expanded.contains(key));
        return cat;
    };
    auto child = [](QTreeWidgetItem *cat, const QString &name, const QString &details, const QStringList &nodes, int kind, int index)
    {
        QTreeWidgetItem *it = new QTreeWidgetItem(cat);
        it->setText(0, name);
        it->setText(1, details);
        it->setToolTip(1, details);
        it->setData(0, Qt::UserRole, nodes);
        it->setData(0, Qt::UserRole + 3, kind);   //RoR element: click selects, double click edits
        it->setData(0, Qt::UserRole + 4, index);
    };
    auto n = [](float v) { return QString::number(v, 'g', 4); };

    //Skin
    if(QTreeWidgetItem *cat = category("cab", tr("Skin triangles"), CurrentNodeBeam->RoRCab.size(), &o.Cab))
    {
        int back = 0, contact = 0;
        for(int i=0; i<CurrentNodeBeam->RoRCab.size(); i++)
        {
            if(CurrentNodeBeam->RoRCab.at(i).BackMesh) back++;
            if(CurrentNodeBeam->RoRCab.at(i).Options.contains('c')) contact++;
        }
        child(cat, tr("backmesh"), QString::number(back), QStringList(), 0, -1);
        child(cat, tr("contact (c)"), QString::number(contact), QStringList(), 0, -1);
    }

    //Wheels
    if(QTreeWidgetItem *cat = category("wheels", tr("Wheels"), e.Wheels.size(), &o.Wheels))
    {
        for(int i=0; i<e.Wheels.size(); i++)
        {
            const RoRWheel &w = e.Wheels.at(i);
            QStringList flags;
            if(w.Braking) flags << tr("braked");
            if(w.Propulsion) flags << tr("driven");
            QString details = QString("%1, nodes %2-%3, r=%4 m, w=%5 m").arg(w.Kind, w.Node1, w.Node2, n(w.Radius), n(w.Width));
            if(w.RimRadius > 0.0f) details += QString(", rim %1 m").arg(n(w.RimRadius));
            if(!flags.isEmpty()) details += ", " + flags.join(", ");
            child(cat, tr("Wheel %1").arg(i+1), details, QStringList() << w.Node1 << w.Node2 << w.Arm, RoRWheelKind, i);
        }
    }
    if(QTreeWidgetItem *cat = category("axles", tr("Axles"), e.Axles.size(), &o.Axles))
        for(int i=0; i<e.Axles.size(); i++)
        {
            const RoRAxle &a = e.Axles.at(i);
            child(cat, tr("Axle %1").arg(i+1), QString("w1(%1 %2) - w2(%3 %4)").arg(a.Wheel1[0], a.Wheel1[1], a.Wheel2[0], a.Wheel2[1]),
                  QStringList() << a.Wheel1[0] << a.Wheel1[1] << a.Wheel2[0] << a.Wheel2[1], RoRAxleKind, i);
        }

    //Aerodynamics and propulsion
    if(QTreeWidgetItem *cat = category("wings", tr("Wings"), e.Wings.size(), &o.Wings))
        for(int i=0; i<e.Wings.size(); i++)
        {
            const RoRWing &w = e.Wings.at(i);
            static const QHash<QChar, QString> types = {{'n', "fixed"}, {'a', "aileron right"}, {'b', "aileron left"},
                                                        {'f', "flap"}, {'e', "elevator"}, {'r', "rudder"}};
            QStringList nodes;
            for(int k=0; k<8; k++) nodes << w.Node[k];
            child(cat, tr("Wing %1: %2").arg(i+1).arg(types.value(w.Type, QString(w.Type))),
                  QString("%1, %2..%3 deg, %4").arg(nodes.join(","), n(w.MinDeflection), n(w.MaxDeflection), w.Airfoil), nodes, RoRWingKind, i);
        }
    if(QTreeWidgetItem *cat = category("props", tr("Propellers"), e.Propellers.size(), &o.Propellers))
        for(int i=0; i<e.Propellers.size(); i++)
        {
            const RoRPropeller &p = e.Propellers.at(i);
            child(cat, tr("Propeller %1").arg(i+1), QString("%1, ref %2, back %3, %4 kW").arg(p.Kind, p.Ref, p.Back, n(p.Power)),
                  QStringList() << p.Ref << p.Back << p.Blade[0] << p.Blade[1] << p.Blade[2] << p.Blade[3], RoRPropellerKind, i);
        }
    if(QTreeWidgetItem *cat = category("jets", tr("Turbojets"), e.Turbojets.size(), &o.Turbojets))
        for(int i=0; i<e.Turbojets.size(); i++)
        {
            const RoRTurbojet &j = e.Turbojets.at(i);
            child(cat, tr("Turbojet %1").arg(i+1), QString("front %1, back %2, %3 kN, d %4/%5 m").arg(j.Front, j.Back, n(j.DryThrust), n(j.FrontDiameter), n(j.BackDiameter)),
                  QStringList() << j.Front << j.Back << j.Side, RoRTurbojetKind, i);
        }
    if(QTreeWidgetItem *cat = category("fusedrag", tr("Fuselage drag"), e.FuseDrags.size(), &o.FuseDrag))
        for(int i=0; i<e.FuseDrags.size(); i++)
        {
            const RoRFuseDrag &d = e.FuseDrags.at(i);
            child(cat, tr("Fusedrag %1").arg(i+1), QString("%1-%2, width %3").arg(d.Front, d.Back, d.Width > 0.0f ? n(d.Width) + " m" : QString("autocalc")),
                  QStringList() << d.Front << d.Back, RoRFuseDragKind, i);
        }
    if(QTreeWidgetItem *cat = category("screwprops", tr("Boat propellers"), e.Screwprops.size(), &o.Screwprops))
        for(int i=0; i<e.Screwprops.size(); i++)
        {
            const RoRScrewprop &p = e.Screwprops.at(i);
            child(cat, tr("Screwprop %1").arg(i+1), QString("ref %1, back %2, %3 kW").arg(p.Ref, p.Back, n(p.Power)),
                  QStringList() << p.Ref << p.Back << p.Top, RoRScrewpropKind, i);
        }

    //Meshes and lights
    int props = 0, flexbodies = 0;
    for(int i=0; i<e.MeshMarkers.size(); i++) { if(e.MeshMarkers.at(i).Flexbody) flexbodies++; else props++; }
    QTreeWidgetItem *propCat = category("propmeshes", tr("Props"), props, &o.PropMarkers);
    QTreeWidgetItem *flexCat = category("flexbodies", tr("Flexbodies"), flexbodies, &o.FlexbodyMarkers);
    for(int i=0; i<e.MeshMarkers.size(); i++)
    {
        const RoRMeshMarker &m = e.MeshMarkers.at(i);
        QString state;
        auto mesh = CurrentNodeBeam->RoRMeshes.constFind(m.Mesh.toLower());
        if(mesh != CurrentNodeBeam->RoRMeshes.constEnd())
            state = mesh.value().Loaded ? tr(", mesh loaded") : QString(", %1").arg(mesh.value().Error);
        child(m.Flexbody ? flexCat : propCat, m.Mesh, QString("ref %1, x %2, y %3, offset %4/%5/%6, rot %7/%8/%9%10")
              .arg(m.Ref, m.X, m.Y, n(m.OffsetX), n(m.OffsetY), n(m.OffsetZ)).arg(n(m.RotX), n(m.RotY), n(m.RotZ), state),
              QStringList() << m.Ref << m.X << m.Y, RoRMeshKind, i);
    }
    if(QTreeWidgetItem *cat = category("flares", tr("Flares"), e.Flares.size(), &o.Flares))
        for(int i=0; i<e.Flares.size(); i++)
        {
            const RoRFlare &f = e.Flares.at(i);
            static const QHash<QChar, QString> types = {{'f', "headlight"}, {'b', "brake light"}, {'l', "blinker left"},
                                                        {'r', "blinker right"}, {'R', "reverse light"}, {'u', "user"}};
            child(cat, tr("Flare %1: %2").arg(i+1).arg(types.value(f.Type, QString(f.Type))),
                  QString("ref %1, x %2, y %3").arg(f.Ref, f.X, f.Y), QStringList() << f.Ref << f.X << f.Y, RoRFlareKind, i);
        }

    //Cameras, cinecam and the other connections between two nodes
    if(QTreeWidgetItem *cat = category("cameras", tr("Cameras"), e.Cameras.size(), &o.Cameras))
        for(int i=0; i<e.Cameras.size(); i++)
        {
            const RoRCamera &c = e.Cameras.at(i);
            child(cat, tr("Camera %1").arg(i+1), QString("center %1, back %2, left %3").arg(c.Center, c.Back, c.Left),
                  QStringList() << c.Center << c.Back << c.Left, RoRCameraKind, i);
        }
    if(QTreeWidgetItem *cat = category("cinecam", tr("Cinecam"), e.Cinecams.size(), &o.Cinecam))
        for(int i=0; i<e.Cinecams.size(); i++)
        {
            const RoRCinecam &c = e.Cinecams.at(i);
            QStringList nodes;
            for(int k=0; k<8; k++) nodes << c.Node[k];
            child(cat, tr("Cinecam %1").arg(i+1), QString("bound to %1 - move it with the move arrows").arg(nodes.join(",")),
                  QStringList(), RoRCinecamKind, i);
        }
    if(QTreeWidgetItem *cat = category("connections", tr("Shocks, hydros, commands"), e.Info.Connections.size(), &o.Connections))
        for(int i=0; i<e.Info.Connections.size(); i++)
        {
            const QPair<QString, QString> &c = e.Info.Connections.at(i);
            QString text = QString("%1 - %2").arg(c.first, c.second);
            const QString kind = e.Info.ConnectionKinds.value(i);
            int k1 = -1;
            if(kind == "commands") k1 = 5; else if(kind == "commands2") k1 = 6; else if(kind == "triggers") k1 = 4;
            if(k1 >= 0)
            {
                //keys in RoR for the command numbers
                const QStringList t = RoRTokenize(CurrentNodeBeam->RoRLine(e.Info.ConnectionLines.value(i, -1))).tok;
                const QString a = RoRCommandKey(t.value(k1)), b = RoRCommandKey(t.value(k1 + 1));
                if(!a.isEmpty() || !b.isEmpty()) text += QString("   %1 / %2").arg(a, b);
            }
            child(cat, QString("%1 %2").arg(kind).arg(i+1), text, QStringList() << c.first << c.second, RoRConnectionKind, i);
        }

    if(RoRTree->topLevelItemCount() == 0)
    {
        QTreeWidgetItem *it = new QTreeWidgetItem(RoRTree);
        it->setText(0, tr("No Rigs of Rods components"));
        it->setText(1, tr("File > Open Rigs of Rods"));
    }
}

/* All Rigs of Rods display options, for load/save in editor.ini */
#define ROR_VIEW_FIELDS(X) \
    X(Cab) X(CabOpacity) X(Wheels) X(WheelsSolid) X(WheelArms) X(Axles) X(WheelSegments) \
    X(Wings) X(WingControlSurfaces) X(WingDeflection) X(WingOpacity) \
    X(Propellers) X(Turbojets) X(FuseDrag) X(Screwprops) X(ThrustArrows) X(ArrowLength) \
    X(PropMarkers) X(FlexbodyMarkers) X(MeshLabels) X(MarkerSize) X(Flares) X(FlareSize) \
    X(Cameras) X(Cinecam) X(CenterOfGravity) X(HighlightIssues) X(Meshes) X(MeshOpacity) X(Textures) X(Buoyancy) X(Connections)

//Store floats as double so editor.ini stays readable
static QVariant RoRIniValue(bool v) { return v; }
static QVariant RoRIniValue(int v) { return v; }
static QVariant RoRIniValue(float v) { return qRound(double(v)*10000.0)/10000.0; }

void MainWindow::LoadRoRViewOptions()
{
    RoRViewOptions &o = CurrentNodeBeam->RoRView;
    EditorSettings *s = AppSettings->appsett;
#define ROR_LOAD(F) o.F = s->value("ror_view/" #F, o.F).value<decltype(o.F)>();
    ROR_VIEW_FIELDS(ROR_LOAD)
#undef ROR_LOAD
}

void MainWindow::SaveRoRViewOptions()
{
    const RoRViewOptions &o = CurrentNodeBeam->RoRView;
    EditorSettings *s = AppSettings->appsett;
#define ROR_SAVE(F) s->setValue("ror_view/" #F, RoRIniValue(o.F));
    ROR_VIEW_FIELDS(ROR_SAVE)
#undef ROR_SAVE
    s->sync();
}

/* Open the RoR tab on a page: 0 Components, 1 Checks, 2 Info, 3 Display */
void MainWindow::ShowRoRPage(int page)
{
    if(page == 3)
    {
        int index = ui->EditorTab->indexOf(RoRDisplayTab);
        if(index >= 0 && ui->EditorTab->isTabVisible(index)) ui->EditorTab->setCurrentIndex(index);
        return;
    }
    if(page == 4) { ShowDrivetrainBlock(QString()); return; }
    if(page == 2)   //Vehicle: tab on top with its values on the left
    {
        const int index = ui->EditorTab->indexOf(VehicleTopPage);
        if(index >= 0 && ui->EditorTab->isTabVisible(index)) ui->EditorTab->setCurrentIndex(index);
        return;
    }
    if(page == 1)   //Checks: tab on top with the list on the left
    {
        const int index = ui->EditorTab->indexOf(ChecksTopPage);
        if(index >= 0 && ui->EditorTab->isTabVisible(index)) ui->EditorTab->setCurrentIndex(index);
        return;
    }
    QWidget *pages[] = { RoRTree, RoRChecksPage, RoRVehicleView };   //Info is part of Vehicle
    int index = ui->tabWidget->indexOf(pages[qBound(0, page, 2)]);
    if(index < 0 || !ui->tabWidget->isTabVisible(index)) return;
    ui->tabWidget->setCurrentIndex(index);
    //Drivetrain, Aircraft, Boat on top: their panel stays (no tabs on the left)
    QWidget *panel = LeftPanelOfTop(ui->EditorTab->currentWidget());
    LeftStackWidget->setCurrentWidget(panel ? panel : ui->tabWidget);
}

/* The RoR tabs are only shown while RoR data is loaded */
void MainWindow::UpdateRoRTabsVisible()
{
    const RoRExtras &e = CurrentNodeBeam->RoRExtra;
    bool ror = RoRMode || !e.Info.NodeOrder.isEmpty() || !CurrentNodeBeam->RoRCab.isEmpty() || !e.Wheels.isEmpty();
    QWidget *left[] = { RoRTree, RoRChecksPage, RoRInfoView, RoRVehicleView };
    bool show[] = { ror, ror, ror, ror };
    for(int i=0; i<4; i++)
    {
        int index = ui->tabWidget->indexOf(left[i]);
        if(index < 0) continue;
        if(!show[i] && ui->tabWidget->currentIndex() == index) ui->tabWidget->setCurrentIndex(0);
        ui->tabWidget->setTabVisible(index, show[i]);
    }
    //tabs of the vehicle type (.truck, .boat, .airplane, ...)
    for(QWidget *page : RoRCreatePages)
    {
        const int t = ui->EditorTab->indexOf(page);
        if(t < 0) continue;
        const bool show = RoRMode && RoRVehicleTabMode(page->property("rorTab").toString()) > 0;
        if(!show && ui->EditorTab->currentIndex() == t) ui->EditorTab->setCurrentIndex(0);
        ui->EditorTab->setTabVisible(t, show);
    }
    for(QWidget *w : { RoRDisplayTab, PhysicsTopPage, ChecksTopPage, VehicleTopPage })
    {
        int top = w ? ui->EditorTab->indexOf(w) : -1;
        if(top < 0) continue;
        if(!ror && ui->EditorTab->currentIndex() == top) ui->EditorTab->setCurrentIndex(0);
        ui->EditorTab->setTabVisible(top, ror);
    }
    //Wheels: not for a boat or a fixed object unless the file has wheels
    {
        const int t = ui->EditorTab->indexOf(ui->tab_4);
        const bool show = !RoRMode || RoRVehicleTabMode("Wheels") > 0;
        if(t >= 0)
        {
            if(!show && ui->EditorTab->currentIndex() == t) ui->EditorTab->setCurrentIndex(0);
            ui->EditorTab->setTabVisible(t, show);
        }
    }
}

void MainWindow::ShowRoRViewOptions()
{
    ShowRoRPage(3);
}

/* Select the given nodes (by name) in the 3D views */
void MainWindow::SelectRoRNodes(const QStringList &names)
{
    if(names.isEmpty()) return;
    QHash<QString, int> index;
    for(int i=0; i<CurrentNodeBeam->Nodes.size(); i++) index.insert(CurrentNodeBeam->Nodes.at(i).NodeName, i);
    CurrentNodeBeam->SelectedNodes.clear();
    for(int i=0; i<names.size(); i++)
    {
        int id = index.value(names.at(i), -1);
        if(id >= 0 && !CurrentNodeBeam->SelectedNodes.contains(id)) CurrentNodeBeam->SelectedNodes.append(id);
    }
    CurrentNodeBeam->SelectedNodes2 = CurrentNodeBeam->SelectedNodes;
    StatusBar_info->setText(tr("Selected nodes: %1").arg(names.join(", ")));
    RefreshGLViews();
}

void MainWindow::UpdateRoRAll()
{
    UpdateRoRTabsVisible();
    UpdateRoRTree();
    UpdateRoRIssues();
    UpdateRoRInfo();
    UpdateRoREngine();
    for(int i=0; i<ListTabCount; i++) UpdateListPanel(i);
    UpdateWheelsPanel();
    UpdateRoRVehicle();
    UpdateSectionUI();
    for(int i=0; i<RoRDisplayRefresh.size(); i++) RoRDisplayRefresh.at(i)();
    if(RoRViewSummary) RoRViewSummary->setText(CurrentNodeBeam->RoRVisualSummary());
}

/* Run the checks on the current vehicle and show the result */
static void RoRValueIssues(const NodeBeam *nb, QVector<RoRIssue> &issues);

void MainWindow::RunRoRChecksUI()
{
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    CurrentNodeBeam->RoRIssues = CurrentNodeBeam->RunRoRChecks();
    RoRValueIssues(CurrentNodeBeam, CurrentNodeBeam->RoRIssues);
    CurrentNodeBeam->RoRIssues += CurrentNodeBeam->RoRStructureIssues();
    CurrentNodeBeam->RoRIssueNodes.clear();
    for(int i=0; i<CurrentNodeBeam->RoRIssues.size(); i++)
        if(CurrentNodeBeam->RoRIssues.at(i).Severity >= 1)
            for(int k=0; k<CurrentNodeBeam->RoRIssues.at(i).Nodes.size(); k++)
                if(!CurrentNodeBeam->RoRIssueNodes.contains(CurrentNodeBeam->RoRIssues.at(i).Nodes.at(k)))
                    CurrentNodeBeam->RoRIssueNodes.append(CurrentNodeBeam->RoRIssues.at(i).Nodes.at(k));
    UpdateRoRAll();
    RefreshGLViews();
}

/* Checks list (left, Checks tab on top): issues grouped by category,
   errors first. The buttons on top count them and filter the list. */
void MainWindow::UpdateRoRIssues()
{
    if(!RoRIssueTree) return;
    QSignalBlocker blocker(RoRIssueTree);
    RoRIssueTree->clear();
    if(ChecksGlowItem)   //the item is gone: its glow too
    {
        ChecksGlowItem = nullptr;
        CurrentNodeBeam->RoRGlowLine = -1;
        CurrentNodeBeam->RoRGlowNodes.clear();
    }
    const QVector<RoRIssue> &issues = CurrentNodeBeam->RoRIssues;
    static const char *names[] = {"Info", "Warning", "Error"};
    static const QColor colors[] = {QColor(110, 110, 110), QColor(200, 120, 0), QColor(210, 30, 30)};
    int total[3] = {0, 0, 0};
    for(const RoRIssue &is : issues) total[qBound(0, is.Severity, 2)]++;
    //buttons on top: count per kind
    static const char *keys[] = {"info", "warnings", "errors"};
    static const char *labels[] = {"Info", "Warnings", "Errors"};
    for(int k=0; k<3; k++)
    {
        QToolButton *b = ChecksButtons.value(keys[k]);
        if(!b) continue;
        b->setText(tr(labels[k]) + "\n" + QString::number(total[k]));
        b->setStyleSheet(total[k] && k > 0 && b->isChecked()
            ? QString("QToolButton { color: %1; font-weight: bold; }").arg(colors[k].name()) : QString());
    }
    if(ChecksTopPage)
    {
        const int t = ui->EditorTab->indexOf(ChecksTopPage);
        if(t >= 0) ui->EditorTab->setTabText(t, (total[2] || total[1]) ? tr("Checks (%1)").arg(total[2] + total[1]) : tr("Checks"));
    }
    if(issues.isEmpty())
    {
        QTreeWidgetItem *it = new QTreeWidgetItem(RoRIssueTree);
        it->setText(0, tr("No results"));
        it->setText(1, tr("Import a Rigs of Rods file or press \"Run checks\""));
        return;
    }
    QMap<QString, QTreeWidgetItem*> categories;
    QMap<QString, QVector<int>> counts;
    for(int severity=2; severity>=0; severity--)
        for(int i=0; i<issues.size(); i++)
        {
            const RoRIssue &is = issues.at(i);
            if(is.Severity != severity) continue;
            if(!ChecksShow[qBound(0, is.Severity, 2)]) continue;
            QTreeWidgetItem *cat = categories.value(is.Category, nullptr);
            if(!cat)
            {
                cat = new QTreeWidgetItem(RoRIssueTree);
                categories.insert(is.Category, cat);
                counts.insert(is.Category, QVector<int>(3, 0));
            }
            counts[is.Category][is.Severity]++;
            QTreeWidgetItem *it = new QTreeWidgetItem(cat);
            it->setText(0, tr(names[is.Severity]));
            it->setForeground(0, colors[is.Severity]);
            it->setText(1, is.Text);
            it->setToolTip(1, is.Text + (is.Nodes.isEmpty() ? QString() : "\n" + tr("Nodes: %1").arg(is.Nodes.join(", ")))
                           + "\n" + tr("Click: light up in 3D, double click: open the message"));
            it->setData(0, Qt::UserRole, is.Nodes);
            //a beam (2 nodes) or a skin triangle is drawn as line / outline, else the nodes
            const bool shape = (is.Category == "Beams" && is.Nodes.size() == 2) || (is.Category == "Skin" && is.Nodes.size() == 3);
            it->setData(0, Qt::UserRole + 1, shape ? 0 : 1);
        }
    for(auto c = categories.begin(); c != categories.end(); ++c)
    {
        const QVector<int> &n = counts.value(c.key());
        QStringList parts;
        if(n.at(2)) parts << (n.at(2) == 1 ? tr("1 error") : tr("%1 errors").arg(n.at(2)));
        if(n.at(1)) parts << (n.at(1) == 1 ? tr("1 warning") : tr("%1 warnings").arg(n.at(1)));
        if(n.at(0)) parts << tr("%1 info").arg(n.at(0));
        c.value()->setText(0, c.key());
        c.value()->setText(1, parts.join(", "));
        c.value()->setForeground(1, n.at(2) ? colors[2] : (n.at(1) ? colors[1] : colors[0]));
        c.value()->setExpanded(n.at(2) || n.at(1) || !ChecksShow[1]);
        //category: all its nodes light up
        QStringList all;
        for(int k=0; k<c.value()->childCount(); k++)
            for(const QString &nm : c.value()->child(k)->data(0, Qt::UserRole).toStringList())
                if(!all.contains(nm)) all << nm;
        c.value()->setData(0, Qt::UserRole, all);
        c.value()->setData(0, Qt::UserRole + 1, 1);
        c.value()->setToolTip(1, tr("Click: light up all nodes of %1 in 3D, double click: all messages").arg(c.key()));
    }
    if(categories.isEmpty())
    {
        QTreeWidgetItem *it = new QTreeWidgetItem(RoRIssueTree);
        it->setText(0, tr("Nothing shown"));
        it->setText(1, tr("Switch on Errors, Warnings or Info on top"));
    }
}

/* A message of the Checks (or all of a category) in full, in a window */
void MainWindow::ShowCheckDialog(QTreeWidgetItem *item)
{
    if(!item || (!item->parent() && !item->childCount())) return;   //"No results"
    const QStringList nodes = item->data(0, Qt::UserRole).toStringList();
    auto message = [this](QTreeWidgetItem *it) -> QString
    {
        const QStringList n = it->data(0, Qt::UserRole).toStringList();
        return it->text(0) + ": " + it->text(1) + (n.isEmpty() ? QString() : "\n" + tr("Nodes: %1").arg(n.join(", ")));
    };
    QStringList texts;
    if(item->parent()) texts << message(item);
    else for(int i=0; i<item->childCount(); i++) texts << message(item->child(i));

    QDialog d(this);
    d.setWindowTitle(tr("Checks - %1").arg((item->parent() ? item->parent() : item)->text(0)));
    QVBoxLayout *v = new QVBoxLayout(&d);
    QPlainTextEdit *text = new QPlainTextEdit(texts.join("\n\n"));
    text->setReadOnly(true);
    text->setMinimumSize(520, item->parent() ? 130 : 320);
    v->addWidget(text);
    QHBoxLayout *h = new QHBoxLayout;
    QPushButton *select = new QPushButton(tr("Select the nodes"));
    select->setEnabled(!nodes.isEmpty());
    select->setToolTip(nodes.isEmpty() ? tr("This message has no nodes") : nodes.join(", "));
    QPushButton *copy = new QPushButton(tr("Copy"));
    QPushButton *close = new QPushButton(tr("Close"));
    close->setDefault(true);
    h->addWidget(select); h->addWidget(copy); h->addStretch(); h->addWidget(close);
    v->addLayout(h);
    QObject::connect(select, &QPushButton::clicked, &d, [this, &d, nodes]() { d.accept(); SelectRoRNodes(nodes); });
    QObject::connect(copy, &QPushButton::clicked, &d, [text]() { QGuiApplication::clipboard()->setText(text->toPlainText()); });
    QObject::connect(close, &QPushButton::clicked, &d, &QDialog::reject);
    d.exec();
}

/* Light up the nodes / beam of a message (or a whole category) in 3D;
   nullptr: off */
void MainWindow::GlowCheckItem(QTreeWidgetItem *item)
{
    NodeBeam *nb = CurrentNodeBeam;
    nb->RoRGlowLine = -1;
    nb->RoRGlowNodes.clear();
    ChecksGlowItem = nullptr;
    if(item)
    {
        nb->RoRGlowNodes = item->data(0, Qt::UserRole).toStringList();
        nb->RoRGlowShape = item->data(0, Qt::UserRole + 1).toInt();
        if(!nb->RoRGlowNodes.isEmpty()) ChecksGlowItem = item;
    }
    if(!ChecksGlowItem && RoRIssueTree) RoRIssueTree->clearSelection();
    StatusBar_info->setText(ChecksGlowItem ? tr("Lit up: %1").arg(nb->RoRGlowNodes.join(", "))
                                           : (item ? tr("This message has no nodes") : QString()));
    RefreshGLViews();
}

static QIcon RoRCreateIcon(const QString &name);

/* Top tab "Checks" like Drivetrain: run, which messages are listed,
   highlight; the list itself is the panel on the left */
void MainWindow::BuildChecksTab()
{
    ChecksTopPage = new QWidget;
    QHBoxLayout *row = new QHBoxLayout(ChecksTopPage);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(6);
    auto tool = [this](const QString &key, const QString &text, const QString &icon, const QString &tip, bool checkable) -> QToolButton*
    {
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setIcon(RoRCreateIcon(icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(checkable);
        b->setMinimumWidth(qMax(70, b->fontMetrics().horizontalAdvance(text) + 14));
        b->setToolTip(tip);
        ChecksButtons.insert(key, b);
        return b;
    };
    auto group = [row](const QString &title, const QList<QWidget*> &widgets)
    {
        QVBoxLayout *g = new QVBoxLayout;
        g->setSpacing(1);
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(3);
        for(QWidget *w : widgets) h->addWidget(w);
        g->addLayout(h);
        QLabel *l = new QLabel(title);
        l->setAlignment(Qt::AlignCenter);
        l->setStyleSheet("color: #666; border-top: 1px solid #d6d6d6;");
        g->addWidget(l);
        row->addLayout(g);
        QFrame *sep = new QFrame;
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        row->addWidget(sep);
    };
    group(tr("Check"), {
        tool("run", tr("Run checks"), "crun", tr("Check the vehicle again"), false) });
    group(tr("List"), {
        tool("errors", tr("Errors") + "\n0", "cerror", tr("Show the errors in the list"), true),
        tool("warnings", tr("Warnings") + "\n0", "cwarn", tr("Show the warnings in the list"), true),
        tool("info", tr("Info") + "\n0", "cinfo", tr("Show the info messages in the list"), true) });
    group(tr("Display"), {
        tool("highlight", tr("Highlight\nproblem nodes"), "chigh", tr("Mark the nodes of errors and warnings in the views"), true) });
    QLabel *hint = new QLabel(tr("Click a message on the left: its nodes or beam light up in 3D (click again: off)\n"
                                 "Click a group: all its nodes light up\n"
                                 "Double click: open the whole message in a window"));
    hint->setStyleSheet("color: #555;");
    row->addWidget(hint);
    row->addStretch();
    ui->EditorTab->addTab(ChecksTopPage, tr("Checks"));   //at the end, after Display

    static const char *keys[] = {"info", "warnings", "errors"};
    for(int k=0; k<3; k++)
    {
        QToolButton *b = ChecksButtons.value(keys[k]);
        b->setChecked(ChecksShow[k]);
        QObject::connect(b, &QToolButton::toggled, this, [this, k](bool on)
        {
            ChecksShow[k] = on;
            UpdateRoRIssues();
            RefreshGLViews();
        });
    }
    QObject::connect(ChecksButtons["run"], &QToolButton::clicked, this, [this]() { RunRoRChecksUI(); });
    QToolButton *highlight = ChecksButtons["highlight"];
    highlight->setChecked(CurrentNodeBeam->RoRView.HighlightIssues);
    QObject::connect(highlight, &QToolButton::toggled, this, [this](bool v)
    {
        CurrentNodeBeam->RoRView.HighlightIssues = v;
        SaveRoRViewOptions();
        for(int i=0; i<RoRDisplayRefresh.size(); i++) RoRDisplayRefresh.at(i)();
        RefreshGLViews();
    });
    RoRDisplayRefresh.append([this, highlight]()
    {
        QSignalBlocker b(highlight);
        highlight->setChecked(CurrentNodeBeam->RoRView.HighlightIssues);
    });
}

/* Info page: data of the imported file, masses, engine, torque curve */
void MainWindow::UpdateRoRInfo()
{
    if(!RoRInfoView) return;
    const RoRInfo &info = CurrentNodeBeam->RoRExtra.Info;
    const RoRExtras &e = CurrentNodeBeam->RoRExtra;
    auto esc = [](const QString &t) { return t.toHtmlEscaped(); };
    auto row = [&esc](const QString &k, const QString &v) { return v.isEmpty() ? QString() : QString("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(esc(k), esc(v)); };

    if(info.NodeOrder.isEmpty() && e.Wheels.isEmpty() && CurrentNodeBeam->RoRCab.isEmpty())
    {
        RoRInfoHtml.clear();
        RoRInfoView->setHtml(tr("<p>No Rigs of Rods file opened.</p><p>File &gt; Open Rigs of Rods ...</p>"));
        return;
    }

    QString html = "<style>td{padding-right:10px;} h3{margin-top:10px;margin-bottom:2px;}</style>";
    html += QString("<h2>%1</h2>").arg(esc(CurrentNodeBeam->VehicleName));

    html += "<h3>" + tr("General") + "</h3><table>";
    html += row(tr("Authors"), info.Authors.join("\n"));
    html += row(tr("File info"), info.FileInfo);
    html += row(tr("Nodes / beams"), QString("%1 / %2").arg(CurrentNodeBeam->Nodes.size()).arg(CurrentNodeBeam->Beams.size()));
    html += row(tr("Other connections"), QString::number(info.Connections.size()));
    html += "</table>";
    if(!info.Description.trimmed().isEmpty())
        html += "<p>" + esc(info.Description.trimmed()).replace("\n", "<br>") + "</p>";

    html += "<h3>" + tr("Mass") + "</h3><table>";
    html += row(tr("Dry mass"), info.DryMass > 0.0f ? QString("%1 kg").arg(info.DryMass) : tr("not set"));
    html += row(tr("Cargo mass"), QString("%1 kg").arg(info.CargoMass));
    html += row(tr("Load nodes"), info.LoadNodes.isEmpty() ? tr("none") : info.LoadNodes.join(", "));
    if(info.DefaultLoadWeight >= 0.0f) html += row(tr("Default load weight"), QString("%1 kg").arg(info.DefaultLoadWeight));
    html += row(tr("Material"), info.Material);
    QVector3D cog; float mass = 0.0f;
    if(CurrentNodeBeam->RoRCenterOfGravity(cog, mass))
    {
        html += row(tr("Center of gravity (approx.)"), QString("%1 / %2 / %3").arg(cog.x(), 0, 'f', 2).arg(cog.y(), 0, 'f', 2).arg(cog.z(), 0, 'f', 2));
        if(mass > 0.0f) html += row(tr("Total mass"), QString("%1 kg").arg(mass, 0, 'f', 0));
    }
    html += "</table>";

    html += "<h3>" + tr("Components") + "</h3><p>" + esc(CurrentNodeBeam->RoRVisualSummary()) +
            QString(", cameras: %1, cinecam: %2").arg(e.Cameras.size()).arg(e.Cinecams.size()) + "</p>";

    if(!info.Engine.isEmpty() || !info.Brakes.isEmpty() || !e.Propellers.isEmpty() || !e.Turbojets.isEmpty())
        html += "<p>" + tr("Engine, gears, brakes and propulsion: see the Drivetrain, Aircraft and Boat tabs.") + "</p>";
    RoRInfoView->setHtml(html);
    RoRInfoHtml = html;
}

/* The drivetrain blocks: buttons on top and blocks of the panel on the left.
   kind 'S': first data line of a section, 'D': a directive line. line: what
   a new entry gets (every value set, so each field can be changed). */
static QIcon RoRCreateIcon(const QString &name);
struct DrivetrainDef { QString key, label, title, icon, group; char kind; QString name, line; };
static const QVector<DrivetrainDef> &DrivetrainDefs()
{
    static const QVector<DrivetrainDef> d = {
        {"engine", "Engine", "Engine", "engine", "Engine", 'S', "engine", "1000, 2500, 1500, 4.0, 3.5, 1.0, 3.2, 2.1, 1.4, 1.0, 0.8, -1"},
        {"engoption", "", "Engine options", "", "", 'S', "engoption", "10, t, -1, -1, -1, -1, -1, -1, -1, -1, -1"},
        {"engturbo", "Turbo", "Turbo (engturbo)", "turbo", "Engine", 'S', "engturbo", "1, 0.2, 1, 430, 3200"},
        {"brakes", "", "Brakes", "", "", 'S', "brakes", "30000, -1"},
        {"abs", "ABS", "ABS (AntiLockBrakes)", "abs", "Driving aids", 'D', "antilockbrakes", "AntiLockBrakes 12, 15, 2000, mode: ON"},
        {"tc", "Traction", "Traction control", "tc", "Driving aids", 'D', "tractioncontrol", "TractionControl 6, 0.01, 100, 2000, mode: ON"},
        {"cruise", "Cruise control", "Cruise control", "cruise", "Driving aids", 'D', "cruisecontrol", "cruisecontrol 10 1"},
        {"limit", "Speed limiter", "Speed limiter", "limit", "Driving aids", 'D', "speedlimiter", "speedlimiter 25"},
        {"interaxles", "Interaxle", "Interaxle differentials", "interaxle", "Power transfer", 'S', "interaxles", "1, 2, d(ol)"},
        {"transfercase", "Transfer case", "Transfer case", "transfer", "Power transfer", 'S', "transfercase", "1, 2, 1, 0"},
    };
    return d;
}
static const DrivetrainDef &DrivetrainDefOf(const QString &key)
{
    const QVector<DrivetrainDef> &d = DrivetrainDefs();
    for(int i=0; i<d.size(); i++) if(d.at(i).key == key) return d.at(i);
    return d.first();
}
/* Line of the entry in the RoR text, -1: the vehicle does not have it */
static int DrivetrainLine(NodeBeam *nb, const DrivetrainDef &d)
{
    if(d.kind == 'D') return nb->RoRFindDirective(d.name);
    return nb->RoRSectionLineNumbers(d.name).value(0, -1);
}
/* Add the entry with its default values; returns its line (-1: not possible) */
static int DrivetrainInsert(NodeBeam *nb, const DrivetrainDef &d, QString *why = nullptr)
{
    if((d.key == "interaxles" || d.key == "transfercase") && nb->RoRExtra.Axles.size() < 2)
    {
        if(why) *why = QObject::tr("%1 needs at least two axles (the vehicle has %2)").arg(d.name).arg(nb->RoRExtra.Axles.size());
        return -1;
    }
    if(d.kind == 'D') return nb->RoRInsertDirective(d.line, false, false);
    const int at = nb->RoRInsertLine(d.name, d.line, false);
    if(d.key == "engine")
    {
        //like a new engine of the create tab: engine options and a torque curve too
        if(nb->RoRSectionLineNumbers("engoption").isEmpty()) nb->RoRInsertLine("engoption", DrivetrainDefOf("engoption").line, false);
        if(nb->RoRSectionLineNumbers("torquecurve").isEmpty()) nb->RoRInsertLine("torquecurve", "turbodiesel", false);
    }
    return DrivetrainLine(nb, d) >= 0 ? DrivetrainLine(nb, d) : at;
}

/* Drivetrain panel (left, no tabs): every drivetrain entry RoR knows as a
   block. A block the vehicle does not have shows empty fields; a value typed
   in adds the entry (the other values RoR defaults). The values are edited
   in place: each change replaces the value in the line of the RoR text
   (WorkText), everything else of the line stays. */
void MainWindow::UpdateRoREngine()
{
    if(!RoREngineView) return;
    NodeBeam *nb = CurrentNodeBeam;
    const RoRInfo &info = nb->RoRExtra.Info;
    const RoRExtras &e = nb->RoRExtra;
    const int scroll = RoREngineView->verticalScrollBar()->value();
    DrivetrainBlocks.clear();

    QWidget *page = new QWidget;
    QVBoxLayout *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(8, 8, 8, 8);
    pageLayout->setSpacing(8);
    QVBoxLayout *v = pageLayout;            //where the current block puts its rows
    if(info.WorkText.isEmpty())
    {
        QLabel *l = new QLabel(tr("No Rigs of Rods vehicle open.\n\nFile > Open Rigs of Rods ..."));
        l->setStyleSheet("color: #555;");
        pageLayout->addWidget(l);
        pageLayout->addStretch();
        RoREngineView->setWidget(page);
        return;
    }
    auto heading = [&v](const QString &text)
    {
        QLabel *l = new QLabel("<b>" + text.toHtmlEscaped() + "</b>");
        v->addSpacing(4);
        v->addWidget(l);
    };
    //after a change: rebuild the page (not from inside the signal of its own widget)
    auto refresh = [this]()
    {
        QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); });
    };
    //first data line of a section
    auto sectionLine = [this](const QString &section) -> int
    {
        const QVector<int> lines = CurrentNodeBeam->RoRSectionLineNumbers(section);
        for(int i=0; i<lines.size(); i++) if(RoRTokenize(CurrentNodeBeam->RoRLine(lines.at(i))).tok.size() >= 2) return lines.at(i);
        return -1;
    };
    //value k of the line: write the text as typed (numbers checked)
    auto setValue = [this, refresh](int line, int k, const QString &text, bool number) -> bool
    {
        const QString value = text.trimmed();
        bool ok = !value.isEmpty() && RoRSyntax::IsValue(value);
        if(ok && number) { value.toDouble(&ok); }
        if(!ok || line < 0) return false;
        if(RoRTokenize(CurrentNodeBeam->RoRLine(line)).tok.value(k) == value) return true;
        const QString why = RoRChangeValue(CurrentNodeBeam, line, k, value);
        if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(value, why), 8000); return false; }
        refresh();
        return true;
    };
    //line edit for value k of a line
    auto edit = [setValue](int line, int k, const QString &value, bool number = true) -> QLineEdit*
    {
        QLineEdit *le = new QLineEdit(value);
        le->setMaximumWidth(110);
        QObject::connect(le, &QLineEdit::editingFinished, le, [le, setValue, line, k, value, number]()
        {
            if(le->text().trimmed() == value) return;
            if(!setValue(line, k, le->text(), number)) le->setText(value);
        });
        return le;
    };
    auto form = [&v]() { QFormLayout *f = new QFormLayout; f->setLabelAlignment(Qt::AlignLeft); v->addLayout(f); return f; };

    /* A block: title, in the vehicle or not, Remove; its rows go to v */
    std::function<QFormLayout*(const QString &)> block = [this, nb, &v, pageLayout](const QString &key) -> QFormLayout*
    {
        const DrivetrainDef &d = DrivetrainDefOf(key);
        const bool present = DrivetrainLine(nb, d) >= 0;
        QFrame *box = new QFrame;
        box->setObjectName("dtBlock");
        const bool marked = (DrivetrainHighlight == key);
        box->setStyleSheet(QString("QFrame#dtBlock { background: %1; border: %2; border-radius: 5px; }")
                           .arg(present ? "#ffffff" : "#fbfbfb",
                                marked ? "2px solid #2f7fc1" : (present ? "1px solid #c9c9c9" : "1px solid #d4d4d4")));
        QVBoxLayout *bl = new QVBoxLayout(box);
        bl->setContentsMargins(9, 6, 9, 8);
        bl->setSpacing(4);
        QHBoxLayout *head = new QHBoxLayout;
        head->setSpacing(8);
        QLabel *title = new QLabel("<b>" + tr(d.title.toUtf8().constData()).toHtmlEscaped() + "</b>");
        head->addWidget(title);
        QLabel *badge = new QLabel(present ? tr("in the vehicle") : tr("not in the vehicle"));
        badge->setStyleSheet(present ? "color: #1e6b34; background: #dff3e5; border: 1px solid #9fd3ae; border-radius: 8px; padding: 0 6px;"
                                     : "color: #555; background: #eeeeee; border: 1px solid #d0d0d0; border-radius: 8px; padding: 0 6px;");
        head->addWidget(badge);
        head->addStretch();
        if(present)
        {
            QPushButton *remove = new QPushButton(tr("Remove"));
            remove->setToolTip(tr("Remove %1 from the vehicle (Undo: Ctrl+Z)").arg(d.name));
            head->addWidget(remove);
            QObject::connect(remove, &QPushButton::clicked, this, [this, key]()
            {
                NodeBeam *nb = CurrentNodeBeam;
                const DrivetrainDef &d = DrivetrainDefOf(key);
                QVector<int> rm;
                if(d.kind == 'D') rm << nb->RoRFindDirective(d.name);
                else rm = nb->RoRSectionLineNumbers(d.name);
                //without an engine its options, turbo and torque curve mean nothing
                if(key == "engine")
                    for(const char *dep : {"engoption", "engturbo", "torquecurve"}) rm += nb->RoRSectionLineNumbers(dep);
                nb->RoRRemoveLines(rm); //the empty section header goes too
                ui->statusBar->showMessage(tr("Removed %1").arg(d.name), 6000);
                QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); });
            });
        }
        bl->addLayout(head);
        pageLayout->addWidget(box);
        DrivetrainBlocks.insert(key, box);
        v = bl;
        QFormLayout *f = new QFormLayout;
        f->setLabelAlignment(Qt::AlignLeft);
        f->setHorizontalSpacing(10);
        f->setVerticalSpacing(3);
        bl->addLayout(f);
        return f;
    };
    /* Field for value k of a block's line. Empty when the vehicle does not
       have it: a value typed in adds the line first. pad: value for fields
       in between that the line does not have yet */
    std::function<QLineEdit*(QFormLayout *, const QString &, const QString &, int, const QString &, bool, const QString &)> field =
        [this, nb, refresh](QFormLayout *f, const QString &key, const QString &label, int k, const QString &unit, bool number, const QString &pad) -> QLineEdit*
    {
        const DrivetrainDef &d = DrivetrainDefOf(key);
        const int line = DrivetrainLine(nb, d);
        const QString value = line >= 0 ? RoRTokenize(nb->RoRLine(line)).tok.value(k) : QString();
        QLineEdit *le = new QLineEdit(value);
        le->setMaximumWidth(110);
        if(line < 0)
        {
            le->setPlaceholderText(QString(QChar(0x2013)));
            le->setStyleSheet("QLineEdit { border: 1px solid #d0d0d0; background: #fafafa; color: #888; }");
            le->setToolTip(tr("Not in the vehicle - a value typed in adds %1").arg(d.name));
        }
        QWidget *w = le;
        if(!unit.isEmpty())
        {
            w = new QWidget;
            QHBoxLayout *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(5);
            h->addWidget(le);
            QLabel *u = new QLabel(unit);
            u->setStyleSheet("color: #555;");
            h->addWidget(u);
            h->addStretch();
        }
        f->addRow(tr(label.toUtf8().constData()), w);
        QObject::connect(le, &QLineEdit::editingFinished, le, [this, le, key, k, value, refresh]()
        {
            const QString text = le->text().trimmed();
            if(text == value) return;
            NodeBeam *nb = CurrentNodeBeam;
            const DrivetrainDef &d = DrivetrainDefOf(key);
            const int now = DrivetrainLine(nb, d);
            const QString why = RoRValueProblem(d.name, k, text, now >= 0 ? RoRTokenize(nb->RoRLine(now)).tok : QStringList());
            if(text.isEmpty() || !why.isEmpty())
            {
                if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(text, why), 8000); }
                le->setText(value);
                return;
            }
            int line = DrivetrainLine(nb, d);
            if(line < 0)
            {
                QString why;
                line = DrivetrainInsert(nb, d, &why);
                if(line < 0) { le->setText(value); ui->statusBar->showMessage(why, 8000); return; }
                ui->statusBar->showMessage(tr("Added %1").arg(d.name), 6000);
            }
            const QString refused = RoRChangeValue(nb, line, k, text);
            if(!refused.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(text, refused), 8000); le->setText(value); return; }
            DrivetrainHighlight = key;
            refresh();
        });
        return le;
    };
    /* Choice for value k (engine type, ABS / TC mode). modeKey: the value
       needs "mode:" in front (ABS, TC) */
    std::function<void(QFormLayout *, const QString &, const QString &, int, const QStringList &, bool)> choice =
        [this, nb, refresh](QFormLayout *f, const QString &key, const QString &label, int k, const QStringList &options, bool modeKey)
    {
        const DrivetrainDef &d = DrivetrainDefOf(key);
        const int line = DrivetrainLine(nb, d);
        const QStringList tok = line >= 0 ? RoRTokenize(nb->RoRLine(line)).tok : QStringList();
        const QString value = modeKey ? tok.mid(k + 1).join(" ") : tok.value(k);
        struct NoWheelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };
        QComboBox *c = new NoWheelCombo;
        c->setEditable(modeKey);              //RoR also takes combinations (ON&NODASH)
        c->addItem(QString());
        c->addItems(options);
        c->setCurrentText(value);
        if(!modeKey)
        {
            int idx = -1;
            for(int i=0; i<c->count(); i++) if(c->itemText(i).section(' ', 0, 0) == value) idx = i;
            if(idx < 0 && !value.isEmpty()) { c->addItem(value); idx = c->count() - 1; }
            c->setCurrentIndex(qMax(0, idx));
        }
        c->setMaximumWidth(150);
        f->addRow(tr(label.toUtf8().constData()), c);
        auto apply = [this, c, key, k, value, modeKey, tok, refresh]()
        {
            const QString text = modeKey ? c->currentText().trimmed() : c->currentText().section(' ', 0, 0).trimmed();
            if(text.isEmpty() || text == value) return;
            //mode: combinations like ON&NODASH; otherwise one of the list
            const QString why = modeKey ? QString() : RoRValueProblem(DrivetrainDefOf(key).name, k, text, tok);
            if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(text, why), 8000); return; }
            NodeBeam *nb = CurrentNodeBeam;
            const DrivetrainDef &d = DrivetrainDefOf(key);
            int line = DrivetrainLine(nb, d);
            if(line < 0)
            {
                QString why;
                line = DrivetrainInsert(nb, d, &why);
                if(line < 0) { ui->statusBar->showMessage(why, 8000); return; }
            }
            QString refused;
            if(modeKey)
            {
                //"mode: ON" (RoR reads the attribute after "mode:"), as last value
                const QString before = nb->RoRLine(line);
                RoRTokenLine t = RoRTokenize(before);
                int at = t.tok.indexOf(QRegularExpression("^mode$", QRegularExpression::CaseInsensitiveOption));
                if(at >= 0) { while(t.tok.size() > at) { t.tok.removeLast(); t.sep.removeLast(); } }
                const RoRSectionDef def = RoRSyntax::Section(d.name, t.tok);
                for(int j=t.tok.size(); j<k && j<def.fields.size(); j++) { RoRSetToken(t, j, def.fields.at(j).none); }
                if(!RoRSetRest(t, k, "mode: " + text)) { refused = tr("no ; here, it starts a comment"); }
                else { refused = RoRLineRefused(d.name, before, t); }
                if(refused.isEmpty()) { nb->RoRReplaceLine(line, RoRJoin(t)); }
            }
            else { refused = RoRChangeValue(nb, line, k, text); }
            if(!refused.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(text, refused), 8000); return; }
            DrivetrainHighlight = key;
            refresh();
        };
        if(modeKey) QObject::connect(c->lineEdit(), &QLineEdit::editingFinished, c, apply);
        QObject::connect(c, QOverload<int>::of(&QComboBox::activated), c, apply);
    };
    auto note = [&v](const QString &text)
    {
        QLabel *l = new QLabel(text);
        l->setWordWrap(true);
        l->setStyleSheet("color: #555;");
        v->addWidget(l);
    };

    //trailer, airplane: only the brakes
    const bool brakesOnly = RoRVehicleTabMode("Drivetrain") == 1;
    if(!brakesOnly)
    {
    /* ---- Engine ---- */
    {
        QFormLayout *f = block("engine");
        field(f, "engine", "Shift down rpm", 0, QString(), true, "-1");
        field(f, "engine", "Shift up rpm", 1, QString(), true, "-1");
        field(f, "engine", "Torque", 2, "Nm", true, "-1");
        field(f, "engine", "Differential ratio", 3, QString(), true, "1");
    }
    //engine: shift down rpm, shift up rpm, torque, differential, reverse, neutral, gears..., -1
    const int engineLine = sectionLine("engine");
    const QStringList en = engineLine >= 0 ? RoRTokenize(CurrentNodeBeam->RoRLine(engineLine)).tok : QStringList();
    double torque = 0.0;
    if(en.size() >= 6)
    {
        torque = en.at(2).toDouble();
        const double diff = en.at(3).toDouble();
        //gears up to the first value <= 0 (the -1 at the end)
        int end = 6;
        while(end < en.size() && en.at(end).toDouble() > 0.0) end++;
        heading(tr("Gears"));
        QGridLayout *g = new QGridLayout;
        g->addWidget(new QLabel("<b>" + tr("Gear") + "</b>"), 0, 0);
        g->addWidget(new QLabel("<b>" + tr("Ratio") + "</b>"), 0, 1);
        g->addWidget(new QLabel("<b>" + tr("Total (x differential)") + "</b>"), 0, 2);
        for(int k=4; k<end; k++)
        {
            const int r = k - 3;
            const QString name = k == 4 ? tr("Reverse") : k == 5 ? tr("Neutral") : QString::number(k - 5);
            const double ratio = en.at(k).toDouble();
            g->addWidget(new QLabel(name), r, 0);
            g->addWidget(edit(engineLine, k, en.at(k)), r, 1);
            g->addWidget(new QLabel(diff > 0.0 && ratio != 0.0 ? QString::number(ratio*diff, 'f', 2) : QString("-")), r, 2);
        }
        g->setColumnStretch(3, 1);
        v->addLayout(g);
        QHBoxLayout *gb = new QHBoxLayout;
        QPushButton *addGear = new QPushButton(tr("Add gear"));
        QPushButton *removeGear = new QPushButton(tr("Remove last gear"));
        removeGear->setEnabled(end > 7);
        gb->addWidget(addGear); gb->addWidget(removeGear); gb->addStretch();
        v->addLayout(gb);
        QObject::connect(addGear, &QPushButton::clicked, this, [this, engineLine, end, refresh]()
        {
            RoRTokenLine t = RoRTokenize(CurrentNodeBeam->RoRLine(engineLine));
            const double last = t.tok.value(end - 1).toDouble();
            const QString value = QString::number(end > 6 ? last*0.75 : 1.0, 'f', 2);
            if(end < t.tok.size()) { t.tok.insert(end, value); t.sep.insert(end, ", "); }
            else { RoRSetToken(t, end, value); }
            CurrentNodeBeam->RoRReplaceLine(engineLine, RoRJoin(t));
            refresh();
        });
        QObject::connect(removeGear, &QPushButton::clicked, this, [this, engineLine, end, refresh]()
        {
            RoRTokenLine t = RoRTokenize(CurrentNodeBeam->RoRLine(engineLine));
            if(end - 1 < 7 || end - 1 >= t.tok.size()) return;
            t.tok.removeAt(end - 1); t.sep.removeAt(end - 1);
            CurrentNodeBeam->RoRReplaceLine(engineLine, RoRJoin(t));
            refresh();
        });
    }
    //Torque curve: name of a predefined curve or points "rpm, torque"
    QVector<int> curveLines, pointLines;
    curveLines = CurrentNodeBeam->RoRSectionLineNumbers("torquecurve");
    int nameLine = -1;
    for(int i=0; i<curveLines.size(); i++)
    {
        if(RoRTokenize(CurrentNodeBeam->RoRLine(curveLines.at(i))).tok.size() >= 2) pointLines << curveLines.at(i);
        else if(nameLine < 0) nameLine = curveLines.at(i);
    }
    if(nameLine >= 0 || !pointLines.isEmpty())
    {
        heading(tr("Torque curve"));
        if(nameLine >= 0)
        {
            QFormLayout *f = form();
            f->addRow(tr("Predefined curve"), edit(nameLine, 0, RoRTokenize(CurrentNodeBeam->RoRLine(nameLine)).tok.value(0), false));
        }
    }
    if(info.TorqueCurve.size() >= 2)
    {
        const int w = 330, h = 190, ml = 46, mb = 34, mt = 8, mr = 10;
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        double maxX = 0.0, maxY = 0.0;
        for(int i=0; i<info.TorqueCurve.size(); i++) { maxX = qMax(maxX, info.TorqueCurve.at(i).x()); maxY = qMax(maxY, info.TorqueCurve.at(i).y()); }
        if(maxX <= 0.0) maxX = 1.0;
        if(maxY <= 0.0) maxY = 1.0;
        const QRectF plot(ml, mt, w - ml - mr, h - mt - mb);
        //grid and axis labels (relative values as in the file, torque in Nm if known)
        QFont axisFont = p.font(); axisFont.setPointSize(7); p.setFont(axisFont);
        for(int i=0; i<=4; i++)
        {
            double fx = plot.left() + plot.width()*i/4.0, fy = plot.bottom() - plot.height()*i/4.0;
            p.setPen(QColor(225, 225, 225));
            p.drawLine(QPointF(fx, plot.top()), QPointF(fx, plot.bottom()));
            p.drawLine(QPointF(plot.left(), fy), QPointF(plot.right(), fy));
            p.setPen(QColor(90, 90, 90));
            p.drawText(QRectF(fx - 20, plot.bottom() + 2, 40, 12), Qt::AlignCenter, QString::number(maxX*i/4.0, 'g', 3));
            QString yl = torque > 0.0 ? QString::number(qRound(torque*maxY*i/4.0)) : QString::number(maxY*i/4.0, 'g', 3);
            p.drawText(QRectF(0, fy - 6, ml - 4, 12), Qt::AlignRight | Qt::AlignVCenter, yl);
        }
        p.setPen(QColor(150, 150, 150));
        p.drawRect(plot);
        QPolygonF line;
        for(int i=0; i<info.TorqueCurve.size(); i++)
            line << QPointF(plot.left() + info.TorqueCurve.at(i).x()/maxX*plot.width(),
                            plot.bottom() - info.TorqueCurve.at(i).y()/maxY*plot.height());
        p.setPen(QPen(QColor(30, 110, 220), 2));
        p.drawPolyline(line);
        p.setPen(QColor(40, 40, 40));
        p.drawText(QRectF(ml, h - 14, plot.width(), 14), Qt::AlignCenter, tr("rpm (relative, as in the file)"));
        p.save(); p.translate(10, plot.center().y()); p.rotate(-90);
        p.drawText(QRectF(-50, -8, 100, 14), Qt::AlignCenter, torque > 0.0 ? tr("torque (Nm)") : tr("torque (relative)"));
        p.restore();
        p.end();
        QLabel *chart = new QLabel;
        chart->setPixmap(QPixmap::fromImage(img));
        v->addWidget(chart);
    }
    if(!pointLines.isEmpty())
    {
        QTableWidget *table = new QTableWidget(pointLines.size(), 2);
        table->setHorizontalHeaderLabels(QStringList() << "rpm" << tr("torque"));
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        for(int i=0; i<pointLines.size(); i++)
        {
            const QStringList t = RoRTokenize(CurrentNodeBeam->RoRLine(pointLines.at(i))).tok;
            table->setItem(i, 0, new QTableWidgetItem(t.value(0)));
            table->setItem(i, 1, new QTableWidgetItem(t.value(1)));
        }
        table->setMaximumWidth(300);
        table->setMinimumHeight(qMin(420, 40 + 32*pointLines.size()));
        v->addWidget(table);
        QObject::connect(table, &QTableWidget::itemChanged, table, [this, table, pointLines, setValue](QTableWidgetItem *item)
        {
            const int line = pointLines.value(item->row(), -1);
            const QString old = RoRTokenize(CurrentNodeBeam->RoRLine(line)).tok.value(item->column());
            if(!setValue(line, item->column(), item->text(), true))
            {
                QSignalBlocker b(table);
                item->setText(old);
            }
        });
        QHBoxLayout *tb = new QHBoxLayout;
        QPushButton *addPoint = new QPushButton(tr("Add point"));
        QPushButton *removePoint = new QPushButton(tr("Remove selected point"));
        tb->addWidget(addPoint); tb->addWidget(removePoint); tb->addStretch();
        v->addLayout(tb);
        QObject::connect(addPoint, &QPushButton::clicked, this, [this, pointLines, refresh]()
        {
            const QStringList t = RoRTokenize(CurrentNodeBeam->RoRLine(pointLines.last())).tok;
            CurrentNodeBeam->RoRInsertLine("torquecurve", QString("%1, %2").arg(t.value(0), t.value(1)));
            refresh();
        });
        QObject::connect(removePoint, &QPushButton::clicked, this, [this, table, pointLines, refresh]()
        {
            const int row = table->currentRow();
            if(row < 0 || row >= pointLines.size() || pointLines.size() <= 2) return;
            CurrentNodeBeam->RoRRemoveLine(pointLines.at(row));
            refresh();
        });
    }


    /* ---- Engine options ---- */
    {
        //inertia, type, clutch force, shift time, clutch time, post shift time,
        //stall rpm, idle rpm, max idle mixture, min idle mixture, braking torque
        QFormLayout *f = block("engoption");
        static const char *names[] = {"Inertia", "Engine type", "Clutch force", "Shift time", "Clutch time", "Post shift time",
                                      "Stall rpm", "Idle rpm", "Max idle mixture", "Min idle mixture", "Braking torque"};
        static const char *units[] = {"", "", "N", "s", "s", "s", "rpm", "rpm", "", "", "Nm"};
        for(int i=0; i<11; i++)
        {
            if(i == 1) choice(f, "engoption", names[i], 1, RoRSyntax::Choice::EngineType(), false);
            else field(f, "engoption", names[i], i, units[i], true, "-1");
        }
    }
    /* ---- Turbo ---- */
    {
        QFormLayout *f = block("engturbo");
        const DrivetrainDef &d = DrivetrainDefOf("engturbo");
        const int line = DrivetrainLine(nb, d);
        const QStringList t = line >= 0 ? RoRTokenize(nb->RoRLine(line)).tok : QStringList();
        const bool boost = line >= 0 && t.value(0) != "1";
        const int engine = DrivetrainLine(nb, DrivetrainDefOf("engine"));
        const double engineTorque = engine >= 0 ? RoRTokenize(nb->RoRLine(engine)).tok.value(2).toDouble() : 0.0;
        //the version decides what the other values mean: they are converted
        struct NoWheelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };
        QComboBox *version = new NoWheelCombo;
        if(line < 0) { version->addItem(QString()); }
        version->addItems(RoRSyntax::Choice::TurboVersion());
        version->setCurrentIndex(line < 0 ? 0 : (boost ? 1 : 0));
        version->setMaximumWidth(170);
        version->setToolTip(tr("1: the turbo adds a fixed torque\n2: boost pressure, with blow-off valve, wastegate and anti-lag"));
        f->addRow(tr("Version"), version);
        QObject::connect(version, QOverload<int>::of(&QComboBox::activated), version, [this, version, line, engineTorque, refresh]()
        {
            const QString v = version->currentText().section(' ', 0, 0);
            if(v.isEmpty()) { return; }
            NodeBeam *nb = CurrentNodeBeam;
            int at = line;
            if(at < 0)
            {
                QString why;
                at = DrivetrainInsert(nb, DrivetrainDefOf("engturbo"), &why);
                if(at < 0) { ui->statusBar->showMessage(why, 8000); return; }
            }
            const QString old = nb->RoRLine(at), now = RoRTurboVersion(old, v, engineTorque);
            if(now == old && line >= 0) { return; }
            if(now != old) { nb->RoRReplaceLine(at, now); }
            DrivetrainHighlight = "engturbo";
            refresh();
        });
        field(f, "engturbo", "Inertia factor", 1, QString(), true, "0.2");
        field(f, "engturbo", "Turbos", 2, QString(), true, "1");
        if(!boost) { field(f, "engturbo", "Extra torque", 3, "Nm", true, "0"); }
        else { field(f, "engturbo", "Max. boost", 3, "PSI", true, "20"); }
        field(f, "engturbo", "From rpm", 4, "rpm", true, "0");
        if(boost)
        {
            const bool bov = t.value(5).toDouble() == 1.0, gate = t.value(7).toDouble() == 1.0, lag = t.value(10).toDouble() == 1.0;
            const QStringList onOff = RoRSyntax::Choice::ZeroOne();
            //values of a part that is switched off do nothing in RoR
            auto part = [&](const QString &label, int k, const QString &unit, bool on, const QString &tip)
            {
                QLineEdit *le = field(f, "engturbo", label, k, unit, true, QString());
                le->setEnabled(on);
                le->setToolTip(on ? tip : tr("Switched off"));
            };
            choice(f, "engturbo", "Blow-off valve", 5, onOff, false);
            part("   Opens from", 6, "PSI", bov, tr("Boost at which the valve opens when the throttle is released"));
            choice(f, "engturbo", "Wastegate", 7, onOff, false);
            part("   Limits at", 8, "PSI", gate, tr("Boost at which the wastegate limits the turbo"));
            part("   Threshold", 9, QString(), gate, tr("How far the boost swings around the limit, 0.01 to 0.1"));
            choice(f, "engturbo", "Anti-lag", 10, onOff, false);
            part("   Chance (0-1)", 11, QString(), lag, tr("Lower: more bangs, 0.95 to 0.99"));
            part("   Min. rpm", 12, "rpm", lag, tr("Engine rpm from which anti-lag works"));
            part("   Power factor", 13, QString(), lag, tr("How strongly it keeps the turbo spinning"));
            double psi = t.value(3).toDouble();
            if(gate && t.size() > 8) { psi = qMin(psi, t.value(8).toDouble()); }
            const double torque = psi * RoRTorquePerPSI * qBound(0, t.value(2).toInt(), 4) * engineTorque;
            if(torque > 0.0) { note(tr("= up to %1 Nm more (6.8 % of the engine torque per PSI and turbo)").arg(qRound(torque))); }
        }
    }
    }   //!brakesOnly
    /* ---- Brakes ---- */
    {
        QFormLayout *f = block("brakes");
        field(f, "brakes", "Brake force", 0, "N", true, "30000");
        field(f, "brakes", "Parking brake force", 1, "N", true, "-1");
        int braked = 0;
        for(int i=0; i<e.Wheels.size(); i++) if(e.Wheels.at(i).Braking) braked++;
        if(!e.Wheels.isEmpty()) f->addRow(tr("Braked wheels"), new QLabel(QString("%1 / %2").arg(braked).arg(e.Wheels.size())));
    }
    const QStringList modes = QStringList() << "ON" << "OFF" << "NODASH" << "NOTOGGLE";
    if(!brakesOnly)
    {
    /* ---- ABS ---- */
    {
        QFormLayout *f = block("abs");
        field(f, "abs", "Regulation force", 1, QString(), true, "-1");
        field(f, "abs", "Min. speed", 2, "km/h", true, "-1");
        field(f, "abs", "Pulse per second", 3, QString(), true, "-1");
        choice(f, "abs", "Mode", 4, modes, true);
    }
    /* ---- Traction control ---- */
    {
        QFormLayout *f = block("tc");
        field(f, "tc", "Regulation force", 1, QString(), true, "-1");
        field(f, "tc", "Wheel slip", 2, QString(), true, "-1");
        field(f, "tc", "Fade speed", 3, "m/s", true, "-1");
        field(f, "tc", "Pulse per second", 4, QString(), true, "-1");
        choice(f, "tc", "Mode", 5, modes, true);
    }
    /* ---- Cruise control ---- */
    {
        QFormLayout *f = block("cruise");
        QLineEdit *le = field(f, "cruise", "Lower speed limit", 1, "m/s", true, "0");
        const double ms = le->text().toDouble();
        field(f, "cruise", "Auto brake (0 / 1)", 2, QString(), true, "0");
        if(ms > 0.0) { note(tr("= %1 km/h").arg(ms*3.6, 0, 'f', 1)); }
    }
    /* ---- Speed limiter ---- */
    {
        QFormLayout *f = block("limit");
        QLineEdit *le = field(f, "limit", "Max. speed", 1, "m/s", true, "0");
        const double ms = le->text().toDouble();
        if(ms > 0.0) note(tr("= %1 km/h").arg(ms*3.6, 0, 'f', 1));
    }
    /* ---- Interaxle differentials (one line per pair of axles) ---- */
    {
        QFormLayout *f = block("interaxles");
        const QVector<int> lines = nb->RoRSectionLineNumbers("interaxles");
        for(int i=0; i<lines.size(); i++)
        {
            const QStringList t = RoRTokenize(nb->RoRLine(lines.at(i))).tok;
            QWidget *w = new QWidget;
            QHBoxLayout *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(5);
            QLineEdit *a1 = edit(lines.at(i), 0, t.value(0));
            QLineEdit *a2 = edit(lines.at(i), 1, t.value(1));
            a1->setMaximumWidth(50); a2->setMaximumWidth(50);
            h->addWidget(a1); h->addWidget(new QLabel("-")); h->addWidget(a2);
            //differential modes d(...), in the order RoR switches through them
            const int line = lines.at(i);
            const QRegularExpressionMatch m = QRegularExpression("d\\s*\\(([^)]*)\\)").match(nb->RoRLine(line));
            const QString value = m.hasMatch() ? m.captured(1).trimmed() : QString();
            QComboBox *o = new QComboBox;
            o->setEditable(true);
            o->addItems({"ol", "o", "l", "ols", "s", "v"});
            o->setEditText(value);
            o->setFixedWidth(80);
            o->setToolTip(tr("Differential modes RoR switches through: o open, l locked, s split, v viscous (without d(...): locked)"));
            auto apply = [this, o, line, value, refresh]()
            {
                const QString modes = RoRDiffModes(o->currentText());   //as RoR reads it: letters only
                if(modes == value || !RoRDiffModesValid(modes)) { return; }
                const RoRTokenLine old = RoRTokenize(CurrentNodeBeam->RoRLine(line));
                QString text = old.lead + old.tok.value(0, "1") + ", " + old.tok.value(1, "2");
                if(!modes.isEmpty()) { text += ", d(" + modes + ")"; }
                if(!old.comment.isEmpty()) { text += " " + old.comment; }
                CurrentNodeBeam->RoRReplaceLine(line, text);
                refresh();
            };
            QObject::connect(o, QOverload<int>::of(&QComboBox::activated), o, apply);
            QObject::connect(o->lineEdit(), &QLineEdit::editingFinished, o, apply);
            h->addWidget(o);
            QLabel *meaning = RoRDiffMeaning(o, value, "l");
            meaning->setWordWrap(true);     //the panel can be narrow
            h->addWidget(meaning, 1);
            f->addRow(tr("Axles"), w);
        }
        if(!lines.isEmpty())
        {
            QLabel *hint = new QLabel(tr("Axle numbers as in the Wheels tab. The game switches through the modes in this order."));
            hint->setWordWrap(true);
            hint->setStyleSheet("color: #555;");
            f->addRow(hint);
        }
        QPushButton *add = new QPushButton(lines.isEmpty() ? tr("Add (axle 1 - 2)") : tr("Add one more"));
        f->addRow(QString(), add);
        if(e.Axles.size() < 2) { add->setEnabled(false); note(tr("Needs at least two axles (the vehicle has %1)").arg(e.Axles.size())); }
        QObject::connect(add, &QPushButton::clicked, this, [this, refresh]()
        {
            QString why;
            const DrivetrainDef &d = DrivetrainDefOf("interaxles");
            if(CurrentNodeBeam->RoRExtra.Axles.size() < 2) return;
            CurrentNodeBeam->RoRInsertLine(d.name, d.line, false);
            CurrentNodeBeam->ReparseRoRElements();
            DrivetrainHighlight = "interaxles";
            refresh();
        });
    }
    /* ---- Transfer case ---- */
    {
        QFormLayout *f = block("transfercase");
        field(f, "transfercase", "Driven axle", 0, QString(), true, "1");
        field(f, "transfercase", "Alternative axle", 1, QString(), true, "-1");
        field(f, "transfercase", "2WD mode (0 / 1)", 2, QString(), true, "1");
        field(f, "transfercase", "2WD low (0 / 1)", 3, QString(), true, "0");
        const int line = DrivetrainLine(nb, DrivetrainDefOf("transfercase"));
        if(line >= 0)
        {
            const QString value = RoRRest(RoRTokenize(nb->RoRLine(line)), 4);
            QLineEdit *le = new QLineEdit(value);
            le->setMaximumWidth(150);
            le->setToolTip(tr("Low range ratios, separated by commas, e.g. 2.0, 4.0"));
            f->addRow(tr("Gear ratios"), le);
            QObject::connect(le, &QLineEdit::editingFinished, le, [this, le, line, value, refresh]()
            {
                const QString text = le->text().trimmed();
                if(text == value) { return; }
                const QString why = RoRChangeRest(CurrentNodeBeam, line, 4, text);
                if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(text, why), 8000); le->setText(value); return; }
                DrivetrainHighlight = "transfercase";
                refresh();
            });
        }
        if(e.Axles.size() < 2) note(tr("Needs at least two axles (the vehicle has %1)").arg(e.Axles.size()));
    }
    }   //!brakesOnly
    v = pageLayout;
    //Propulsion (overview only)
    int driven = 0;
    for(int i=0; i<e.Wheels.size(); i++) if(e.Wheels.at(i).Propulsion) driven++;
    if(driven || !e.Propellers.isEmpty() || !e.Turbojets.isEmpty() || !e.Screwprops.isEmpty())
    {
        heading(tr("Propulsion"));
        QFormLayout *f = form();
        if(driven) f->addRow(tr("Driven wheels"), new QLabel(QString("%1 / %2").arg(driven).arg(e.Wheels.size())));
        if(!e.Axles.isEmpty()) f->addRow(tr("Axles"), new QLabel(QString::number(e.Axles.size())));
        double propPower = 0.0, jetThrust = 0.0, screwPower = 0.0;
        for(int i=0; i<e.Propellers.size(); i++) propPower += e.Propellers.at(i).Power;
        for(int i=0; i<e.Turbojets.size(); i++) jetThrust += e.Turbojets.at(i).DryThrust;
        for(int i=0; i<e.Screwprops.size(); i++) screwPower += e.Screwprops.at(i).Power;
        if(!e.Propellers.isEmpty())
        {
            QStringList kinds;
            for(int i=0; i<e.Propellers.size(); i++) if(!kinds.contains(e.Propellers.at(i).Kind)) kinds << e.Propellers.at(i).Kind;
            f->addRow(tr("Propellers"), new QLabel(tr("%1 x (%2), total %3 kW").arg(e.Propellers.size()).arg(kinds.join(", ")).arg(propPower)));
        }
        if(!e.Turbojets.isEmpty()) f->addRow(tr("Turbojets"), new QLabel(tr("%1 x, total dry thrust %2 kN").arg(e.Turbojets.size()).arg(jetThrust)));
        if(!e.Screwprops.isEmpty()) f->addRow(tr("Boat propellers"), new QLabel(tr("%1 x, total %2 kW").arg(e.Screwprops.size()).arg(screwPower)));
    }
    pageLayout->addStretch();
    RoREngineView->setWidget(page);
    RoREngineView->verticalScrollBar()->setValue(scroll);
    //a click on top: the block in view
    if(property("dtScroll").toBool() && DrivetrainBlocks.contains(DrivetrainHighlight))
    {
        setProperty("dtScroll", false);
        QPointer<QFrame> box = DrivetrainBlocks.value(DrivetrainHighlight);
        QTimer::singleShot(0, this, [this, box]() { if(box && RoREngineView) RoREngineView->ensureWidgetVisible(box, 0, 12); });
    }
}

/* Open the drivetrain panel at a block and mark it */
void MainWindow::ShowDrivetrainBlock(const QString &key)
{
    DrivetrainHighlight = key;
    setProperty("dtScroll", true);
    if(DrivetrainTopPage && ui->EditorTab->currentWidget() != DrivetrainTopPage)
    {
        const int i = ui->EditorTab->indexOf(DrivetrainTopPage);
        if(i >= 0 && ui->EditorTab->isTabVisible(i)) ui->EditorTab->setCurrentIndex(i);
    }
    if(LeftStackWidget) LeftStackWidget->setCurrentWidget(RoREngineView);
    UpdateRoRAll();
    RefreshGLViews();
}

/* Drivetrain tab on top: what the vehicle has (blue, with its value) and
   what it has not (dashed, "+"). Click: the block in the panel on the left
   (a missing entry is added first); right click: edit, remove */
QWidget *MainWindow::BuildDrivetrainTopPage()
{
    QWidget *page = new QWidget;
    QHBoxLayout *outer = new QHBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    QWidget *groupsBox = new QWidget;          //hidden when the vehicle type has only brakes
    outer->addWidget(groupsBox);
    QLabel *brakesNote = new QLabel(tr("This vehicle type has no drive: only the brakes are edited (panel on the left)."));
    brakesNote->setStyleSheet("color: #555; padding: 8px;");
    brakesNote->setVisible(false);
    outer->addWidget(brakesNote);
    outer->addStretch();
    QHBoxLayout *row = new QHBoxLayout(groupsBox);
    row->setContentsMargins(4, 2, 4, 2);
    row->setSpacing(6);
    const QVector<DrivetrainDef> &defs = DrivetrainDefs();
    QString lastGroup;
    QHBoxLayout *groupButtons = nullptr;
    QVector<QPair<QToolButton*, int>> buttons;
    for(int i=0; i<defs.size(); i++)
    {
        const DrivetrainDef &d = defs.at(i);
        if(d.label.isEmpty()) continue;
        if(d.group != lastGroup)
        {
            if(groupButtons)
            {
                QFrame *sep = new QFrame;
                sep->setFrameShape(QFrame::VLine);
                sep->setFrameShadow(QFrame::Sunken);
                row->addWidget(sep);
            }
            QVBoxLayout *g = new QVBoxLayout;
            g->setSpacing(1);
            groupButtons = new QHBoxLayout;
            groupButtons->setSpacing(4);
            g->addLayout(groupButtons);
            QLabel *t = new QLabel(tr(d.group.toUtf8().constData()));
            t->setAlignment(Qt::AlignCenter);
            t->setStyleSheet("color: #555; border-top: 1px solid #d6d6d6;");
            g->addWidget(t);
            row->addLayout(g);
            lastGroup = d.group;
        }
        QToolButton *b = new QToolButton;
        b->setIcon(RoRCreateIcon(d.icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setFixedSize(98, 74);
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        groupButtons->addWidget(b);
        buttons.append(qMakePair(b, i));
        const QString key = d.key;
        auto open = [this, key]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            if(nb->RoRExtra.Info.WorkText.isEmpty()) { ui->statusBar->showMessage(tr("Open a Rigs of Rods vehicle first"), 6000); return; }
            const DrivetrainDef &d = DrivetrainDefOf(key);
            if(DrivetrainLine(nb, d) < 0)
            {
                QString why;
                if(DrivetrainInsert(nb, d, &why) < 0) ui->statusBar->showMessage(why, 8000);
                else
                {
                    nb->ReparseRoRElements();
                    ui->statusBar->showMessage(tr("Added %1 with RoR default values").arg(d.name), 6000);
                    ShowDrivetrainBlock(key);
                    UndoCheckpoint();
                    return;
                }
            }
            ShowDrivetrainBlock(key);
        };
        QObject::connect(b, &QToolButton::clicked, this, open);
        QObject::connect(b, &QToolButton::customContextMenuRequested, this, [this, b, key, open](const QPoint &pos)
        {
            NodeBeam *nb = CurrentNodeBeam;
            const DrivetrainDef &d = DrivetrainDefOf(key);
            const bool present = DrivetrainLine(nb, d) >= 0;
            QMenu menu(this);
            QObject::connect(menu.addAction(present ? tr("Edit in the panel") : tr("Add with default values")), &QAction::triggered, this, open);
            QAction *remove = menu.addAction(tr("Remove"));
            remove->setEnabled(present);
            QObject::connect(remove, &QAction::triggered, this, [this, key]()
            {
                NodeBeam *nb = CurrentNodeBeam;
                const DrivetrainDef &d = DrivetrainDefOf(key);
                QVector<int> rm;
                if(d.kind == 'D') rm << nb->RoRFindDirective(d.name);
                else rm = nb->RoRSectionLineNumbers(d.name);
                //without an engine its options, turbo and torque curve mean nothing
                if(key == "engine")
                    for(const char *dep : {"engoption", "engturbo", "torquecurve"}) rm += nb->RoRSectionLineNumbers(dep);
                nb->RoRRemoveLines(rm); //the empty section header goes too
                UpdateRoRAll();
                RefreshGLViews();
                UndoCheckpoint();
                ui->statusBar->showMessage(tr("Removed %1").arg(d.name), 6000);
            });
            menu.exec(b->mapToGlobal(pos));
        });
    }
    row->addSpacing(10);
    QLabel *legend = new QLabel(tr("<span style='color:#2a9d4b'>&#9679;</span> blue: in the vehicle, its value below<br>"
                                   "<b style='color:#2f7fc1'>+</b> grey: not in the vehicle - click adds it<br>"
                                   "Click: the block in the panel on the left"));
    legend->setStyleSheet("color: #555;");
    row->addWidget(legend);
    row->addStretch();

    /* States of the buttons (after every change of the RoR text) */
    RoRDisplayRefresh.append([this, groupsBox, brakesNote]()
    {
        const bool brakesOnly = RoRVehicleTabMode("Drivetrain") == 1;
        groupsBox->setVisible(!brakesOnly);
        brakesNote->setVisible(brakesOnly);
    });
    RoRDisplayRefresh.append([this, buttons]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        const bool open = !nb->RoRExtra.Info.WorkText.isEmpty();
        for(const QPair<QToolButton*, int> &p : buttons)
        {
            const DrivetrainDef &d = DrivetrainDefs().at(p.second);
            const int line = open ? DrivetrainLine(nb, d) : -1;
            const QStringList t = line >= 0 ? RoRTokenize(nb->RoRLine(line)).tok : QStringList();
            QString value;
            if(line >= 0)
            {
                if(d.key == "engine") value = tr("%1 Nm").arg(t.value(2));
                else if(d.key == "engturbo") value = t.value(0) == "1" ? tr("+%1 Nm").arg(t.value(3)) : tr("%1 PSI").arg(t.value(3));
                else if(d.key == "abs" || d.key == "tc") value = t.value(1);
                else if(d.key == "cruise") value = tr("from %1 km/h").arg(t.value(1).toDouble()*3.6, 0, 'f', 0);
                else if(d.key == "limit") value = tr("%1 km/h").arg(t.value(1).toDouble()*3.6, 0, 'f', 0);
                else if(d.key == "interaxles") value = tr("%1 x").arg(nb->RoRSectionLineNumbers("interaxles").size());
                else if(d.key == "transfercase") value = tr("axle %1 / %2").arg(t.value(0), t.value(1));
            }
            p.first->setText(tr(d.label.toUtf8().constData()) + "\n" + (line >= 0 ? value : QString("+ ") + tr("add")));
            p.first->setStyleSheet(line >= 0 ? "QToolButton { border: 2px solid #2f7fc1; background: #dbe9f6; color: #1d1d1d; border-radius: 4px; }"
                                             : "QToolButton { border: 1px solid #cdcdcd; background: #fafafa; color: #666; border-radius: 4px; }"
                                               "QToolButton:hover { background: #eef4fb; }");
            p.first->setToolTip(line >= 0 ? tr("%1: %2\nClick: edit in the panel on the left, right click: remove").arg(d.title, nb->RoRLine(line).trimmed())
                                          : tr("%1 is not in the vehicle\nClick: add it with RoR default values").arg(d.title));
        }
    });

    /* Drivetrain, Aircraft, Boat on top: only their panel on the left (no tabs) */
    QObject::connect(ui->EditorTab, &QTabWidget::currentChanged, this, [this](int)
    {
        if(!LeftStackWidget) return;
        QWidget *top = ui->EditorTab->currentWidget();
        QWidget *panel = LeftPanelOfTop(top);
        if(panel)
        {
            LeftStackWidget->setCurrentWidget(panel);
            if(top == DrivetrainTopPage) UpdateRoREngine();
            else if(ListIndexOfTop(top) >= 0) UpdateListPanel(ListIndexOfTop(top));
            else if(panel == RoRWheelsView) UpdateWheelsPanel();
            else if(panel == RoRVehicleView) UpdateRoRVehicle();
            else if(top == ChecksTopPage) RunRoRChecksUI();   //the vehicle may have changed since the last run
        }
        if(top != ListTopPages[ListTabIndex("Meshes")]) UpdateAnimBar();   //hidden there
        //what was lit up belongs to the tab it was clicked in
        if(CurrentNodeBeam->RoRGlowLine >= 0 || !CurrentNodeBeam->RoRGlowNodes.isEmpty())
        {
            CurrentNodeBeam->RoRGlowLine = -1;
            CurrentNodeBeam->RoRGlowNodes.clear();
            ChecksGlowItem = nullptr;
            if(RoRIssueTree) RoRIssueTree->clearSelection();
            if(ListIndexOfTop(top) >= 0) UpdateListPanel(ListIndexOfTop(top));
            RefreshGLViews();
        }
        bool listShown = false;
        for(int i=0; i<ListTabCount; i++) if(ListViews[i] && LeftStackWidget->currentWidget() == ListViews[i]) listShown = true;
        if(panel) {}
        else if(LeftStackWidget->currentWidget() == RoREngineView || listShown || LeftStackWidget->currentWidget() == SectionLeftPage
                || LeftStackWidget->currentWidget() == RoRChecksPage || LeftStackWidget->currentWidget() == RoRWheelsView
                || LeftStackWidget->currentWidget() == RoRVehicleView)
            LeftStackWidget->setCurrentWidget(ui->tabWidget);
    });
    return page;
}

/* Display page (former options dialog): switch the RoR elements on/off and
   adjust how they are drawn. Changes are applied and saved at once. */
QWidget *MainWindow::BuildRoRDisplayPage()
{
    RoRViewOptions &o = CurrentNodeBeam->RoRView;
    QWidget *page = new QWidget;

    auto changed = [this]()
    {
        SaveRoRViewOptions();
        RefreshGLViews();
        UpdateRoRTree();
        for(int i=0; i<RoRDisplayRefresh.size(); i++) RoRDisplayRefresh.at(i)();
    };
    auto noWheel = [this](QWidget *w)
    {
        w->setFocusPolicy(Qt::StrongFocus);
        w->setProperty("rorNoWheel", true);
        w->installEventFilter(this);
    };

    //Groups side by side, entries column by column (max. 3 rows) to fit
    //into the low top tool row
    QHBoxLayout *mainLayout = new QHBoxLayout(page);
    mainLayout->setContentsMargins(2, 0, 2, 0);
    mainLayout->setSpacing(6);
    struct Group { QGridLayout *grid; int count; };
    const int rows = 3;
    auto addGroup = [&](const QString &title, const QString &help) -> Group
    {
        QGroupBox *box = new QGroupBox(title);
        box->setToolTip(help);
        QGridLayout *grid = new QGridLayout(box);
        grid->setContentsMargins(6, 12, 6, 2);   //below the title (it was drawn over the first row)
        grid->setVerticalSpacing(0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(0);
        mainLayout->addWidget(box);
        return Group{grid, 0};
    };
    auto place = [&](Group &g, QWidget *w)
    {
        g.grid->addWidget(w, g.count % rows, g.count / rows);
        g.count++;
    };
    auto labeled = [](const QString &text, QWidget *control)
    {
        QWidget *w = new QWidget;
        QHBoxLayout *l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        l->addWidget(new QLabel(text));
        l->addWidget(control);
        return w;
    };
    auto addCheck = [&](Group &g, const QString &text, bool *target)
    {
        QCheckBox *cb = new QCheckBox(text);
        cb->setChecked(*target);
        QObject::connect(cb, &QCheckBox::toggled, page, [target, changed](bool v) { *target = v; changed(); });
        RoRDisplayRefresh.append([cb, target]() { QSignalBlocker b(cb); cb->setChecked(*target); });
        place(g, cb);
    };
    auto addPercent = [&](Group &g, const QString &text, float *target)
    {
        QSlider *sl = new QSlider(Qt::Horizontal);
        noWheel(sl);
        sl->setRange(5, 100);
        sl->setMinimumWidth(90);
        sl->setValue(qRound(*target*100.0f));
        QObject::connect(sl, &QSlider::valueChanged, page, [target, changed](int v) { *target = v/100.0f; changed(); });
        RoRDisplayRefresh.append([sl, target]() { QSignalBlocker b(sl); sl->setValue(qRound(*target*100.0f)); });
        place(g, labeled(text, sl));
    };
    auto addDouble = [&](Group &g, const QString &text, float *target, double min, double max, double step, const QString &suffix)
    {
        QDoubleSpinBox *sb = new QDoubleSpinBox;
        noWheel(sb);
        sb->setRange(min, max);
        sb->setSingleStep(step);
        sb->setSuffix(suffix);
        sb->setValue(*target);
        QObject::connect(sb, QOverload<double>::of(&QDoubleSpinBox::valueChanged), page,
                         [target, changed](double v) { *target = float(v); changed(); });
        RoRDisplayRefresh.append([sb, target]() { QSignalBlocker b(sb); sb->setValue(*target); });
        place(g, labeled(text, sb));
    };
    auto addInt = [&](Group &g, const QString &text, int *target, int min, int max)
    {
        QSpinBox *sb = new QSpinBox;
        noWheel(sb);
        sb->setRange(min, max);
        sb->setValue(*target);
        QObject::connect(sb, QOverload<int>::of(&QSpinBox::valueChanged), page,
                         [target, changed](int v) { *target = v; changed(); });
        RoRDisplayRefresh.append([sb, target]() { QSignalBlocker b(sb); sb->setValue(*target); });
        place(g, labeled(text, sb));
    };

    Group skin = addGroup(tr("Skin"), tr("submesh / cab triangles"));
    addCheck(skin, tr("Show skin"), &o.Cab);
    addPercent(skin, tr("Opacity"), &o.CabOpacity);

    Group wheels = addGroup(tr("Wheels and axles"), tr("Rim: red = braked, green = driven, yellow = both, grey = none"));
    addCheck(wheels, tr("Show wheels"), &o.Wheels);
    addCheck(wheels, tr("Solid tires"), &o.WheelsSolid);
    addCheck(wheels, tr("Arm nodes"), &o.WheelArms);
    addCheck(wheels, tr("Axles"), &o.Axles);
    addInt(wheels, tr("Segments"), &o.WheelSegments, 8, 96);

    Group aero = addGroup(tr("Aerodynamics and propulsion"), tr("Wings: orange = ailerons, blue = flaps, red = elevator, purple = rudder, grey = fixed"));
    addCheck(aero, tr("Wings"), &o.Wings);
    addCheck(aero, tr("Control surfaces"), &o.WingControlSurfaces);
    addCheck(aero, tr("Deflection range"), &o.WingDeflection);
    addPercent(aero, tr("Wing opacity"), &o.WingOpacity);
    addCheck(aero, tr("Propellers"), &o.Propellers);
    addCheck(aero, tr("Turbojets"), &o.Turbojets);
    addCheck(aero, tr("Fuselage drag"), &o.FuseDrag);
    addCheck(aero, tr("Boat propellers"), &o.Screwprops);
    addCheck(aero, tr("Thrust arrows"), &o.ThrustArrows);
    addDouble(aero, tr("Arrow"), &o.ArrowLength, 0.5, 50.0, 0.5, " m");

    Group meshes = addGroup(tr("Meshes and lights"), tr("OGRE .mesh files of props and flexbodies (flexbodies undeformed) with their textures (.material, .dds, .png, ...); searched in the folder of the file and in the mesh folders, also inside .zip"));
    addCheck(meshes, tr("Show meshes"), &o.Meshes);
    addPercent(meshes, tr("Mesh opacity"), &o.MeshOpacity);
    addCheck(meshes, tr("Textures (meshes and skin)"), &o.Textures);
    {
        QWidget *buttons = new QWidget;
        QHBoxLayout *bl = new QHBoxLayout(buttons);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setSpacing(4);
        QPushButton *folders = new QPushButton(tr("Mesh folders..."));
        QPushButton *reload = new QPushButton(tr("Reload"));
        bl->addWidget(folders);
        bl->addWidget(reload);
        QObject::connect(folders, &QPushButton::clicked, this, [this]() { EditRoRMeshFolders(); });
        QObject::connect(reload, &QPushButton::clicked, this, [this]() { LoadRoRMeshesUI(); RunRoRChecksUI(); });
        place(meshes, buttons);
    }
    addCheck(meshes, tr("Prop positions"), &o.PropMarkers);
    addCheck(meshes, tr("Flexbody positions"), &o.FlexbodyMarkers);
    addCheck(meshes, tr("Labels"), &o.MeshLabels);
    addDouble(meshes, tr("Marker"), &o.MarkerSize, 0.05, 5.0, 0.05, " m");
    addCheck(meshes, tr("Flares"), &o.Flares);
    addDouble(meshes, tr("Flare"), &o.FlareSize, 2.0, 40.0, 1.0, " px");

    Group cams = addGroup(tr("Cameras, mass, checks"), QString());
    addCheck(cams, tr("Cameras"), &o.Cameras);
    addCheck(cams, tr("Cinecam"), &o.Cinecam);
    addCheck(cams, tr("Center of gravity"), &o.CenterOfGravity);
    addCheck(cams, tr("Problem nodes"), &o.HighlightIssues);
    addCheck(cams, tr("Shocks, hydros, commands"), &o.Connections);

    Group misc = addGroup(tr("Settings"), QString());
    QPushButton *reset = new QPushButton(tr("Reset to defaults"));
    place(misc, reset);
    QObject::connect(reset, &QPushButton::clicked, this, [this]()
    {
        CurrentNodeBeam->RoRView = RoRViewOptions();
        SaveRoRViewOptions();
        UpdateRoRAll();
        RefreshGLViews();
    });
    RoRViewSummary = nullptr; //the summary is shown in the overview of the Vehicle tab

    mainLayout->addStretch();
    return page;
}

/* ===== Meshes of props and flexbodies ===== */

/* Search and load the meshes; folders are stored in user.ini (ror_mesh_folders) */
void MainWindow::LoadRoRMeshesUI()
{
    QStringList folders = AppSettings->appsett->value("ror_mesh_folders").toStringList();
    //Settings > Rigs of Rods: the mods and vehicles of the RoR user folder
    const QString user = AppSettings->appsett->value("ror_user_folder").toString();
    if(!user.isEmpty())
        for(const char *sub : { "mods", "vehicles", "packs" })
        {
            const QString d = QDir(user).filePath(sub);
            if(QFileInfo(d).isDir() && !folders.contains(d)) folders << d;
        }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString summary = CurrentNodeBeam->LoadRoRMeshes(folders);
    QApplication::restoreOverrideCursor();
    if(!summary.isEmpty()) statusBar()->showMessage(summary, 8000);
    UpdateRoRAll();
    RefreshGLViews();
}

/* Dialog to edit the list of folders searched for .mesh files */
void MainWindow::EditRoRMeshFolders()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Mesh folders"));
    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Folders searched for .mesh files (with subfolders and .zip files),\n"
                                    "after the folder of the imported file. For example the RoR resources\n"
                                    "folder or your mods folder.")));
    QListWidget *list = new QListWidget;
    list->addItems(AppSettings->appsett->value("ror_mesh_folders").toStringList());
    layout->addWidget(list);
    QHBoxLayout *buttons = new QHBoxLayout;
    QPushButton *add = new QPushButton(tr("Add..."));
    QPushButton *remove = new QPushButton(tr("Remove"));
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    layout->addLayout(buttons);
    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(box);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&dialog, list]()
    {
        QString start = list->count() ? list->item(list->count()-1)->text() : QString();
        QString dir = QFileDialog::getExistingDirectory(&dialog, tr("Add mesh folder"), start);
        if(!dir.isEmpty() && list->findItems(dir, Qt::MatchExactly).isEmpty()) list->addItem(QDir::toNativeSeparators(dir));
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [list]() { qDeleteAll(list->selectedItems()); });
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(520, 300);
    if(dialog.exec() != QDialog::Accepted) return;
    QStringList folders;
    for(int i=0; i<list->count(); i++) folders << list->item(i)->text();
    AppSettings->appsett->setValue("ror_mesh_folders", folders);
    AppSettings->appsett->sync();
    LoadRoRMeshesUI();
    RunRoRChecksUI();
}

/* ===== Editing Rigs of Rods elements =====
   Each element knows its line in the RoR text (RoRInfo::WorkText). A line
   is split into tokens (separated by commas and/or spaces, as RoR reads
   it); the separators are kept, so only the changed values differ. */

/* Dashboard values: those of RoR and the vehicle's own (customdashboardinputs) */
static QStringList RoRDashboardLinks(const NodeBeam *nb)
{
    QStringList links = RoRSyntax::DashboardLinks();
    for(const QString &l : nb->RoRSectionLines("customdashboardinputs"))
    {
        const QStringList a = RoRSyntax::Args(l);
        if(a.size() >= 2 && !links.contains(a.at(0))) { links.prepend(a.at(0)); }
    }
    return links;
}

/* Every line of the sections and directives RoRSections.h knows: what RoR's
   parser cannot read (it skips the line, takes its default or reads the
   line wrongly) */
static void RoRValueIssues(const NodeBeam *nb, QVector<RoRIssue> &issues)
{
    const QStringList lines = nb->RoRWorkLines();
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    for(int i=0; i<lines.size(); i++)
    {
        const bool directive = info.at(i).kind == RoRSyntax::Directive;
        if(!info.at(i).data && !directive) { continue; }
        const QString section = directive ? info.at(i).keyword : info.at(i).block;
        for(const RoRLineProblem &p : RoRSyntax::LineProblems(section, lines.at(i)))
        {
            RoRIssue issue;
            issue.Severity = p.skipped ? 2 : 1;
            issue.Category = "Values";
            issue.Text = QObject::tr("%1, line %2: %3").arg(section).arg(i + 1).arg(p.Message());
            issues.append(issue);
        }
    }
    //lines without the prop or flexbody they belong to, unknown dashboard values
    const QVector<int> owners = RoRSyntax::Owners(lines, info);
    const QStringList links = RoRDashboardLinks(nb);
    for(int i=0; i<lines.size(); i++)
    {
        const char kind = info.at(i).kind == RoRSyntax::Directive ? RoRSyntax::OwnerKind(info.at(i).keyword) : 0;
        if(!kind) { continue; }
        RoRIssue issue;
        issue.Severity = 1;
        issue.Category = "Values";
        if(owners.at(i) < 0)
        {
            issue.Text = (kind == 'p' ? QObject::tr("%1, line %2: there is no prop above it, RoR skips the line")
                                      : QObject::tr("%1, line %2: there is no flexbody above it, RoR skips the line")).arg(info.at(i).keyword).arg(i + 1);
            issues.append(issue);
        }
        if(info.at(i).keyword != "add_animation") { continue; }
        const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(lines.at(i));
        const QString link = a.Text("link");
        if(!a.Option("source").contains("dashboard") || link.isEmpty() || links.contains(link)) { continue; }
        issue.Text = QObject::tr("%1, line %2: RoR does not know the dashboard value '%3'").arg(info.at(i).keyword).arg(i + 1).arg(link);
        issues.append(issue);
    }
    //numbers that name a flare, wheel or axle the vehicle does not have
    for(const RoRSyntax::NumberedRef &ref : RoRSyntax::NumberedRefs())
    {
        const int count = RoRSyntax::NumberedLines(info, ref).size();
        for(int i=0; i<lines.size(); i++)
        {
            if(!info.at(i).data || info.at(i).block != ref.section) { continue; }
            const QStringList a = RoRSyntax::Args(lines.at(i));
            for(int k : ref.values)
            {
                const int n = a.value(k).toInt() - ref.first;
                if(k >= a.size() || (n >= 0 && n < count) || (ref.section == "transfercase" && k == 1 && n < 0)) { continue; }
                RoRIssue issue;
                issue.Severity = 1;
                issue.Category = "Values";
                issue.Text = count ? QObject::tr("%1, line %2: there is no number %3 (the vehicle has %4 to %5)").arg(ref.section).arg(i + 1).arg(a.value(k)).arg(ref.first).arg(ref.first + count - 1)
                                   : QObject::tr("%1, line %2: number %3, but the vehicle has none of them").arg(ref.section).arg(i + 1).arg(a.value(k));
                issues.append(issue);
            }
        }
    }
}

static RoRElementKind RoRKindOfSection(const QString &s)
{
    if(s == "wheels" || s == "wheels2" || s == "meshwheels" || s == "meshwheels2" || s == "flexbodywheels") return RoRWheelKind;
    if(s == "axles") return RoRAxleKind;
    return RoRNone;
}

/* Wheel field positions: radius, rim, width, rays, node1, node2, braking, propulsion, arm, mass, side */
struct RoRWheelFields { int radius, rim, width, rays, n1, n2, braking, propulsion, arm, mass, side; };
static RoRWheelFields RoRWheelLayout(const QString &section)
{
    if(section == "wheels") return {0, -1, 1, 2, 3, 4, 6, 7, 8, 9, -1};
    if(section == "wheels2") return {1, 0, 2, 3, 4, 5, 7, 8, 9, 10, -1};        //rim radius first
    const int side = (section == "meshwheels" || section == "meshwheels2") ? 13 : (section == "flexbodywheels" ? 15 : -1);
    return {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, side};
}

/* Starting line for a new wheel when the file has none of that type */
static QString RoRWheelTemplate(const QString &section)
{
    if(section == "wheels") return "0.5, 0.25, 12, 0, 0, 9999, 1, 1, 0, 50.0, 800000.0, 4000.0, tracks/wheelface tracks/wheelband1";
    if(section == "wheels2") return "0.3, 0.5, 0.25, 12, 0, 0, 9999, 1, 1, 0, 50.0, 400000.0, 4000.0, 100000.0, 500.0, tracks/wheelface tracks/wheelband1";
    if(section == "flexbodywheels") return "0.5, 0.3, 0.25, 12, 0, 0, 9999, 1, 1, 0, 50.0, 400000.0, 4000.0, 100000.0, 500.0, l, RIM.mesh TIRE.mesh";
    return "0.5, 0.3, 0.25, 12, 0, 0, 9999, 1, 1, 0, 50.0, 800000.0, 4000.0, l, WHEEL.mesh MATERIAL"; //meshwheels(2)
}

void MainWindow::SetViewsOverlay(const QString &text)
{
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->TextOverlay = text;
        glWidgetViews[i]->updateGL();
    }
}

/* RoR mode: a RoR file is open. Hides what only applies to BeamNG/JBEAM. */
void MainWindow::SetRoRMode(bool on)
{
    RoRMode = on;
    const bool beamng = !on;
    ui->toolButton_19->setVisible(beamng);                 //hubwheels
    for(QWidget *w : BeamNGBeamTools) w->setVisible(beamng);   //group, arguments, organize (JBEAM)
    for(QWidget *w : RoRBeamTools) w->setVisible(on);          //beam options, set_beam_defaults
    if(on) UpdateRoRBeamTools(true);
    if(RoRWheelPanel) RoRWheelPanel->setVisible(on);
    if(LeftStackWidget && RoRWheelsView && ui->EditorTab->currentWidget() == ui->tab_4)
    {
        LeftStackWidget->setCurrentWidget(on ? static_cast<QWidget*>(RoRWheelsView) : static_cast<QWidget*>(ui->tabWidget));
        if(on) UpdateWheelsPanel();
    }
    int t = ui->EditorTab->indexOf(ui->tab_5);             //Triangles
    if(t >= 0) ui->EditorTab->setTabVisible(t, beamng);
    t = ui->tabWidget->indexOf(ui->tab_5_lua);             //Script (Lua)
    if(t >= 0) ui->tabWidget->setTabVisible(t, beamng);
    ui->menuGenerate->menuAction()->setVisible(beamng);   //Scripts menu
    QAction *jbeam[] = { ui->actionNew_JBEAM, ui->actionImport_BeamNG, ui->actionReload, ui->actionSave, ui->actionExport_to_BeamNG };
    for(QAction *a : jbeam) a->setVisible(beamng);
    ui->toolButton_18->setVisible(beamng);                 //Test in BeamNG
    t = ui->EditorTab->indexOf(ui->tab_3);                 //Editor (JBEAM text settings)
    if(t >= 0) ui->EditorTab->setTabVisible(t, beamng);
    for(QWidget *page : RoRCreatePages)                     //Drivetrain, Hydraulics, ... (create)
    {
        t = ui->EditorTab->indexOf(page);
        if(t >= 0) ui->EditorTab->setTabVisible(t, on && RoRVehicleTabMode(page->property("rorTab").toString()) > 0);
    }
    t = ui->EditorTab->indexOf(ui->tab_4);                  //Wheels: not for a boat without wheels
    if(t >= 0)
    {
        const bool show = !on || RoRVehicleTabMode("Wheels") > 0;
        if(!show && ui->EditorTab->currentIndex() == t) ui->EditorTab->setCurrentIndex(0);
        ui->EditorTab->setTabVisible(t, show);
    }
    //Beams tab: what the letters of the beam options mean in RoR
    if(!RoRBeamLegend)
    {
        RoRBeamLegend = new QLabel(ui->groupBox);
        RoRBeamLegend->setTextFormat(Qt::RichText);
        RoRBeamLegend->setText("<small><b>" + tr("Beam options (RoR)") + "</b><br>"
            "<b>v</b> " + tr("visible (default)") + "<br>"
            "<b>i</b> " + tr("invisible") + "<br>"
            "<b>r</b> " + tr("rope (pulls only)") + "<br>"
            "<b>s</b> " + tr("support (pushes only)") + "<br>"
            "<b>n</b> " + tr("not valid (warning)") + "</small>");
        RoRBeamLegend->setToolTip(tr("Options of a beam, e.g. \"i\" or \"is\".\n"
                                     "s: a 4th value sets the length at which the support beam breaks (1 = never)."));
        RoRBeamLegend->setWordWrap(true);
        RoRBeamLegend->setFixedWidth(135);
        RoRBeamLegend->move(308, 18);
        RoRBeamLegend->adjustSize();
    }
    RoRBeamLegend->setVisible(on);
    if(RoRModeChip) RoRModeChip->setVisible(!on && !StartPageShown);   //marker only for BeamNG
    //JBEAM text only for BeamNG; RoR mode shows its own tabs on the left
    ui->actionJBEAM->setVisible(beamng);                   //View > JBEAM
    if(RoRTree) UpdateRoRTabsVisible();
    if(LeftStackWidget)
    {
        if(on) LeftStackWidget->setCurrentWidget(ui->tabWidget);
        else if(CurrentNodeBeam->RoRExtra.Info.WorkText.isEmpty()) LeftStackWidget->setCurrentWidget(ui->JBEAM);
    }
    ui->menuBar->adjustSize();
    ui->menuBar->update();
    if(!on && !RoRAddSection.isEmpty()) StopRoRAdd(QString());
}

/* Wheels tab: buttons to add RoR wheels/axles and the values for new wheels */
void MainWindow::BuildRoRWheelPanel()
{
    RoRWheelPanel = new QWidget(ui->tab_4);
    QHBoxLayout *row = new QHBoxLayout(RoRWheelPanel);
    row->setContentsMargins(4, 0, 4, 0);
    row->setSpacing(8);

    auto icon = [](int style) -> QIcon
    {
        QPixmap pm(64, 64);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(40, 40, 40), 4));
        if(style == 5) //axle
        {
            p.drawEllipse(QPointF(12, 32), 9, 9);
            p.drawEllipse(QPointF(52, 32), 9, 9);
            p.drawLine(QPointF(21, 32), QPointF(43, 32));
            return QIcon(pm);
        }
        if(style == 4) p.setPen(QPen(QColor(40, 40, 40), 4, Qt::DashLine));
        p.drawEllipse(QPointF(32, 32), 26, 26);
        p.setPen(QPen(QColor(40, 40, 40), 4));
        if(style == 0) //spokes
            for(int k=0; k<4; k++) { double a = k*M_PI/4; p.drawLine(QPointF(32 - 26*qCos(a), 32 - 26*qSin(a)), QPointF(32 + 26*qCos(a), 32 + 26*qSin(a))); }
        else
        {
            if(style == 2 || style == 3) p.setBrush(style == 2 ? QColor(156, 195, 230) : QColor(200, 200, 200));
            p.drawEllipse(QPointF(32, 32), 15, 15);
        }
        return QIcon(pm);
    };

    /* Groups like the Drivetrain tab: blue = in the vehicle with the count,
       dashed = missing (click starts picking the nodes) */
    const QStringList sections = {"wheels", "wheels2", "meshwheels", "meshwheels2", "flexbodywheels", "axles"};
    QHBoxLayout *groupRow = nullptr;
    for(int i=0; i<sections.size(); i++)
    {
        if(i == 0 || i == 5)
        {
            if(i == 5)
            {
                QFrame *sep = new QFrame;
                sep->setFrameShape(QFrame::VLine);
                sep->setFrameShadow(QFrame::Sunken);
                row->addWidget(sep);
            }
            QVBoxLayout *g = new QVBoxLayout;
            g->setSpacing(1);
            groupRow = new QHBoxLayout;
            groupRow->setSpacing(4);
            g->addLayout(groupRow);
            QLabel *t = new QLabel(i == 0 ? tr("Wheels") : tr("Axles"));
            t->setAlignment(Qt::AlignCenter);
            t->setStyleSheet("color: #555; border-top: 1px solid #d6d6d6;");
            g->addWidget(t);
            row->addLayout(g);
        }
        const QString section = sections.at(i);
        QToolButton *b = new QToolButton;
        b->setProperty("section", section);
        b->setIcon(icon(i));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setFixedSize(104, 74);
        QObject::connect(b, &QToolButton::clicked, this, [this, b, section]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            if(nb->RoRExtra.Info.WorkText.isEmpty()) { b->setChecked(false); ui->statusBar->showMessage(tr("Open a Rigs of Rods vehicle first"), 6000); return; }
            WheelsHighlight = section;
            WheelsScrollTo = true;
            if(LeftStackWidget && RoRWheelsView) LeftStackWidget->setCurrentWidget(RoRWheelsView);
            if(!nb->RoRSectionLineNumbers(section).isEmpty() && RoRAddSection != section)
            {
                b->setChecked(false);   //in the vehicle: show its block (add more there)
                UpdateWheelsPanel();
                return;
            }
            StartRoRAdd(section);       //missing: pick the nodes (again: cancel)
            UpdateWheelsPanel();
        });
        RoRWheelButtons.append(b);
        groupRow->addWidget(b);
    }
    row->addSpacing(10);
    QLabel *legend = new QLabel(tr("<span style='color:#2a9d4b'>&#9679;</span> blue: in the vehicle, count below<br>"
                                   "<b style='color:#2f7fc1'>+</b> grey: missing - click starts picking the nodes<br>"
                                   "Click: the block in the panel on the left"));
    legend->setStyleSheet("color: #555;");
    row->addWidget(legend);
    row->addStretch();
    RoRDisplayRefresh.append([this]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        const bool open = !nb->RoRExtra.Info.WorkText.isEmpty();
        for(QToolButton *b : RoRWheelButtons)
        {
            const QString sec = b->property("section").toString();
            const int n = open ? nb->RoRSectionLineNumbers(sec).size() : 0;
            const QString what = sec == "axles" ? (n == 1 ? tr("1 axle") : tr("%1 axles").arg(n)) : (n == 1 ? tr("1 wheel") : tr("%1 wheels").arg(n));
            b->setText(sec + "\n" + (n ? what : QString("+ ") + tr("add")));
            b->setStyleSheet(n ? "QToolButton { border: 2px solid #2f7fc1; background: #dbe9f6; color: #1d1d1d; border-radius: 4px; }"
                                 "QToolButton:checked { background: #ffe8a8; }"
                               : "QToolButton { border: 1px solid #cdcdcd; background: #fafafa; color: #666; border-radius: 4px; }"
                                 "QToolButton:hover { background: #eef4fb; } QToolButton:checked { background: #ffe8a8; }");
            b->setToolTip(n ? tr("%1 in the vehicle\nClick: the block on the left (add more there)").arg(sec)
                            : (sec == "axles" ? tr("No axles yet\nClick: then click two wheels in the 3D view")
                                              : tr("No %1 yet\nClick: then click node 1, node 2 and the arm node in the 3D view").arg(sec)));
        }
    });

    /* Values for new wheels: taken from the wheel marked on the left (not shown) */
    QWidget *values = new QWidget(RoRWheelPanel);
    values->hide();
    auto edit = [values](const QString &v) { return new QLineEdit(v, values); };
    RoRWheelRadius = edit("0.5"); RoRWheelRim = edit("0.3"); RoRWheelWidth = edit("0.25"); RoRWheelRays = edit("12");
    RoRWheelMass = edit("50");
    RoRWheelBraking = new QComboBox(values); RoRWheelBraking->addItems(RoRSyntax::Choice::Braking());
    RoRWheelBraking->setCurrentIndex(1);
    RoRWheelPropulsion = new QComboBox(values); RoRWheelPropulsion->addItems({"0 - none", "1 - forward", "2 - backward"});
    RoRWheelPropulsion->setCurrentIndex(1);
    RoRWheelSide = new QComboBox(values); RoRWheelSide->addItems({"l - left", "r - right"});

    RoRWheelPanel->setGeometry(0, 0, 1250, qMax(100, ui->toolButton_19->height() + 6));
    RoRWheelPanel->hide();
}

/* Values of the selected wheel into the panel, so the next wheel is alike */
void MainWindow::FillRoRWheelPanel(int index)
{
    NodeBeam *nb = CurrentNodeBeam;
    const int line = nb->RoRElementLine(RoRWheelKind, index);
    if(line < 0 || !RoRWheelRadius) return;
    const QString section = nb->RoRSectionOfLine(line);
    const RoRTokenLine t = RoRTokenize(nb->RoRLine(line));
    const RoRWheelFields w = RoRWheelLayout(section);
    auto tok = [&t](int i) { return (i >= 0 && i < t.tok.size()) ? t.tok.at(i) : QString(); };
    RoRWheelRadius->setText(tok(w.radius));
    if(w.rim >= 0) RoRWheelRim->setText(tok(w.rim));
    RoRWheelWidth->setText(tok(w.width));
    RoRWheelRays->setText(tok(w.rays));
    RoRWheelMass->setText(tok(w.mass));
    RoRWheelBraking->setCurrentIndex(qBound(0, tok(w.braking).toInt(), RoRWheelBraking->count()-1));
    RoRWheelPropulsion->setCurrentIndex(qBound(0, tok(w.propulsion).toInt(), RoRWheelPropulsion->count()-1));
    if(w.side >= 0) RoRWheelSide->setCurrentIndex(tok(w.side).toLower() == "r" ? 1 : 0);
}

void MainWindow::StartRoRAdd(const QString &section)
{
    if(RoRAddSection == section) { StopRoRAdd(tr("Cancelled")); return; }
    if(!RoRMode) return;
    if(!RoRAddSection.isEmpty()) StopRoRAdd(QString());
    ButtsUp(99); //other tools off
    RoRAddPointerWas = false;
    RoRAddSection = section;
    RoRAddSpec = -1;
    RoRAddPicks.clear();
    for(int i=0; i<RoRWheelButtons.size(); i++) RoRWheelButtons.at(i)->setChecked(RoRWheelButtons.at(i)->property("section").toString() == section);
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->PointerSelect = true; //clicks report nodes and wheels
        glWidgetViews[i]->PreferRoRElements = (section == "axles");
    }
    RoRAddPrompt();
}

void MainWindow::RoRAddPrompt()
{
    QString text;
    if(RoRAddSpec >= 0)
    {
        const RoRCreateSpec sp = RoRCreateSpecs().value(RoRAddSpec);
        text = tr("%1: click %2 - step %3 of %4 (button again = cancel)").arg(sp.label, sp.steps.value(RoRAddPicks.size()))
               .arg(RoRAddPicks.size() + 1).arg(sp.steps.size());
        if(!RoRAddPicks.isEmpty()) text += "   " + tr("picked: %1").arg(RoRAddPicks.join(", "));
    }
    else if(RoRAddSection == "axles")
        text = tr("axles: click wheel %1 of 2 (button again = cancel)").arg(RoRAddPicks.size() + 1);
    else
    {
        const QStringList steps = {tr("node 1 (inner axle node)"), tr("node 2 (outer axle node)"), tr("the arm node")};
        text = tr("%1: click %2 - step %3 of 3 (button again = cancel)").arg(RoRAddSection, steps.value(RoRAddPicks.size()))
               .arg(RoRAddPicks.size() + 1);
        if(!RoRAddPicks.isEmpty()) text += "   " + tr("picked: %1").arg(RoRAddPicks.join(", "));
    }
    SetViewsOverlay(text);
    ui->statusBar->showMessage(text);
}

void MainWindow::StopRoRAdd(const QString &message)
{
    RoRAddSection.clear();
    RoRAddPicks.clear();
    RoRAddSpec = -1;
    for(int i=0; i<RoRWheelButtons.size(); i++) RoRWheelButtons.at(i)->setChecked(false);
    for(int i=0; i<RoRCreateButtons.size(); i++) RoRCreateButtons.at(i)->setChecked(false);
    const bool pointer = PointerSelectButton && PointerSelectButton->isChecked();
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->PointerSelect = pointer;
        glWidgetViews[i]->PreferRoRElements = false;
    }
    SetViewsOverlay(message);
    if(message.isEmpty()) ui->statusBar->clearMessage();
    else ui->statusBar->showMessage(message, 8000);
}

void MainWindow::FinishRoRAdd()
{
    NodeBeam *nb = CurrentNodeBeam;
    const QString section = RoRAddSection;
    QString line;
    bool needsDialog = false;
    if(section == "axles")
    {
        const int w1 = RoRAddPicks.value(0).toInt(), w2 = RoRAddPicks.value(1).toInt();
        if(w1 < 0 || w2 < 0 || w1 >= nb->RoRExtra.Wheels.size() || w2 >= nb->RoRExtra.Wheels.size()) { StopRoRAdd(tr("No such wheel")); return; }
        const RoRWheel &a = nb->RoRExtra.Wheels.at(w1), &b = nb->RoRExtra.Wheels.at(w2);
        line = QString("w1(%1 %2), w2(%3 %4), d(o)").arg(a.Node1, a.Node2, b.Node1, b.Node2);
    }
    else
    {
        //Copy of the last wheel of this type, or a starting line
        const QStringList existing = nb->RoRSectionLines(section);
        QString base = existing.isEmpty() ? RoRWheelTemplate(section) : existing.last();
        needsDialog = existing.isEmpty();
        RoRTokenLine t = RoRTokenize(base);
        t.comment.clear();
        t.lead.clear();
        const RoRWheelFields w = RoRWheelLayout(section);
        RoRSetToken(t, w.n1, RoRAddPicks.value(0));
        RoRSetToken(t, w.n2, RoRAddPicks.value(1));
        RoRSetToken(t, w.arm, RoRAddPicks.value(2));
        auto put = [&t](int i, const QString &v) { if(i >= 0 && !v.trimmed().isEmpty()) RoRSetToken(t, i, v.trimmed()); };
        put(w.radius, RoRWheelRadius->text());
        put(w.rim, RoRWheelRim->text());
        put(w.width, RoRWheelWidth->text());
        put(w.rays, RoRWheelRays->text());
        put(w.mass, RoRWheelMass->text());
        put(w.braking, RoRWheelBraking->currentText().section(' ', 0, 0));
        put(w.propulsion, RoRWheelPropulsion->currentText().section(' ', 0, 0));
        if(w.side >= 0)
        {
            //keep the letter case the file uses (e.g. "L")
            const QString old = (w.side < t.tok.size()) ? t.tok.at(w.side) : QString("l");
            QString v = RoRWheelSide->currentText().section(' ', 0, 0);
            if(old.size() == 1 && old.at(0).isUpper()) v = v.toUpper();
            put(w.side, v);
        }
        line = RoRJoin(t);
    }
    const int at = nb->RoRInsertLine(section, line);
    UpdateRoRAll();
    const int kind = section == "axles" ? RoRAxleKind : RoRWheelKind;
    int index = -1;
    for(int i=0; i<nb->RoRElementCount(kind); i++) if(nb->RoRElementLine(kind, i) == at) index = i;
    StopRoRAdd(tr("Added %1 (line %2)").arg(nb->RoRElementName(kind, index)).arg(at + 1));
    UndoCheckpoint();
    if(index >= 0)
    {
        SelectRoRElement(kind, index, false);
        if(needsDialog) OpenRoRElementDialog(kind, index); //mesh/material still to fill in
    }
    RefreshGLViews();
}

/* Values shown next to the buttons of a tab: key, label, default */
static QVector<QStringList> RoRCreateFields(const QString &tab)
{
    if(tab == "Drivetrain") return { {"abs_force", "ABS force", "12"}, {"tc_force", "TC force", "6"}, {"speed", "Speed limit (m/s)", "25"},
                                     {"turbo_torque", "Turbo torque (Nm)", "430"}, {"turbo_rpm", "Turbo from rpm", "3200"} };
    if(tab == "Hydraulics") return { {"spring", "Spring", "150000"}, {"damp", "Damping", "20000"}, {"short", "Shortbound", "0.3"}, {"long", "Longbound", "0.3"},
                                     {"factor", "Hydro factor", "0.2"}, {"rate", "Command rate", "0.1"}, {"cshort", "Command short", "0.7"}, {"clong", "Command long", "1.3"},
                                     {"keyS", "Key short", "1"}, {"keyL", "Key long", "2"} };
    if(tab == "Lights & Sounds") return { {"flaresize", "Flare size", "-1"}, {"sound", "Sound", "tracks/default_diesel"}, {"flarematerial", "Glowing material", "mymaterial"} };
    if(tab == "Hooks & Ropes") return { {"hookrange", "Hook range", "0.4"}, {"tielen", "Tie max length", "1.5"}, {"group", "Ropable group", "-1"},
                                        {"wheel", "Wheel", "0"}, {"detacher", "Detacher group", "1"} };
    if(tab == "Meshes") return { {"mesh", "Mesh", "MESH.mesh"}, {"material", "Material name", "mymaterial"}, {"texture", "Texture", "mytexture.png"} };
    if(tab == "Aircraft" || tab == "Boat") return { {"chord", "Wing chord", "1.0"}, {"airfoil", "Airfoil", "NACA64.1.412.afl"}, {"power", "Power (kW)", "1500"}, {"thrust", "Thrust (kN)", "50"} };
    return {};
}

/* Small icons, drawn on a 36x36 grid: c x y r | l x1 y1 x2 y2 | r x y w h | p x1 y1 x2 y2 ... */
static QIcon RoRCreateIcon(const QString &name)
{
    static const QHash<QString, QString> icons = {
        {"engine", "r 6 10 20 16;p 26 14 30 14 30 22 26 22;p 10 10 10 6 18 6 18 10;l 12 18 20 18"},
        //turbo: turbine wheel in its housing with the outlet
        {"turbo", "c 15 18 11;c 15 18 2.5;l 15 15.5 15 9;l 17.2 16.8 22.8 13.5;l 17.2 19.2 22.8 22.5;l 15 20.5 15 27;l 12.8 19.2 7.2 22.5;l 12.8 16.8 7.2 13.5;l 26 13 33 13;l 33 13 33 23;l 33 23 26 23"},
        //ABS: the warning light (letters in a circle between two brackets)
        {"abs", "c 18 18 10;a 2 6 12 24 110 140;a 22 6 12 24 -70 140;t 18 18 7 ABS"},
        //traction control: car with skid lines under the wheels
        {"tc", "p 8 15 11 9 25 9 28 15;r 6 15 24 7;c 11 24 2.5;c 25 24 2.5;p 9 34 12 31 9 28;p 25 34 28 31 25 28"},
        {"cruise", "p 6 24 9 15 18 12 27 15 30 24;l 18 24 23 15"},
        {"limit", "c 18 18 12;l 12 18 24 18"},
        {"slope", "p 4 28 32 12 32 28 4 28;c 16 20 3"},
        {"interaxle", "c 7 10 4;c 7 26 4;c 29 10 4;c 29 26 4;l 7 18 29 18"},
        {"project", "r 6 6 24 22;l 6 12 30 12;l 11 18 25 18;l 11 23 21 23"},
        {"float", "p 4 20 9 17 14 20 19 17 24 20 29 17 33 20;p 8 13 28 13 25 18 11 18 8 13"},
        {"v_truck", "r 3 10 18 12;p 21 14 28 14 33 19 33 22 21 22;c 9 25 3;c 27 25 3"},
        {"v_trailer", "r 8 9 25 12;l 2 17 8 17;c 15 24 3;c 25 24 3"},
        {"v_boat", "p 3 21 33 21 28 28 8 28 3 21;l 18 21 18 5;p 18 6 28 18 18 18"},
        //airplane seen from above: fuselage, wings, tail
        {"v_airplane", "p 18 2 20 5 20 13 34 20 34 23 20 20 20 28 25 31 25 33 18 31 11 33 11 31 16 28 16 20 2 23 2 20 16 13 16 5 18 2"},
        {"v_train", "r 6 5 24 18;l 6 15 30 15;c 12 19 1;c 24 19 1;l 11 25 8 29;l 25 25 28 29"},
        {"v_load", "p 6 12 18 6 30 12 30 25 18 31 6 25 6 12;p 6 12 18 18 30 12;l 18 18 18 31"},
        {"v_fixed", "r 9 4 4 26;p 13 6 31 6 27 11;l 27 11 27 19;r 23 19 8 5;l 4 30 18 30"},
        {"transfer", "r 12 12 12 12;l 4 18 12 18;l 24 18 32 18;l 18 4 18 12;l 18 24 18 32"},
        {"spring", "c 6 30 3;c 30 6 3;p 8 28 12 26 10 22 16 20 14 16 20 14 18 10 22 8"},
        {"spring2", "c 6 30 3;c 30 6 3;p 8 28 12 26 10 22 16 20 14 16 20 14 18 10 22 8;l 4 10 12 10;l 8 6 8 14"},
        {"spring3", "c 6 30 3;c 30 6 3;p 8 28 12 26 10 22 16 20 14 16 20 14 18 10 22 8;l 3 9 13 9;l 3 13 13 13"},
        {"hydro", "c 5 18 3;c 31 18 3;r 9 13 12 10;l 21 18 28 18"},
        {"command", "c 5 18 3;c 31 18 3;r 9 13 12 10;l 21 18 28 18;p 14 6 10 10 14 14;p 22 6 26 10 22 14"},
        {"animation", "c 18 18 3;p 27 11 23 7 18 6 12 8 8 12 6 18 8 24 12 28 18 30 24 28 28 24 30 18;p 21 13 28 12 28 5"},
        {"anim", "c 5 24 3;c 31 24 3;l 8 24 28 24;p 10 12 14 7 22 7 26 12;l 18 12 22 8"},
        {"rotator", "c 18 18 11;l 18 7 18 11;l 29 18 25 18;l 18 29 18 25;l 7 18 11 18"},
        {"trigger", "c 5 18 3;c 31 18 3;p 8 18 14 18 16 12 20 24 22 18 28 18"},
        {"flare", "c 18 18 5;l 18 4 18 10;l 18 26 18 32;l 4 18 10 18;l 26 18 32 18"},
        {"beacon", "p 10 28 26 28 23 14 13 14 10 28;l 18 6 18 10;l 8 10 11 13;l 28 10 25 13"},
        {"exhaust", "p 4 24 20 24 20 18 26 18;c 29 12 3;c 32 6 2"},
        {"particles", "c 10 26 2;c 16 18 2;c 24 12 2;c 30 6 2;c 22 24 2"},
        {"sound", "p 6 14 12 14 20 8 20 28 12 22 6 22 6 14;p 25 12 28 18 25 24"},
        {"hook", "l 18 4 18 18;p 18 18 18 24 14 29 8 27 7 22"},
        {"tie", "c 6 18 3;p 9 18 14 13 18 18 22 23 27 18;p 27 14 31 18 27 22"},
        {"rope", "c 5 8 3;c 31 28 3;p 7 10 16 14 18 22 29 26"},
        {"ropable", "c 18 18 6;c 18 18 11"},
        {"slide", "l 4 26 32 26;l 4 30 32 30;c 16 18 4;l 16 22 16 26"},
        {"rail", "c 5 26 3;c 18 18 3;c 31 10 3;l 8 24 15 20;l 21 16 28 12"},
        {"lock", "r 9 16 18 14;p 13 16 13 11 18 6 23 11 23 16"},
        {"contacter", "c 12 18 6;c 27 18 3;l 20 12 23 15;l 20 24 23 21;l 19 18 22 18"},
        {"collbox", "r 7 9 22 18;c 7 9 2;c 29 9 2;c 7 27 2;c 29 27 2"},
        {"detach", "c 11 20 7;c 11 20 2;l 22 20 32 20;l 27 15 32 20;l 27 25 32 20;l 20 8 23 12"},
        {"matflare", "r 6 8 12 20;l 22 12 31 9;l 22 18 32 18;l 22 24 31 27"},
        {"noimport", "c 11 18 5;c 26 18 5;l 16 18 21 18;l 14 10 23 26"},
        {"fix", "c 18 14 4;l 6 30 30 30;l 10 30 14 22;l 26 30 22 22"},
        {"camera", "r 4 11 20 14;p 24 15 32 11 32 25 24 21"},
        {"cinecam", "r 4 11 20 14;p 24 15 32 11 32 25 24 21;c 14 18 3"},
        {"extcam", "c 18 18 11;c 18 18 3;l 18 3 18 7;l 18 29 18 33;l 3 18 7 18;l 29 18 33 18"},
        {"video", "r 6 6 24 18;l 12 30 24 30;l 18 24 18 30;p 15 11 21 15 15 19 15 11"},
        {"camrail", "c 5 28 3;c 18 12 3;c 31 24 3;l 7 26 16 14;l 20 14 29 22"},
        {"prop", "p 18 4 30 11 30 25 18 32 6 25 6 11 18 4;p 6 11 18 18 30 11;l 18 18 18 32"},
        {"flexbody", "p 6 26 10 14 18 8 26 14 30 26 6 26;c 6 26 2;c 30 26 2;c 18 8 2"},
        {"dash", "p 6 24 9 15 18 12 27 15 30 24;l 18 24 24 16;l 4 28 32 28"},
        {"material", "c 12 14 7;c 22 14 7;c 17 23 7"},
        {"cab", "p 4 28 16 6 32 28 4 28;l 10 18 22 18"},
        {"wing", "p 4 20 12 13 24 11 32 14 30 18 20 16 4 20"},
        {"airbrake", "l 4 22 32 22;p 12 22 18 12 24 22"},
        {"turboprop", "c 18 18 3;l 18 15 18 4;l 18 21 18 32;l 15 18 4 18;l 21 18 32 18"},
        {"piston", "r 12 6 12 14;l 18 20 18 30;l 10 30 26 30"},
        {"jet", "p 4 14 24 14 32 18 24 22 4 22 4 14"},
        {"fusedrag", "c 18 18 9;l 4 18 32 18"},
        {"screw", "l 6 18 16 18;p 16 18 20 10 26 9 30 12;p 16 18 20 26 26 27 30 24"},
        {"secx", "p 6 10 18 4 30 10 30 26 18 32 6 26 6 10;l 18 2 18 34"},
        {"secy", "p 6 10 18 4 30 10 30 26 18 32 6 26 6 10;l 3 18 33 18"},
        {"secz", "p 6 10 18 4 30 10 30 26 18 32 6 26 6 10;l 4 8 32 28"},
        {"nodes3", "p 4 28 18 6 32 28 4 28;c 4 28 3;c 18 6 3;c 32 28 3"},
        {"secview", "r 4 8 28 20;l 4 18 32 18"},
        {"slab", "l 10 4 10 32;l 26 4 26 32;l 10 18 26 18"},
        {"secbox", "p 8 12 18 6 28 12 28 24 18 30 8 24 8 12;p 8 12 18 18 28 12;l 18 18 18 30"},
        {"drag", "l 18 4 18 32;l 4 18 32 18;p 14 8 18 4 22 8;p 14 28 18 32 22 28"},
        {"flip", "l 18 4 18 32;p 14 12 6 18 14 24;p 22 12 30 18 22 24"},
        {"secrotate", "p 28 18 26 25 18 28 10 25 8 18 10 11 18 8 24 10;p 24 4 24 10 30 10"},
        {"cap", "r 6 6 24 24;l 6 6 30 30"},
        {"hatch", "r 6 6 24 24;l 6 14 14 6;l 6 22 22 6;l 6 30 30 6;l 14 30 30 14;l 22 30 30 22"},
        {"points", "l 18 2 18 34;c 18 9 3;c 18 20 3;c 18 29 3;l 6 6 30 12;l 4 22 32 18"},
        {"ghost", "p 8 12 18 6 28 12 28 24 18 30 8 24 8 12;l 18 6 18 30"},
        {"plane", "p 4 24 14 10 32 10 22 24 4 24"},
        {"view2d", "r 4 4 28 28;p 10 24 16 14 20 20 26 8"},
        {"measure", "p 4 26 26 4 32 10 10 32 4 26;l 10 20 13 23;l 14 16 17 19;l 18 12 21 15"},
        {"secselect", "l 18 2 18 34;r 6 8 8 8;r 22 20 8 8"},
        {"alhoriz", "c 6 18 3;c 30 18 3;l 9 18 27 18;l 4 26 32 26"},
        {"alvert", "c 18 6 3;c 18 30 3;l 18 9 18 27;l 26 4 26 32"},
        {"alpara", "l 4 26 22 8;l 14 30 32 12"},
        {"alperp", "l 6 30 30 30;l 12 30 12 6;p 12 24 18 24 18 30"},
        {"alequal", "l 6 12 30 12;l 6 24 30 24;l 6 9 6 15;l 30 9 30 15;l 6 21 6 27;l 30 21 30 27"},
        {"alsym", "l 18 3 18 33;c 8 18 3;c 28 18 3;p 12 12 18 9 24 12"},
        {"almid", "c 5 26 3;c 31 26 3;l 8 26 28 26;c 18 12 3;l 18 15 18 26"},
        {"aldist", "c 4 18 2;c 13 18 2;c 22 18 2;c 31 18 2;l 4 26 31 26"},
        {"alcoinc", "c 18 18 4;c 18 18 9;l 8 8 14 14;l 28 28 22 22"},
        {"alflat", "p 4 24 14 12 32 12 22 24 4 24;c 18 6 2;l 18 8 18 17"},
        {"pstart", "p 11 7 29 18 11 29 11 7"},
        {"ppause", "l 12 8 12 28;l 24 8 24 28"},
        {"pstep", "p 8 8 20 18 8 28 8 8;l 26 8 26 28"},
        {"preset", "p 26 11 21 7 14 7 9 12 8 20 12 27 20 29 27 24 28 18;p 26 5 26 12 19 12"},
        {"prest", "l 4 30 32 30;r 8 14 20 8;c 12 25 3;c 24 25 3;p 14 9 18 5 22 9"},
        {"plift", "l 18 3 18 10;p 14 10 22 10 18 15 14 10;r 8 17 20 7;l 4 32 32 32;l 30 26 30 16;p 27 19 30 16 33 19"},
        {"pdrop", "r 8 8 20 7;l 18 18 18 27;p 14 23 18 27 22 23;l 4 32 32 32"},
        {"pcrane", "l 6 4 30 4;l 10 4 10 18;c 10 20 2;p 10 20 26 26 10 30 10 20"},
        {"ptravel", "r 13 4 10 28;r 15 16 6 14;l 8 10 28 10"},
        {"pstress", "l 4 28 14 8;l 14 8 24 28;l 24 28 32 10"},
        {"pload", "c 10 24 3;c 24 14 7;l 12 22 19 17"},
        {"pghost", "r 6 8 24 8;r 6 20 24 8"},
        {"pforces", "c 18 22 3;l 18 19 18 5;p 14 9 18 5 22 9"},
        {"pgraph", "r 4 4 28 28;p 7 22 11 12 15 24 19 14 23 20 29 18"},
        {"papply", "p 6 6 24 6 30 12 30 30 6 30 6 6;p 11 19 16 24 25 14"},
        {"preport", "p 8 4 22 4 28 10 28 32 8 32 8 4;l 12 16 24 16;l 12 21 24 21;l 12 26 20 26"},
        {"crun", "p 6 18 14 26 30 8;c 18 18 15"},
        {"cerror", "c 18 18 13;l 12 12 24 24;l 24 12 12 24"},
        {"cwarn", "p 18 4 33 31 3 31 18 4;l 18 13 18 22;c 18 26 1"},
        {"cinfo", "c 18 18 13;l 18 16 18 26;c 18 11 1"},
        {"bpload", "r 3 9 24 20;p 6 25 12 18 17 23 20 20 24 25;c 20 15 2;l 30 3 30 13;l 25 8 35 8"},
        {"bprepl", "r 3 5 18 15;r 13 16 20 16;p 26 8 30 8 30 12;l 30 8 25 13"},
        {"bpdel", "r 3 6 22 18;l 21 20 32 31;l 32 20 21 31"},
        {"bpfit", "r 3 10 30 18;p 8 23 28 23 25 17 15 17 8 23;l 3 4 3 8;l 33 4 33 8;l 3 6 33 6"},
        {"bpcal", "l 6 21 30 7;c 6 21 3;c 30 7 3;t 18 30 10 2.4 m"},
        {"bpmir", "l 18 3 18 33;p 14 10 6 18 14 26 14 10;p 22 10 30 18 22 26 22 10"},
        {"bphand", "p 11 19 11 9 15 9 15 17;p 15 9 15 6 19 6 19 17;p 19 8 23 8 23 18;p 23 11 27 11 27 23 23 31 13 31 6 23 9 19 13 22"},
        {"bpplane", "p 4 26 14 12 32 12 22 26 4 26;l 11 19 25 19;p 14 16 11 19 14 22;p 22 16 25 19 22 22"},
        {"bpaxis", "p 4 26 14 12 32 12 22 26 4 26;l 18 33 18 3;p 14 7 18 3 22 7;p 14 29 18 33 22 29"},
        {"bprot", "p 26 11 21 7 14 7 9 12 8 20 12 27 20 29 27 24 28 18;p 26 5 26 12 19 12"},
        {"bdefs", "r 4 4 24 26;l 9 11 23 11;l 9 17 23 17;l 9 23 17 23;c 27 26 6;l 27 22 27 30;l 23 26 31 26"},
        {"chigh", "c 18 18 5;l 18 3 18 9;l 18 27 18 33;l 3 18 9 18;l 27 18 33 18;l 8 8 12 12;l 28 28 24 24;l 28 8 24 12;l 8 28 12 24"},
        {"spicker", "c 15 15 9;l 22 22 31 31;c 15 15 2"},
        {"sorg", "c 7 8 2;c 7 18 2;c 7 28 2;l 12 8 30 8;l 12 18 26 18;l 12 28 30 28"},
        {"peye", "p 2 18 10 10 18 7 26 10 34 18 26 26 18 29 10 26 2 18;c 18 18 5"},
        {"phand", "p 11 30 8 20 9 17 12 19 13 22 13 8 15 6 17 8 17 18 17 5 19 3 21 5 21 18 21 7 23 5 25 7 25 19 25 10 27 9 29 11 28 24 24 30 11 30"},
    };
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(64.0/36.0, 64.0/36.0);
    p.setPen(QPen(QColor(40, 40, 40), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QStringList parts = icons.value(name).split(';', Qt::SkipEmptyParts);
    for(const QString &part : parts)
    {
        const QStringList t = part.split(' ', Qt::SkipEmptyParts);
        if(t.isEmpty()) continue;
        QVector<double> v;
        for(int i=1; i<t.size(); i++) v << t.at(i).toDouble();
        if(t.at(0) == "c" && v.size() >= 3) p.drawEllipse(QPointF(v[0], v[1]), v[2], v[2]);
        else if(t.at(0) == "l" && v.size() >= 4) p.drawLine(QPointF(v[0], v[1]), QPointF(v[2], v[3]));
        else if(t.at(0) == "r" && v.size() >= 4) p.drawRect(QRectF(v[0], v[1], v[2], v[3]));
        //a x y w h start span: arc in its box, angles in degrees
        else if(t.at(0) == "a" && v.size() >= 6) p.drawArc(QRectF(v[0], v[1], v[2], v[3]), int(v[4]*16), int(v[5]*16));
        //t x y size text: text centred on x, y
        else if(t.at(0) == "t" && t.size() >= 5)
        {
            QFont f = p.font();
            f.setPixelSize(int(t.at(3).toDouble()));
            f.setBold(true);
            p.setFont(f);
            const double x = t.at(1).toDouble(), y = t.at(2).toDouble();
            p.drawText(QRectF(x - 16, y - 8, 32, 16), Qt::AlignCenter, t.mid(4).join(' '));
        }
        else if(t.at(0) == "p" && v.size() >= 4)
        {
            QPolygonF poly;
            for(int i=0; i+1<v.size(); i+=2) poly << QPointF(v[i], v[i+1]);
            p.drawPolyline(poly);
        }
    }
    return QIcon(pm);
}

static int ListTabIndex(const QString &tab);

void MainWindow::BuildRoRCreateTabs()
{
    const QVector<RoRCreateSpec> &specs = RoRCreateSpecs();
    const QStringList tabs = {"Drivetrain", "Hydraulics", "Lights & Sounds", "Hooks & Ropes", "Cameras", "Meshes", "Aircraft", "Boat"};
    for(const QString &tab : tabs)
    {
        if(tab == "Drivetrain" || ListTabIndex(tab) >= 0)
        {
            //what the vehicle has; editing in the panel on the left (no tabs there)
            QWidget *top;
            if(tab == "Drivetrain") top = DrivetrainTopPage = BuildDrivetrainTopPage();
            else top = BuildListTopPage(ListTabIndex(tab));
            top->setProperty("rorTab", tab);
            const int at = ui->EditorTab->indexOf(RoRDisplayTab);
            QString title = tr(tab.toUtf8().constData());
            title.replace("&", "&&");   //"Lights & Sounds": no shortcut letter
            ui->EditorTab->insertTab(at < 0 ? ui->EditorTab->count() : at, top, title);
            RoRCreatePages.append(top);
            ui->EditorTab->setTabVisible(ui->EditorTab->indexOf(top), RoRMode && RoRVehicleTabMode(tab) > 0);
            continue;
        }
        QWidget *page = new QWidget;
        page->setProperty("rorTab", tab);
        QHBoxLayout *row = new QHBoxLayout(page);
        row->setContentsMargins(4, 2, 4, 2);
        row->setSpacing(8);
        QVBoxLayout *col = new QVBoxLayout;
        col->setSpacing(2);
        QLabel *title = new QLabel(tr("Rigs of Rods - add (choose a type, then click the nodes in the 3D view)"));
        title->setStyleSheet("color: #555;");
        col->addWidget(title);
        QHBoxLayout *buttons = new QHBoxLayout;
        buttons->setSpacing(3);
        for(int i=0; i<specs.size(); i++)
        {
            if(specs.at(i).tab != tab) continue;
            QToolButton *b = new QToolButton;
            b->setText(specs.at(i).label);
            b->setIcon(RoRCreateIcon(specs.at(i).icon));
            b->setIconSize(QSize(36, 36));
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setCheckable(true);
            b->setMinimumWidth(70);
            QString tip = specs.at(i).tip + "\n" + tr("Section: %1").arg(specs.at(i).section);
            if(!specs.at(i).steps.isEmpty()) tip += "\n" + tr("Click: %1").arg(specs.at(i).steps.join(", "));
            b->setToolTip(tip);
            b->setProperty("rorSpec", i);
            QObject::connect(b, &QToolButton::clicked, this, [this, i]() { StartRoRCreate(i); });
            RoRCreateButtons.append(b);
            buttons->addWidget(b);
        }
        buttons->addStretch();
        col->addLayout(buttons);
        row->addLayout(col);
        const QVector<QStringList> fields = RoRCreateFields(tab);
        if(!fields.isEmpty())
        {
            QFrame *sep = new QFrame;
            sep->setFrameShape(QFrame::VLine);
            sep->setFrameShadow(QFrame::Sunken);
            row->addWidget(sep);
            QGridLayout *grid = new QGridLayout;
            grid->setHorizontalSpacing(8);
            grid->setVerticalSpacing(0);
            QLabel *vt = new QLabel(tr("Values for new entries"));
            vt->setStyleSheet("color: #555;");
            grid->addWidget(vt, 0, 0, 1, 5);
            for(int f=0; f<fields.size(); f++)
            {
                QWidget *box = new QWidget;
                QVBoxLayout *l = new QVBoxLayout(box);
                l->setContentsMargins(0, 0, 0, 0);
                l->setSpacing(0);
                QLabel *lab = new QLabel(fields.at(f).at(1));
                lab->setStyleSheet("color: #555;");
                QLineEdit *e = new QLineEdit(fields.at(f).at(2));
                e->setMaximumWidth(fields.at(f).at(2).size() > 8 ? 150 : 80);
                l->addWidget(lab);
                if(fields.at(f).at(0).startsWith("key"))
                {
                    //command number and the keys RoR uses for it, side by side (no third row)
                    lab->setToolTip(tr("Command number of new commands"));
                    e->setMaximumWidth(44);
                    QHBoxLayout *kl = new QHBoxLayout;
                    kl->setSpacing(4);
                    QLabel *keys = new QLabel(RoRCommandKey(e->text()));
                    keys->setStyleSheet("color: #1f5f99;");
                    QObject::connect(e, &QLineEdit::textChanged, keys, [keys](const QString &t) { keys->setText(RoRCommandKey(t)); });
                    kl->addWidget(e);
                    kl->addWidget(keys);
                    kl->addStretch();
                    l->addLayout(kl);
                }
                else l->addWidget(e);
                grid->addWidget(box, 1 + f/5, f%5);
                RoRCreateValues.insert(fields.at(f).at(0), e);
            }
            row->addLayout(grid);
        }
        row->addStretch();
        {
            /* What the file already has for this tab (engine, ABS, interaxles,
               shocks, ...): directives and lines leave no mark in the 3D view */
            QSet<QString> blocks, directives;
            for(const RoRCreateSpec &sp : specs)
            {
                if(sp.tab != tab) continue;
                if(sp.mode == 'D') directives.insert(sp.section.toLower());
                else if(sp.mode == 'E') blocks << "engine" << "engoption" << "torquecurve";
                else blocks.insert(sp.section.toLower());
            }
            QFrame *sep = new QFrame;
            sep->setFrameShape(QFrame::VLine);
            sep->setFrameShadow(QFrame::Sunken);
            row->addWidget(sep);
            QVBoxLayout *have = new QVBoxLayout;
            have->setSpacing(2);
            QLabel *head = new QLabel;
            head->setStyleSheet("color: #555;");
            QHBoxLayout *hl = new QHBoxLayout;
            hl->setSpacing(4);
            QListWidget *list = new QListWidget;
            list->setMinimumWidth(300);
            list->setMaximumHeight(72);
            list->setToolTip(tr("Lines of this tab in the file; select one and press Remove to delete it"));
            QToolButton *remove = new QToolButton;
            remove->setText(tr("Remove"));
            remove->setToolTip(tr("Remove the selected line from the file (Undo: Ctrl+Z)"));
            hl->addWidget(list);
            hl->addWidget(remove, 0, Qt::AlignTop);
            have->addWidget(head);
            have->addLayout(hl);
            row->addLayout(have);
            RoRDisplayRefresh.append([this, blocks, directives, list, head]()
            {
                list->clear();
                const QStringList lines = CurrentNodeBeam->RoRWorkLines();
                if(CurrentNodeBeam->RoRExtra.Info.WorkText.isEmpty()) { head->setText(tr("In the file: (no Rigs of Rods vehicle open)")); return; }
                const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
                for(int i=0; i<lines.size(); i++)
                {
                    const RoRSyntax::LineInfo &l = info.at(i);
                    const bool line = l.data && blocks.contains(l.block);
                    const bool directive = l.kind == RoRSyntax::Directive && directives.contains(l.keyword);
                    if(!line && !directive) continue;
                    QListWidgetItem *item = new QListWidgetItem(line ? QString("%1: %2").arg(l.block, lines.at(i).trimmed())
                                                                     : lines.at(i).trimmed());
                    item->setData(Qt::UserRole, i);
                    item->setToolTip(tr("Line %1").arg(i + 1));
                    list->addItem(item);
                    //the entry added last: selected and visible
                    if(property("rorLastAdded").toInt() == i) { list->setCurrentItem(item); list->scrollToItem(item); }
                }
                head->setText(tr("In the file (%1)").arg(list->count()));
            });
            QObject::connect(remove, &QToolButton::clicked, this, [this, list]()
            {
                QListWidgetItem *item = list->currentItem();
                if(!item) { SetViewsOverlay(tr("Select a line in the list first")); return; }
                const int line = item->data(Qt::UserRole).toInt();
                //with the lines that belong to it and the empty section header
                if(line < 1 || line >= CurrentNodeBeam->RoRWorkLines().size()) return;
                CurrentNodeBeam->RoRRemoveLine(line);
                UpdateRoRAll();
                UndoCheckpoint();
                RefreshGLViews();
                ui->statusBar->showMessage(tr("Removed line %1").arg(line + 1), 6000);
            });
        }
        const int at = ui->EditorTab->indexOf(RoRDisplayTab);
        ui->EditorTab->insertTab(at < 0 ? ui->EditorTab->count() : at, page, tr(tab.toUtf8().constData()).replace("&", "&&"));
        RoRCreatePages.append(page);
        ui->EditorTab->setTabVisible(ui->EditorTab->indexOf(page), RoRMode);
    }
}

void MainWindow::StartRoRCreate(int spec)
{
    const QVector<RoRCreateSpec> &specs = RoRCreateSpecs();
    if(spec < 0 || spec >= specs.size()) return;
    if(!RoRAddSection.isEmpty() && RoRAddSpec == spec) { StopRoRAdd(tr("Cancelled")); return; }
    if(!RoRMode) return;
    if(!RoRAddSection.isEmpty()) StopRoRAdd(QString());
    if(CurrentNodeBeam->RoRExtra.Info.WorkText.isEmpty())
    {
        for(int i=0; i<RoRCreateButtons.size(); i++) RoRCreateButtons.at(i)->setChecked(false);
        SetViewsOverlay(tr("Open a Rigs of Rods vehicle first (File > Open Rigs of Rods)"));
        return;
    }
    const RoRCreateSpec &s = specs.at(spec);
    RoRAddSection = s.section;
    RoRAddSpec = spec;
    RoRAddPicks.clear();
    for(int i=0; i<RoRCreateButtons.size(); i++) RoRCreateButtons.at(i)->setChecked(RoRCreateButtons.at(i)->property("rorSpec").toInt() == spec);
    if(s.steps.isEmpty()) { FinishRoRCreate(); return; }
    ButtsUp(99); //other tools off
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->PointerSelect = true;
        glWidgetViews[i]->PreferRoRElements = false;
    }
    RoRAddPrompt();
}

static QVector<int> RoRPropLines(NodeBeam *nb);

void MainWindow::FinishRoRCreate()
{
    NodeBeam *nb = CurrentNodeBeam;
    const RoRCreateSpec s = RoRCreateSpecs().value(RoRAddSpec);
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    QStringList sel;
    for(int i=0; i<nb->SelectedNodes.size(); i++)
        if(nb->SelectedNodes.at(i) >= 0 && nb->SelectedNodes.at(i) < nb->Nodes.size()) sel << nb->Nodes.at(nb->SelectedNodes.at(i)).NodeName;
    auto fill = [&](QString t, const QString &node = QString()) -> QString
    {
        for(int i=RoRAddPicks.size(); i>=1; i--) t.replace(QString("{n%1}").arg(i), RoRAddPicks.value(i-1));
        for(auto it = RoRCreateValues.constBegin(); it != RoRCreateValues.constEnd(); ++it)
            t.replace("{" + it.key() + "}", it.value()->text().trimmed());
        t.replace("{sel}", sel.join(", "));
        t.replace("{node}", node);
        t.replace("{forset}", (sel.isEmpty() ? RoRAddPicks : sel).join(", "));
        t.replace("{count1}", QString::number(nb->RoRSectionLineNumbers(s.section).size() + 1));
        return t;
    };
    auto fail = [this](const QString &message) { StopRoRAdd(message); };
    for(auto it = RoRCreateValues.constBegin(); it != RoRCreateValues.constEnd(); ++it)
    {
        const QString value = it.value()->text().trimmed();
        if(!s.tmpl.contains("{" + it.key() + "}")) { continue; }
        if(value.isEmpty() || !RoRSyntax::IsValue(value)) { fail(tr("%1: '%2' is not one value (blanks , : | ; split it)").arg(it.key(), value)); return; }
    }
    //the same rules as the Checks: nothing goes in that RoR would not read
    for(const QString &node : (s.mode == 'P' ? sel : QStringList(QString())))
    {
        if(s.tmpl.isEmpty() || ((s.mode == 'L' || s.mode == 'P') && sel.isEmpty())) { break; }   //own message below
        const QString line = fill(s.tmpl, node).section('\n', 0, 0);
        for(const RoRLineProblem &p : RoRSyntax::LineProblems(s.section.toLower(), line)) { fail(p.Message()); return; }
    }
    int at = -1;
    switch(s.mode)
    {
    case 'D':
        //already in the file: the line gets the new values (speedlimiter, ABS, ...)
        at = nb->RoRFindDirective(s.section);
        if(at >= 0) nb->RoRReplaceLine(at, fill(s.tmpl), false);
        else at = nb->RoRInsertDirective(fill(s.tmpl), false, false);
        break;
    case 'L':
        if(sel.isEmpty()) { fail(tr("Select the nodes first, then click %1").arg(s.label)); return; }
        at = nb->RoRInsertLine(s.section, fill(s.tmpl), false);
        break;
    case 'P':
        if(sel.isEmpty()) { fail(tr("Select the nodes first, then click %1").arg(s.label)); return; }
        for(int i=0; i<sel.size(); i++)
        {
            const int l = nb->RoRInsertLine(s.section, fill(s.tmpl, sel.at(i)), false);
            if(at < 0) at = l;
        }
        break;
    case 'C':
    {
        if(nb->Nodes.size() < 8) { fail(tr("The cinecam needs at least 8 nodes")); return; }
        QVector3D c;
        const QVector<int> &pick = nb->SelectedNodes.isEmpty() ? QVector<int>() : nb->SelectedNodes;
        int n = 0;
        if(!pick.isEmpty()) for(int i : pick) { if(i >= 0 && i < nb->Nodes.size()) { c += QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ); n++; } }
        else for(int i=0; i<nb->Nodes.size(); i++) { c += QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ); n++; }
        if(n) c /= float(n);
        QVector<QPair<float,int>> dist;
        for(int i=0; i<nb->Nodes.size(); i++)
            dist.append(qMakePair((QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ) - c).lengthSquared(), i));
        std::sort(dist.begin(), dist.end());
        //file axes (see ParseRoRInfo)
        const QVector3D f = nb->RoRExtra.Info.SourceEditorMode == 1 ? QVector3D(c.y(), c.z(), c.x()) : c;
        QStringList t;
        for(int k=0; k<3; k++) t << QString::number(f[k], 'f', 3);
        for(int k=0; k<8; k++) t << nb->Nodes.at(dist.at(k).second).NodeName;
        t << "8000" << "800";
        at = nb->RoRInsertLine("cinecam", t.join(", "), false);
        break;
    }
    default: //'S'
    {
        //RoR: cab triangles must come after "submesh"
        if(s.section == "cab" && nb->RoRSectionLineNumbers("cab").isEmpty() && nb->RoRFindDirective("submesh") < 0)
            nb->RoRInsertDirective("submesh", false, false);
        const QStringList lines = fill(s.tmpl).split('\n');
        for(int i=0; i<lines.size(); i++)
        {
            int l;
            if(i == 0) l = nb->RoRInsertLine(s.section, lines.at(i), false);
            else
            {
                //following lines (forset) directly after the first one
                QStringList all = nb->RoRWorkLines();
                all.insert(at + i, lines.at(i));
                nb->SetRoRWorkLines(all);
                l = at + i;
            }
            if(at < 0) at = l;
        }
        break;
    }
    }
    nb->ReparseRoRElements();
    setProperty("rorLastAdded", at);
    const int newProp = RoRPropLines(nb).indexOf(at);
    if(newProp >= 0) { StopAnimPreview(); AnimProp = newProp; AnimIndex = 0; }
    UpdateRoRAll();
    //select the new element if it is one the editor shows
    int kind = RoRNone, index = -1;
    for(int k=RoRWheelKind; k<=RoRConnectionKind && index < 0; k++)
        for(int i=0; i<nb->RoRElementCount(k); i++)
            if(nb->RoRElementLine(k, i) == at) { kind = k; index = i; break; }
    StopRoRAdd(tr("Added %1 (line %2)").arg(s.label).arg(at + 1));
    UndoCheckpoint();
    if(index >= 0) SelectRoRElement(kind, index, false);
    RefreshGLViews();
}

/* ===== Structure tab: the Nodes and the Beams tab in one =====
   Groups in the order of the work: Select, Nodes, Beams, Transform; then the
   options of the active tool (stack), the align tools and the display options. */
void MainWindow::BuildStructureTab()
{
    QWidget *tab = ui->tab;
    const int bw = 64, bh = 78, gap = 3;
    int x = 0;
    auto place = [&](QToolButton *b, const QString &text, const QString &tip = QString(), int w = 0)
    {
        if(w <= 0) w = bw;
        b->setParent(tab);
        b->setGeometry(x, 0, w, bh);
        b->setIconSize(QSize(40, 40));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        if(!text.isEmpty()) b->setText(text);
        if(!tip.isEmpty()) b->setToolTip(tip);
        b->show();
        x += w + gap;
    };
    auto stack3 = [&](const QList<QWidget*> &ws, int w)
    {
        int y = 0;
        for(QWidget *wd : ws)
        {
            wd->setParent(tab);
            wd->setGeometry(x, y, w, 24);
            wd->show();
            y += 27;
        }
        x += w + gap;
    };
    int groupStart = 0;
    auto endGroup = [&](const QString &title)
    {
        QLabel *t = new QLabel(title, tab);
        t->setAlignment(Qt::AlignCenter);
        t->setStyleSheet("color: #555; border-top: 1px solid #d6d6d6;");
        t->setGeometry(groupStart, bh + 2, x - gap - groupStart, 16);
        t->show();
        QFrame *sep = new QFrame(tab);
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        sep->setGeometry(x + 2, 2, 3, bh + 14);
        sep->show();
        x += 10;
        groupStart = x;
    };
    //Select
    place(PointerSelectButton, tr("Select"));
    place(ui->toolButton_6, tr("Rect. Sel."), tr("Rectangle select"), 74);   //wider: the text was cut while checked
    place(ui->toolButton_31, tr("Picker"), tr("Node picker: pick nodes by name or number"));
    ui->toolButton_31->setIcon(RoRCreateIcon("spicker"));
    endGroup(tr("Select"));
    //Nodes
    place(ui->toolButton, tr("Add"), tr("Add nodes"));
    place(ui->toolButton_5, tr("Duplicate"), tr("Duplicate the selected nodes"));
    place(ui->toolButton_7, tr("Delete"), tr("Delete the selected nodes (with their beams)"));
    stack3({ui->toolButton_16, ui->toolButton_14, ui->toolButton_15}, 64);
    endGroup(tr("Nodes"));
    //Beams (from the former Beams tab)
    place(ui->toolButton_8, tr("Single"), tr("Add single beams: click two nodes"));
    place(ui->toolButton_9, tr("Chain"), tr("Add beams in a chain: each click connects to the last node"));
    place(ui->toolButton_10, tr("Delete"), tr("Delete the selected beams"));
    const int beamToolsX = x;
    {
        QLabel *gl = new QLabel(tr("Group"), tab);
        BeamNGBeamTools << gl << ui->comboBox << ui->toolButton_12 << ui->toolButton_11 << ui->toolButton_36;
        gl->setStyleSheet("color: #555;");
        gl->setGeometry(x, 0, 120, 18);
        gl->show();
        ui->comboBox->setParent(tab);
        ui->comboBox->setGeometry(x, 20, 120, 24);
        ui->comboBox->setToolTip(tr("Beam group of new beams"));
        ui->comboBox->show();
        ui->toolButton_12->setParent(tab);
        ui->toolButton_12->setGeometry(x, 48, 120, 26);
        ui->toolButton_12->setText(tr("Assign group"));
        ui->toolButton_12->setToolTip(tr("Put the selected beams into this group"));
        ui->toolButton_12->setToolButtonStyle(Qt::ToolButtonTextOnly);
        ui->toolButton_12->show();
        x += 120 + gap;
    }
    place(ui->toolButton_11, tr("Options"), tr("Options (arguments) of the selected beams"));
    const int beamngEnd = x;
    {
        //RoR mode: options of the selected beams and their set_beam_defaults block
        x = beamToolsX;
        QFrame *opt = new QFrame(tab);
        opt->setObjectName("rorBeamOpt");
        opt->setStyleSheet("QFrame#rorBeamOpt { border: 1px solid #d0a060; border-radius: 4px; background: #fffaf2; }");
        opt->setGeometry(x, 0, 172, bh);
        QVBoxLayout *ov = new QVBoxLayout(opt);
        ov->setContentsMargins(5, 2, 5, 3);
        ov->setSpacing(2);
        RoRBeamOptTitle = new QLabel(opt);
        RoRBeamOptTitle->setStyleSheet("border: none; background: transparent;");
        ov->addWidget(RoRBeamOptTitle);
        QHBoxLayout *chips = new QHBoxLayout;
        chips->setSpacing(2);
        const char *chipText[] = { QT_TR_NOOP("normal"), "i", "r", "s" };
        const char *chipTip[] = { QT_TR_NOOP("Normal beam (no rope, no support)"), QT_TR_NOOP("i: invisible"),
                                  QT_TR_NOOP("r: rope, pulls only"), QT_TR_NOOP("s: support beam, pushes only; breaks when extended beyond its limit") };
        for(int c=0; c<4; c++)
        {
            QToolButton *b = new QToolButton(opt);
            b->setCheckable(true);
            b->setToolButtonStyle(Qt::ToolButtonTextOnly);
            b->setToolTip(tr(chipTip[c]));
            b->setProperty("chipText", tr(chipText[c]));
            b->setStyleSheet("QToolButton { border: 1px solid #bdbdbd; border-radius: 3px; background: white; padding: 1px 4px; }"
                             "QToolButton:checked { border: 1px solid #2f7fc1; background: #dbe9f6; }");
            QObject::connect(b, &QToolButton::clicked, this, [this, c]() { ApplyRoRBeamChip(c); });
            RoRBeamChip[c] = b;
            chips->addWidget(b);
        }
        chips->addStretch();
        ov->addLayout(chips);
        QHBoxLayout *lim = new QHBoxLayout;
        QLabel *ll = new QLabel(tr("s: limit"), opt);
        ll->setStyleSheet("border: none; background: transparent;");
        ll->setToolTip(tr("Extension break limit of support beams: times the spawn length (RoR default 4)"));
        RoRSupportLimit = new QDoubleSpinBox(opt);
        RoRSupportLimit->setRange(0.0, 1000.0);
        RoRSupportLimit->setDecimals(0);       //RoR reads a whole number
        RoRSupportLimit->setSingleStep(1.0);
        RoRSupportLimit->setSpecialValueText(tr("default (4)"));
        RoRSupportLimit->setKeyboardTracking(false);
        RoRSupportLimit->setToolTip(ll->toolTip());
        lim->addWidget(ll);
        lim->addWidget(RoRSupportLimit, 1);
        ov->addLayout(lim);
        QObject::connect(RoRSupportLimit, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v)
        {
            NodeBeam *nb = CurrentNodeBeam;
            int n = 0;
            for(int i : nb->SelectedBeams)
            {
                RoRBeamAttr *a = nb->RoRAttrOf(i, true);
                if(!a) continue;
                QStringList f = RoRBeamFields(a->Props);
                if(f.isEmpty() || !f.first().contains('s')) continue;
                while(f.size() < 2) f << QString();
                f[1] = v > 0.0 ? QString::number(v, 'g', 6) : QString();
                while(!f.isEmpty() && f.last().isEmpty()) f.removeLast();
                a->Props = f.join(", ");
                n++;
            }
            if(n) RoRBeamsChanged();
        });
        x += 172 + gap;
        QFrame *defs = new QFrame(tab);
        defs->setObjectName("rorBeamDefs");
        defs->setStyleSheet("QFrame#rorBeamDefs { border: 1px solid #d0a060; border-radius: 4px; background: #fffaf2; }");
        defs->setGeometry(x, 0, 170, bh);
        QVBoxLayout *dv = new QVBoxLayout(defs);
        dv->setContentsMargins(5, 2, 5, 3);
        dv->setSpacing(2);
        QLabel *dt = new QLabel("<b style='color:#8a4a00'>" + tr("Beam defaults") + "</b>", defs);
        dt->setStyleSheet("border: none; background: transparent;");
        dv->addWidget(dt);
        RoRBeamDefCombo = new QComboBox(defs);
        RoRBeamDefCombo->setToolTip(tr("set_beam_defaults of new beams"));
        dv->addWidget(RoRBeamDefCombo);
        QPushButton *assign = new QPushButton(tr("Assign to selection"), defs);
        assign->setToolTip(tr("Put the selected beams under these beam defaults"));
        dv->addWidget(assign);
        QObject::connect(RoRBeamDefCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int)
        {
            CurrentNodeBeam->RoRNewBeamBlock = RoRBeamDefCombo->currentData().toInt();
        });
        QObject::connect(assign, &QPushButton::clicked, this, [this]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            const int b = RoRBeamDefCombo->currentData().toInt();
            for(int i : nb->SelectedBeams) if(RoRBeamAttr *a = nb->RoRAttrOf(i, true)) a->Block = b;
            if(!nb->SelectedBeams.isEmpty()) RoRBeamsChanged();
            statusBar()->showMessage(tr("%n beam(s) under beam defaults #%1", nullptr, nb->SelectedBeams.size()).arg(b), 6000);
        });
        x += 170 + gap;
        QFrame *det = new QFrame(tab);
        det->setObjectName("rorBeamDet");
        det->setStyleSheet("QFrame#rorBeamDet { border: 1px solid #d0a060; border-radius: 4px; background: #fffaf2; }");
        det->setGeometry(x, 0, 104, bh);
        det->setToolTip(RoRDetacherTip());
        QVBoxLayout *tv = new QVBoxLayout(det);
        tv->setContentsMargins(5, 2, 5, 3);
        tv->setSpacing(2);
        QLabel *tt = new QLabel("<b style='color:#8a4a00'>" + tr("Detacher") + "</b>", det);
        tt->setStyleSheet("border: none; background: transparent;");
        tv->addWidget(tt);
        RoRDetacherSpin = new QSpinBox(det);
        RoRDetacherSpin->setRange(-999, 999);
        RoRDetacherSpin->setKeyboardTracking(false);
        tv->addWidget(RoRDetacherSpin);
        QPushButton *groupButton = new QPushButton(tr("Select"), det);
        groupButton->setToolTip(tr("Select all beams of this detacher group"));
        tv->addWidget(groupButton);
        QObject::connect(RoRDetacherSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int g)
        {
            NodeBeam *nb = CurrentNodeBeam;
            for(int i : nb->SelectedBeams) if(RoRBeamAttr *a = nb->RoRAttrOf(i, true)) a->Detacher = g;
            if(!nb->SelectedBeams.isEmpty()) RoRBeamsChanged();
        });
        QObject::connect(groupButton, &QPushButton::clicked, this, [this]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            const int g = qAbs(RoRDetacherSpin->value());
            const QVector<const RoRBeamAttr*> attrs = nb->RoRAttrList();
            nb->SelectedBeams.clear();
            for(int i=0; i<attrs.size(); i++) if(g && attrs.at(i) && qAbs(attrs.at(i)->Detacher) == g) nb->SelectedBeams << i;
            UpdateSelection();
            RefreshGLViews();
            statusBar()->showMessage(g ? tr("%n beam(s) in detacher group %1", nullptr, nb->SelectedBeams.size()).arg(g) : tr("Group 0: no detacher group"), 6000);
        });
        x += 104 + gap;
        QToolButton *defsButton = new QToolButton;
        defsButton->setIcon(RoRCreateIcon("bdefs"));
        place(defsButton, tr("Defaults"), tr("The set_beam_defaults of the vehicle: values, new, delete"));
        QObject::connect(defsButton, &QToolButton::clicked, this, [this]() { RoRBeamDefaultsDialog(); });
        RoRBeamTools << opt << defs << det << defsButton;
        x = qMax(x, beamngEnd);
        QTimer *poll = new QTimer(this);   //the selection changes in the views: counts follow
        QObject::connect(poll, &QTimer::timeout, this, [this]() { UpdateRoRBeamTools(); });
        poll->start(400);
    }
    endGroup(tr("Beams"));
    //Transform
    place(ui->toolButton_2, tr("Move"));
    place(ui->toolButton_3, tr("Scale"));
    place(ui->toolButton_4, tr("Rotate"));
    place(ui->toolButton_36, tr("Organize"), tr("Organize nodes"));
    ui->toolButton_36->setIcon(RoRCreateIcon("sorg"));
    endGroup(tr("Transform"));
    //options of the active tool (Move values, Array, Mirror, ...); the align tools
    //and the display options follow (BuildAlignPanel places them after it)
    ui->stackedWidget->move(x, -1);
    ui->frame_2->move(x + 400, ui->frame_2->y());
    //one tool at a time: a beam tool ends the node tools and the other way round
    for(QToolButton *bt : { ui->toolButton_8, ui->toolButton_9 })
        QObject::connect(bt, &QToolButton::clicked, this, [this](bool on) { if(on) { ButtsUp(50); ui->stackedWidget->setCurrentWidget(ui->page_3); } });
    //the Beams tab is empty now
    const int b = ui->EditorTab->indexOf(ui->tab_2);
    if(b >= 0) ui->EditorTab->removeTab(b);
    const int n = ui->EditorTab->indexOf(ui->tab);
    if(n >= 0)
    {
        ui->EditorTab->setTabText(n, tr("Structure"));
        ui->EditorTab->setTabToolTip(n, tr("Nodes and beams: select, add, delete, transform"));
    }
}

/* ===== Nodes tab: align tools for the 2D views (like the constraints of Creo drawings) =====
   They work in the plane of the 2D view clicked last; the depth stays.
   The first selected beam (or node) is the reference. */
void MainWindow::BuildAlignPanel()
{
    AlignBox = new QGroupBox(tr("Align (2D view)"), ui->tab);
    /* After all tools of the tab (Grid size, Organize nodes, ...), the snap
       options move right if needed: nothing is covered, whatever the font size */
    const int w = 4*30 + 10;
    int right = 0;
    for(QWidget *c : ui->tab->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
        if(c != ui->frame_2 && c != AlignBox && !c->isHidden() && c->geometry().left() < ui->frame_2->geometry().left())
        {
            if(c == ui->stackedWidget) //wider than its tools: the widest page counts (Add shows its own page)
            {
                for(int pg=0; pg<ui->stackedWidget->count(); pg++)
                    for(QWidget *t : ui->stackedWidget->widget(pg)->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
                        right = qMax(right, c->x() + t->geometry().right());
            }
            else right = qMax(right, c->geometry().right());
        }
    AlignBox->setGeometry(right + 8, 0, w, qMax(100, ui->frame_2->height()));
    if(ui->frame_2->geometry().left() < AlignBox->geometry().right() + 8)
        ui->frame_2->move(AlignBox->geometry().right() + 8, ui->frame_2->y());
    QGridLayout *g = new QGridLayout(AlignBox);
    g->setContentsMargins(4, 16, 4, 2);
    g->setSpacing(2);
    struct Tool { const char *op, *icon, *tip; };
    const Tool tools[] = {
        {"horizontal", "alhoriz", "Horizontal: beams horizontal in this view (2nd node moves); nodes: same height as the 1st node"},
        {"vertical", "alvert", "Vertical: beams vertical in this view (2nd node moves); nodes: same side position as the 1st node"},
        {"parallel", "alpara", "Parallel: the other selected beams parallel to the 1st beam (in this view, length kept)"},
        {"perpendicular", "alperp", "Perpendicular: the other selected beams at 90 degrees to the 1st beam (in this view)"},
        {"equal", "alequal", "Equal length: the other selected beams as long as the 1st beam (2nd node moves along the beam)"},
        {"symmetric", "alsym", "Symmetric: 2nd node mirrored to the 1st node about the center line of this view"},
        {"midpoint", "almid", "Midpoint: the last selected node in the middle between the first two (in this view)"},
        {"distribute", "aldist", "Distribute: the selected nodes at equal distances between the first and the last (in this view)"},
        {"coincident", "alcoinc", "Coincident: the selected nodes onto the 1st node (in this view)"},
        {"flatten", "alflat", "Same depth: the selected nodes to the depth of the 1st node (into the plane of this view)"} };
    int n = 0;
    for(const Tool &t : tools)
    {
        QToolButton *b = new QToolButton;
        b->setIcon(RoRCreateIcon(t.icon));
        b->setIconSize(QSize(20, 20));
        b->setFixedSize(QSize(28, 26));
        b->setToolTip(tr(t.tip));
        const QString op = t.op;
        QObject::connect(b, &QToolButton::clicked, this, [this, op]() { AlignNodes(op); });
        g->addWidget(b, n/4, n%4);
        n++;
    }
    auto update = [this]() { AlignBox->setVisible(OpenGLViews->currentIndex() != 0); };
    QObject::connect(OpenGLViews, &QTabWidget::currentChanged, this, update);
    update();
}

void MainWindow::AlignNodes(const QString &op)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    QVector3D h, v;
    glWidgetOViews[qBound(0, LastOrthoView, 3)]->ViewAxes(h, v);
    h.normalize(); v.normalize();
    const QVector3D depthAxis = QVector3D::crossProduct(h, v).normalized();
    auto P = [nb](int i) { return QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ); };
    auto setP = [nb](int i, const QVector3D &p) { nb->Nodes[i].locX = p.x(); nb->Nodes[i].locY = p.y(); nb->Nodes[i].locZ = p.z(); };
    auto inPlane = [&](const QVector3D &d) { return h*QVector3D::dotProduct(d, h) + v*QVector3D::dotProduct(d, v); };
    QVector<int> nodes;
    for(int i : nb->SelectedNodes) if(i >= 0 && i < nb->Nodes.size() && !nodes.contains(i)) nodes << i;
    QVector<QPair<int,int>> beams;
    for(int i : nb->SelectedBeams)
        if(i >= 0 && i < nb->Beams.size())
        {
            const int a = nb->Beams.at(i).Node1GlobalID, b = nb->Beams.at(i).Node2GlobalID;
            if(a >= 0 && b >= 0 && a < nb->Nodes.size() && b < nb->Nodes.size()) beams << qMakePair(a, b);
        }
    auto fail = [this](const QString &t) { ui->statusBar->showMessage(t, 8000); };
    int changed = 0;
    if(op == "horizontal" || op == "vertical")
    {
        const QVector3D axis = op == "horizontal" ? v : h; //this coordinate is made equal
        if(!beams.isEmpty())
            for(const auto &b : beams) { setP(b.second, P(b.second) + axis*QVector3D::dotProduct(P(b.first) - P(b.second), axis)); changed++; }
        else if(nodes.size() >= 2)
            for(int k=1; k<nodes.size(); k++) { setP(nodes[k], P(nodes[k]) + axis*QVector3D::dotProduct(P(nodes[0]) - P(nodes[k]), axis)); changed++; }
        else { fail(tr("Select beams or at least two nodes")); return; }
    }
    else if(op == "parallel" || op == "perpendicular" || op == "equal")
    {
        if(beams.size() < 2) { fail(tr("Select the reference beam first, then the beams to change")); return; }
        const QVector3D ref = P(beams[0].second) - P(beams[0].first);
        QVector3D d0 = inPlane(ref);
        if(op != "equal")
        {
            if(d0.lengthSquared() < 1e-12f) { fail(tr("The reference beam points into the view")); return; }
            d0.normalize();
            if(op == "perpendicular") d0 = QVector3D::crossProduct(depthAxis, d0).normalized();
        }
        for(int k=1; k<beams.size(); k++)
        {
            const QVector3D a = P(beams[k].first), d = P(beams[k].second) - a;
            if(op == "equal")
            {
                if(d.lengthSquared() < 1e-12f) continue;
                setP(beams[k].second, a + d.normalized()*ref.length());
            }
            else
            {
                const QVector3D w = inPlane(d);
                const float len = w.length();
                const QVector3D dir = QVector3D::dotProduct(w, d0) < 0.0f ? -d0 : d0;
                setP(beams[k].second, a + dir*len + (d - w)); //depth part stays
            }
            changed++;
        }
    }
    else if(op == "symmetric")
    {
        if(nodes.size() != 2) { fail(tr("Select exactly two nodes: the 1st stays, the 2nd is mirrored to it")); return; }
        const QVector3D a = P(nodes[0]), b = P(nodes[1]);
        //mirror about the vertical center line of the view: horizontal coordinate negated
        const QVector3D target = a - h*(2.0f*QVector3D::dotProduct(a, h));
        setP(nodes[1], target + depthAxis*QVector3D::dotProduct(b - target, depthAxis));
        changed++;
    }
    else if(op == "midpoint")
    {
        if(nodes.size() < 3) { fail(tr("Select two nodes, then the node to put in the middle")); return; }
        const QVector3D m = (P(nodes[0]) + P(nodes[1]))*0.5f, c = P(nodes.last());
        setP(nodes.last(), c + inPlane(m - c));
        changed++;
    }
    else if(op == "distribute")
    {
        if(nodes.size() < 3) { fail(tr("Select at least three nodes (first and last stay)")); return; }
        const QVector3D a = P(nodes.first()), b = P(nodes.last());
        for(int k=1; k<nodes.size()-1; k++)
        {
            const QVector3D target = a + (b - a)*(float(k)/(nodes.size() - 1)), c = P(nodes[k]);
            setP(nodes[k], c + inPlane(target - c));
            changed++;
        }
    }
    else if(op == "coincident" || op == "flatten")
    {
        if(nodes.size() < 2) { fail(tr("Select at least two nodes (the 1st stays)")); return; }
        for(int k=1; k<nodes.size(); k++)
        {
            const QVector3D c = P(nodes[k]), d = P(nodes[0]) - c;
            setP(nodes[k], c + (op == "coincident" ? inPlane(d) : depthAxis*QVector3D::dotProduct(d, depthAxis)));
            changed++;
        }
    }
    if(!changed) return;
    nb->TextBoxoutdated = 1;
    MainNodeBeamUpdated();
    UndoCheckpoint();
    RefreshGLViews();
    ui->statusBar->showMessage(tr("Align %1: %2 changed").arg(op).arg(changed), 6000);
}

/* ===== Tab "Section": cut the 3D view like the section tool of Creo View ===== */

static QVector3D SectionNodeCenter(const NodeBeam *nb)
{
    QVector3D c;
    if(!nb || nb->Nodes.isEmpty()) return c;
    for(int i=0; i<nb->Nodes.size(); i++) c += QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ);
    return c/float(nb->Nodes.size());
}

void MainWindow::BuildSectionTabs()
{
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->Sections = &Section;
        QObject::connect(glWidgetViews[i], &GLWidget::SectionChanged, this, [this]() { UpdateSectionUI(); });
    }
    /* Top tab: tool bar in groups */
    SectionTopPage = new QWidget;
    QHBoxLayout *row = new QHBoxLayout(SectionTopPage);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(6);
    auto tool = [this](const QString &key, const QString &text, const QString &icon, const QString &tip, bool checkable) -> QToolButton*
    {
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setIcon(RoRCreateIcon(icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(checkable);
        b->setMinimumWidth(qMax(58, b->fontMetrics().horizontalAdvance(text) + 14));
        b->setToolTip(tip);
        SectionButtons.insert(key, b);
        return b;
    };
    auto group = [row](const QString &title, const QList<QWidget*> &widgets)
    {
        QVBoxLayout *g = new QVBoxLayout;
        g->setSpacing(1);
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(3);
        for(QWidget *w : widgets) h->addWidget(w);
        g->addLayout(h);
        QLabel *l = new QLabel(title);
        l->setAlignment(Qt::AlignCenter);
        l->setStyleSheet("color: #666; border-top: 1px solid #d6d6d6;");
        g->addWidget(l);
        row->addLayout(g);
        QFrame *sep = new QFrame;
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        row->addWidget(sep);
    };
    group(tr("Create"), {
        tool("x", "X", "secx", tr("Section plane across X"), false),
        tool("y", "Y", "secy", tr("Section plane across Y"), false),
        tool("z", "Z", "secz", tr("Section plane across Z"), false),
        tool("nodes3", tr("3 nodes"), "nodes3", tr("Section plane through 3 nodes (click them in 3D)"), false),
        tool("view", tr("View"), "secview", tr("Section plane across the viewing direction"), false),
        tool("slab", tr("Slab"), "slab", tr("Two parallel planes: only what lies between stays visible"), false),
        tool("box", tr("Box"), "secbox", tr("Section box around the selected nodes"), false) });

    //offset, step, angle, thickness
    QWidget *values = new QWidget;
    QGridLayout *vg = new QGridLayout(values);
    vg->setContentsMargins(0, 0, 0, 0);
    vg->setVerticalSpacing(1);
    SectionOffsetEdit = new QLineEdit("0.000");
    SectionOffsetEdit->setMaximumWidth(80);
    SectionSlider = new QSlider(Qt::Horizontal);
    SectionSlider->setRange(0, 1000);
    SectionSlider->setMinimumWidth(140);
    SectionStepEdit = new QLineEdit("0.05");
    SectionStepEdit->setMaximumWidth(50);
    SectionAngleEdit = new QLineEdit("15");
    SectionAngleEdit->setMaximumWidth(40);
    SectionThickEdit = new QLineEdit("0.20");
    SectionThickEdit->setMaximumWidth(50);
    vg->addWidget(new QLabel(tr("Offset")), 0, 0); vg->addWidget(SectionOffsetEdit, 0, 1); vg->addWidget(new QLabel("m"), 0, 2);
    vg->addWidget(SectionSlider, 1, 0, 1, 6);
    vg->addWidget(new QLabel(tr("Step")), 2, 0); vg->addWidget(SectionStepEdit, 2, 1);
    vg->addWidget(new QLabel(tr("Angle")), 2, 2); vg->addWidget(SectionAngleEdit, 2, 3);
    vg->addWidget(new QLabel(tr("Slab")), 0, 3); vg->addWidget(SectionThickEdit, 0, 4); vg->addWidget(new QLabel("m"), 0, 5);
    group(tr("Edit"), {
        tool("drag", tr("Drag"), "drag", tr("Handle in the 3D view: drag it, or the mouse wheel over it (Ctrl = 1 mm)"), true),
        tool("flip", tr("Flip"), "flip", tr("Show the other side"), false),
        tool("rotate", tr("Rotate"), "secrotate", tr("Tilt the plane by the angle"), false),
        values });
    group(tr("Display"), {
        tool("cap", tr("Cap"), "cap", tr("Fill the cut (outline of the cut points)"), true),
        tool("hatch", tr("Hatch"), "hatch", tr("Hatch the cut"), true),
        tool("points", tr("Cut points"), "points", tr("Mark where beams cross the plane"), true),
        tool("ghost", tr("Ghost"), "ghost", tr("Show the cut away beams faint"), true),
        tool("plane", tr("Plane"), "plane", tr("Show the section plane"), true) });
    group(tr("Tools"), {
        tool("view2d", tr("2D section"), "view2d", tr("Small 2D view onto the active section"), true),
        tool("measure", tr("Measure"), "measure", tr("Distance between two nodes (also in the plane)"), false),
        tool("select", tr("Select"), "secselect", tr("Select the beams that are cut"), false) });
    row->addStretch();
    const int at = ui->EditorTab->indexOf(RoRDisplayTab);
    ui->EditorTab->insertTab(at < 0 ? ui->EditorTab->count() : at, SectionTopPage, tr("Section"));

    /* Left tab: list, values at the cut, options */
    SectionLeftPage = new QWidget;
    QVBoxLayout *lv = new QVBoxLayout(SectionLeftPage);
    lv->setContentsMargins(6, 6, 6, 6);
    QLabel *t = new QLabel("<b>" + tr("Sections") + "</b>");
    lv->addWidget(t);
    SectionList = new QTreeWidget;
    SectionList->setHeaderLabels(QStringList() << tr("Name") << tr("Plane") << tr("Side"));
    SectionList->setRootIsDecorated(false);
    SectionList->setMaximumHeight(140);
    lv->addWidget(SectionList);
    QHBoxLayout *lb = new QHBoxLayout;
    QPushButton *bNew = new QPushButton(tr("New"));
    QPushButton *bDel = new QPushButton(tr("Delete"));
    QPushButton *bOff = new QPushButton(tr("All off"));
    lb->addWidget(bNew); lb->addWidget(bDel); lb->addWidget(bOff); lb->addStretch();
    lv->addLayout(lb);
    lv->addWidget(new QLabel("<b>" + tr("At the cut") + "</b>"));
    SectionStats = new QLabel;
    SectionStats->setTextFormat(Qt::RichText);
    lv->addWidget(SectionStats);
    QHBoxLayout *ls = new QHBoxLayout;
    QPushButton *selBeams = new QPushButton(tr("Select cut beams"));
    QPushButton *selNodes = new QPushButton(tr("Select visible nodes"));
    ls->addWidget(selBeams); ls->addWidget(selNodes); ls->addStretch();
    lv->addLayout(ls);
    lv->addWidget(new QLabel("<b>" + tr("Options") + "</b>"));
    QCheckBox *cutMeshes = new QCheckBox(tr("Cut meshes too"));
    cutMeshes->setChecked(Section.CutMeshes);
    QCheckBox *keepWheels = new QCheckBox(tr("Do not cut wheels"));
    keepWheels->setChecked(Section.KeepWheels);
    lv->addWidget(cutMeshes);
    lv->addWidget(keepWheels);
    QHBoxLayout *lc = new QHBoxLayout;
    lc->addWidget(new QLabel(tr("Cap color")));
    QPushButton *capColor = new QPushButton;
    capColor->setFixedSize(40, 18);
    capColor->setStyleSheet(QString("background: %1; border: 1px solid #888;").arg(Section.CapColor.name()));
    lc->addWidget(capColor);
    lc->addStretch();
    lv->addLayout(lc);
    QLabel *note = new QLabel(tr("<small>Sections cut the 3D views (not the orthographic views). "
                                 "Hidden nodes cannot be picked.</small>"));
    note->setWordWrap(true);
    lv->addWidget(note);
    lv->addStretch();
    LeftStackWidget->addWidget(SectionLeftPage);   //shown while the Section tab is open (no tab of its own)

    /* Actions */
    auto refresh = [this]() { UpdateSectionUI(); RefreshGLViews(); };
    auto active = [this]() -> SectionPlane* { return (Section.Active >= 0 && Section.Active < Section.Planes.size()) ? &Section.Planes[Section.Active] : nullptr; };
    auto add = [this, refresh](SectionPlane sp)
    {
        //OpenGL has 6 clip planes: switch older sections off when needed
        int used = sp.Bounds().size();
        for(int i=Section.Planes.size()-1; i>=0; i--)
        {
            if(!Section.Planes.at(i).On) continue;
            if(used + Section.Planes.at(i).Bounds().size() > 6) Section.Planes[i].On = false;
            else used += Section.Planes.at(i).Bounds().size();
        }
        int n = Section.Planes.size() + 1;
        sp.Name = (sp.Type == 1 ? tr("Slab %1") : sp.Type == 2 ? tr("Box %1") : tr("Section %1")).arg(n);
        Section.Planes.append(sp);
        Section.Active = Section.Planes.size() - 1;
        refresh();
    };
    auto axisPlane = [this, add](const QVector3D &n)
    {
        SectionPlane sp;
        sp.Normal = n;
        sp.Offset = QVector3D::dotProduct(n, SectionNodeCenter(CurrentNodeBeam));
        add(sp);
    };
    QObject::connect(SectionButtons["x"], &QToolButton::clicked, this, [axisPlane]() { axisPlane(QVector3D(1, 0, 0)); });
    QObject::connect(SectionButtons["y"], &QToolButton::clicked, this, [axisPlane]() { axisPlane(QVector3D(0, 1, 0)); });
    QObject::connect(SectionButtons["z"], &QToolButton::clicked, this, [axisPlane]() { axisPlane(QVector3D(0, 0, 1)); });
    QObject::connect(bNew, &QPushButton::clicked, this, [axisPlane]() { axisPlane(QVector3D(0, 0, 1)); });
    QObject::connect(SectionButtons["view"], &QToolButton::clicked, this, [this, add]()
    {
        SectionPlane sp;
        sp.Normal = -glWidgetViews[0]->ViewDirection();
        sp.Offset = QVector3D::dotProduct(sp.Normal, SectionNodeCenter(CurrentNodeBeam));
        add(sp);
    });
    QObject::connect(SectionButtons["nodes3"], &QToolButton::clicked, this, [this]()
    {
        SectionPickMode = 1;
        SectionPicks.clear();
        for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = true;
        SetViewsOverlay(tr("Section through 3 nodes: click node 1"));
    });
    QObject::connect(SectionButtons["slab"], &QToolButton::clicked, this, [this, add, active]()
    {
        SectionPlane sp;
        if(SectionPlane *a = active()) { sp.Normal = a->Normal; sp.Offset = a->Offset; }
        else sp.Offset = SectionNodeCenter(CurrentNodeBeam).z();
        sp.Type = 1;
        sp.Thickness = qMax(0.001f, SectionThickEdit->text().toFloat());
        add(sp);
    });
    QObject::connect(SectionButtons["box"], &QToolButton::clicked, this, [this, add]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        if(nb->Nodes.isEmpty()) return;
        QVector<int> idx = nb->SelectedNodes;
        bool all = idx.isEmpty();
        if(all) for(int i=0; i<nb->Nodes.size(); i++) idx << i;
        QVector3D lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        for(int i : idx)
        {
            if(i < 0 || i >= nb->Nodes.size()) continue;
            const QVector3D p(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ);
            lo = QVector3D(qMin(lo.x(), p.x()), qMin(lo.y(), p.y()), qMin(lo.z(), p.z()));
            hi = QVector3D(qMax(hi.x(), p.x()), qMax(hi.y(), p.y()), qMax(hi.z(), p.z()));
        }
        if(all) { const QVector3D c = (lo + hi)*0.5f, h = (hi - lo)*0.25f; lo = c - h; hi = c + h; }
        const QVector3D m(0.05f, 0.05f, 0.05f);
        SectionPlane sp;
        sp.Type = 2;
        sp.BoxMin = lo - m;
        sp.BoxMax = hi + m;
        add(sp);
    });
    QObject::connect(SectionButtons["flip"], &QToolButton::clicked, this, [active, refresh]()
    {
        if(SectionPlane *a = active()) { a->Flip = !a->Flip; refresh(); }
    });
    QObject::connect(SectionButtons["rotate"], &QToolButton::clicked, this, [this, active, refresh]()
    {
        SectionPlane *a = active();
        if(!a || a->Type == 2) return;
        const QVector3D c = SectionNodeCenter(CurrentNodeBeam);
        const QVector3D n = a->Normal.normalized();
        const QVector3D onPlane = c + n*(a->Offset - QVector3D::dotProduct(n, c));
        const QVector3D axis = qAbs(n.z()) > 0.9f ? QVector3D(1, 0, 0) : QVector3D(0, 0, 1);
        a->Normal = QQuaternion::fromAxisAndAngle(axis, SectionAngleEdit->text().toFloat()).rotatedVector(n).normalized();
        a->Offset = QVector3D::dotProduct(a->Normal, onPlane);
        refresh();
    });
    QObject::connect(SectionOffsetEdit, &QLineEdit::editingFinished, this, [this, active, refresh]()
    {
        bool ok;
        const float v = SectionOffsetEdit->text().toFloat(&ok);
        if(SectionPlane *a = active()) if(ok) { a->Offset = v; refresh(); }
    });
    QObject::connect(SectionThickEdit, &QLineEdit::editingFinished, this, [this, active, refresh]()
    {
        const float v = SectionThickEdit->text().toFloat();
        if(SectionPlane *a = active()) if(a->Type == 1 && v > 0.0f) { a->Thickness = v; refresh(); }
    });
    QObject::connect(SectionStepEdit, &QLineEdit::editingFinished, this, [this]()
    {
        const float v = SectionStepEdit->text().toFloat();
        if(v > 0.0f) Section.Step = v;
    });
    QObject::connect(SectionSlider, &QSlider::valueChanged, this, [this, active]()
    {
        SectionPlane *a = active();
        if(!a || SectionSliderBusy) return;
        a->Offset = SectionSliderMin + (SectionSliderMax - SectionSliderMin)*SectionSlider->value()/1000.0f;
        SectionOffsetEdit->setText(QString::number(a->Offset, 'f', 3));
        RefreshGLViews();
    });
    QObject::connect(SectionSlider, &QSlider::sliderReleased, this, [this]() { UpdateSectionUI(); });
    //display switches
    struct Flag { const char *key; bool SectionState::*member; };
    const Flag flags[] = { {"drag", &SectionState::ShowHandle}, {"cap", &SectionState::Cap}, {"hatch", &SectionState::Hatch},
                           {"points", &SectionState::Points}, {"ghost", &SectionState::Ghost}, {"plane", &SectionState::ShowPlane},
                           {"view2d", &SectionState::View2D} };
    for(const Flag &f : flags)
    {
        QToolButton *b = SectionButtons.value(f.key);
        bool SectionState::*m = f.member;
        b->setChecked(Section.*m);
        QObject::connect(b, &QToolButton::toggled, this, [this, m](bool on) { Section.*m = on; RefreshGLViews(); });
    }
    QObject::connect(SectionButtons["measure"], &QToolButton::clicked, this, [this]()
    {
        SectionPickMode = 2;
        SectionPicks.clear();
        for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = true;
        SetViewsOverlay(tr("Measure: click node 1"));
    });
    //cut beams (over all boundary planes)
    auto cutBeams = [this]() -> QVector<int>
    {
        NodeBeam *nb = CurrentNodeBeam;
        QVector<int> out;
        const QVector<QVector4D> bounds = Section.Bounds();
        for(int i=0; i<nb->Beams.size(); i++)
        {
            const int a = nb->Beams.at(i).Node1GlobalID, c = nb->Beams.at(i).Node2GlobalID;
            if(a < 0 || c < 0 || a >= nb->Nodes.size() || c >= nb->Nodes.size()) continue;
            const QVector3D p(nb->Nodes.at(a).locX, nb->Nodes.at(a).locY, nb->Nodes.at(a).locZ);
            const QVector3D q(nb->Nodes.at(c).locX, nb->Nodes.at(c).locY, nb->Nodes.at(c).locZ);
            for(const QVector4D &b : bounds)
            {
                const float dp = QVector3D::dotProduct(b.toVector3D(), p) + b.w(), dq = QVector3D::dotProduct(b.toVector3D(), q) + b.w();
                if((dp > 0.0f) == (dq > 0.0f) || dp == dq) continue;
                const QVector3D x = p + (q - p)*(dp/(dp - dq));
                if(Section.Visible(x, 1e-3f)) { out << i; break; }
            }
        }
        return out;
    };
    SectionCutBeams = cutBeams;
    auto selectCut = [this, cutBeams]()
    {
        CurrentNodeBeam->SelectedBeams = cutBeams();
        SetViewsOverlay(tr("%1 cut beams selected").arg(CurrentNodeBeam->SelectedBeams.size()));
        RefreshGLViews();
    };
    QObject::connect(SectionButtons["select"], &QToolButton::clicked, this, selectCut);
    QObject::connect(selBeams, &QPushButton::clicked, this, selectCut);
    QObject::connect(selNodes, &QPushButton::clicked, this, [this]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        nb->SelectedNodes.clear();
        for(int i=0; i<nb->Nodes.size(); i++)
            if(Section.Visible(QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ), 1e-4f)) nb->SelectedNodes << i;
        SetViewsOverlay(tr("%1 visible nodes selected").arg(nb->SelectedNodes.size()));
        RefreshGLViews();
    });
    //list
    /* The list is rebuilt by UpdateSectionUI: never from inside a signal of
       one of its items (the item would be deleted while Qt still uses it) */
    QObject::connect(SectionList, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int)
    {
        const int i = SectionList->indexOfTopLevelItem(item);
        if(i < 0 || i >= Section.Planes.size() || SectionSliderBusy) return;
        const bool on = item->checkState(0) == Qt::Checked;
        if(on == Section.Planes.at(i).On) return;
        if(on)
        {
            int used = 0;
            for(const SectionPlane &p : Section.Planes) if(p.On) used += p.Bounds().size();
            if(used + Section.Planes.at(i).Bounds().size() > 6)
            {
                SetViewsOverlay(tr("At most 6 clip planes are possible (a box uses 6, a slab 2): switch another section off first"));
                QTimer::singleShot(0, this, [this]() { UpdateSectionUI(); });
                return;
            }
        }
        Section.Planes[i].On = on;
        QTimer::singleShot(0, this, [this]() { UpdateSectionUI(); RefreshGLViews(); });
    });
    QObject::connect(SectionList, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item)
    {
        const int i = SectionList->indexOfTopLevelItem(item);
        if(i < 0 || i >= Section.Planes.size() || SectionSliderBusy || i == Section.Active) return;
        Section.Active = i;
        QTimer::singleShot(0, this, [this]() { UpdateSectionUI(); RefreshGLViews(); });
    });
    QObject::connect(bDel, &QPushButton::clicked, this, [this, refresh]()
    {
        if(Section.Active < 0 || Section.Active >= Section.Planes.size()) return;
        Section.Planes.removeAt(Section.Active);
        Section.Active = Section.Planes.size() - 1;
        refresh();
    });
    QObject::connect(bOff, &QPushButton::clicked, this, [this, refresh]()
    {
        for(int i=0; i<Section.Planes.size(); i++) Section.Planes[i].On = false;
        refresh();
    });
    QObject::connect(cutMeshes, &QCheckBox::toggled, this, [this](bool on) { Section.CutMeshes = on; RefreshGLViews(); });
    QObject::connect(keepWheels, &QCheckBox::toggled, this, [this](bool on) { Section.KeepWheels = on; RefreshGLViews(); });
    QObject::connect(capColor, &QPushButton::clicked, this, [this, capColor]()
    {
        const QColor c = ColorWheelDialog::getColor(Section.CapColor, this, tr("Cap color"), false);
        if(!c.isValid()) return;
        Section.CapColor = c;
        capColor->setStyleSheet(QString("background: %1; border: 1px solid #888;").arg(c.name()));
        RefreshGLViews();
    });
    //tab open: handle and labels, left tab "Section"
    QObject::connect(ui->EditorTab, &QTabWidget::currentChanged, this, [this](int)
    {
        const bool on = ui->EditorTab->currentWidget() == SectionTopPage;
        if(on == Section.ToolActive) return;
        Section.ToolActive = on;
        if(on) UpdateSectionUI();
        RefreshGLViews();
    });
    UpdateSectionUI();
}

/* Node picked in 3D for "3 nodes" or "Measure" */
bool MainWindow::SectionPicked(int node)
{
    if(!SectionPickMode) return false;
    NodeBeam *nb = CurrentNodeBeam;
    if(node >= 0 && node < nb->Nodes.size() && !SectionPicks.contains(node)) SectionPicks << node;
    const int need = SectionPickMode == 1 ? 3 : 2;
    auto pos = [nb](int i) { return QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ); };
    if(SectionPicks.size() < need)
    {
        SetViewsOverlay((SectionPickMode == 1 ? tr("Section through 3 nodes: click node %1") : tr("Measure: click node %1")).arg(SectionPicks.size() + 1));
        return true;
    }
    for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = false;
    if(SectionPickMode == 1)
    {
        const QVector3D a = pos(SectionPicks.at(0)), b = pos(SectionPicks.at(1)), c = pos(SectionPicks.at(2));
        QVector3D n = QVector3D::crossProduct(b - a, c - a);
        if(n.lengthSquared() < 1e-12f) SetViewsOverlay(tr("The 3 nodes lie on one line"));
        else
        {
            SectionPlane sp;
            sp.Normal = n.normalized();
            sp.Offset = QVector3D::dotProduct(sp.Normal, a);
            sp.Name = tr("Section %1").arg(Section.Planes.size() + 1);
            int used = sp.Bounds().size();
            for(int i=Section.Planes.size()-1; i>=0; i--)
            {
                if(!Section.Planes.at(i).On) continue;
                if(used + Section.Planes.at(i).Bounds().size() > 6) Section.Planes[i].On = false;
                else used += Section.Planes.at(i).Bounds().size();
            }
            Section.Planes.append(sp);
            Section.Active = Section.Planes.size() - 1;
            SetViewsOverlay(tr("Section through %1, %2, %3").arg(nb->Nodes.at(SectionPicks.at(0)).NodeName,
                            nb->Nodes.at(SectionPicks.at(1)).NodeName, nb->Nodes.at(SectionPicks.at(2)).NodeName));
        }
    }
    else
    {
        const QVector3D a = pos(SectionPicks.at(0)), b = pos(SectionPicks.at(1));
        QString t = tr("Distance %1 - %2: %3 m").arg(nb->Nodes.at(SectionPicks.at(0)).NodeName, nb->Nodes.at(SectionPicks.at(1)).NodeName)
                    .arg((b - a).length(), 0, 'f', 3);
        if(Section.Active >= 0 && Section.Active < Section.Planes.size() && Section.Planes.at(Section.Active).Type != 2)
        {
            const QVector3D n = Section.Planes.at(Section.Active).Normal.normalized();
            const QVector3D d = (b - a) - n*QVector3D::dotProduct(b - a, n);
            t += tr("  (in the plane %1 m, across %2 m)").arg(d.length(), 0, 'f', 3).arg(qAbs(QVector3D::dotProduct(b - a, n)), 0, 'f', 3);
        }
        Section.MeasureText = t;
        SetViewsOverlay(QString());
    }
    SectionPickMode = 0;
    SectionPicks.clear();
    UpdateSectionUI();
    RefreshGLViews();
    return true;
}

void MainWindow::UpdateSectionUI()
{
    if(!SectionList) return;
    NodeBeam *nb = CurrentNodeBeam;
    if(Section.Active >= Section.Planes.size()) Section.Active = Section.Planes.size() - 1;
    SectionSliderBusy = true;
    const QSignalBlocker block(SectionList);
    SectionList->clear();
    for(int i=0; i<Section.Planes.size(); i++)
    {
        const SectionPlane &sp = Section.Planes.at(i);
        const QVector3D n = sp.Normal.normalized();
        QString axis = "n";
        if(qAbs(n.x()) > 0.999f) axis = "X"; else if(qAbs(n.y()) > 0.999f) axis = "Y"; else if(qAbs(n.z()) > 0.999f) axis = "Z";
        QString plane = sp.Type == 2 ? tr("box") : sp.Type == 1 ? QString("%1 %2 %3%4").arg(axis).arg(sp.Offset, 0, 'f', 3).arg(QString(QChar(0x00B1))).arg(sp.Thickness*0.5f, 0, 'f', 2)
                                                         : QString("%1 %2").arg(axis).arg(sp.Offset, 0, 'f', 3);
        QTreeWidgetItem *it = new QTreeWidgetItem(QStringList() << sp.Name << plane << (sp.Type == 0 ? (sp.Flip ? "+" : "-") : tr("inside")));
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(0, sp.On ? Qt::Checked : Qt::Unchecked);
        SectionList->addTopLevelItem(it);
        if(i == Section.Active) SectionList->setCurrentItem(it);
    }
    //offset and slider of the active section
    if(Section.Active >= 0 && Section.Active < Section.Planes.size() && Section.Planes.at(Section.Active).Type != 2)
    {
        const SectionPlane &sp = Section.Planes.at(Section.Active);
        float lo = 1e9f, hi = -1e9f;
        for(int i=0; i<nb->Nodes.size(); i++)
        {
            const float d = QVector3D::dotProduct(sp.Normal.normalized(), QVector3D(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ));
            lo = qMin(lo, d); hi = qMax(hi, d);
        }
        if(lo > hi) { lo = -1.0f; hi = 1.0f; }
        SectionSliderMin = qMin(lo - 0.1f, sp.Offset);
        SectionSliderMax = qMax(hi + 0.1f, sp.Offset);
        SectionSlider->setEnabled(true);
        SectionSlider->setValue(qRound((sp.Offset - SectionSliderMin)/qMax(1e-6f, SectionSliderMax - SectionSliderMin)*1000.0f));
        SectionOffsetEdit->setText(QString::number(sp.Offset, 'f', 3));
        if(sp.Type == 1) SectionThickEdit->setText(QString::number(sp.Thickness, 'f', 3));
    }
    else SectionSlider->setEnabled(false);
    SectionSliderBusy = false;
    //values at the cut
    int inPlane = 0, visible = 0;
    const QVector<QVector4D> bounds = Section.Bounds();
    for(int i=0; i<nb->Nodes.size(); i++)
    {
        const QVector3D p(nb->Nodes.at(i).locX, nb->Nodes.at(i).locY, nb->Nodes.at(i).locZ);
        if(Section.Visible(p, 1e-4f)) visible++;
        for(const QVector4D &b : bounds) if(qAbs(QVector3D::dotProduct(b.toVector3D(), p) + b.w()) <= 0.01f) { inPlane++; break; }
    }
    const int cut = SectionCutBeams ? SectionCutBeams().size() : 0;
    SectionStats->setText(QString("<table cellspacing=2>"
        "<tr><td>%1</td><td align=right><b>%2</b></td></tr>"
        "<tr><td>%3</td><td align=right><b>%4</b></td></tr>"
        "<tr><td>%5</td><td align=right><b>%6 / %7</b></td></tr>"
        "<tr><td>%8</td><td align=right><b>%9</b></td></tr></table>")
        .arg(tr("Cut beams")).arg(cut)
        .arg(tr("Nodes in the plane (%1 1 cm)").arg(QString(QChar(0x00B1)))).arg(inPlane)
        .arg(tr("Visible nodes")).arg(visible).arg(nb->Nodes.size())
        .arg(tr("Cut meshes")).arg(bounds.isEmpty() ? 0 : Section.CutMeshCount));
}

/* Top tab "Vehicle" (like Drivetrain): what the file is, its size and
   where it lies; the values themselves are in the panel on the left */
void MainWindow::BuildVehicleTopPage()
{
    VehicleTopPage = new QWidget;
    QHBoxLayout *row = new QHBoxLayout(VehicleTopPage);
    row->setContentsMargins(6, 4, 6, 0);
    row->setSpacing(10);
    auto group = [row](const QString &title, QWidget *content)
    {
        QVBoxLayout *g = new QVBoxLayout;
        g->setSpacing(1);
        g->addWidget(content, 1);
        QLabel *t = new QLabel(title);
        t->setAlignment(Qt::AlignCenter);
        t->setStyleSheet("color: #555; border-top: 1px solid #d6d6d6;");
        g->addWidget(t);
        row->addLayout(g);
        QFrame *sep = new QFrame;
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        row->addWidget(sep);
    };
    QLabel *name = new QLabel;
    name->setMinimumWidth(220);
    QLabel *size = new QLabel;
    size->setMinimumWidth(260);
    QWidget *fileBox = new QWidget;
    QVBoxLayout *fl = new QVBoxLayout(fileBox);
    fl->setContentsMargins(0, 0, 0, 0);
    QLabel *file = new QLabel;
    file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPushButton *folder = new QPushButton(tr("Open folder"));
    folder->setToolTip(tr("Show the folder of the file"));
    fl->addWidget(file);
    QHBoxLayout *fb = new QHBoxLayout;
    fb->addWidget(folder);
    fb->addStretch();
    fl->addLayout(fb);
    group(tr("Vehicle"), name);
    group(tr("Size"), size);
    group(tr("File"), fileBox);
    row->addStretch();
    QObject::connect(folder, &QPushButton::clicked, this, [this]()
    {
        const QString src = CurrentNodeBeam->RoRExtra.Info.SourceFile;
        if(!src.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(src).absolutePath()));
    });
    RoRDisplayRefresh.append([this, name, size, file, folder]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        const RoRExtras &e = nb->RoRExtra;
        const bool open = !e.Info.WorkText.isEmpty();
        const QString type = RoRVehicleType();
        QString title;   //the first line of the file is the vehicle's name
        for(const QString &l : e.Info.WorkText.split('\n')) if(!l.trimmed().isEmpty()) { title = l.trimmed(); break; }
        if(title.isEmpty()) title = QFileInfo(e.Info.SourceFile).completeBaseName();
        name->setText(open ? QString("<span style='font-size:13pt'><b>%1</b></span><br>%2")
                                 .arg(title.toHtmlEscaped(), tr("Type: %1").arg(type.isEmpty() ? QString("truck") : type))
                           : tr("No vehicle open"));
        size->setText(open ? tr("%1 nodes, %2 beams<br>%3 wheels, %4 skin triangles<br>dry mass %5 kg, cargo %6 kg")
                                 .arg(nb->Nodes.size()).arg(nb->Beams.size()).arg(e.Wheels.size()).arg(nb->RoRCab.size())
                                 .arg(QString::number(e.Info.DryMass, 'f', 0), QString::number(e.Info.CargoMass, 'f', 0))
                           : QString());
        file->setText(open ? QFileInfo(e.Info.SourceFile).fileName().toHtmlEscaped() + "<br><span style='color:#777'>"
                                 + QDir::toNativeSeparators(QFileInfo(e.Info.SourceFile).absolutePath()).toHtmlEscaped() + "</span>"
                           : QString());
        folder->setEnabled(open && !e.Info.SourceFile.isEmpty());
    });
    ui->EditorTab->insertTab(0, VehicleTopPage, tr("Vehicle"));
}

/* Order of the tabs on top: the vehicle, its structure, then the parts
   from the ground up (wheels, drive, hydraulics, aircraft/boat parts,
   hooks, lights, cameras, meshes), then the tools (section, physics,
   checks, display). Tabs not named here (BeamNG) keep their order after. */
void MainWindow::SortTopTabs()
{
    QList<QWidget*> order;
    auto add = [&order](QWidget *w) { if(w && !order.contains(w)) order << w; };
    auto create = [this](const QString &tab) -> QWidget*
    {
        for(QWidget *p : RoRCreatePages) if(p->property("rorTab").toString() == tab) return p;
        return nullptr;
    };
    add(VehicleTopPage);
    add(ui->tab);
    add(ui->tab_4);
    add(DrivetrainTopPage ? DrivetrainTopPage : create("Drivetrain"));
    for(const QString &t : {"Hydraulics", "Aircraft", "Boat", "Hooks & Ropes", "Lights & Sounds", "Cameras", "Meshes"}) add(create(t));
    add(SectionTopPage);
    add(BlueprintsTopPage);
    add(PhysicsTopPage);
    add(ChecksTopPage);
    add(RoRDisplayTab);
    QTabBar *bar = ui->EditorTab->tabBar();
    QWidget *current = ui->EditorTab->currentWidget();
    int to = 0;
    for(QWidget *w : order)
    {
        const int from = ui->EditorTab->indexOf(w);
        if(from < 0) continue;
        if(from != to) bar->moveTab(from, to);
        to++;
    }
    if(current) ui->EditorTab->setCurrentWidget(current);
}

/* Panel of the Vehicle tab: the general values of the RoR file */
void MainWindow::UpdateRoRVehicle()
{
    if(!RoRVehicleView) return;
    NodeBeam *nb = CurrentNodeBeam;
    const int scroll = RoRVehicleView->verticalScrollBar()->value();
    QWidget *page = new QWidget;
    QVBoxLayout *v = new QVBoxLayout(page);
    v->setContentsMargins(6, 6, 6, 6);
    if(nb->RoRExtra.Info.WorkText.isEmpty())
    {
        QLabel *empty = new QLabel(tr("No Rigs of Rods vehicle is open.\nFile > Open Rigs of Rods"));
        empty->setStyleSheet("color: #555;");
        v->addWidget(empty);
        v->addStretch();
        RoRVehicleView->setWidget(page);
        return;
    }
    auto heading = [v](const QString &text)
    {
        QLabel *l = new QLabel("<b>" + text.toHtmlEscaped() + "</b>");
        QFont f = l->font(); f.setPointSizeF(f.pointSizeF()*1.2); l->setFont(f);
        v->addSpacing(6);
        v->addWidget(l);
    };
    auto refresh = [this]()
    {
        QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); });
    };
    auto form = [v]() { QFormLayout *f = new QFormLayout; f->setLabelAlignment(Qt::AlignLeft); v->addLayout(f); return f; };
    //write value k of a line; a missing directive line is created from its template
    auto setToken = [this, refresh](int line, const QString &templ, int k, const QString &text, bool number) -> bool
    {
        const QString value = text.trimmed();
        const QString why = RoRSyntax::ValueProblem({QString(), number ? 'n' : 's', QString(), {}, QString()}, value);
        if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(value, why), 8000); }
        if(value.isEmpty() || !why.isEmpty()) return false;
        NodeBeam *nb = CurrentNodeBeam;
        if(line < 0)
        {
            if(templ.isEmpty()) return false;
            line = nb->RoRInsertDirective(templ, true, false);
        }
        if(RoRTokenize(nb->RoRLine(line)).tok.value(k) == value) return true;
        const QString refused = RoRChangeValue(nb, line, k, value);
        if(!refused.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(value, refused), 8000); return false; }
        refresh();
        return true;
    };
    auto edit = [setToken](int line, const QString &templ, int k, const QString &value, bool number, int width = 110) -> QLineEdit*
    {
        QLineEdit *le = new QLineEdit(value);
        le->setMaximumWidth(width);
        QObject::connect(le, &QLineEdit::editingFinished, le, [le, setToken, line, templ, k, value, number]()
        {
            if(le->text().trimmed() == value) return;
            if(!setToken(line, templ, k, le->text(), number)) le->setText(value);
        });
        return le;
    };
    auto sectionLine = [nb](const QString &section) -> int { return nb->RoRSectionLineNumbers(section).value(0, -1); };
    auto tok = [nb](int line, int k) { return line < 0 ? QString() : RoRTokenize(nb->RoRLine(line)).tok.value(k); };

    //Title (first line of the file)
    heading(tr("Vehicle"));
    QFormLayout *f = form();
    {
        QLineEdit *title = new QLineEdit(nb->RoRLine(RoRSyntax::TitleLine(nb->RoRWorkLines())).trimmed());
        title->setMaximumWidth(300);
        const QString old = title->text();
        QObject::connect(title, &QLineEdit::editingFinished, title, [this, title, old, refresh]()
        {
            const QString text = title->text().trimmed();
            const int line = RoRSyntax::TitleLine(CurrentNodeBeam->RoRWorkLines());
            if(text.isEmpty() || text == old || line < 0 || RoRSyntax::IsComment(text)) { title->setText(old); return; }   //a comment is no name
            CurrentNodeBeam->RoRReplaceLine(line, text);
            CurrentNodeBeam->VehicleName = title->text().trimmed();
            refresh();
        });
        f->addRow(tr("Name (first line)"), title);
    }
    int l = nb->RoRFindDirective("guid");
    {
        //GUID: field, new GUID right here, link to guidgenerator.com
        QWidget *row = new QWidget;
        QHBoxLayout *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        QLineEdit *guid = edit(l, "guid GUID", 1, tok(l, 1), false, 300);
        h->addWidget(guid);
        QPushButton *gen = new QPushButton(tr("New"));
        gen->setToolTip(tr("Create a new GUID"));
        QObject::connect(gen, &QPushButton::clicked, guid, [guid]()
        {
            guid->setText(QUuid::createUuid().toString(QUuid::WithoutBraces));
            emit guid->editingFinished();
        });
        h->addWidget(gen);
        QLabel *link = new QLabel("<a href=\"https://guidgenerator.com/\">guidgenerator.com</a>");
        link->setToolTip("https://guidgenerator.com/");
        link->setOpenExternalLinks(true);
        h->addWidget(link);
        h->addStretch();
        f->addRow(tr("GUID"), row);
    }
    l = nb->RoRFindDirective("fileinfo");
    f->addRow(tr("fileinfo: UID"), edit(l, "fileinfo UID, -1, 1", 1, tok(l, 1), false));
    f->addRow(tr("Category"), edit(l, "fileinfo UID, -1, 1", 2, tok(l, 2), true));
    f->addRow(tr("Version"), edit(l, "fileinfo UID, -1, 1", 3, tok(l, 3), true));
    l = nb->RoRFindDirective("author");
    f->addRow(tr("Author: type"), edit(l, "author chassis -1 name", 1, tok(l, 1), false));
    f->addRow(tr("Author ID"), edit(l, "author chassis -1 name", 2, tok(l, 2), true));
    f->addRow(tr("Author name"), edit(l, "author chassis -1 name", 3, tok(l, 3), false, 200));
    l = nb->RoRFindDirective("fileformatversion");
    f->addRow(tr("Fileformatversion"), edit(l, "fileformatversion 3", 1, tok(l, 1), true));
    l = sectionLine("help");
    {
        QLineEdit *help = edit(l, QString(), 0, tok(l, 0), false, 200);
        f->addRow(tr("Help material"), help);
        if(l < 0) QObject::connect(help, &QLineEdit::editingFinished, help, [this, help, refresh]()
        {
            const QString t = help->text().trimmed();
            if(t.isEmpty() || !RoRSyntax::IsValue(t)) { return; }
            CurrentNodeBeam->RoRInsertLine("help", t);
            refresh();
        });
    }

    //Description: the lines between description and end_description
    {
        const QStringList lines = nb->RoRWorkLines();
        int d0 = -1, d1 = -1;
        for(int i=1; i<lines.size(); i++)
        {
            if(d0 < 0 && lines.at(i).trimmed() == "description") d0 = i;
            else if(d0 >= 0 && lines.at(i).trimmed() == "end_description") { d1 = i; break; }
        }
        QString text;
        if(d0 >= 0 && d1 > d0) text = lines.mid(d0 + 1, d1 - d0 - 1).join("\n");
        QPlainTextEdit *desc = new QPlainTextEdit(text);
        desc->setMaximumHeight(70);
        QPushButton *apply = new QPushButton(tr("Apply description"));
        QObject::connect(apply, &QPushButton::clicked, this, [this, desc, refresh]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            QStringList all = nb->RoRWorkLines();
            int a = -1, b = -1;
            for(int i=1; i<all.size(); i++)
            {
                if(a < 0 && all.at(i).trimmed() == "description") a = i;
                else if(a >= 0 && all.at(i).trimmed() == "end_description") { b = i; break; }
            }
            QStringList text = desc->toPlainText().split('\n');
            for(int i=text.size()-1; i>=0; i--) { if(RoRSyntax::Keyword(text.at(i).trimmed()) == RoRSyntax::EndBlock) { text.removeAt(i); } }   //would end the section
            if(a >= 0 && b > a)
            {
                for(int i=b-1; i>a; i--) all.removeAt(i);
                for(int i=0; i<text.size(); i++) all.insert(a + 1 + i, text.at(i));
            }
            else
            {
                int at = RoRSyntax::TitleLine(all) + 1;
                all.insert(at++, "description");
                for(int i=0; i<text.size(); i++) all.insert(at++, text.at(i));
                all.insert(at, "end_description");
            }
            nb->SetRoRWorkLines(all);
            nb->ReparseRoRElements();
            refresh();
        });
        f->addRow(tr("Description"), desc);
        f->addRow(QString(), apply);
    }

    //globals: dry mass, cargo mass, material
    heading(tr("Globals"));
    f = form();
    l = sectionLine("globals");
    f->addRow(tr("Dry mass (kg)"), edit(l, QString(), 0, tok(l, 0), true));
    f->addRow(tr("Cargo mass (kg)"), edit(l, QString(), 1, tok(l, 1), true));
    f->addRow(tr("Material"), edit(l, QString(), 2, tok(l, 2), false, 200));

    /* Defaults and settings: every line the file has of each, one button to
       add a missing one. Defaults count for the lines behind them, a new one
       goes to the top. The fields come from RoRSections.h. */
    struct Setting { const char *group, *name, *line, *tip; bool section; };
    static const Setting settings[] = {
        {QT_TR_NOOP("Defaults"), "set_node_defaults", "set_node_defaults -1, -1, -1, -1", QT_TR_NOOP("Values of the nodes behind it; -1: RoR default"), false},
        {QT_TR_NOOP("Defaults"), "set_beam_defaults_scale", "set_beam_defaults_scale 1, 1, 1, 1", QT_TR_NOOP("Factors for the values of all beams behind it"), false},
        {QT_TR_NOOP("Defaults"), "set_inertia_defaults", "set_inertia_defaults 0, 0", QT_TR_NOOP("Soft start and stop of hydros, commands, rotators and flares3 behind it; negative: RoR default"), false},
        {QT_TR_NOOP("Defaults"), "set_default_minimass", "set_default_minimass 50", QT_TR_NOOP("Minimum mass (kg) of the nodes behind it"), false},
        {QT_TR_NOOP("Defaults"), "set_managedmaterials_options", "set_managedmaterials_options 0", QT_TR_NOOP("Managed materials behind it are visible from both sides"), false},
        {QT_TR_NOOP("Masses and collision"), "minimass", "50", QT_TR_NOOP("Minimum mass (kg) of every node"), true},
        {QT_TR_NOOP("Masses and collision"), "set_collision_range", "set_collision_range 0.02", QT_TR_NOOP("Distance (m) from which nodes and skin triangles collide; RoR default 0.02"), false},
        {QT_TR_NOOP("Masses and collision"), "submesh_groundmodel", "submesh_groundmodel metal", QT_TR_NOOP("How the skin feels to others: concrete, asphalt, gravel, rock, ice, snow, metal, grass, sand"), false},
        {QT_TR_NOOP("Skeleton view"), "set_skeleton_settings", "set_skeleton_settings 150, 0.01", QT_TR_NOOP("Skeleton view in the game: distance and thickness of the beams"), false},
    };
    QString lastGroup;
    for(const Setting &set : settings)
    {
        if(lastGroup != set.group) { lastGroup = set.group; heading(tr(set.group)); }
        const QString name = set.name, line = set.line;
        const bool section = set.section;
        const QVector<int> found = section ? nb->RoRSectionLineNumbers(name) : nb->RoRDirectiveLines(name);
        for(int n=0; n<qMax(1, int(found.size())); n++)
        {
            const int at = found.value(n, -1);
            QHBoxLayout *head = new QHBoxLayout;
            QLabel *title = new QLabel("<b>" + name + "</b>" + (found.size() > 1 ? tr(" (line %1)").arg(at + 1) : QString()));
            title->setToolTip(tr(set.tip));
            head->addWidget(title);
            QToolButton *button = new QToolButton;
            button->setText(at < 0 ? tr("+ Add") : QString::fromUtf8("\xC3\x97"));
            button->setToolTip(at < 0 ? tr(set.tip) : tr("Remove this line (Undo: Ctrl+Z)"));
            head->addWidget(button);
            head->addStretch();
            v->addLayout(head);
            QObject::connect(button, &QToolButton::clicked, this, [this, at, name, line, section, refresh]()
            {
                NodeBeam *nb = CurrentNodeBeam;
                if(at >= 0) { nb->RoRRemoveLine(at); }
                else if(section) { nb->RoRInsertLine(name, line); }
                else { nb->RoRInsertDirective(line, true); }
                refresh();
            });
            if(at < 0) { continue; }
            QLabel *tip = new QLabel(tr(set.tip));
            tip->setWordWrap(true);
            tip->setStyleSheet("color: #555;");
            v->addWidget(tip);
            f = form();
            const RoRSectionDef def = RoRSyntax::Section(name);
            for(int k=def.first; k<def.fields.size(); k++)
            {
                const RoRFieldDef &fd = def.fields.at(k);
                QLineEdit *le = edit(at, QString(), k, tok(at, k), fd.type == 'n' || fd.type == 'i');
                le->setPlaceholderText(fd.none);
                le->setToolTip(RoRFieldTip(fd));
                f->addRow(tr(fd.label.toUtf8().constData()), le);
            }
        }
    }

    //Switches: lines with only a keyword
    heading(tr("Options"));
    static const char *flags[][2] = {
        {"enable_advanced_deformation", QT_TR_NOOP("Newer deformation of the beams with set_beam_defaults behind it")},
        {"rescuer", QT_TR_NOOP("Marks the rescue vehicle")},
        {"hideInChooser", QT_TR_NOOP("Not shown in the vehicle selection")},
        {"disabledefaultsounds", QT_TR_NOOP("No built-in sounds, only soundsources")},
        {"slidenode_connect_instantly", QT_TR_NOOP("Slide nodes are on their rail from the start")},
        {"forwardcommands", QT_TR_NOOP("Command keys also work on coupled vehicles that have importcommands")},
        {"importcommands", QT_TR_NOOP("Takes command keys from coupled vehicles that have forwardcommands")},
        {"lockgroup_default_nolock", QT_TR_NOOP("Hooks grab only nodes of a lockgroup")},
        {"rollon", QT_TR_NOOP("Other vehicles can drive on it (always on in newer RoR versions)")},
    };
    for(const auto &entry : flags)
    {
        const QString flag = entry[0];
        QCheckBox *cb = new QCheckBox(flag);
        cb->setToolTip(tr(entry[1]));
        cb->setChecked(nb->RoRFindDirective(flag) >= 0);
        QObject::connect(cb, &QCheckBox::toggled, this, [this, flag, refresh](bool on)
        {
            NodeBeam *nb = CurrentNodeBeam;
            const int line = nb->RoRFindDirective(flag);
            if(on && line < 0) nb->RoRInsertDirective(flag, false);
            else if(!on && line >= 0) nb->RoRRemoveLine(line);
            refresh();
        });
        v->addWidget(cb);
    }
    //Overview (the former Info tab): what the file has, size, mass, components
    if(!RoRInfoHtml.isEmpty())
    {
        heading(tr("Overview"));
        QLabel *overview = new QLabel(RoRInfoHtml);
        overview->setTextFormat(Qt::RichText);
        overview->setWordWrap(true);
        overview->setTextInteractionFlags(Qt::TextSelectableByMouse);
        overview->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        v->addWidget(overview);
    }
    v->addStretch();
    RoRVehicleView->setWidget(page);
    RoRVehicleView->verticalScrollBar()->setValue(scroll);
}

/* Select a RoR element: its nodes (for moving), the entry in Components,
   the highlight in 3D. The cinecam has no nodes of its own: the move
   arrows move the cinecam itself. */
void MainWindow::SelectRoRElement(int kind, int index, bool fromTree)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(index < 0 || index >= nb->RoRElementCount(kind)) return;
    nb->RoRSelectedKind = kind;
    nb->RoRSelectedIndex = index;
    nb->SelectedCinecams.clear();
    if(kind == RoRCinecamKind) nb->SelectedCinecams.append(index);
    nb->SelectedNodes.clear();
    if(kind != RoRCinecamKind)
    {
        const QStringList names = nb->RoRElementNodes(kind, index);
        for(int i=0; i<nb->Nodes.size(); i++)
            if(names.contains(nb->Nodes.at(i).NodeName)) nb->SelectedNodes.append(i);
    }
    nb->SelectedNodes2 = nb->SelectedNodes;
    nb->Editing3D_CalculateSelectionCenter();
    if(!fromTree && RoRTree)
    {
        for(QTreeWidgetItemIterator it(RoRTree); *it; ++it)
            if((*it)->data(0, Qt::UserRole + 3).toInt() == kind && (*it)->data(0, Qt::UserRole + 4).toInt() == index)
            {
                QSignalBlocker b(RoRTree);
                if((*it)->parent()) (*it)->parent()->setExpanded(true);
                RoRTree->setCurrentItem(*it);
                RoRTree->scrollToItem(*it);
                break;
            }
        ShowRoRPage(0);
    }
    if(kind == RoRWheelKind) FillRoRWheelPanel(index);
    const int line = nb->RoRElementLine(kind, index);
    ui->statusBar->showMessage(tr("%1 - line %2: %3").arg(nb->RoRElementName(kind, index)).arg(line + 1)
                               .arg(nb->RoRLine(line).trimmed()), 8000);
    RefreshGLViews();
}

void MainWindow::RoRElementActivated(int kind, int index)
{
    OpenRoRElementDialog(kind, index);
}

/* The cinecam was moved with the move arrows: write its new position */
/* Rect select caught a cinecam: show it in the tree and status bar, the
   nodes in the rectangle stay selected */
void MainWindow::CinecamRectSelected(int index)
{
    NodeBeam *nb = CurrentNodeBeam;
    const QVector<int> nodes = nb->SelectedNodes;
    const QVector<int> cams = nb->SelectedCinecams;
    SelectRoRElement(RoRCinecamKind, index, false);
    nb->SelectedCinecams = cams;
    nb->SelectedNodes = nodes;
    nb->SelectedNodes2 = nodes;
    nb->Editing3D_CalculateSelectionCenter();
    RefreshGLViews();
}

void MainWindow::RoRElementMoved(int kind, int index)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(kind != RoRCinecamKind || index < 0 || index >= nb->RoRExtra.Cinecams.size()) return;
    const int line = nb->RoRElementLine(kind, index);
    if(line < 0) return;
    const QVector3D p = nb->RoRExtra.Cinecams.at(index).Position;
    //back to file axes (see ParseRoRInfo)
    const QVector3D f = nb->RoRExtra.Info.SourceEditorMode == 1 ? QVector3D(p.y(), p.z(), p.x()) : p;
    RoRTokenLine t = RoRTokenize(nb->RoRLine(line));
    for(int k=0; k<3; k++) RoRSetToken(t, k, RoRNumber(f[k], k < t.tok.size() ? t.tok.at(k) : QString()));
    nb->RoRReplaceLine(line, RoRJoin(t));
    UpdateRoRAll();
    //nodes moved together with the cinecam stay selected
    const QVector<int> nodes = nb->SelectedNodes;
    const QVector<int> cams = nb->SelectedCinecams;
    SelectRoRElement(kind, index, false);
    nb->SelectedCinecams = cams;
    if(!nodes.isEmpty()) { nb->SelectedNodes = nodes; nb->SelectedNodes2 = nodes; nb->Editing3D_CalculateSelectionCenter(); }
    UndoCheckpoint();
}

/* Settings of one RoR element: the fields of its line, grouped. Changes
   show live in 3D; Cancel restores the line. */
/* Axles: "w1(a b), w2(c d), d(modes)". Fields for the two wheels (choose a
   wheel or pick the axis nodes) and the differential modes; they write the
   line into the line field returned by lineEdit (created after this). */
void MainWindow::BuildRoRAxleEditor(QDialog *d, QVBoxLayout *main, const QString &line, std::function<QLineEdit*()> lineEdit)
{
    const RoRExtras &e = CurrentNodeBeam->RoRExtra;
    QRegularExpressionMatch wm[2];
    wm[0] = QRegularExpression("w1\\s*\\(\\s*([^\\s\\)]+)\\s+([^\\s\\)]+)\\s*\\)").match(line);
    wm[1] = QRegularExpression("w2\\s*\\(\\s*([^\\s\\)]+)\\s+([^\\s\\)]+)\\s*\\)").match(line);
    const QRegularExpressionMatch dm = QRegularExpression("d\\s*\\(\\s*([^\\)]*)\\)").match(line);
    const int c = line.indexOf(';');
    const QString comment = c >= 0 ? line.mid(c) : QString();

    auto nodes = std::make_shared<QVector<QLineEdit*>>();
    auto order = std::make_shared<QLineEdit*>(nullptr);
    auto compose = [nodes, order, lineEdit, comment]()
    {
        QLineEdit *raw = lineEdit();
        if(!raw || nodes->size() < 4 || !*order) return;
        QString l = QString("w1(%1 %2), w2(%3 %4)").arg(nodes->at(0)->text().trimmed(), nodes->at(1)->text().trimmed(),
                                                         nodes->at(2)->text().trimmed(), nodes->at(3)->text().trimmed());
        const QString modes = RoRDiffModes((*order)->text());   //as RoR reads it: letters only
        if(!modes.isEmpty()) l += QString(", d(%1)").arg(modes);
        if(!comment.isEmpty()) l += " " + comment;
        raw->setText(l);
    };

    for(int w=0; w<2; w++)
    {
        QGroupBox *box = new QGroupBox(tr("Wheel %1").arg(w + 1));
        QGridLayout *grid = new QGridLayout(box);
        QComboBox *wheel = new QComboBox;
        wheel->addItem(tr("(nodes below)"));
        for(int i=0; i<e.Wheels.size(); i++)
            wheel->addItem(QString("Wheel %1 (%2): %3 %4").arg(i + 1).arg(e.Wheels.at(i).Kind, e.Wheels.at(i).Node1, e.Wheels.at(i).Node2), i);
        grid->addWidget(new QLabel(tr("Wheel")), 0, 0);
        grid->addWidget(wheel, 0, 1, 1, 4);
        QLineEdit *edits[2];
        for(int k=0; k<2; k++)
        {
            edits[k] = new QLineEdit(wm[w].hasMatch() ? wm[w].captured(k + 1) : QString());
            edits[k]->setMaximumWidth(90);
            QToolButton *pick = new QToolButton;
            pick->setText(QString(QChar(0x25CE)));
            pick->setToolTip(tr("Pick the node in the 3D view"));
            QPointer<QLineEdit> target = edits[k];
            const QString label = tr("Wheel %1, axis node %2").arg(w + 1).arg(k + 1);
            QObject::connect(pick, &QToolButton::clicked, d, [this, target, label]()
            {
                RoRPendingNodeField = target;
                RoRPendingPointerWas = glWidgetViews[0]->PointerSelect;
                for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = true;
                SetViewsOverlay(tr("Click the node for \"%1\"").arg(label));
            });
            grid->addWidget(new QLabel(tr("Axis node %1").arg(k + 1)), 1, k*3);
            grid->addWidget(edits[k], 1, k*3 + 1);
            grid->addWidget(pick, 1, k*3 + 2);
            nodes->append(edits[k]);
        }
        grid->setColumnStretch(6, 1);
        //the wheel that has these axis nodes
        auto match = [wheel, edits, &e]()
        {
            const QSet<QString> pair = QSet<QString>() << edits[0]->text().trimmed() << edits[1]->text().trimmed();
            int found = 0;
            for(int i=0; i<e.Wheels.size(); i++)
                if(QSet<QString>() << e.Wheels.at(i).Node1 << e.Wheels.at(i).Node2 == pair) { found = i + 1; break; }
            QSignalBlocker b(wheel);
            wheel->setCurrentIndex(found);
        };
        match();
        QLineEdit *a = edits[0], *b = edits[1];
        QObject::connect(wheel, QOverload<int>::of(&QComboBox::activated), d, [this, wheel, a, b, compose](int i)
        {
            if(i <= 0) return;
            const RoRWheel &w = CurrentNodeBeam->RoRExtra.Wheels.at(wheel->itemData(i).toInt());
            a->setText(w.Node1); b->setText(w.Node2);
            compose();
        });
        for(int k=0; k<2; k++)
            QObject::connect(edits[k], &QLineEdit::textChanged, d, [match, compose]() { match(); compose(); });
        main->addWidget(box);
    }

    //differential: modes in the order they are switched through in the game
    QGroupBox *diff = new QGroupBox(tr("Differential"));
    QGridLayout *dg = new QGridLayout(diff);
    *order = new QLineEdit(dm.hasMatch() ? dm.captured(1).trimmed() : QString());
    (*order)->setMaximumWidth(90);
    static const char *modes[][2] = { {"o", "open"}, {"l", "locked"}, {"s", "split evenly"}, {"v", "viscous"} };
    QVector<QCheckBox*> boxes;
    for(int m=0; m<4; m++)
    {
        QCheckBox *cb = new QCheckBox(QString("%1  %2").arg(modes[m][0], tr(modes[m][1])));
        cb->setChecked((*order)->text().contains(modes[m][0]));
        dg->addWidget(cb, 0, m);
        boxes << cb;
        const QString letter = modes[m][0];
        QObject::connect(cb, &QCheckBox::toggled, d, [order, letter, compose](bool on)
        {
            QString t = (*order)->text();
            t.remove(letter);
            if(on) t += letter;
            (*order)->setText(t);
            compose();
        });
    }
    dg->addWidget(new QLabel(tr("Order (switched in this order in the game)")), 1, 0, 1, 3);
    dg->addWidget(*order, 1, 3);
    QObject::connect(*order, &QLineEdit::textEdited, d, [order, boxes, compose]()
    {
        for(int m=0; m<4; m++) { QSignalBlocker b(boxes.at(m)); boxes.at(m)->setChecked((*order)->text().contains(modes[m][0])); }
        compose();
    });
    QLabel *hint = new QLabel(tr("<small>Without d(...) RoR uses open and locked (\"ol\"). The axis nodes must be those of a wheel.</small>"));
    dg->addWidget(hint, 2, 0, 1, 4);
    main->addWidget(diff);
}

void MainWindow::OpenRoRElementDialog(int kind, int index)
{
    NodeBeam *nb = CurrentNodeBeam;
    const int line = nb->RoRElementLine(kind, index);
    if(line < 0) return;
    SelectRoRElement(kind, index, false);
    const QString section = nb->RoRSectionOfLine(line);

    struct State
    {
        int line = -1;
        QString original, written;
        RoRTokenLine tokens;
        QVector<QWidget*> editors;
        QVector<int> field;
        QVector<char> types;
        QLineEdit *raw = nullptr, *rest = nullptr;
        QLabel *preview = nullptr;
        QCheckBox *live = nullptr, *all = nullptr;
        bool done = false;
    };
    auto st = std::make_shared<State>();
    st->line = line;
    st->original = st->written = nb->RoRLine(line);
    st->tokens = RoRTokenize(st->original);

    QDialog *d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Edit %1").arg(nb->RoRElementName(kind, index)));
    QVBoxLayout *main = new QVBoxLayout(d);
    QLabel *head = new QLabel(tr("<b>%1</b> &nbsp; section <i>%2</i>, line %3").arg(nb->RoRElementName(kind, index).toHtmlEscaped(), section).arg(line + 1));
    main->addWidget(head);

    const RoRSectionDef def = RoRSyntax::Section(section, st->tokens.tok);
    const QVector<RoRFieldDef> schema = def.fields;
    const bool beacon = (section == "props" && st->tokens.tok.value(9).toLower().startsWith("beacon"));

    QHash<int, QLineEdit*> fieldEdits;
    std::function<void()> changed; //set below
    if(!def.known())
    {
        //no field list for this section: the line as text
        if(section == "axles") BuildRoRAxleEditor(d, main, st->original, [st]() { return st->raw; });
        main->addWidget(new QLabel(tr("Line")));
        st->raw = new QLineEdit(st->original);
        st->raw->setMinimumWidth(520);
        main->addWidget(st->raw);
    }
    else
    {
        QStringList groups;
        const int count = def.rest ? schema.size() : qMax(schema.size(), st->tokens.tok.size());   //rest: one text below
        for(int i=0; i<count; i++)
        {
            const QString g = i < schema.size() ? schema.at(i).group : QString("More");
            if(!groups.contains(g)) groups << g;
        }
        QHash<QString, QGridLayout*> grids;
        QHash<QString, int> used;
        for(int gi=0; gi<groups.size(); gi++)
        {
            QGroupBox *box = new QGroupBox(groups.at(gi));
            QGridLayout *grid = new QGridLayout(box);
            grid->setHorizontalSpacing(10);
            grid->setVerticalSpacing(4);
            grids.insert(groups.at(gi), grid);
            main->addWidget(box);
        }
        for(int i=0; i<count; i++)
        {
            const RoRFieldDef def = i < schema.size() ? schema.at(i) : RoRFieldDef{QString("Field %1").arg(i + 1), 's', "More", {}, QString()};
            const QString value = st->tokens.tok.value(i);
            QWidget *cellWidget = new QWidget;
            QVBoxLayout *cl = new QVBoxLayout(cellWidget);
            cl->setContentsMargins(0, 0, 0, 0);
            cl->setSpacing(1);
            QLabel *lab = new QLabel(def.label);
            lab->setStyleSheet("color: #555;");
            cl->addWidget(lab);
            QWidget *editor = nullptr;
            if(def.type == 'e' || def.type == 'b')
            {
                QComboBox *cb = new QComboBox;
                cb->setEditable(true);
                cb->lineEdit()->setPlaceholderText(def.none);
                cb->addItems(def.options);
                int found = -1;
                for(int k=0; k<def.options.size(); k++) if(def.options.at(k).section(' ', 0, 0) == value) found = k;
                if(found >= 0) cb->setCurrentIndex(found);
                else cb->setEditText(value);
                editor = cb;
                cl->addWidget(cb);
            }
            else
            {
                QLineEdit *le = new QLineEdit(value);
                le->setMinimumWidth(def.type == 's' ? 150 : 80);
                editor = le;
                le->setPlaceholderText(def.none);   //what RoR takes without a value
                le->setToolTip(RoRFieldTip(def));
                fieldEdits.insert(i, le);
                if(def.type == 'o')
                {
                    //the letters RoR knows here, with their meaning
                    QHBoxLayout *h = new QHBoxLayout;
                    h->setSpacing(2);
                    h->addWidget(le);
                    QToolButton *letters = new QToolButton;
                    letters->setText(QString(QChar(0x25BE)));
                    letters->setToolTip(tr("Choose from the options RoR knows"));
                    const QStringList options = def.options;
                    const QString none = def.none;
                    QObject::connect(letters, &QToolButton::clicked, d, [le, letters, options, none]()
                    {
                        QMenu menu(letters);
                        for(const QString &o : options)
                        {
                            const QString key = o.section(' ', 0, 0);
                            if(o.contains("(nothing)")) { continue; }   //fillers
                            QAction *a = menu.addAction(o);
                            a->setCheckable(true);
                            a->setChecked(le->text().contains(key));
                            a->setData(key);
                        }
                        QAction *chosen = menu.exec(letters->mapToGlobal(QPoint(0, letters->height())));
                        if(!chosen) { return; }
                        const QString key = chosen->data().toString();
                        QString t = le->text().trimmed();
                        if(t.contains(key)) { t.remove(key); }
                        else { if(t == none) { t.clear(); } t += key; }
                        le->setText(t.isEmpty() ? none : t);
                    });
                    h->addWidget(letters);
                    cl->addLayout(h);
                }
                else if(def.type == 'N' || def.type == 'M')
                {
                    QHBoxLayout *h = new QHBoxLayout;
                    h->setSpacing(2);
                    h->addWidget(le);
                    QToolButton *pick = new QToolButton;
                    pick->setText(QString(QChar(0x25CE)));
                    pick->setToolTip(tr("Pick the node in the 3D view"));
                    QPointer<QLineEdit> target = le;
                    const QString label = def.label;
                    QObject::connect(pick, &QToolButton::clicked, d, [this, target, label]()
                    {
                        RoRPendingNodeField = target;
                        RoRPendingPointerWas = glWidgetViews[0]->PointerSelect;
                        for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = true;
                        SetViewsOverlay(tr("Click the node for \"%1\"").arg(label));
                    });
                    h->addWidget(pick);
                    cl->addLayout(h);
                }
                else if(def.type == 'K')
                {
                    //command number -> keys in RoR (default input.map)
                    QHBoxLayout *h = new QHBoxLayout;
                    h->setSpacing(6);
                    le->setMinimumWidth(50);
                    le->setMaximumWidth(60);
                    h->addWidget(le);
                    QLabel *keys = new QLabel(RoRCommandKey(value));
                    keys->setStyleSheet("color: #1f5f99; font-weight: bold;");
                    keys->setToolTip(tr("Keys in Rigs of Rods for this command number (default input.map: COMMANDS_%1)").arg(value));
                    QObject::connect(le, &QLineEdit::textChanged, keys, [keys](const QString &t)
                    {
                        keys->setText(RoRCommandKey(t));
                        keys->setToolTip(QObject::tr("Keys in Rigs of Rods for this command number (default input.map: COMMANDS_%1)").arg(t.trimmed()));
                    });
                    h->addWidget(keys);
                    h->addStretch();
                    cl->addLayout(h);
                }
                else cl->addWidget(le);
            }
            QGridLayout *grid = grids.value(def.group);
            const int n = used.value(def.group, 0);
            grid->addWidget(cellWidget, n/4, n%4);
            used.insert(def.group, n + 1);
            st->editors.append(editor);
            st->field.append(i);
            st->types.append(def.type);
        }
        if(def.rest)
        {
            QGroupBox *box = new QGroupBox(def.restLabel);
            QVBoxLayout *bl = new QVBoxLayout(box);
            st->rest = new QLineEdit(RoRRest(st->tokens, schema.size()));
            if(!def.words.isEmpty()) { st->rest->setToolTip(def.words.join(", ")); }
            bl->addWidget(st->rest);
            main->addWidget(box);
        }
        if(beacon)
        {
            QPushButton *colorButton = new QPushButton(tr("Light color..."));
            grids.value("Beacon light")->addWidget(colorButton, (used.value("Beacon light") + 3)/4, 0);
            QObject::connect(colorButton, &QPushButton::clicked, d, [d, fieldEdits]()
            {
                QLineEdit *r = fieldEdits.value(11), *g = fieldEdits.value(12), *b = fieldEdits.value(13);
                if(!r || !g || !b) return;
                QColor c = QColor::fromRgbF(qBound(0.0, r->text().toDouble(), 1.0), qBound(0.0, g->text().toDouble(), 1.0), qBound(0.0, b->text().toDouble(), 1.0));
                c = ColorWheelDialog::getColor(c, d, tr("Beacon light color"), false); //RoR stores no alpha
                if(!c.isValid()) return;
                r->setText(QString::number(c.redF(), 'f', 2));
                g->setText(QString::number(c.greenF(), 'f', 2));
                b->setText(QString::number(c.blueF(), 'f', 2));
            });
        }
    }

    st->preview = new QLabel;
    st->preview->setWordWrap(true);
    st->preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    st->preview->setStyleSheet("background: #263033; color: #cfe3ee; padding: 6px; font-family: Consolas, 'DejaVu Sans Mono', monospace;");
    main->addWidget(st->preview);
    st->live = new QCheckBox(tr("Live preview in 3D"));
    st->live->setChecked(true);
    main->addWidget(st->live);
    const int sameSection = nb->RoRSectionLineNumbers(section).size();
    if(def.known() && sameSection > 1)
    {
        st->all = new QCheckBox(tr("Apply changed fields to all %1 lines of \"%2\" (node fields excepted)").arg(sameSection).arg(section));
        main->addWidget(st->all);
    }
    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    main->addWidget(box);

    //the line from the fields; why: what RoR could not read that way
    auto compose = [st, section](QStringList *why = nullptr) -> QString
    {
        if(st->raw) { return st->raw->text(); }
        RoRTokenLine t = st->tokens;
        QStringList bad;
        for(int i=0; i<st->editors.size(); i++)
        {
            QString v;
            if(QComboBox *cb = qobject_cast<QComboBox*>(st->editors.at(i))) v = cb->currentText().section(' ', 0, 0).trimmed();
            else if(QLineEdit *le = qobject_cast<QLineEdit*>(st->editors.at(i))) v = le->text().trimmed();
            if(v == st->tokens.tok.value(st->field.at(i))) { continue; }   //unchanged: the line keeps its look
            if(!RoRSetToken(t, st->field.at(i), v)) { bad << tr("'%1': blanks or , : | ; split it into several values").arg(v); }
        }
        if(st->rest && st->rest->text().trimmed() != RoRRest(st->tokens, st->editors.size())
           && !RoRSetRest(t, st->editors.size(), st->rest->text())) { bad << tr("no ; here, it starts a comment"); }
        const QString missing = RoRSyntax::FillGaps(section, t.tok);
        if(!missing.isEmpty()) { bad << tr("fill in \"%1\", RoR has no empty values").arg(missing); }
        if(why) { *why = bad; }
        if(RoRJoin(t) != RoRJoin(st->tokens)) { RoRCommas(section, t); }
        return RoRJoin(t);
    };
    //what a change makes unreadable for RoR (the same rules as the Checks);
    //old: also what the line had wrong before the change
    auto problems = [st, section, compose](bool old = false) -> QString
    {
        QStringList p;
        const QString l = compose(&p);
        if(!p.isEmpty()) { return p.join("\n"); }   //with a gap the values behind it are not in their place
        if(old) { for(const RoRLineProblem &x : RoRSyntax::LineProblems(section, l)) { p << x.Message(); } }
        else { p += RoRSyntax::NewProblems(section, st->original, l); }
        return p.join("\n");
    };
    auto stillOurs = [this, st]() { return CurrentNodeBeam->RoRLine(st->line) == st->written; };
    changed = [this, st, compose, stillOurs, problems]()
    {
        const QString l = compose();
        const QString all = problems(true);
        st->preview->setText(l.toHtmlEscaped() + (all.isEmpty() ? QString() : "<br><span style='color:#ff9b8a'>" + all.toHtmlEscaped().replace("\n", "<br>") + "</span>"));
        if(!problems().isEmpty()) { return; }
        if(st->live->isChecked() && stillOurs() && l != st->written)
        {
            CurrentNodeBeam->RoRReplaceLine(st->line, l);
            st->written = l;
            RefreshGLViews();
        }
    };
    for(int i=0; i<st->editors.size(); i++)
    {
        if(QComboBox *cb = qobject_cast<QComboBox*>(st->editors.at(i)))
            QObject::connect(cb, &QComboBox::currentTextChanged, d, [changed]() { changed(); });
        else if(QLineEdit *le = qobject_cast<QLineEdit*>(st->editors.at(i)))
            QObject::connect(le, &QLineEdit::textChanged, d, [changed]() { changed(); });
    }
    if(st->raw) QObject::connect(st->raw, &QLineEdit::textChanged, d, [changed]() { changed(); });
    if(st->rest) QObject::connect(st->rest, &QLineEdit::textChanged, d, [changed]() { changed(); });
    QObject::connect(st->live, &QCheckBox::toggled, d, [changed]() { changed(); });

    const char restKind = def.rest;
    auto apply = [this, st, compose, stillOurs, problems, section, kind, index, d, restKind]() -> bool
    {
        NodeBeam *nb = CurrentNodeBeam;
        if(!problems().isEmpty())
        {
            QMessageBox::warning(d, tr("Edit"), tr("Rigs of Rods cannot read some fields:") + "<br>" + problems().toHtmlEscaped().replace("\n", "<br>"));
            return false;
        }
        if(!stillOurs())
        {
            QMessageBox::warning(d, tr("Edit"), tr("The line was changed elsewhere since this window was opened. Please open it again."));
            return false;
        }
        const QString l = compose();
        nb->RoRReplaceLine(st->line, l, false);
        if(st->all && st->all->isChecked())
        {
            //same values for the other lines of the section, except node fields
            const RoRTokenLine now = RoRTokenize(l);
            const RoRTokenLine before = RoRTokenize(st->original);
            const QVector<int> lines = nb->RoRSectionLineNumbers(section);
            int refused = 0;
            for(int li=0; li<lines.size(); li++)
            {
                if(lines.at(li) == st->line) continue;
                const QString old = nb->RoRLine(lines.at(li));
                RoRTokenLine other = RoRTokenize(old);
                for(int f=0; f<st->field.size(); f++)
                {
                    const int idx = st->field.at(f);
                    if(st->types.at(f) == 'N' || st->types.at(f) == 'M') continue;
                    if(now.tok.value(idx) == before.tok.value(idx)) continue;
                    RoRSetToken(other, idx, now.tok.value(idx));
                }
                //options of hooks and animators, gears (node lists stay)
                if(st->rest && restKind != 'N' && RoRRest(now, st->field.size()) != RoRRest(before, st->field.size()))
                { RoRSetRest(other, st->field.size(), RoRRest(now, st->field.size())); }
                if(!RoRLineRefused(section, old, other).isEmpty()) { refused++; continue; }
                nb->RoRReplaceLine(lines.at(li), RoRJoin(other), false);
            }
            if(refused) { QMessageBox::information(d, tr("Edit"), tr("%1 lines stay as they were, RoR could not read them with these values.").arg(refused)); }
        }
        nb->ReparseRoRElements();
        st->original = st->written = l;
        st->tokens = RoRTokenize(l);
        UpdateRoRAll();
        RunRoRChecksUI();
        SelectRoRElement(kind, index, false);
        UndoCheckpoint();
        return true;
    };
    QObject::connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, d, [apply]() { apply(); });
    QObject::connect(box, &QDialogButtonBox::accepted, d, [apply, st, d]() { if(apply()) { st->done = true; d->accept(); } });
    QObject::connect(box, &QDialogButtonBox::rejected, d, &QDialog::reject);
    QObject::connect(d, &QDialog::finished, this, [this, st](int)
    {
        //closed without OK: back to the line as it was
        if(!st->done && st->written != st->original && CurrentNodeBeam->RoRLine(st->line) == st->written)
        {
            CurrentNodeBeam->RoRReplaceLine(st->line, st->original);
            UpdateRoRAll();
            RefreshGLViews();
        }
        if(RoRPendingNodeField) { RoRPendingNodeField = nullptr; for(int v=0; v<2; v++) glWidgetViews[v]->PointerSelect = RoRPendingPointerWas; SetViewsOverlay(QString()); }
    });
    changed();
    d->show();
}

/* ===== Undo / redo =====
   The JBEAM text is the source of the vehicle data (the node/beam model is
   rebuilt from it), so a snapshot of all JBEAM text widgets is one undo
   step. A checkpoint is taken shortly after each mouse/key release or menu
   command; it only creates a step if the text actually changed. */

QStringList MainWindow::UndoTakeSnapshot()
{
    QStringList snapshot;
    for(int i=0; i<JBEAMwidgets.size(); i++) snapshot.append(JBEAMwidgets.at(i)->toPlainText());
    //the RoR text (edited RoR elements) as last entry
    snapshot.append(QString("\x01RoR\x01") + CurrentNodeBeam->RoRExtra.Info.WorkText
                    + QString("\x01RoRBeams\x01") + CurrentNodeBeam->RoRBeamStateText());
    return snapshot;
}

void MainWindow::UndoUpdateActions()
{
    if(UndoAction) UndoAction->setEnabled(!UndoStack.isEmpty());
    if(RedoAction) RedoAction->setEnabled(!RedoStack.isEmpty());
}

/* Start a new history, e.g. after New/Open */
void MainWindow::UndoReset()
{
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    UndoStack.clear();
    RedoStack.clear();
    UndoCurrent = UndoTakeSnapshot();
    UndoUpdateActions();
}

void MainWindow::UndoCheckpoint()
{
    if(UndoRestoring) return;
    //Write node positions changed in the 3D views into the text first
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }

    QStringList snapshot = UndoTakeSnapshot();
    if(snapshot.size() != UndoCurrent.size())
    {
        //JBEAM tabs were added/removed: start a new history
        UndoReset();
        return;
    }
    if(snapshot == UndoCurrent) return;

    UndoStack.append(UndoCurrent);
    while(UndoStack.size() > qMax(1, Prefs().UndoSteps)) UndoStack.removeFirst();   //Settings > Editing
    RedoStack.clear();
    UndoCurrent = snapshot;
    UndoUpdateActions();
}

void MainWindow::UndoRestore(const QStringList &snapshot)
{
    UndoRestoring = true;
    UndoTimer->stop();
    for(int i=0; i<JBEAMwidgets.size() && i<snapshot.size(); i++)
    {
        if(JBEAMwidgets.at(i)->toPlainText() != snapshot.at(i))
            JBEAMwidgets.at(i)->setPlainText(snapshot.at(i));
    }
    UndoCurrent = snapshot;
    if(!snapshot.isEmpty() && snapshot.last().startsWith(QString("\x01RoR\x01")))
    {
        QString work = snapshot.last().mid(5);
        const int beams = work.indexOf(QString("\x01RoRBeams\x01"));
        if(beams >= 0)
        {
            CurrentNodeBeam->SetRoRBeamStateText(work.mid(beams + 10));   //beam options, beam defaults
            work.truncate(beams);
        }
        if(work != CurrentNodeBeam->RoRExtra.Info.WorkText)
        {
            CurrentNodeBeam->RoRExtra.Info.WorkText = work;
            CurrentNodeBeam->ReparseRoRElements();
            UpdateRoRAll();
        }
    }
    JBEAM_ParseTextEdit();
    *TexboxOutdated = 0;
    RefreshGLViews();
    UndoRestoring = false;
    UndoUpdateActions();
}

void MainWindow::Undo()
{
    UndoCheckpoint(); //keep the latest change
    if(UndoStack.isEmpty()) return;
    RedoStack.append(UndoCurrent);
    UndoRestore(UndoStack.takeLast());
    StatusBar_info->setText(tr("Undo (%1 more)").arg(UndoStack.size()));
}

void MainWindow::Redo()
{
    if(RedoStack.isEmpty()) return;
    UndoStack.append(UndoCurrent);
    UndoRestore(RedoStack.takeLast());
    StatusBar_info->setText(tr("Redo (%1 more)").arg(RedoStack.size()));
}

/* Take a checkpoint after user input in this window (not in dialogs) */
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    //Display page: the mouse wheel only changes a slider/spin box that has
    //the focus, otherwise it scrolls the page
    if(event->type() == QEvent::Wheel && watched->property("rorNoWheel").toBool())
    {
        QWidget *w = static_cast<QWidget*>(watched);
        if(!w->hasFocus())
        {
            QScrollArea *area = nullptr;
            for(QWidget *p = w->parentWidget(); p && !area; p = p->parentWidget()) area = qobject_cast<QScrollArea*>(p);
            if(area) QCoreApplication::sendEvent(area->viewport(), event);
            return true;
        }
    }
    if((event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::KeyRelease) && UndoTimer && !UndoRestoring)
    {
        QWidget *w = qobject_cast<QWidget*>(watched);
        if(w && w->window() == this)
        {
            if(event->type() == QEvent::KeyRelease)
            {
                QKeyEvent *k = static_cast<QKeyEvent*>(event);
                if(k->isAutoRepeat() || k->key() == Qt::Key_Control || k->key() == Qt::Key_Shift || k->key() == Qt::Key_Alt)
                    return QMainWindow::eventFilter(watched, event);
            }
            UndoTimer->start();
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::RefreshGLViews()
{
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->updateGL();
    }
    for(int i=0; i<4; i++)
    {
        glWidgetOViews[i]->updateGL();
    }
}

/* Load reference mesh from OBJ file */
void MainWindow::on_toolButton_33_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this);
    if (!fileName.isEmpty())
    {
        qDebug() << fileName;
        for(int i=0; i<1; i++)
        {
            glWidgetViews[i]->LoadRefMesh(fileName);
            glWidgetViews[i]->updateGL();
        }
    }
}
void MainWindow::on_actionImport_reference_model_from_OBJ_triggered()
{
    QString fileName = QFileDialog::getOpenFileName(this);
    if (!fileName.isEmpty())
    {
        RefMeshPath = fileName; //saved with the project
        for(int i=0; i<1; i++)
        {
            glWidgetViews[i]->LoadRefMesh(fileName);
            glWidgetViews[i]->updateGL();
        }
    }
}

//Send jbeamtextbox contents to lua
void MainWindow::LUA_JBEAM_Get()
{
    QString jbeamtext = this->JBEAMtextbox->toPlainText();
    CurrentNodeBeam->Lua_Jbeamtext = jbeamtext;
}

//Set jbeamtextbox contents from lua
void MainWindow::LUA_JBEAM_Set(QString text)
{
    this->JBEAMtextbox->setPlainText(text);
}

/* Get values from WebView inputdialog */
void MainWindow::htmlinputdialog(QString html)
{
    HtmlInputDialog dialog(this,html);
    dialog.exec();
    CurrentNodeBeam->Lua_InputDialogResult = dialog.result;
}

/* Left stacked widget change to JBEAM page */
void MainWindow::on_actionJBEAM_triggered()
{
    LeftStackWidget->setCurrentIndex(0);
}

void MainWindow::on_actionNode_triggered()
{
    LeftStackWidget->setCurrentWidget(ui->tabWidget);
}


void MainWindow::NewJbeamTextWidget(QString filename)
{
    QTimer::singleShot(0, this, [this]() { UndoReset(); }); //new undo history
    JBEAM_TextBox *temp = new JBEAM_TextBox(this, CurrentNodeBeam);
    JBEAMwidgets.append(temp);
    if(filename.length()>0) temp->SetFilePath(filename);
    JBEAMtabwidget->addTab(temp, temp->FileName);
    JBEAMtabwidget->setCurrentWidget(JBEAMwidgets.at(JBEAMwidgets.size()-1));
}

void MainWindow::on_actionNew_JBEAM_triggered()
{
    SetRoRMode(false); //BeamNG/JBEAM or empty project
    NewJbeamTextWidget(tr(""));
    ShowStartPage(false);
}

//JBEAM tab changed
void MainWindow::JBEAMtabwidget_tabchanged(int current_tab)
{
    JBEAMtextbox = JBEAMwidgets.at(current_tab);
    QString title = JBEAMtextbox->FileName + " - " + EditorTitle;
    setWindowTitle(title);
}

//Close current jbeam
void MainWindow::on_actionClose_triggered()
{
    if(JBEAMwidgets.size() <= 1 || RoRMode)
    {
        //Last file: unload everything (nodes, beams, RoR elements) and back to the start page
        on_actionNew_triggered();
        ShowStartPage(true);
        return;
    }
    int id = JBEAMtabwidget->currentIndex();
    JBEAMwidgets.removeAt(id);
    JBEAMtabwidget->removeTab(id);
    //The loaded nodes belonged to the closed tab: don't write them into the next one
    *TexboxOutdated = 0;
    on_pushButton_3_clicked();
}

void MainWindow::nodeCountChanged(int count)
{
    StatusBar_nodecount->setText(tr("Nodes: ") + QString::number(count));
}
void MainWindow::beamCountChanged(int count)
{
    StatusBar_beamcount->setText(tr("Beams: ") + QString::number(count));
}

//Organize nodes button clicked
void MainWindow::on_toolButton_36_clicked()
{
    CurrentNodeBeam->JBEAM_temp.clear();
    CurrentNodeBeam->cutNodes();

    QStringList nodelines;

    //Cut nodes
    for(int i=0; i<JBEAMwidgets.size(); ++i)
    {
        QStringList temp = JBEAMwidgets.at(i)->JBEAM_CutNodeLines();
        for(int i2=0; i2<temp.size(); ++i2)
        {
            nodelines.append(temp.at(i2));
        }
    }
    CurrentNodeBeam->JBEAM_temp.clear();

    //Paste at textcursor position
    for(int i=0; i<nodelines.size(); ++i)
    {
        JBEAMtextbox->JBEAM_PasteNodeLine(nodelines.at(i));
    }
}

/* ---------------- Tab "Physics": test after the RoR physics ---------------- */

/* (Re)build the simulation from the vehicle as it would be saved now */
bool MainWindow::PhysicsBuild()
{
    if(!Physics) Physics = new RoRPhysicsSim;
    if(*TexboxOutdated) { JBEAM_UpdateAllNodes(); *TexboxOutdated = 0; }
    QString text, summary;
    const RoRPhysicsSim keep = *Physics;
    QHash<QString, QString> names;      //node names of the text -> editor names
    bool ok = CurrentNodeBeam->SaveRoRAs(QString(), summary, &text, &names);
    if(ok) ok = Physics->Build(CurrentNodeBeam, text, &names);
    else Physics->Error = summary;
    //settings and view switches stay
    Physics->Shown = keep.Shown;
    Physics->ShowTravel = keep.ShowTravel; Physics->ShowStress = keep.ShowStress; Physics->ShowLoad = keep.ShowLoad;
    Physics->ShowGhost = keep.ShowGhost; Physics->ShowForces = keep.ShowForces; Physics->ShowGraph = keep.ShowGraph;
    Physics->Gravity = keep.Gravity;
    Physics->GmMs = keep.GmMs; Physics->GmMc = keep.GmMc; Physics->GmVa = keep.GmVa; Physics->GmVs = keep.GmVs; Physics->GmT2 = keep.GmT2;
    Physics->LiftHeight = keep.LiftHeight; Physics->RopeK = keep.RopeK;
    Physics->HandMode = keep.HandMode;
    for(int p=0; p<RoRPhysicsSim::PartCount; p++)
    {
        Physics->PartState[p] = keep.PartState[p];
        for(int c=0; c<3; c++) Physics->PartColor[p][c] = keep.PartColor[p][c];
    }
    Physics->GroupState = keep.GroupState;
    Physics->GreyAlpha = keep.GreyAlpha;
    Physics->StressChassisOnly = keep.StressChassisOnly;
    Physics->GreyNoPick = keep.GreyNoPick;
    Physics->StressScale = keep.StressScale;
    if(ok) { Physics->Ground += Physics->Gap - keep.Gap; Physics->Gap = keep.Gap; }
    for(int i=0; i<2; i++) glWidgetViews[i]->Physics = Physics;
    PhysicsRun = 0;
    if(!ok)
    {
        Physics->Valid = false;
        Physics->Status = Physics->Error;
        ui->statusBar->showMessage(tr("Physics: %1").arg(Physics->Error));
    }
    else Physics->Status = tr("Ready - Start, Rest position or Lift");
    if(PhysicsRebuildParts) PhysicsRebuildParts();
    return ok;
}

void MainWindow::BuildPhysicsTabs()
{
    Physics = new RoRPhysicsSim;
    for(int i=0; i<2; i++) glWidgetViews[i]->Physics = Physics;
    PhysicsTimer = new QTimer(this);
    PhysicsTimer->setInterval(16);

    /* Top tab: tool bar in groups (like Section) */
    QHash<QString, QToolButton*> buttons;
    PhysicsTopPage = new QWidget;
    QHBoxLayout *row = new QHBoxLayout(PhysicsTopPage);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(6);
    auto tool = [&buttons](const QString &key, const QString &text, const QString &icon, const QString &tip, bool checkable) -> QToolButton*
    {
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setIcon(RoRCreateIcon(icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(checkable);
        b->setMinimumWidth(qMax(58, b->fontMetrics().horizontalAdvance(text) + 14));
        b->setToolTip(tip);
        buttons.insert(key, b);
        return b;
    };
    auto group = [row](const QString &title, const QList<QWidget*> &widgets)
    {
        QVBoxLayout *g = new QVBoxLayout;
        g->setSpacing(1);
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(3);
        for(QWidget *w : widgets) h->addWidget(w);
        g->addLayout(h);
        QLabel *l = new QLabel(title);
        l->setAlignment(Qt::AlignCenter);
        l->setStyleSheet("color: #666; border-top: 1px solid #d6d6d6;");
        g->addWidget(l);
        row->addLayout(g);
        QFrame *sep = new QFrame;
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        row->addWidget(sep);
    };
    group(tr("Simulation"), {
        tool("start", tr("Start"), "pstart", tr("Run the simulation in real time (or slow motion)"), false),
        tool("pause", tr("Pause"), "ppause", tr("Stop the simulation"), false),
        tool("step", tr("Step"), "pstep", tr("Run 10 ms"), false),
        tool("reset", tr("Reset"), "preset", tr("Back to the editor geometry"), false) });
    group(tr("Test"), {
        tool("rest", tr("Rest position"), "prest", tr("Put the vehicle on the ground and let it settle: sag of the shocks under its own weight"), false),
        tool("lift", tr("Lift"), "plift", tr("Lift the vehicle (whole or at the crane node) until its lowest point is at the height above ground (Environment)"), false),
        tool("drop", tr("Drop"), "pdrop", tr("Drop from the height above ground (Environment, lowest point); after Lift: let go"), false),
        tool("crane", tr("Crane at node"), "pcrane", tr("Choose the node the crane holds: click it in the 3D view"), false),
        tool("hand", tr("Hand"), "phand", tr("Grab a node of the vehicle with the mouse and pull it while the simulation runs"), true) });
    group(tr("Display"), {
        tool("travel", tr("Travel"), "ptravel", tr("Shock travel next to each shock (red line = bump stop)"), true),
        tool("stress", tr("Beam stress"), "pstress", tr("Beams coloured by force / break: blue tension, red compression"), true),
        tool("load", tr("Node load"), "pload", tr("Sum of the beam forces at each node"), true),
        tool("ghost", tr("Ghost"), "pghost", tr("Show the editor geometry dashed"), true),
        tool("forces", tr("Forces"), "pforces", tr("Ground reaction forces as arrows"), true) });
    group(tr("Tools"), {
        tool("graph", tr("Graph"), "pgraph", tr("Shock travel over time"), true),
        tool("apply", tr("Use rest position"), "papply", tr("Move the nodes of the vehicle to the simulated position (undo with Ctrl+Z)"), false),
        tool("report", tr("Report"), "preport", tr("Save the results as a text file"), false) });
    row->addStretch();
    const int at = ui->EditorTab->indexOf(RoRDisplayTab);
    ui->EditorTab->insertTab(at < 0 ? ui->EditorTab->count() : at, PhysicsTopPage, tr("Physics"));
    buttons["travel"]->setChecked(true);
    buttons["stress"]->setChecked(true);
    buttons["graph"]->setChecked(true);

    /* Left tab */
    QScrollArea *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    QWidget *page = new QWidget;
    scroll->setWidget(page);
    PhysicsLeftPage = scroll;
    QVBoxLayout *lv = new QVBoxLayout(page);
    lv->setContentsMargins(6, 6, 6, 6);
    auto head = [lv](const QString &t) { lv->addWidget(new QLabel("<b>" + t + "</b>")); };
    auto box = [](QLabel *l) { l->setTextFormat(Qt::RichText); l->setStyleSheet("background: #fff; border: 1px solid #ccc; padding: 4px;"); l->setWordWrap(true); return l; };

    head(tr("Components"));
    QLabel *partsNote = new QLabel(tr("<small>Greyed parts are still simulated, only drawn faint. \"Off\" only hides them.</small>"));
    partsNote->setWordWrap(true);
    lv->addWidget(partsNote);
    QFrame *partsBox = new QFrame;
    partsBox->setObjectName("physicsParts");
    partsBox->setStyleSheet("QFrame#physicsParts { background: #fff; border: 1px solid #ccc; }");
    QGridLayout *partsGrid = new QGridLayout(partsBox);
    partsGrid->setContentsMargins(4, 3, 4, 3);
    partsGrid->setHorizontalSpacing(6);
    partsGrid->setVerticalSpacing(1);
    lv->addWidget(partsBox);
    QHBoxLayout *ga = new QHBoxLayout;
    QSlider *greyAlpha = new QSlider(Qt::Horizontal);
    greyAlpha->setRange(5, 60);
    greyAlpha->setValue(20);
    QLabel *greyAlphaLabel = new QLabel("20 %");
    ga->addWidget(new QLabel(tr("Greyed: opacity"))); ga->addWidget(greyAlpha); ga->addWidget(greyAlphaLabel);
    lv->addLayout(ga);
    QCheckBox *stressChassis = new QCheckBox(tr("Stress colours only on the chassis (wheels in their own colour)"));
    stressChassis->setChecked(true);
    QCheckBox *greyNoPick = new QCheckBox(tr("Greyed parts cannot be clicked (hand, crane)"));
    greyNoPick->setChecked(true);
    lv->addWidget(stressChassis);
    lv->addWidget(greyNoPick);
    QHBoxLayout *pb = new QHBoxLayout;
    QPushButton *allNormal = new QPushButton(tr("All normal"));
    QPushButton *onlySel = new QPushButton(tr("Show selection only"));
    QPushButton *greySel = new QPushButton(tr("Grey out selection"));
    pb->addWidget(allNormal); pb->addWidget(onlySel); pb->addWidget(greySel); pb->addStretch();
    lv->addLayout(pb);
    QLabel *partsHint = new QLabel(tr("<small>In the 3D view: right click on a part - grey out / hide / show only this.</small>"));
    partsHint->setWordWrap(true);
    lv->addWidget(partsHint);

    head(tr("Mass (RoR rules)"));
    QLabel *massLabel = box(new QLabel);
    lv->addWidget(massLabel);

    head(tr("Environment"));
    QGridLayout *env = new QGridLayout;
    QLineEdit *gravity = new QLineEdit("-9.807");
    QComboBox *ground = new QComboBox;
    //ground models of RoR (skeleton/config/ground_models.cfg): ms, mc, va, vs, t2; terrain default gravel
    struct Gm { const char *name; float ms, mc, va, vs, t2; };
    const Gm gms[] = { {"gravel (RoR terrain default)", 0.85f, 0.6f, 3, 3, 0.006f}, {"concrete / asphalt", 1.2f, 0.75f, 3, 6, 0.01f},
                       {"rock", 0.95f, 0.7f, 3, 8, 0.007f}, {"grass", 0.8f, 0.55f, 3, 7, 0.005f}, {"sand", 0.7f, 0.55f, 3, 9, 0.0001f},
                       {"snow", 0.65f, 0.4f, 2, 6, 0.004f}, {"metal", 0.7f, 0.4f, 3, 3, 0.001f}, {"ice", 0.3f, 0.2f, 1, 3, 0.0001f} };
    for(const Gm &g : gms)
        ground->addItem(QString("%1 (%2 / %3)").arg(tr(g.name)).arg(g.ms).arg(g.mc), QVariantList() << g.ms << g.mc << g.va << g.vs << g.t2);
    //one height for Start, Reset, Lift and Drop (the start height did not reach a running simulation)
    QLineEdit *height = new QLineEdit("0.30");
    height->setToolTip(tr("Lowest point of the vehicle this high above the ground (0 - 20 m):\n"
                          "Start, Reset, Lift and Drop. While the simulation runs, Enter puts the vehicle\n"
                          "this high at once and lets it fall."));
    QLineEdit *quiet = new QLineEdit("5");
    env->addWidget(new QLabel(tr("Gravity")), 0, 0); env->addWidget(gravity, 0, 1); env->addWidget(new QLabel("m/s²"), 0, 2);
    env->addWidget(new QLabel(tr("Ground")), 1, 0); env->addWidget(ground, 1, 1, 1, 2);
    env->addWidget(new QLabel(tr("Height above ground")), 2, 0); env->addWidget(height, 2, 1); env->addWidget(new QLabel("m"), 2, 2);
    env->addWidget(new QLabel(tr("Time step (like RoR, 2000 Hz)")), 3, 0); env->addWidget(new QLabel("0.5 ms"), 3, 1);
    env->addWidget(new QLabel(tr("At rest below")), 4, 0); env->addWidget(quiet, 4, 1); env->addWidget(new QLabel("mm/s"), 4, 2);
    lv->addLayout(env);

    head(tr("Display"));
    QHBoxLayout *sc = new QHBoxLayout;
    QComboBox *stressScale = new QComboBox;
    stressScale->addItem(tr("Auto: the most loaded beam"), 0.0);
    for(int p : {100, 50, 25, 10, 5, 2, 1})
        stressScale->addItem(p == 100 ? tr("100 % of deform (like RoR)") : tr("%1 % of deform").arg(p), p/100.0);
    stressScale->setCurrentIndex(0);
    stressScale->setToolTip(tr("RoR colours a beam fully only near its deform limit, so at rest almost nothing shows. "
                               "A smaller value shows small loads clearly."));
    sc->addWidget(new QLabel(tr("Stress colour full at")));
    sc->addWidget(stressScale, 1);
    lv->addLayout(sc);

    head(tr("Shock travel"));
    QTreeWidget *shocks = new QTreeWidget;
    shocks->setHeaderLabels(QStringList() << tr("Shock") << tr("Sag") << tr("Travel") << tr("Status"));
    shocks->setRootIsDecorated(false);
    shocks->setMinimumHeight(110);
    shocks->setMaximumHeight(170);
    lv->addWidget(shocks);

    head(tr("Wheel and axle loads"));
    QLabel *loads = box(new QLabel);
    lv->addWidget(loads);

    head(tr("Lift"));
    QRadioButton *liftWhole = new QRadioButton(tr("Whole vehicle (all nodes held)"));
    QRadioButton *liftCrane = new QRadioButton(tr("Hang at one node (crane, like a RoR hook)"));
    liftCrane->setChecked(true);
    lv->addWidget(liftWhole);
    lv->addWidget(liftCrane);
    QGridLayout *lg = new QGridLayout;
    QLineEdit *craneNode = new QLineEdit;
    QPushButton *pick = new QPushButton(QString(QChar(0x25CE)) + " " + tr("pick"));
    QComboBox *rope = new QComboBox;
    rope->addItem(tr("soft (0.5 MN/m)"), 500000.0);
    rope->addItem(tr("hard (5 MN/m)"), 5000000.0);
    lg->addWidget(new QLabel(tr("Node")), 0, 0); lg->addWidget(craneNode, 0, 1); lg->addWidget(pick, 0, 2);
    lg->addWidget(new QLabel(tr("Rope")), 1, 0); lg->addWidget(rope, 1, 1, 1, 2);
    QLabel *liftHint = new QLabel(tr("<small>Up to the height above ground (Environment).</small>"));
    lg->addWidget(liftHint, 2, 0, 1, 3);
    lv->addLayout(lg);
    QHBoxLayout *lb = new QHBoxLayout;
    QPushButton *liftButton = new QPushButton(tr("Lift"));
    QPushButton *dropButton = new QPushButton(tr("Let go"));
    dropButton->setStyleSheet("color: #c0281e; font-weight: bold;");
    lb->addWidget(liftButton); lb->addWidget(dropButton); lb->addStretch();
    lv->addLayout(lb);

    head(tr("Playback"));
    QHBoxLayout *sp = new QHBoxLayout;
    QSlider *speed = new QSlider(Qt::Horizontal);
    speed->setRange(1, 100);
    speed->setValue(100);
    QLabel *speedLabel = new QLabel("1.00x");
    sp->addWidget(new QLabel(tr("Slow motion"))); sp->addWidget(speed); sp->addWidget(speedLabel);
    lv->addLayout(sp);
    QCheckBox *stopBump = new QCheckBox(tr("Stop at a bump stop hit or a broken beam"));
    lv->addWidget(stopBump);

    head(tr("Result (since start / last drop)"));
    QLabel *impact = box(new QLabel);
    lv->addWidget(impact);
    impact->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    impact->setToolTip(tr("Click a shock or the beam: it lights up in the 3D view (click again: off)"));
    QObject::connect(impact, &QLabel::linkActivated, this, [this](const QString &link)
    {
        if(!Physics || !link.startsWith("beam:")) return;
        const int b = link.mid(5).toInt();
        Physics->HighlightBeam = (b == Physics->HighlightBeam) ? -1 : b;
        if(PhysicsUpdateUI) PhysicsUpdateUI();
        RefreshGLViews();
    });
    QHBoxLayout *ib = new QHBoxLayout;
    QPushButton *selDeformed = new QPushButton(tr("Select deformed beams"));
    QPushButton *selBump = new QPushButton(tr("Select shock at bump stop"));
    ib->addWidget(selDeformed); ib->addWidget(selBump); ib->addStretch();
    lv->addLayout(ib);
    QLabel *note = new QLabel(tr("<small>Rules of RoR: node masses like ActorSpawner (dry mass over the beam lengths, "
                                 "load nodes, minimass, wheel mass on the wheel nodes), beams with spring, damp, deform, break, "
                                 "shocks/shocks2/shocks3, the wheel rings with the tyre beams, flat ground with friction. "
                                 "Engine, brakes, aerodynamics and collisions between parts are not simulated. "
                                 "The simulation works on a copy; the vehicle changes only with \"Use rest position\".</small>"));
    note->setWordWrap(true);
    lv->addWidget(note);
    lv->addStretch();
    LeftStackWidget->addWidget(PhysicsLeftPage);   //no tab of its own: shown while the Physics tab on top is open

    /* Settings into the simulation */
    auto applySettings = [this, gravity, ground, height, rope]()
    {
        if(!Physics) return;
        Physics->Gravity = qBound(-50.0f, gravity->text().toFloat(), 0.0f);
        const QVariantList gm = ground->currentData().toList();   //ms, mc, va, vs, t2 of ground_models.cfg
        if(gm.size() == 5)
        {
            Physics->GmMs = gm.at(0).toFloat(); Physics->GmMc = gm.at(1).toFloat(); Physics->GmVa = gm.at(2).toFloat();
            Physics->GmVs = gm.at(3).toFloat(); Physics->GmT2 = gm.at(4).toFloat();
        }
        Physics->LiftHeight = qBound(0.0f, height->text().toFloat(), 20.0f);
        Physics->RopeK = float(rope->currentData().toDouble());
    };
    auto ensure = [this, applySettings, height]() -> bool
    {
        Physics->Gap = qBound(0.0f, height->text().toFloat(), 20.0f);
        if(!Physics->Valid && !PhysicsBuild()) return false;
        applySettings();
        return true;
    };
    auto quietSpeed = [quiet]() { return qMax(0.0001f, quiet->text().toFloat()*0.001f); };   //stiff beams always hum a little

    /* Results into the left tab */
    PhysicsUpdateUI = [this, massLabel, shocks, loads, impact, speed]()
    {
        RoRPhysicsSim *s = Physics;
        if(!s || !s->Valid)
        {
            massLabel->setText(s ? s->Error : QString());
            shocks->clear(); loads->clear(); impact->clear();
            return;
        }
        const QVector3D com = s->CenterOfMass();
        QString m = "<table>";
        auto rowKg = [&m](const QString &a, const QString &b) { m += "<tr><td>" + a + "</td><td align=right><b>" + b + "</b></td></tr>"; };
        rowKg(tr("Dry mass (globals, over the beams)"), QString("%1 kg").arg(s->DryMass, 0, 'f', 0));
        rowKg(tr("Cargo (load nodes \"l\")"), QString("%1 kg").arg(s->CargoMass, 0, 'f', 0));
        rowKg(tr("Wheels (%1)").arg(s->Wheels), QString("%1 kg").arg(s->WheelMass, 0, 'f', 0));
        rowKg(tr("minimass per node"), QString("%1 kg").arg(s->MinMassGlobal, 0, 'f', 0));
        rowKg(tr("Total (incl. minimass)"), QString("%1 kg").arg(s->TotalMass, 0, 'f', 0));
        rowKg(tr("Centre of mass X / Y / Z"), QString("%1 / %2 / %3 m").arg(com.x(), 0, 'f', 2).arg(com.y(), 0, 'f', 2).arg(com.z(), 0, 'f', 2));
        rowKg(tr("Nodes / beams / shocks"), QString("%1 / %2 / %3").arg(s->N.size()).arg(s->B.size()).arg(s->S.size()));
        m += "</table>";
        if(!s->Notes.isEmpty()) m += "<br><small>" + s->Notes.join("<br>") + "</small>";
        massLabel->setText(m);

        //shocks
        if(shocks->topLevelItemCount() != s->S.size())
        {
            shocks->clear();
            for(const PhysShock &sh : s->S) shocks->addTopLevelItem(new QTreeWidgetItem(QStringList() << sh.Name));
        }
        for(int i=0; i<s->S.size(); i++)
        {
            const PhysShock &sh = s->S.at(i);
            const PhysBeam &b = s->B.at(sh.Beam);
            const float len = (s->N.at(b.A).P - s->N.at(b.B).P).length();
            QTreeWidgetItem *it = shocks->topLevelItem(i);
            it->setText(1, QString("%1 cm").arg((b.L0 - len)*100.0f, 0, 'f', 1));
            it->setText(2, QString("%1 %").arg(qRound(sh.Ratio*100.0f)));
            QString st = tr("ok");
            QColor bg(Qt::transparent);
            if(sh.Ratio >= 0.999f) { st = tr("at bump stop"); bg = QColor("#fde3e1"); }
            else if(sh.Ratio > 0.9f) { st = tr("near bump stop"); bg = QColor("#fff6d6"); }
            else if(sh.Ratio < 0.0f) st = tr("extended");
            it->setText(3, st);
            for(int c=0; c<4; c++) it->setBackground(c, bg);
        }
        for(int c=0; c<4; c++) shocks->resizeColumnToContents(c);

        //wheel and axle loads: wheels grouped by their position along the vehicle
        const QVector<RoRWheel> &wheels = CurrentNodeBeam->RoRExtra.Wheels;
        const QVector<float> wl = s->WheelLoads(wheels.size());
        QVector<float> pos(wheels.size(), 0.0f);
        QVector<int> cnt(wheels.size(), 0);
        for(const PhysNode &n : s->N) if(n.Wheel >= 0 && n.Wheel < wheels.size()) { pos[n.Wheel] += QVector3D::dotProduct(n.P0, s->Long); cnt[n.Wheel]++; }
        QVector<QPair<float, QVector<int>>> axles;
        for(int w=0; w<wheels.size(); w++)
        {
            if(!cnt.at(w)) continue;
            const float p = pos.at(w)/cnt.at(w);
            bool added = false;
            for(auto &a : axles) if(qAbs(a.first - p) < 0.3f) { a.second.append(w); added = true; break; }
            if(!added) axles.append(qMakePair(p, QVector<int>() << w));
        }
        std::sort(axles.begin(), axles.end(), [](const QPair<float, QVector<int>> &a, const QPair<float, QVector<int>> &b) { return a.first > b.first; });
        float total = 0.0f;
        for(float l : wl) total += l;
        QString t = "<table>";
        for(int a=0; a<axles.size(); a++)
        {
            float sum = 0.0f;
            QStringList each;
            for(int w : axles.at(a).second) { sum += wl.at(w); each << QString("%1: %2").arg(w + 1).arg(wl.at(w), 0, 'f', 0); }
            t += QString("<tr><td>%1 (%2)</td><td align=right><b>%3 kg - %4 %</b></td></tr>")
                     .arg(tr("Axle %1").arg(a + 1)).arg(tr("wheels ") + each.join(", "))
                     .arg(sum, 0, 'f', 0).arg(total > 0.0f ? qRound(sum*100.0f/total) : 0);
        }
        float c0 = 0.0f, c1 = 0.0f;
        s->Clearance(c0, c1);
        t += QString("<tr><td>%1</td><td align=right><b>%2 m</b> (%3 %4 m)</td></tr>").arg(tr("Ground clearance")).arg(c1, 0, 'f', 2).arg(tr("editor")).arg(c0, 0, 'f', 2);
        t += "</table>";
        if(axles.isEmpty()) t = tr("No wheels") + "<br>" + t;
        loads->setText(t);

        //result since the start or the last drop
        QString r = "<table>";
        auto rowR = [&r](const QString &a, const QString &b) { r += "<tr><td>" + a + "</td><td align=right><b>" + b + "</b></td></tr>"; };
        //clickable: the shock/beam glows in the 3D view
        auto rowL = [&r, s](int beam, const QString &a, const QString &b)
        {
            const bool on = beam >= 0 && beam == s->HighlightBeam;
            r += QString("<tr%1><td><a href='beam:%2' style='color:%3; text-decoration:none'>%4</a></td><td align=right><b>%5</b></td></tr>")
                     .arg(on ? " bgcolor='#ffe7a8'" : "").arg(beam).arg(on ? "#a04800" : "#1d1d1d").arg(a, b);
        };
        int bumps = 0;
        for(const PhysShock &sh : s->S)
        {
            bumps += sh.Bumps;
            rowL(sh.Beam, tr("Max. travel %1").arg(sh.Name), QString("%1 %").arg(qRound(sh.MaxRatio*100.0f)));
        }
        rowR(tr("Bump stop hits"), QString::number(bumps));
        QString beam = "-";
        if(s->MaxStressBeam >= 0) beam = QString("%1 % break - %2-%3").arg(qRound(s->MaxStress*100.0f))
                                          .arg(s->N.at(s->B.at(s->MaxStressBeam).A).Name, s->N.at(s->B.at(s->MaxStressBeam).B).Name);
        if(s->MaxStressBeam >= 0) rowL(s->MaxStressBeam, tr("Highest beam stress"), beam);
        else rowR(tr("Highest beam stress"), beam);
        rowR(tr("Deformed for good (deform)"), QString::number(s->DeformedCount));
        rowR(tr("Broken"), QString::number(s->BrokenCount));
        const double from = s->ReleaseTime >= 0.0 ? s->ReleaseTime : 0.0;
        rowR(tr("At rest after"), s->SettledAt >= 0.0 ? QString("%1 s").arg(s->SettledAt - from, 0, 'f', 2) : tr("not yet"));
        r += "</table>";
        impact->setText(r);
        Q_UNUSED(speed);
    };

    auto status = [this, speed]()
    {
        if(!Physics || !Physics->Valid) return;
        RoRPhysicsSim *s = Physics;
        QString lift;
        if(s->LiftMode == 1) lift = tr(" - vehicle held, lowest point %1 m above the ground").arg(s->LowestAboveGround(), 0, 'f', 2);
        else if(s->LiftMode == 2) lift = tr(" - crane at %1, lowest point %2 m above the ground").arg(s->N.at(s->CraneNode).Name).arg(s->LowestAboveGround(), 0, 'f', 2);
        if(s->Unstable) s->Status = tr("Simulation unstable (too stiff or too light nodes for the time step) - press Reset");
        else if(PhysicsRun == 2) s->Status = tr("Settling ... t = %1 s - mean speed %2 mm/s").arg(s->Time, 0, 'f', 2).arg(s->RestSpeed()*1000.0f, 0, 'f', 1);
        else if(PhysicsRun == 1) s->Status = tr("Running - %1x - t = %2 s").arg(speed->value()/100.0, 0, 'f', 2).arg(s->Time, 0, 'f', 2) + lift;
        else if(s->SettledAt >= 0.0 && s->ReleaseTime < 0.0 && !s->LiftMode)
            s->Status = tr("Rest position after %1 s simulated time - %2 steps").arg(s->SettledAt, 0, 'f', 2).arg(qRound(s->Time/s->Dt))
                        + (s->ShowGhost ? tr(" - dashed = editor geometry") : QString());
        else s->Status = tr("Paused - t = %1 s").arg(s->Time, 0, 'f', 2) + lift;
        if(s->HandMode) s->Status += tr(" - hand: drag a node");
    };
    auto refresh = [this, status]()
    {
        status();
        if(PhysicsUpdateUI) PhysicsUpdateUI();
        RefreshGLViews();
    };

    /* Timer: real time (slow motion) or as fast as possible until at rest */
    QObject::connect(PhysicsTimer, &QTimer::timeout, this, [this, speed, stopBump, quietSpeed, refresh]()
    {
        RoRPhysicsSim *s = Physics;
        if(!s || !s->Valid || PhysicsRun == 0) { PhysicsTimer->stop(); return; }
        QElapsedTimer et;
        et.start();
        auto bumps = [s]() { int b = s->BrokenCount; for(const PhysShock &sh : s->S) b += sh.Bumps; return b; };
        const int before = bumps();
        if(PhysicsRun == 1)
        {
            const int steps = qMax(1, qRound(0.016f/s->Dt*speed->value()/100.0f));
            for(int i=0; i<steps; i+=10)
            {
                s->Run(qMin(10, steps - i), quietSpeed());
                if(stopBump->isChecked() && bumps() > before) { PhysicsRun = 0; break; }
                if(et.elapsed() > 40) break;                 //slow computer: rather slower than frozen
            }
        }
        else
        {
            while(et.elapsed() < 30)
            {
                if(s->Run(200, quietSpeed())) { PhysicsRun = 0; break; }
                if(s->Time > 30.0) { PhysicsRun = 0; ui->statusBar->showMessage(tr("Physics: not at rest after 30 s (vibrating?)")); break; }
            }
        }
        static int tick = 0;
        if(s->Unstable) PhysicsRun = 0;
        if(PhysicsRun == 0 || ++tick % 6 == 0) refresh();
        else { RefreshGLViews(); }
        if(PhysicsRun == 0) { PhysicsTimer->stop(); refresh(); }
    });
    auto run = [this](int mode) { PhysicsRun = mode; if(mode) PhysicsTimer->start(); };

    /* Tool bar */
    QObject::connect(buttons["start"], &QToolButton::clicked, this, [ensure, run]() { if(ensure()) run(1); });
    QObject::connect(buttons["pause"], &QToolButton::clicked, this, [this, refresh]() { PhysicsRun = 0; refresh(); });
    QObject::connect(buttons["step"], &QToolButton::clicked, this, [this, ensure, quietSpeed, refresh]()
    {
        if(!ensure()) return;
        PhysicsRun = 0;
        Physics->Run(20, quietSpeed());
        refresh();
    });
    QObject::connect(buttons["reset"], &QToolButton::clicked, this, [this, applySettings, height, refresh]()
    {
        Physics->Gap = qBound(0.0f, height->text().toFloat(), 20.0f);
        PhysicsBuild();
        applySettings();
        refresh();
    });
    QObject::connect(buttons["rest"], &QToolButton::clicked, this, [this, applySettings, run, refresh]()
    {
        //rest position: set down just above the ground (not from the start height) and let it settle
        Physics->Gap = 0.02f;
        if(!PhysicsBuild()) { refresh(); return; }
        applySettings();
        run(2);
        refresh();
    });
    auto lift = [this, ensure, run, liftWhole, craneNode, refresh]()
    {
        if(!ensure()) return;
        int crane = -1;
        if(!liftWhole->isChecked())
        {
            for(int i=0; i<Physics->N.size(); i++) if(Physics->N.at(i).Name == craneNode->text().trimmed()) { crane = i; break; }
            if(crane < 0)
            {
                //no crane node yet: pick it, the lift starts after the click
                PhysicsLiftAfterPick = true;
                Physics->PickNode = true;
                SetViewsOverlay(tr("Crane: click the node the vehicle hangs at - then it is lifted"));
                ui->statusBar->showMessage(tr("Physics: click the crane node in the 3D view"));
                return;
            }
        }
        Physics->Lift(liftWhole->isChecked() ? 1 : 2, crane);
        run(1);
        refresh();
    };
    auto drop = [this, ensure, run, refresh]()
    {
        if(!ensure()) return;
        if(Physics->LiftMode) Physics->Release();
        else Physics->DropFromHeight();          //not lifted: drop from the height at once
        run(1);
        refresh();
    };
    QObject::connect(buttons["lift"], &QToolButton::clicked, this, lift);
    QObject::connect(liftButton, &QPushButton::clicked, this, lift);
    QObject::connect(buttons["drop"], &QToolButton::clicked, this, drop);
    QObject::connect(dropButton, &QPushButton::clicked, this, drop);
    auto startPick = [this, ensure, liftCrane]()
    {
        if(!ensure()) return;
        liftCrane->setChecked(true);
        Physics->PickNode = true;
        SetViewsOverlay(tr("Crane: click the node the vehicle hangs at"));
    };
    QObject::connect(buttons["crane"], &QToolButton::clicked, this, startPick);
    QObject::connect(pick, &QPushButton::clicked, this, startPick);
    //crane node: clicked on the simulated vehicle (its nodes, also the wheel nodes)
    for(int v=0; v<2; v++)
        QObject::connect(glWidgetViews[v], &GLWidget::PhysicsNodePicked, this, [this, craneNode, lift](int index)
        {
            SetViewsOverlay(QString());
            if(index >= 0 && index < Physics->N.size()) craneNode->setText(Physics->N.at(index).Name);
            const bool go = PhysicsLiftAfterPick;
            PhysicsLiftAfterPick = false;
            if(go) lift();
            else RefreshGLViews();
        });
    QObject::connect(buttons["hand"], &QToolButton::toggled, this, [this, ensure, refresh](bool on)
    {
        if(on && !ensure()) return;
        Physics->HandMode = on;
        Physics->GrabNode = -1;
        if(on) ui->statusBar->showMessage(tr("Physics: hand - drag a node of the vehicle in the 3D view (the simulation runs)"));
        refresh();
    });
    for(int v=0; v<2; v++)
        QObject::connect(glWidgetViews[v], &GLWidget::PhysicsGrabbed, this, [this, run]() { if(PhysicsRun != 1) run(1); });
    auto view = [this, refresh](QToolButton *b, bool RoRPhysicsSim::*flag)
    {
        QObject::connect(b, &QToolButton::toggled, this, [this, flag, refresh](bool on) { Physics->*flag = on; refresh(); });
        Physics->*flag = b->isChecked();
    };
    view(buttons["travel"], &RoRPhysicsSim::ShowTravel);
    view(buttons["stress"], &RoRPhysicsSim::ShowStress);
    view(buttons["load"], &RoRPhysicsSim::ShowLoad);
    view(buttons["ghost"], &RoRPhysicsSim::ShowGhost);
    view(buttons["forces"], &RoRPhysicsSim::ShowForces);
    view(buttons["graph"], &RoRPhysicsSim::ShowGraph);

    QObject::connect(buttons["apply"], &QToolButton::clicked, this, [this, refresh]()
    {
        RoRPhysicsSim *s = Physics;
        if(!s || !s->Valid) return;
        if(QMessageBox::question(this, tr("Use rest position"),
               tr("Move the nodes of the vehicle to the simulated position?\n(The tyres stay at the height of the editor; Ctrl+Z undoes it.)")) != QMessageBox::Yes) return;
        NodeBeam *nb = CurrentNodeBeam;
        int moved = 0;
        for(const PhysNode &n : s->N)
        {
            if(n.Editor < 0 || n.Editor >= nb->Nodes.size()) continue;
            const QVector3D p = n.P + s->Up*s->Gap;
            Node &e = nb->Nodes[n.Editor];
            e.locX = p.x(); e.locY = p.y(); e.locZ = p.z();
            moved++;
        }
        nb->TextBoxoutdated = 1;
        nb->Editing3D_CalculateSelectionCenter();
        UndoCheckpoint();
        PhysicsBuild();
        ui->statusBar->showMessage(tr("Physics: %1 nodes moved to the rest position").arg(moved));
        refresh();
    });
    QObject::connect(buttons["report"], &QToolButton::clicked, this, [this, massLabel, shocks, loads, impact]()
    {
        if(!Physics || !Physics->Valid) return;
        const QString file = QFileDialog::getSaveFileName(this, tr("Save physics report"), QString(), tr("Text (*.txt)"));
        if(file.isEmpty()) return;
        QFile f(file);
        if(!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
        QTextStream out(&f);
        auto plain = [](const QString &html) { QTextDocument d; d.setHtml(QString(html).replace("</tr>", "</tr>\n").replace("</td>", "</td>\t")); return d.toPlainText(); };
        out << "NodeBeam Editor - physics test (RoR rules)\n" << CurrentNodeBeam->RoRExtra.Info.SourceFile << "\n\n";
        out << "Mass\n" << plain(massLabel->text()) << "\n\nShock travel\n";
        for(int i=0; i<shocks->topLevelItemCount(); i++)
        {
            QTreeWidgetItem *it = shocks->topLevelItem(i);
            out << it->text(0) << "\t" << it->text(1) << "\t" << it->text(2) << "\t" << it->text(3) << "\n";
        }
        out << "\nWheel and axle loads\n" << plain(loads->text()) << "\n\nResult\n" << plain(impact->text()) << "\n";
        ui->statusBar->showMessage(tr("Physics report saved: %1").arg(file));
    });
    QObject::connect(selDeformed, &QPushButton::clicked, this, [this]()
    {
        if(!Physics || !Physics->Valid) return;
        NodeBeam *nb = CurrentNodeBeam;
        nb->SelectedBeams.clear();
        for(const PhysBeam &b : Physics->B) if(b.Deformed && b.Editor >= 0) nb->SelectedBeams.append(b.Editor);
        ui->statusBar->showMessage(tr("Physics: %1 deformed beams selected").arg(nb->SelectedBeams.size()));
        RefreshGLViews();
    });
    QObject::connect(selBump, &QPushButton::clicked, this, [this]()
    {
        if(!Physics || !Physics->Valid) return;
        QStringList names;
        for(const PhysShock &sh : Physics->S)
            if(sh.MaxRatio >= 0.999f) { const PhysBeam &b = Physics->B.at(sh.Beam); names << Physics->N.at(b.A).Name << Physics->N.at(b.B).Name; }
        if(names.isEmpty()) { ui->statusBar->showMessage(tr("Physics: no shock hit its bump stop")); return; }
        SelectRoRNodes(names);
        RefreshGLViews();
    });
    QObject::connect(stressScale, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, stressScale, refresh]()
    {
        Physics->StressScale = float(stressScale->currentData().toDouble());
        refresh();
    });
    QObject::connect(speed, &QSlider::valueChanged, this, [speedLabel](int v) { speedLabel->setText(QString("%1x").arg(v/100.0, 0, 'f', 2)); });
    QObject::connect(gravity, &QLineEdit::editingFinished, this, applySettings);
    //new height while the simulation exists: put the vehicle there at once (it falls if it runs)
    QObject::connect(height, &QLineEdit::editingFinished, this, [this, applySettings, height, refresh]()
    {
        applySettings();
        if(!Physics || !Physics->Valid) return;
        Physics->Gap = qBound(0.0f, height->text().toFloat(), 20.0f);
        if(Physics->LiftMode) { refresh(); return; }   //lifted: it goes to the new height on the rope
        Physics->DropFromHeight();
        refresh();
    });
    QObject::connect(ground, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applySettings);
    QObject::connect(rope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applySettings);

    /* Components: one row per part and per node group */
    PhysicsRebuildParts = [this, partsBox, partsGrid, refresh]()
    {
        while(QLayoutItem *it = partsGrid->takeAt(0)) { if(it->widget()) it->widget()->deleteLater(); delete it; }
        RoRPhysicsSim *s = Physics;
        if(!s || !s->Valid) return;
        int row = 0;
        std::function<void(const QString&)> header;
        header = [&row, partsGrid](const QString &t)
        {
            QLabel *l = new QLabel("<small>" + t + "</small>");
            l->setStyleSheet("color: #666;");
            partsGrid->addWidget(l, row++, 0, 1, 5);
        };
        //get / set the state of one row
        /* (explicit std::function: MSVC refuses an auto lambda here) */
        std::function<void(const QString&, int, float*, std::function<int()>, std::function<void(int)>)> addPartRow;
        addPartRow = [this, &row, partsGrid, refresh](const QString &name, int count, float *color, std::function<int()> get, std::function<void(int)> set)
        {
            const int st = get();
            QToolButton *eye = new QToolButton;
            eye->setIcon(RoRCreateIcon("peye"));
            eye->setAutoRaise(true);
            eye->setToolTip(tr("Show / hide"));
            QLabel *label = new QLabel(name);
            if(st) label->setStyleSheet("color: #999;");
            QLabel *num = new QLabel(QString::number(count));
            num->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            num->setStyleSheet("color: #777;");
            partsGrid->addWidget(eye, row, 0);
            partsGrid->addWidget(label, row, 1);
            partsGrid->addWidget(num, row, 2);
            if(color)
            {
                QPushButton *c = new QPushButton;
                c->setFixedSize(22, 14);
                c->setStyleSheet(QString("background: rgb(%1,%2,%3); border: 1px solid #888;").arg(int(color[0]*255)).arg(int(color[1]*255)).arg(int(color[2]*255)));
                c->setToolTip(tr("Colour"));
                QObject::connect(c, &QPushButton::clicked, this, [this, c, color, name, refresh]()
                {
                    const QColor q = ColorWheelDialog::getColor(QColor::fromRgbF(color[0], color[1], color[2]), this, tr("Colour: %1").arg(name), false);
                    if(!q.isValid()) return;
                    color[0] = float(q.redF()); color[1] = float(q.greenF()); color[2] = float(q.blueF());
                    c->setStyleSheet(QString("background: %1; border: 1px solid #888;").arg(q.name()));
                    refresh();
                });
                partsGrid->addWidget(c, row, 3);
            }
            QWidget *seg = new QWidget;
            QHBoxLayout *sh = new QHBoxLayout(seg);
            sh->setContentsMargins(0, 0, 0, 0);
            sh->setSpacing(0);
            QButtonGroup *bg = new QButtonGroup(seg);
            const QStringList texts = QStringList() << tr("Normal") << tr("Grey") << tr("Off");
            for(int k=0; k<3; k++)
            {
                QToolButton *b = new QToolButton;
                b->setText(texts.at(k));
                b->setCheckable(true);
                b->setChecked(k == st);
                b->setStyleSheet("QToolButton { padding: 0 5px; border: 1px solid #b9b9b9; background: #fff; } QToolButton:checked { background: #2f7fc1; color: #fff; font-weight: bold; }");
                bg->addButton(b, k);
                sh->addWidget(b);
            }
            partsGrid->addWidget(seg, row, 4);
            QObject::connect(bg, &QButtonGroup::idClicked, this, [set, label, refresh](int k)
            {
                set(k);
                label->setStyleSheet(k ? "color: #999;" : "");
                refresh();
            });
            QObject::connect(eye, &QToolButton::clicked, this, [get, set, bg, label, refresh]()
            {
                const int k = get() == 2 ? 0 : 2;
                set(k);
                bg->button(k)->setChecked(true);
                label->setStyleSheet(k ? "color: #999;" : "");
                refresh();
            });
            row++;
        };
        QVector<int> partCount(RoRPhysicsSim::PartCount, 0);
        for(const PhysBeam &b : s->B) if(!b.Virtual) partCount[b.Part]++;
        const QStringList partNames = QStringList() << tr("Chassis (beams)") << tr("Wheels: tyres") << tr("Wheels: spokes / rim")
                                                    << tr("Shocks") << tr("Hydros / commands") << tr("Ropes / support");
        for(int p=0; p<RoRPhysicsSim::PartCount; p++)
        {
            if(!partCount.at(p)) continue;
            std::function<int()> get = [this, p]() { return Physics->PartState[p]; };
            std::function<void(int)> set = [this, p](int k) { Physics->PartState[p] = k; };
            addPartRow(partNames.at(p), partCount.at(p), s->PartColor[p], get, set);
        }
        QHash<int, int> groupCount;
        for(const PhysNode &n : s->N) if(n.Group >= 0) groupCount[n.Group]++;
        const QVector<NodeGroup> &groups = CurrentNodeBeam->NodeGroups;
        if(groupCount.size() > 1)
        {
            header(tr("Node groups of the file"));
            for(int g=0; g<groups.size(); g++)
            {
                if(!groupCount.value(g)) continue;
                const QString name = groups.at(g).NodeGroupName.isEmpty() ? tr("group %1").arg(g) : groups.at(g).NodeGroupName;
                std::function<int()> get = [this, g]() { return Physics->GroupState.value(g, 0); };
                std::function<void(int)> set = [this, g](int k) { Physics->GroupState[g] = k; };
                addPartRow(name, groupCount.value(g), nullptr, get, set);
            }
        }
        partsBox->setVisible(row > 0);
    };
    QObject::connect(greyAlpha, &QSlider::valueChanged, this, [this, greyAlphaLabel, refresh](int v)
    {
        greyAlphaLabel->setText(QString("%1 %").arg(v));
        Physics->GreyAlpha = v/100.0f;
        refresh();
    });
    QObject::connect(stressChassis, &QCheckBox::toggled, this, [this, refresh](bool on) { Physics->StressChassisOnly = on; refresh(); });
    QObject::connect(greyNoPick, &QCheckBox::toggled, this, [this](bool on) { Physics->GreyNoPick = on; });
    QObject::connect(allNormal, &QPushButton::clicked, this, [this, refresh]()
    {
        Physics->ResetDisplay();
        if(PhysicsRebuildParts) PhysicsRebuildParts();
        refresh();
    });
    auto selectionNodes = [this]() -> QSet<int>
    {
        QSet<int> sel;
        for(int id : CurrentNodeBeam->SelectedNodes) sel.insert(id);
        if(sel.isEmpty()) ui->statusBar->showMessage(tr("Physics: select nodes first (Nodes tab or 3D view)"));
        return sel;
    };
    QObject::connect(onlySel, &QPushButton::clicked, this, [this, selectionNodes, refresh]()
    {
        const QSet<int> sel = selectionNodes();
        if(sel.isEmpty() || !Physics->Valid) return;
        for(PhysNode &n : Physics->N) n.State = sel.contains(n.Editor) ? 0 : 2;
        refresh();
    });
    QObject::connect(greySel, &QPushButton::clicked, this, [this, selectionNodes, refresh]()
    {
        const QSet<int> sel = selectionNodes();
        if(sel.isEmpty() || !Physics->Valid) return;
        for(PhysNode &n : Physics->N) if(sel.contains(n.Editor)) n.State = qMax(n.State, 1);
        refresh();
    });

    /* Right click in the 3D view: the part under the mouse (wheel, node group or chassis) */
    for(int v=0; v<2; v++)
        QObject::connect(glWidgetViews[v], &GLWidget::PhysicsContextMenu, this, [this, refresh](int index, QPoint global)
        {
            RoRPhysicsSim *s = Physics;
            if(!s || !s->Valid) return;
            QMenu menu(this);
            if(index >= 0)
            {
                const PhysNode &n = s->N.at(index);
                QString unit;
                std::function<bool(const PhysNode&)> member;
                int group = -1;
                if(n.Tyre) { const int w = n.Wheel; unit = tr("Wheel %1").arg(w + 1); member = [w](const PhysNode &m) { return m.Wheel == w; }; }
                else if(n.Group >= 0 && n.Group < CurrentNodeBeam->NodeGroups.size() && CurrentNodeBeam->NodeGroups.size() > 1)
                {
                    group = n.Group;
                    unit = CurrentNodeBeam->NodeGroups.at(group).NodeGroupName;
                    member = [group](const PhysNode &m) { return m.Group == group; };
                }
                else { unit = tr("Chassis"); member = [](const PhysNode &m) { return !m.Tyre; }; }
                QAction *title = menu.addAction(tr("%1 - node %2").arg(unit, n.Name));
                title->setEnabled(false);
                menu.addSeparator();
                auto apply = [this, s, member, group](int k)
                {
                    if(group >= 0) s->GroupState[group] = k;
                    else for(PhysNode &m : s->N) if(member(m)) m.State = k;
                    if(PhysicsRebuildParts) PhysicsRebuildParts();
                };
                QObject::connect(menu.addAction(tr("Grey out")), &QAction::triggered, this, [apply, refresh]() { apply(1); refresh(); });
                QObject::connect(menu.addAction(tr("Hide")), &QAction::triggered, this, [apply, refresh]() { apply(2); refresh(); });
                QObject::connect(menu.addAction(tr("Show only this")), &QAction::triggered, this, [this, s, member, refresh]()
                {
                    s->ResetDisplay();
                    for(PhysNode &m : s->N) m.State = member(m) ? 0 : 2;
                    if(PhysicsRebuildParts) PhysicsRebuildParts();
                    refresh();
                });
                menu.addSeparator();
            }
            QObject::connect(menu.addAction(tr("All normal")), &QAction::triggered, this, [this, s, refresh]()
            {
                s->ResetDisplay();
                if(PhysicsRebuildParts) PhysicsRebuildParts();
                refresh();
            });
            menu.exec(global);
        });

    /* Tab open: show the simulated vehicle; tab left: pause, editor geometry again */
    QObject::connect(ui->EditorTab, &QTabWidget::currentChanged, this, [this, refresh](int)
    {
        const bool on = ui->EditorTab->currentWidget() == PhysicsTopPage;
        if(on == Physics->Shown) return;
        Physics->Shown = on;
        if(on)
        {
            LeftStackWidget->setCurrentWidget(PhysicsLeftPage);
            //the vehicle may have changed since the last visit
            PhysicsBuild();
            refresh();
        }
        else
        {
            PhysicsRun = 0;
            if(LeftStackWidget->currentWidget() == PhysicsLeftPage) LeftStackWidget->setCurrentWidget(ui->tabWidget);
            Physics->PickNode = false;
            Physics->GrabNode = -1;
            RefreshGLViews();
        }
    });
}

/* ===== 3D view: rotation centre and construction planes (like Creo) ===== */

static QIcon ViewBarIcon(const QString &kind)
{
    QPixmap pm(40, 40);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    auto pen = [&p](const QColor &c, double w) { QPen q(c, w); q.setCapStyle(Qt::RoundCap); q.setJoinStyle(Qt::RoundJoin); p.setPen(q); };
    if(kind == "origin")
    {
        pen(QColor(210, 50, 50), 3); p.drawLine(20, 22, 36, 22);
        pen(QColor(40, 160, 40), 3); p.drawLine(20, 22, 8, 32);
        pen(QColor(50, 90, 230), 3); p.drawLine(20, 22, 20, 5);
        p.setBrush(QColor(40, 40, 40)); pen(QColor(40, 40, 40), 1); p.drawEllipse(QPointF(20, 22), 3.5, 3.5);
    }
    else if(kind == "mouse")
    {
        p.setBrush(Qt::white); pen(QColor(40, 40, 40), 2);
        QPolygonF arrow; arrow << QPointF(8, 5) << QPointF(26, 19) << QPointF(18, 21) << QPointF(23, 31) << QPointF(19, 33) << QPointF(14, 23) << QPointF(8, 29);
        p.drawPolygon(arrow);
        p.setBrush(Qt::NoBrush); pen(QColor(47, 127, 193), 2.5); p.drawEllipse(QPointF(30, 30), 6, 6);
    }
    else if(kind == "views")
    {
        //eye over a small cube: choose the direction of view
        p.setBrush(QColor(220, 232, 244)); pen(QColor(40, 40, 40), 2);
        p.drawRect(QRectF(16, 16, 18, 18));
        p.setBrush(Qt::NoBrush);
        pen(QColor(47, 127, 193), 2.5);
        QPainterPath eye;
        eye.moveTo(3, 12); eye.quadTo(12, 2, 21, 12); eye.quadTo(12, 22, 3, 12);
        p.drawPath(eye);
        p.setBrush(QColor(47, 127, 193)); p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
        pen(QColor(40, 40, 40), 2); p.drawLine(QPointF(29, 4), QPointF(36, 4)); p.drawLine(QPointF(36, 4), QPointF(32.5, 8));
    }
    else if(kind == "home")
    {
        //view cube in the standard orientation
        p.setBrush(QColor(220, 232, 244)); pen(QColor(40, 40, 40), 2);
        QPolygonF top; top << QPointF(20, 6) << QPointF(34, 13) << QPointF(20, 20) << QPointF(6, 13);
        p.drawPolygon(top);
        p.setBrush(QColor(170, 196, 222));
        QPolygonF l; l << QPointF(6, 13) << QPointF(20, 20) << QPointF(20, 35) << QPointF(6, 28);
        p.drawPolygon(l);
        p.setBrush(QColor(120, 160, 200));
        QPolygonF r; r << QPointF(20, 20) << QPointF(34, 13) << QPointF(34, 28) << QPointF(20, 35);
        p.drawPolygon(r);
    }
    else
    {
        //plane: orange parallelogram, oriented a little like the axis
        QPolygonF q;
        if(kind == "X") q << QPointF(10, 6) << QPointF(30, 12) << QPointF(30, 34) << QPointF(10, 28);
        else if(kind == "Y") q << QPointF(5, 12) << QPointF(24, 6) << QPointF(35, 28) << QPointF(16, 34);
        else q << QPointF(3, 22) << QPointF(20, 13) << QPointF(37, 22) << QPointF(20, 31);
        p.setBrush(QColor(232, 160, 60, 110)); pen(QColor(199, 127, 29), 2); p.drawPolygon(q);
    }
    return QIcon(pm);
}

/* Frame over the OpenGL view with round corners: the view cannot show
   through a child widget, so what lies outside the corners is cut away
   (else the corners are black on Windows) */
struct RoundedOverlayFrame : public QFrame
{
    using QFrame::QFrame;
    void resizeEvent(QResizeEvent *e) override
    {
        QFrame::resizeEvent(e);
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()), 5, 5);
        setMask(QRegion(path.toFillPolygon().toPolygon()));
    }
};

void MainWindow::BuildViewBar()
{
    //settings
    EditorSettings *ini = AppSettings->appsett;
    /* Only how things are shown is a setting; the construction aids (planes,
       blueprints, sections) belong to the project (see SaveRoRProject).
       Remove what older versions kept in the settings. */
    for(int a=0; a<3; a++)
    {
        ini->remove(QString("work_planes/show_%1").arg(WorkPlane::Name(a)));
        ini->remove(QString("work_planes/offset_%1").arg(WorkPlane::Name(a)));
        ini->remove(QString("work_planes/blueprint_%1").arg(WorkPlane::Name(a)));
    }
    ini->remove("work_planes/symmetric");
    ini->remove("work_planes/work");
    ini->beginGroup("blueprints");
    for(const QString &g : ini->childGroups()) ini->remove(g);   //pictures per vehicle (0.38-dev)
    ini->endGroup();
    WorkPlanes.RotateCenter = ini->value("work_planes/rotate_center", 1).toInt() == 0 ? 0 : 1;
    //display of the blueprints
    WorkPlanes.PrintsAll = ini->value("blueprints/show_all", true).toBool();
    WorkPlanes.Prints3D = ini->value("blueprints/in_3d", true).toBool();
    WorkPlanes.PrintsOrtho = ini->value("blueprints/in_ortho", true).toBool();
    WorkPlanes.PrintsBehind = ini->value("blueprints/behind", true).toBool();
    WorkPlanes.PrintsOwnView = ini->value("blueprints/own_view", false).toBool();
    WorkPlanes.PrintsOpacity = qBound(0.05f, ini->value("blueprints/opacity_all", 1.0).toFloat(), 1.0f);
    for(int i=0; i<2; i++)
    {
        glWidgetViews[i]->Planes = &WorkPlanes;
        QObject::connect(glWidgetViews[i], &GLWidget::PlaneContextMenu, this, [this](int axis, QPoint global) { ShowPlaneMenu(axis, global); });
    }
    for(int i=0; i<4; i++) glWidgetOViews[i]->Planes = &WorkPlanes;

    /* The bar: floats at the top of the 3D view */
    GLWidget *view = glWidgetViews[0];
    view->OverlayTop = 44;
    QFrame *bar = new RoundedOverlayFrame(view);
    ViewBar = bar;
    bar->setObjectName("viewBar");
    bar->setStyleSheet("QFrame#viewBar { background: #f7f7f7; border: 1px solid #b0b0b0; border-radius: 5px; }"
                       "QToolButton { border: 1px solid #cfcfcf; background: #ffffff; border-radius: 3px; padding: 1px 4px; font-weight: 600; }"
                       "QToolButton:hover { background: #eef4fb; }"
                       "QToolButton:checked { border: 2px solid #2f7fc1; background: #dbe9f6; }"
                       "QToolButton[plane=\"true\"]:checked { border: 2px solid #e8a03c; background: #fcefdc; }"
                       "QLabel { color: #555; font-size: 11px; background: transparent; border: none; }");
    QHBoxLayout *h = new QHBoxLayout(bar);
    h->setContentsMargins(6, 3, 6, 3);
    h->setSpacing(4);
    h->addWidget(new QLabel(tr("Rotate about")));
    QButtonGroup *center = new QButtonGroup(bar);
    center->setExclusive(true);
    const char *centerKinds[] = { "origin", "mouse" };
    const QString centerTips[] = { tr("Rotation centre: origin of the coordinates"),
                                   tr("Rotation centre: the point under the mouse when the rotation starts\n(empty space: the middle of the view)") };
    QVector<QToolButton*> centerButtons, planeButtons;
    for(int k=0; k<2; k++)
    {
        QToolButton *b = new QToolButton;
        b->setIcon(ViewBarIcon(centerKinds[k]));
        b->setIconSize(QSize(20, 20));
        b->setCheckable(true);
        b->setToolTip(centerTips[k]);
        center->addButton(b, k);
        h->addWidget(b);
        centerButtons << b;
        QObject::connect(b, &QToolButton::clicked, this, [this, k]() { WorkPlanes.RotateCenter = k; SaveWorkPlanes(); });
    }
    QFrame *sep = new QFrame;
    sep->setFrameShape(QFrame::VLine);
    sep->setStyleSheet("color: #c8c8c8;");
    h->addSpacing(4);
    h->addWidget(sep);
    h->addSpacing(4);
    h->addWidget(new QLabel(tr("Planes")));
    for(int a=0; a<3; a++)
    {
        QToolButton *b = new QToolButton;
        b->setProperty("plane", true);
        b->setIcon(ViewBarIcon(WorkPlane::Name(a)));
        b->setIconSize(QSize(16, 16));
        b->setText(WorkPlane::Name(a));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setCheckable(true);
        b->setToolTip(tr("Plane %1 on/off\nRight click: symmetric, mirror, align, offset, work plane").arg(WorkPlane::Name(a)));
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        h->addWidget(b);
        planeButtons << b;
        QObject::connect(b, &QToolButton::toggled, this, [this, a](bool on)
        {
            if(WorkPlanes.Show[a] == on) return;
            WorkPlanes.Show[a] = on;
            SaveWorkPlanes();
            RefreshGLViews();
        });
        QObject::connect(b, &QToolButton::customContextMenuRequested, this, [this, b, a](const QPoint &pos) { ShowPlaneMenu(a, b->mapToGlobal(pos)); });
    }
    {
        QFrame *sep2 = new QFrame;
        sep2->setFrameShape(QFrame::VLine);
        sep2->setStyleSheet("color: #c8c8c8;");
        h->addSpacing(4);
        h->addWidget(sep2);
        h->addSpacing(4);
        QToolButton *home = new QToolButton;
        home->setIcon(ViewBarIcon("home"));
        home->setIconSize(QSize(20, 20));
        home->setToolTip(tr("Isometric view (like Creo): from the front right and above, centred, as after loading"));
        h->addWidget(home);
        QObject::connect(home, &QToolButton::clicked, this, [this]() { for(int i=0; i<2; i++) glWidgetViews[i]->ResetView(); });
        //fixed views: front, back, left, right, top, bottom
        QToolButton *views = new QToolButton;
        views->setIcon(ViewBarIcon("views"));
        views->setIconSize(QSize(20, 20));
        views->setToolTip(tr("View from the front, back, side, top or bottom"));
        views->setPopupMode(QToolButton::InstantPopup);
        views->setStyleSheet("QToolButton::menu-indicator { image: none; width: 0; }");
        QMenu *menu = new QMenu(views);
        struct V { const char *name; int tilt, heading; };
        /* tilt 270 degrees: looking level; heading turns about the vertical axis.
           Editor axes of a RoR vehicle: front towards -Y, left towards +X, up +Z */
        const V list[] = { {"Front", 270*16, 0}, {"Back", 270*16, 180*16}, {"Left", 270*16, 270*16},
                           {"Right", 270*16, 90*16}, {"Top", 0, 180*16}, {"Bottom", 180*16, 0} };
        for(const V &d : list)
        {
            const int tilt = d.tilt, heading = d.heading;
            menu->addAction(tr(d.name), this, [this, tilt, heading]() { for(int i=0; i<2; i++) glWidgetViews[i]->SetViewDirection(tilt, heading); });
        }
        menu->addSeparator();
        menu->addAction(ViewBarIcon("home"), tr("Isometric"), this, [this]() { for(int i=0; i<2; i++) glWidgetViews[i]->ResetView(); });
        views->setMenu(menu);
        h->addWidget(views);
    }
    ViewBarRefresh.append([this, centerButtons, planeButtons]()
    {
        centerButtons.at(WorkPlanes.RotateCenter == 0 ? 0 : 1)->setChecked(true);
        for(int a=0; a<3; a++)
        {
            const QSignalBlocker block(planeButtons.at(a));
            planeButtons.at(a)->setChecked(WorkPlanes.Show[a]);
            QString t = WorkPlane::Name(a);
            if(WorkPlanes.Symmetric == a) t += " sym";
            if(WorkPlanes.Work == a) t += " work";
            planeButtons.at(a)->setText(t);
        }
        if(ViewBar) ViewBar->adjustSize();
    });
    for(auto &f : ViewBarRefresh) f();

    /* keep it centred at the top of the view */
    struct Watcher : public QObject
    {
        std::function<void()> place;
        bool eventFilter(QObject *, QEvent *e) override
        {
            if(e->type() == QEvent::Resize || e->type() == QEvent::Show || e->type() == QEvent::LayoutRequest) place();
            return false;
        }
    };
    Watcher *w = new Watcher;
    w->setParent(bar);
    w->place = [view, bar]() { bar->adjustSize(); bar->move(qMax(4, (view->width() - bar->width())/2), 6); bar->raise(); };
    view->installEventFilter(w);
    bar->installEventFilter(w);
    w->place();
    bar->show();
}

void MainWindow::SaveWorkPlanes()
{
    //settings: only the display; the planes themselves go into the project
    EditorSettings *ini = AppSettings->appsett;
    ini->setValue("work_planes/rotate_center", WorkPlanes.RotateCenter);
    ini->setValue("blueprints/show_all", WorkPlanes.PrintsAll);
    ini->setValue("blueprints/in_3d", WorkPlanes.Prints3D);
    ini->setValue("blueprints/in_ortho", WorkPlanes.PrintsOrtho);
    ini->setValue("blueprints/behind", WorkPlanes.PrintsBehind);
    ini->setValue("blueprints/own_view", WorkPlanes.PrintsOwnView);
    ini->setValue("blueprints/opacity_all", double(WorkPlanes.PrintsOpacity));
    for(auto &f : ViewBarRefresh) f();
}

/* Menu of a construction plane (right click on it in the 3D view or on X/Y/Z in the bar) */
void MainWindow::ShowPlaneMenu(int a, const QPoint &global)
{
    if(a < 0 || a > 2) return;
    NodeBeam *nb = CurrentNodeBeam;
    const QString name = WorkPlane::Name(a);
    const float offset = WorkPlanes.Offset[a];
    const int selected = nb->SelectedNodes.size();
    QMenu menu(this);
    QAction *title = menu.addAction(tr("Plane %1 (%1 = %2 m)").arg(name).arg(offset, 0, 'f', 3));
    title->setEnabled(false);
    menu.addSeparator();
    QAction *sym = menu.addAction(tr("Create symmetric"));
    sym->setCheckable(true);
    sym->setChecked(WorkPlanes.Symmetric == a);
    sym->setToolTip(tr("Nodes added in the views get their mirror image, beams too"));
    QAction *mirror = menu.addAction(tr("Mirror selection at the plane"));
    QAction *align = menu.addAction(tr("Align selection symmetric"));
    QAction *onPlane = menu.addAction(tr("Put selection on the plane"));
    for(QAction *x : { mirror, align, onPlane }) x->setEnabled(selected > 0);
    menu.addSeparator();
    QAction *off = menu.addAction(tr("Offset ..."));
    QAction *work = menu.addAction(tr("Work plane (new nodes lie in it)"));
    work->setCheckable(true);
    work->setChecked(WorkPlanes.Work == a);
    menu.addSeparator();
    QAction *show = menu.addAction(WorkPlanes.Show[a] ? tr("Hide plane") : tr("Show plane"));
    menu.addSeparator();
    QAction *bpTab = menu.addAction(tr("Blueprints ..."));
    bpTab->setToolTip(tr("Pictures of the vehicle sides: tab \"Blueprints\""));
    menu.setToolTipsVisible(true);
    QAction *chosen = menu.exec(global);
    if(!chosen) return;

    auto finish = [this](const QString &message)
    {
        MainNodeBeamUpdated();
        UpdateSelection();
        UndoCheckpoint();
        RefreshGLViews();
        statusBar()->showMessage(message, 8000);
    };
    if(chosen == sym)
    {
        WorkPlanes.Symmetric = sym->isChecked() ? a : -1;
        if(sym->isChecked()) WorkPlanes.Show[a] = true;
        SaveWorkPlanes();
        RefreshGLViews();
        statusBar()->showMessage(sym->isChecked() ? tr("Symmetric to plane %1: added nodes and beams get their mirror image").arg(name)
                                                  : tr("Symmetric off"), 8000);
    }
    else if(chosen == mirror)
    {
        nb->JBEAM_temp.clear();
        int added = 0, beams = 0;
        const QStringList images = WorkPlane::MirrorSelection(*nb, a, offset, added, beams);
        JBEAM_AddFromTemp();
        //select the mirror images
        nb->SelectedNodes.clear();
        for(const QString &n : images) { const int i = WorkPlane::FindName(*nb, n); if(i >= 0 && !nb->SelectedNodes.contains(i)) nb->SelectedNodes << i; }
        finish(tr("Mirrored at plane %1: %2 nodes, %3 beams added (mirror images selected)").arg(name).arg(added).arg(beams));
    }
    else if(chosen == align)
    {
        const int moved = WorkPlane::AlignSymmetric(*nb, a, offset);
        finish(moved ? tr("Aligned symmetric to plane %1: %2 nodes moved").arg(name).arg(moved)
                     : tr("No pairs found (the partner must lie within 10 cm of the mirror image)"));
    }
    else if(chosen == onPlane)
    {
        const int moved = WorkPlane::SetOnPlane(*nb, a, offset);
        finish(tr("%1 nodes put on plane %2").arg(moved).arg(name));
    }
    else if(chosen == off)
    {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, tr("Plane %1").arg(name), tr("%1 = (m)").arg(name), offset, -1000.0, 1000.0, 3, &ok);
        if(!ok) return;
        WorkPlanes.Offset[a] = float(v);
        WorkPlanes.Show[a] = true;
        SaveWorkPlanes();
        RefreshGLViews();
    }
    else if(chosen == work)
    {
        WorkPlanes.Work = work->isChecked() ? a : -1;
        if(work->isChecked()) WorkPlanes.Show[a] = true;
        SaveWorkPlanes();
        RefreshGLViews();
        statusBar()->showMessage(work->isChecked() ? tr("Work plane %1: nodes added in a view looking at it lie in it").arg(name)
                                                   : tr("Work plane off"), 8000);
    }
    else if(chosen == show)
    {
        WorkPlanes.Show[a] = !WorkPlanes.Show[a];
        SaveWorkPlanes();
        RefreshGLViews();
    }
    else if(chosen == bpTab) OpenBlueprintsTab(a*2);
}

/* Blueprint as large as the vehicle along the plane's horizontal axis, centred on it */
void MainWindow::BlueprintFit(int slot)
{
    NodeBeam *nb = CurrentNodeBeam;
    PlaneBlueprint &bp = WorkPlanes.Prints[slot];
    if(nb->Nodes.isEmpty()) return;
    const int a = WorkPlane::SlotAxis(slot), H = WorkPlane::HAxis(a), V = WorkPlane::VAxis(a);
    QVector3D mn = WorkPlane::Pos(nb->Nodes.at(0)), mx = mn;
    for(const Node &n : nb->Nodes) { const QVector3D p = WorkPlane::Pos(n); for(int k=0; k<3; k++) { mn[k] = qMin(mn[k], p[k]); mx[k] = qMax(mx[k], p[k]); } }
    bp.Width = qMax(0.1f, mx[H] - mn[H]);
    bp.Angle = 0.0f;
    bp.CenterH = 0.5f*(mn[H] + mx[H]);
    bp.CenterV = 0.5f*(mn[V] + mx[V]);
}

/* ===== Vehicle type: which tabs ===== */

/* Type of the open vehicle from the file's extension (truck, car -> truck) */
QString MainWindow::RoRVehicleType() const
{
    const QString ext = QFileInfo(CurrentNodeBeam->RoRExtra.Info.SourceFile).suffix().toLower();
    if(ext == "car") return "truck";
    static const QStringList known = {"truck", "trailer", "boat", "airplane", "train", "load", "fixed"};
    return known.contains(ext) ? ext : QString("truck");
}

/* 0: tab hidden, 1: Drivetrain with the brakes only, 2: shown. Aircraft and
   Boat also show when the file has such entries (e.g. a .truck with wings) */
int MainWindow::RoRVehicleTabMode(const QString &tab) const
{
    const QString type = RoRVehicleType();
    const RoRExtras &e = CurrentNodeBeam->RoRExtra;
    if(tab == "Drivetrain")
    {
        if(type == "truck" || type == "train") return 2;
        if(type == "trailer" || type == "airplane") return 1;
        return 0;
    }
    if(tab == "Aircraft")
        return (type == "airplane" || !e.Wings.isEmpty() || !e.Propellers.isEmpty() || !e.Turbojets.isEmpty()
                || !e.FuseDrags.isEmpty() || !CurrentNodeBeam->RoRSectionLineNumbers("airbrakes").isEmpty()) ? 2 : 0;
    if(tab == "Boat") return (type == "boat" || !e.Screwprops.isEmpty()) ? 2 : 0;
    if(tab == "Wheels") return ((type == "boat" || type == "fixed") && e.Wheels.isEmpty() && e.Axles.isEmpty()) ? 0 : 2;
    if(tab == "Hydraulics") return (type == "load" || type == "fixed") ? 0 : 2;
    if(tab == "Cameras") return (type == "trailer" || type == "load" || type == "fixed") ? 0 : 2;
    return 2;   //Lights & Sounds, Hooks & Ropes, Meshes
}

/* ===== Aircraft and Boat: top tab with what the vehicle has, panel on the left =====
   Each entry type is a block with one row per line of the file; values are
   edited in place (token of the line), nodes are picked in the 3D view. */
struct ListCol
{
    QString header;
    int tok;                 //value of the line ('n': number of node tokens from 0)
    int width;
    char kind;               //'n' nodes, 'e' number, 't' text, 'c' choice (editable), 'r' rest of the line from tok on, 'g' detacher_group, 'a' animations of a prop
    QStringList options;
    QString altSection;      //older section with other positions (turboprops)
    int altTok;
    QString field;           //value for new entries this column gives (RoRCreateFields key)
};
/* Nodes column ('n'): tok = number of nodes, width = index of the first node */
struct ListDef
{
    QString key, label, title, icon, group, spec;
    QStringList sections;
    QVector<ListCol> cols;
    int valueTok;            //value shown on the top button (-1: count only)
    QString unit;
    bool (*match)(const QStringList &tok, const QString &section);   //lines of a shared section (flares, props)
};

/* Position of a column's value in a line of this section (flares3: like flares2) */
static int ListColTok(const ListCol &col, const QString &section)
{
    const bool alt = !col.altSection.isEmpty() && col.altTok >= 0 && (col.altSection == section || (col.altSection == "flares2" && section == "flares3"));
    return alt ? col.altTok : col.tok;
}
/* The templates of "+ Add" (several: separated by |) */
static QStringList ListSpecNames(const ListDef &d) { return d.spec.split('|', Qt::SkipEmptyParts); }

static const QStringList &ListTabNames()
{
    static const QStringList n = {"Aircraft", "Boat", "Hydraulics", "Lights & Sounds", "Hooks & Ropes", "Cameras", "Meshes"};
    return n;
}
static QString ListTabName(int which) { return ListTabNames().value(which); }
static int ListTabIndex(const QString &tab) { return ListTabNames().indexOf(tab); }

static const QVector<ListDef> &ListDefs(int which)
{
    static QVector<ListDef> aircraft, boat, hydraulics, lights, hooks, cameras, meshes;
    if(aircraft.isEmpty())
    {
        const QStringList surfaces = RoRSyntax::Choice::Wing();
        aircraft = {
            {"wings", "Wings", "Wings", "wing", "Lift", "wing", {"wings"},
             {{"Nodes", 8, 0, 'n', {}, "", -1}, {"Control surface", 16, 88, 'c', surfaces, "", -1}, {"Ratio", 17, 40, 'e', {}, "", -1},
              {"Min deg", 18, 40, 'e', {}, "", -1}, {"Max deg", 19, 40, 'e', {}, "", -1}, {"Airfoil", 20, 84, 't', {}, "", -1}}, -1, ""},
            {"airbrakes", "Airbrakes", "Airbrakes", "airbrake", "Lift", "airbrake", {"airbrakes"},
             {{"Nodes", 4, 0, 'n', {}, "", -1}, {"Width", 7, 46, 'e', {}, "", -1}, {"Height", 8, 46, 'e', {}, "", -1}, {"Max deg", 9, 46, 'e', {}, "", -1}}, -1, ""},
            {"turboprops", "Turboprop", "Turboprops", "turboprop", "Propulsion", "turboprop", {"turboprops2", "turboprops"},
             {{"Nodes", 6, 0, 'n', {}, "", -1}, {"Power kW", 7, 60, 'e', {}, "turboprops", 6}, {"Airfoil", 8, 100, 't', {}, "turboprops", 7}}, 7, "kW"},
            {"pistonprops", "Piston prop", "Piston props", "piston", "Propulsion", "pistonprop", {"pistonprops"},
             {{"Nodes", 6, 0, 'n', {}, "", -1}, {"Power kW", 7, 60, 'e', {}, "", -1}, {"Pitch", 8, 46, 'e', {}, "", -1}, {"Airfoil", 9, 100, 't', {}, "", -1}}, 7, "kW"},
            {"turbojets", "Turbojet", "Turbojets", "jet", "Propulsion", "turbojet", {"turbojets"},
             {{"Nodes", 3, 0, 'n', {}, "", -1}, {"Reverse 0/1", 3, 46, 'e', {}, "", -1}, {"Dry kN", 4, 52, 'e', {}, "", -1}, {"Wet kN", 5, 52, 'e', {}, "", -1}}, 4, "kN"},
            {"fusedrag", "Fuselage drag", "Fuselage drag", "fusedrag", "Body", "fusedrag", {"fusedrag"},
             {{"Nodes", 2, 0, 'n', {}, "", -1}, {"Width / autocalc", 2, 80, 't', {}, "", -1}, {"Airfoil", 3, 100, 't', {}, "", -1}}, 2, ""},
        };
        boat = {
            {"screwprops", "Boat propeller", "Boat propellers", "screw", "Propulsion", "screwprop", {"screwprops"},
             {{"Nodes", 3, 0, 'n', {}, "", -1}, {"Power kW", 3, 60, 'e', {}, "", -1}}, 3, "kW"},
            {"buoyancy", "Buoyant skin", "Buoyant skin (cab option)", "float", "Buoyancy", "", {}, {}, -1, ""},
        };
    }
    if(hydraulics.isEmpty())
    {
        typedef QVector<ListCol> C;
        const ListCol A = {"Moves", -1, 0, 'a', {}, "", -1, ""};      //animations of a prop
        auto N = [](int count, int first = 0) { return ListCol{"Nodes", count, first, 'n', {}, "", -1, ""}; };
        auto E = [](const QString &h, int tok, int w = 46, const QString &field = QString(), const QString &alt = QString(), int altTok = -1)
        { return ListCol{h, tok, w, 'e', {}, alt, altTok, field}; };
        auto T = [](const QString &h, int tok, int w = 90, const QString &field = QString(), const QString &alt = QString(), int altTok = -1)
        { return ListCol{h, tok, w, 't', {}, alt, altTok, field}; };
        //the rest of the line as one text (options with their own values)
        auto R = [](const QString &h, int tok, int w) { return ListCol{h, tok, w, 'r', {}, "", -1, ""}; };
        //beams of a detacher group break together
        const ListCol G = ListCol{"Detacher", -1, 40, 'g', {}, "", -1, ""};
        //flare type: 6th value (flares) or 7th (flares2)
        auto flareType = [](const QStringList &t, const QString &sec) { const QString v = t.value(sec == "flares" ? 5 : 6); return v.isEmpty() ? QString("f") : v; };
        static auto flareTypeS = flareType;
        hydraulics = {
            {"shocks", "shocks", "Shocks", "spring", "Suspension", "shocks", {"shocks"},
             C{N(2), E("Spring", 2, 54, "spring"), E("Damping", 3, 46, "damp"), E("Short", 4, 34, "short"), E("Long", 5, 34, "long"),
               E("Precomp", 6, 34), T("Options", 7, 40), G}, -1, "", nullptr},
            {"shocks2", "shocks2", "Shocks2 (in / out)", "spring2", "Suspension", "shocks2", {"shocks2"},
             C{N(2), E("Spring in", 2, 54, "spring"), E("Damp in", 3, 46, "damp"), E("Spring out", 6, 54), E("Damp out", 7, 46),
               E("Short", 10, 34, "short"), E("Long", 11, 34, "long"), E("Precomp", 12, 34), G}, -1, "", nullptr},
            {"shocks3", "shocks3", "Shocks3 (slow / fast)", "spring3", "Suspension", "shocks3", {"shocks3"},
             C{N(2), E("Spring in", 2, 54, "spring"), E("Damp in", 3, 46, "damp"), E("Spring out", 7, 54), E("Damp out", 8, 46),
               E("Short", 12, 34, "short"), E("Long", 13, 34, "long"), G}, -1, "", nullptr},
            {"hydros", "hydros", "Hydros (steering)", "hydro", "Hydraulics", "hydros", {"hydros"},
             C{N(2), E("Factor", 2, 50, "factor"), T("Options", 3, 40), G}, -1, "", nullptr},
            {"commands", "commands2", "Commands", "command", "Hydraulics", "commands2", {"commands2", "commands"},
             C{N(2), E("Rate short", 2, 40, "rate", "commands", 2), E("Rate long", 3, 40, "", "commands", 2),
               E("Short", 4, 34, "cshort", "commands", 3), E("Long", 5, 34, "clong", "commands", 4),
               E("Key short", 6, 30, "keyS", "commands", 5), E("Key long", 7, 30, "keyL", "commands", 6), T("Options", 8, 40, "", "commands", 7), G}, -1, "", nullptr},
            {"animators", "animators", "Animators", "anim", "Hydraulics", "animators", {"animators"},
             C{N(2), E("Factor", 2, 50), R("Options", 3, 130), G}, -1, "", nullptr},
            {"rotators", "rotators", "Rotators", "rotator", "Other", "rotators", {"rotators", "rotators2"},
             C{N(10), E("Rate", 10, 40, "rate"), E("Key left", 11, 30, "keyS"), E("Key right", 12, 30, "keyL")}, -1, "", nullptr},
            {"triggers", "triggers", "Triggers", "trigger", "Other", "triggers", {"triggers"},
             C{N(2), E("Contract", 2, 40), E("Expand", 3, 40), E("Key short", 4, 30, "keyS"), E("Key long", 5, 30, "keyL"), T("Options", 6, 40), G}, -1, "", nullptr},
        };
        auto light = [&](const QString &key, const QString &label, const QString &title, const QString &spec, bool (*m)(const QStringList &, const QString &))
        {
            return ListDef{key, label, title, "flare", "Lights", spec, {"flares", "flares2", "flares3"},
                           C{N(3), E("Offset X", 3, 40), E("Offset Y", 4, 40), E("Size", 8, 34, "flaresize", "flares2", 9),
                             T("Material", 9, 90, "", "flares2", 10)}, -1, "", m};
        };
        lights = {
            light("headlight", "Headlight", "Headlights", "headlight", [](const QStringList &t, const QString &s) { return flareTypeS(t, s) == "f"; }),
            light("brake", "Brake light", "Brake lights", "brake light", [](const QStringList &t, const QString &s) { return flareTypeS(t, s) == "b"; }),
            light("blinkl", "Left blinker", "Left blinkers", "left blinker", [](const QStringList &t, const QString &s) { return flareTypeS(t, s) == "l"; }),
            light("blinkr", "Right blinker", "Right blinkers", "right blinker", [](const QStringList &t, const QString &s) { return flareTypeS(t, s) == "r"; }),
            light("reverse", "Reverse", "Reverse lights", "reverse", [](const QStringList &t, const QString &s) { return flareTypeS(t, s) == "R"; }),
            {"otherlights", "Other lights", "Other lights (high beam, fog, tail, side, user, dashboard)", "flare", "Lights",
             "high beam|fog light|tail light|side light|user light|dashboard light|soft light", {"flares", "flares2", "flares3"},
             C{N(3), ListCol{"Type", 5, 110, 'c', RoRSyntax::Choice::Flare(), "flares2", 6, ""}, T("Number / link", 6, 70, "", "flares2", 7),
               E("Size", 8, 34, "", "flares2", 9)}, -1, "",
             [](const QStringList &t, const QString &s) { const QString v = flareTypeS(t, s); return v != "f" && v != "b" && v != "l" && v != "r" && v != "R"; }},
            {"materialflares", "Glow material", "Materials that glow with a light", "matflare", "Lights", "material light", {"materialflarebindings"},
             C{E("Light (from 0)", 0, 60), T("Material", 1, 150)}, -1, "", nullptr},
            {"noimport", "Own lights", "Lights that do not follow the coupled vehicle", "noimport", "Lights", "no import", {"flaregroups_no_import"},
             C{ListCol{"Type", 0, 110, 'c', RoRSyntax::Choice::Flare(), "", -1, ""}, E("User light", 1, 50)}, -1, "", nullptr},
            {"beacon", "Beacon", "Beacons (props)", "beacon", "Lights", "beacon", {"props"},
             C{N(3), E("Offset X", 3, 40), E("Offset Y", 4, 40), E("Offset Z", 5, 40)}, -1, "",
             [](const QStringList &t, const QString &) { return t.value(9).toLower().startsWith("beacon"); }},
            {"exhausts", "Exhaust", "Exhausts", "exhaust", "Effects", "exhaust", {"exhausts"},
             C{N(2), T("Particle", 3, 120)}, -1, "", nullptr},
            {"particles", "Particles", "Particles", "particles", "Effects", "particles", {"particles"},
             C{N(2), T("System", 2, 160)}, -1, "", nullptr},
            {"sounds", "Sound", "Sounds", "sound", "Sound", "sound", {"soundsources", "soundsources2"},
             C{N(1), T("Sound", 1, 170, "sound", "soundsources2", 2)}, -1, "", nullptr},
        };
        hooks = {
            {"hooks", "Hook", "Hooks", "hook", "Pulling", "hook", {"hooks"}, C{N(1), R("Options", 1, 170)}, -1, "", nullptr},
            {"ties", "Tie", "Ties", "tie", "Pulling", "tie", {"ties"},
             C{N(1), E("Max length", 1, 40, "tielen"), E("Rate", 2, 36), E("Short", 3, 34), E("Long", 4, 34), E("Group", 7, 30), G}, -1, "", nullptr},
            {"ropes", "Rope", "Ropes", "rope", "Pulling", "rope", {"ropes"}, C{N(2), T("Options", 2, 40), G}, -1, "", nullptr},
            {"ropables", "Ropable", "Ropables", "ropable", "Pulling", "ropable", {"ropables"}, C{N(1), E("Group", 1, 30, "group"), E("Multi lock", 2, 30)}, -1, "", nullptr},
            {"slidenodes", "Slide node", "Slide nodes", "slide", "Guiding", "slidenode", {"slidenodes"}, C{N(1)}, -1, "", nullptr},
            {"railgroups", "Rail group", "Rail groups", "rail", "Guiding", "railgroup", {"railgroups"}, C{N(60, 1), T("ID", 0, 40)}, -1, "", nullptr},
            {"lockgroups", "Lock group", "Lock groups", "lock", "Other", "lockgroup", {"lockgroups"}, C{N(60, 1), T("ID", 0, 40)}, -1, "", nullptr},
            {"fixes", "Fix", "Fixed nodes", "fix", "Other", "fix", {"fixes"}, C{N(1)}, -1, "", nullptr},
            {"contacters", "Contacter", "Contacters (nodes that collide)", "contacter", "Collision", "contacter", {"contacters"}, C{N(1)}, -1, "", nullptr},
            {"collisionboxes", "Collision box", "Collision boxes", "collbox", "Collision", "collision box", {"collisionboxes"}, C{N(200)}, -1, "", nullptr},
            {"wheeldetachers", "Wheel detacher", "Wheels that come off", "detach", "Breaking", "wheel detacher", {"wheeldetachers"},
             C{E("Wheel (from 0)", 0, 60), E("Detacher group", 1, 60)}, -1, "", nullptr},
        };
        cameras = {
            {"cameras", "Camera", "Cameras (center, back, left)", "camera", "Vehicle", "camera", {"cameras"}, C{N(3)}, -1, "", nullptr},
            {"cinecam", "Cinecam", "Cinecams", "cinecam", "Vehicle", "cinecam", {"cinecam"},
             C{N(8, 3), E("X", 0, 40), E("Y", 1, 40), E("Z", 2, 40), E("Spring", 11, 46), E("Damping", 12, 46)}, -1, "", nullptr},
            {"extcamera", "Ext. camera", "External camera", "extcam", "Extra", "extcamera", {"@extcamera"},
             C{T("Mode", 1, 70), T("Node", 2, 40)}, -1, "", nullptr},
            {"videocamera", "Video camera", "Video cameras", "video", "Extra", "videocam", {"videocamera"},
             C{N(3), E("FOV", 11, 34), E("Width", 12, 40), E("Height", 13, 40), T("Material", 18, 80)}, -1, "", nullptr},
            {"camerarail", "Camera rail", "Camera rail", "camrail", "Extra", "camerarail", {"camerarail"}, C{N(1)}, -1, "", nullptr},
        };
        meshes = {
            {"props", "Prop", "Props", "prop", "Parts", "prop", {"props"},
             C{A, N(3), E("Off X", 3, 36), E("Off Y", 4, 36), E("Off Z", 5, 36), E("Rot X", 6, 30), E("Rot Y", 7, 30), E("Rot Z", 8, 30), T("Mesh", 9, 110, "mesh")}, -1, "",
             [](const QStringList &t, const QString &) { const QString m = t.value(9).toLower(); return !m.startsWith("beacon") && !m.contains("dashboard"); }},
            {"flexbodies", "Flexbody", "Flexbodies", "flexbody", "Parts", "flexbody", {"flexbodies"},
             C{N(3), E("Off X", 3, 36), E("Off Y", 4, 36), E("Off Z", 5, 36), E("Rot X", 6, 30), E("Rot Y", 7, 30), E("Rot Z", 8, 30), T("Mesh", 9, 110, "mesh")}, -1, "",
             [](const QStringList &t, const QString &) { return !t.value(0).toLower().startsWith("forset") && t.size() >= 10; }},
            {"dashboard", "Dashboard", "Dashboard (props)", "dash", "Parts", "dashboard", {"props"},
             C{A, N(3), E("Off X", 3, 36), E("Off Y", 4, 36), E("Off Z", 5, 36)}, -1, "",
             [](const QStringList &t, const QString &) { return t.value(9).toLower().contains("dashboard"); }},
            {"animations", "Animation", "Movement of the props", "animation", "Movement", "", {"@*add_animation"}, C{}, -1, "", nullptr},
            {"materials", "Material", "Managed materials", "material", "Material", "material", {"managedmaterials"},
             C{T("Name", 0, 110, "material"), T("Type", 1, 120), T("Texture", 2, 110, "texture")}, -1, "", nullptr},
            {"cab", "Skin (cab)", "Skin triangles (cab)", "cab", "Skin", "cab", {"cab"}, C{}, -1, "", nullptr},
        };
    }
    static const QVector<ListDef> *all[] = { &aircraft, &boat, &hydraulics, &lights, &hooks, &cameras, &meshes };
    return *all[qBound(0, which, 6)];
}

static const ListDef &ListDefOf(int which, const QString &key)
{
    const QVector<ListDef> &d = ListDefs(which);
    for(int i=0; i<d.size(); i++) if(d.at(i).key == key) return d.at(i);
    return d.first();
}

/* Lines of an entry type: (line, section) in file order; "@name" is a directive */
static QVector<QPair<int, QString>> ListLines(NodeBeam *nb, const ListDef &d)
{
    QVector<QPair<int, QString>> out;
    for(const QString &sec : d.sections)
    {
        if(sec.startsWith("@*"))   //all lines of a directive, not only the first
        {
            for(int l : nb->RoRDirectiveLines(sec.mid(2))) out << qMakePair(l, sec);
            continue;
        }
        if(sec.startsWith('@'))
        {
            const int l = nb->RoRFindDirective(sec.mid(1));
            if(l >= 0) out << qMakePair(l, sec);
            continue;
        }
        for(int l : nb->RoRSectionLineNumbers(sec))
        {
            if(d.match)
            {
                const QStringList tok = RoRTokenize(nb->RoRLine(l)).tok;
                if(tok.isEmpty() || !d.match(tok, sec)) continue;
            }
            out << qMakePair(l, sec);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

/* Skin triangles with a buoyancy option (b, p, u) */
static int BuoyantTriangles(NodeBeam *nb)
{
    int n = 0;
    for(const RoRCabTriangle &t : nb->RoRCab)
        if(t.Options.contains('b') || t.Options.contains('p') || t.Options.contains('u')) n++;
    return n;
}

static int ListSpecIndex(const QString &tab, const QString &label)
{
    const QVector<RoRCreateSpec> &specs = RoRCreateSpecs();
    for(int i=0; i<specs.size(); i++) if(specs.at(i).tab == tab && specs.at(i).label == label) return i;
    return -1;
}

int MainWindow::ListIndexOfTop(QWidget *top) const
{
    if(!top) return -1;
    for(int i=0; i<ListTabCount; i++) if(ListTopPages[i] == top) return i;
    return -1;
}

QWidget *MainWindow::LeftPanelOfTop(QWidget *top) const
{
    if(!top) return nullptr;
    if(top == DrivetrainTopPage) return RoREngineView;
    if(top == SectionTopPage) return SectionLeftPage;
    if(top == BlueprintsTopPage) return BlueprintsLeftPage;
    if(top == ChecksTopPage) return RoRChecksPage;
    if(top == VehicleTopPage) return RoRVehicleView;
    if(top == ui->tab_4 && RoRMode) return RoRWheelsView;   //Wheels in RoR mode
    const int list = ListIndexOfTop(top);
    if(list >= 0) return ListViews[list];
    return nullptr;
}

QWidget *MainWindow::BuildListTopPage(int which)
{
    const QString tab = ListTabName(which);
    /* the panel on the left */
    ListViews[which] = new QScrollArea;
    ListViews[which]->setWidgetResizable(true);
    ListViews[which]->setFrameShape(QFrame::NoFrame);
    LeftStackWidget->addWidget(ListViews[which]);

    QWidget *page = new QWidget;
    ListTopPages[which] = page;
    QHBoxLayout *row = new QHBoxLayout(page);
    row->setContentsMargins(4, 2, 4, 2);
    row->setSpacing(6);
    //values for new entries (power, thrust, ...): defaults, changed afterwards in the panel
    for(const QStringList &f : RoRCreateFields(tab))
        if(!RoRCreateValues.contains(f.at(0)))
        {
            QLineEdit *e = new QLineEdit(f.at(2), page);
            e->hide();
            RoRCreateValues.insert(f.at(0), e);
        }
    const QVector<ListDef> &defs = ListDefs(which);
    QString lastGroup;
    QHBoxLayout *groupButtons = nullptr;
    QVector<QPair<QToolButton*, QString>> buttons;
    for(const ListDef &d : defs)
    {
        if(d.group != lastGroup)
        {
            if(groupButtons)
            {
                QFrame *sep = new QFrame;
                sep->setFrameShape(QFrame::VLine);
                sep->setFrameShadow(QFrame::Sunken);
                row->addWidget(sep);
            }
            QVBoxLayout *g = new QVBoxLayout;
            g->setSpacing(1);
            groupButtons = new QHBoxLayout;
            groupButtons->setSpacing(4);
            g->addLayout(groupButtons);
            QLabel *t = new QLabel(tr(d.group.toUtf8().constData()));
            t->setAlignment(Qt::AlignCenter);
            t->setStyleSheet("color: #555; border-top: 1px solid #d6d6d6;");
            g->addWidget(t);
            row->addLayout(g);
            lastGroup = d.group;
        }
        QToolButton *b = new QToolButton;
        b->setIcon(RoRCreateIcon(d.icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        //many types: the buttons get narrower instead of covering each other
        b->setFixedHeight(74);
        b->setMinimumWidth(66);
        b->setMaximumWidth(104);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        groupButtons->addWidget(b);
        buttons.append(qMakePair(b, d.key));
        const QString key = d.key;
        QObject::connect(b, &QToolButton::clicked, this, [this, which, key, tab]()
        {
            if(CurrentNodeBeam->RoRExtra.Info.WorkText.isEmpty()) { ui->statusBar->showMessage(tr("Open a Rigs of Rods vehicle first"), 6000); return; }
            const ListDef &d = ListDefOf(which, key);
            const bool present = d.key == "buoyancy" ? BuoyantTriangles(CurrentNodeBeam) > 0 : !ListLines(CurrentNodeBeam, d).isEmpty();
            ShowListBlock(which, key);
            //missing: start adding it (pick the nodes in the 3D view); several kinds: choose one in the block
            if(!present && ListSpecNames(d).size() == 1) StartRoRCreate(ListSpecIndex(tab, d.spec));
        });
        QObject::connect(b, &QToolButton::customContextMenuRequested, this, [this, b, which, key, tab](const QPoint &pos)
        {
            const ListDef &d = ListDefOf(which, key);
            QMenu menu(this);
            QAction *show = menu.addAction(tr("Show in the panel"));
            QAction *add = ListSpecNames(d).size() != 1 ? nullptr : menu.addAction(tr("Add one (pick the nodes)"));
            QAction *remove = d.spec.isEmpty() ? nullptr : menu.addAction(tr("Remove all"));
            if(remove) remove->setEnabled(!ListLines(CurrentNodeBeam, d).isEmpty());
            QAction *chosen = menu.exec(b->mapToGlobal(pos));
            if(!chosen) return;
            if(chosen == show) ShowListBlock(which, key);
            else if(chosen == add) { ShowListBlock(which, key); StartRoRCreate(ListSpecIndex(tab, d.spec)); }
            else if(chosen == remove)
            {
                QVector<int> rm;
                for(const auto &l : ListLines(CurrentNodeBeam, d)) rm << l.first;
                CurrentNodeBeam->RoRRemoveLines(rm);
                UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint();
                ui->statusBar->showMessage(tr("Removed %1").arg(d.title), 6000);
            }
        });
    }
    row->addSpacing(10);
    QLabel *legend = new QLabel(tr("<span style='color:#2a9d4b'>&#9679;</span> blue: in the vehicle, count / value below<br>"
                                   "<b style='color:#2f7fc1'>+</b> grey: missing - click starts picking the nodes<br>"
                                   "Click: the block in the panel on the left, right click: more"));
    legend->setStyleSheet("color: #555;");
    legend->setMinimumWidth(0);
    legend->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(legend, 1);
    RoRDisplayRefresh.append([this, which, buttons]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        const bool open = !nb->RoRExtra.Info.WorkText.isEmpty();
        for(const auto &p : buttons)
        {
            const ListDef &d = ListDefOf(which, p.second);
            QString value;
            int count = 0;
            if(open && d.key == "buoyancy")
            {
                count = BuoyantTriangles(nb);
                value = tr("%1 triangles").arg(count);
            }
            else if(open)
            {
                const auto lines = ListLines(nb, d);
                count = lines.size();
                QStringList values;
                for(const auto &l : lines)
                {
                    int tok = d.valueTok;
                    for(const ListCol &c : d.cols) if(d.valueTok >= 0 && c.kind != 'n' && c.tok == d.valueTok) tok = ListColTok(c, l.second);
                    if(tok >= 0) values << RoRTokenize(nb->RoRLine(l.first)).tok.value(tok);
                }
                values.removeDuplicates();
                if(count && values.size() == 1 && !values.first().isEmpty())
                    value = count > 1 ? QString("%1 x %2 %3").arg(count).arg(values.first(), d.unit) : QString("%1 %2").arg(values.first(), d.unit);
                else value = QString::number(count);
            }
            const bool present = count > 0;
            p.first->setText(tr(d.label.toUtf8().constData()) + "\n" + (present ? value.trimmed() : QString("+ ") + tr("add")));
            p.first->setStyleSheet(present ? "QToolButton { border: 2px solid #2f7fc1; background: #dbe9f6; color: #1d1d1d; border-radius: 4px; }"
                                           : "QToolButton { border: 1px solid #cdcdcd; background: #fafafa; color: #666; border-radius: 4px; }"
                                             "QToolButton:hover { background: #eef4fb; }");
            p.first->setToolTip(present ? tr("%1 in the vehicle\nClick: the block on the left, right click: add / remove").arg(d.title)
                                        : (d.spec.isEmpty() ? tr("%1: none yet\nClick: the block on the left").arg(d.title)
                                                            : tr("%1 is not in the vehicle\nClick: pick the nodes in the 3D view").arg(d.title)));
        }
    });
    return page;
}

/* ===== Movement of the props (add_animation, Meshes tab) =====
   Which line belongs to which prop: RoRSyntax::Owners; what RoR knows and how
   it moves: RoRAnimation.h. */

/* Lines of all props (also beacons and dashboards), in file order */
static QVector<int> RoRPropLines(NodeBeam *nb)
{
    QVector<int> out;
    for(int l : nb->RoRSectionLineNumbers("props")) if(RoRSyntax::Args(nb->RoRLine(l)).size() >= 10) out << l;
    return out;
}
static QString RoRPropName(NodeBeam *nb, int line) { return RoRSyntax::Args(nb->RoRLine(line)).value(9); }

static QString AnimNumber(double v, int digits = 4)
{
    QString t = QString::number(v, 'f', digits);
    while(t.contains('.') && (t.endsWith('0') || t.endsWith('.'))) { const bool dot = t.endsWith('.'); t.chop(1); if(dot) break; }
    return t == "-0" ? QString("0") : t;
}

/* "Rev counter", "Key COMMANDS_10", "One gear 3" */
static QString AnimSourceText(const RoRSyntax::Animation &a)
{
    QStringList out;
    for(const QString &t : a.Option("source"))
    {
        int number = 0;
        const RoRSyntax::AnimSource *s = RoRSyntax::FindAnimSource(t, &number);
        QString text = s ? s->label : t + " ?";
        if(number) text += " " + QString::number(number);
        if(t == "event") text += " " + a.Text("event").toUpper();
        if(t == "dashboard") text += " " + a.Text("link");
        out << text;
    }
    return out.isEmpty() ? QObject::tr("nothing") : out.join(" + ");
}
static QString AnimModeText(const RoRSyntax::Animation &a)
{
    QStringList turn, shift;
    for(const QString &m : a.Option("mode")) (m.endsWith("-offset") ? shift : turn) << m.left(1).toUpper();
    QStringList out;
    if(!turn.isEmpty()) out << QObject::tr("turns around %1").arg(turn.join(", "));
    if(!shift.isEmpty()) out << QObject::tr("shifts along %1").arg(shift.join(", "));
    return out.isEmpty() ? QObject::tr("does not move") : out.join(", ");
}
static QString AnimAmount(const RoRSyntax::Animation &a, double value)
{
    const double v = value*a.Value(0);
    if(a.Has("autoanimate")) return a.Shifts() ? QObject::tr("%1 per second").arg(AnimNumber(v*2000.0, 3)) : QObject::tr("%1\xC2\xB0 per second").arg(AnimNumber(v*2000.0, 1));
    return a.Shifts() ? AnimNumber(v) : AnimNumber(v, 1) + QString(QChar(0x00B0));
}
static const RoRSyntax::AnimSource *AnimMainSource(const RoRSyntax::Animation &a)
{
    for(const QString &t : a.Option("source")) if(const RoRSyntax::AnimSource *s = RoRSyntax::FindAnimSource(t)) return s;
    return nullptr;
}

/* Another source: what only the old one needs goes, what the new one needs comes */
static void AnimSetSource(RoRSyntax::Animation &a, const QString &source)
{
    a.SetOption("source", source);
    if(source != "event") { a.SetOption("event", QString()); a.Set("eventlock", false); }
    else if(a.Text("event").isEmpty()) a.SetOption("event", "COMMANDS_01");
    if(source != "dashboard") a.SetOption("link", QString());
    else if(a.Text("link").isEmpty()) a.SetOption("link", "headlights");
    //the limits are command keys for "sequential", else they are for autoanimate
    if(!a.Has("autoanimate")) { a.SetNumber(1, "0"); a.SetNumber(2, "0"); }
}
/* Another movement; degrees and lengths are different values */
static bool AnimSetMode(RoRSyntax::Animation &a, const QString &mode)
{
    const bool shifted = a.Shifts() && !a.Turns(), shift = mode.endsWith("-offset"), first = a.Option("mode").isEmpty();
    a.SetOption("mode", mode);
    if(first || shifted == shift) return false;
    const QString sign = a.Value(0) < 0.0 ? "-" : "";
    if(a.Has("autoanimate")) a.SetNumber(0, sign + (shift ? "0.0005" : "0.05"));
    else a.SetNumber(0, sign + (shift ? "0.1" : "90"));
    a.SetNumber(1, "0"); a.SetNumber(2, "0");
    return true;
}
static void AnimSetRunning(RoRSyntax::Animation &a, bool on)
{
    a.Set("autoanimate", on);
    if(!on) { a.Set("noflip", false); a.Set("bounce", false); }
    const QString sign = a.Value(0) < 0.0 ? "-" : "";
    if(on) a.SetNumber(0, sign + (a.Shifts() ? "0.0005" : "0.05"));
    else a.SetNumber(0, sign + (a.Shifts() ? "0.1" : "90"));
    a.SetNumber(1, "0"); a.SetNumber(2, "0");
}

/* A changed animation line; a comment behind the values, which RoR would
   read as part of the last one, moves to a line of its own above it.
   Returns why it is refused (empty: fine). */
static QString RoRStoreAnimation(NodeBeam *nb, int line, const RoRSyntax::Animation &a)
{
    const QString before = nb->RoRLine(line), after = a.Join();
    if(RoRSyntax::Args(before).value(0).toLower() != "add_animation") return QObject::tr("the line was changed elsewhere");
    const QStringList why = RoRSyntax::NewProblems("add_animation", before, after);
    if(!why.isEmpty()) return why.join("; ");
    if(a.comment.trimmed().size() > 1)
    {
        QStringList lines = nb->RoRWorkLines();
        lines[line] = after;
        lines.insert(line, a.comment);
        nb->SetRoRWorkLines(lines);
        nb->ReparseRoRElements();
    }
    else nb->RoRReplaceLine(line, after);
    return QString();
}

/* Key of the keyboard as RoR calls it (OIS: by the place on the keyboard) */
static QString RoRKeyName(const QKeyEvent *e)
{
    static const QHash<int, QString> special = {
        {Qt::Key_Up, "UP"}, {Qt::Key_Down, "DOWN"}, {Qt::Key_Left, "LEFT"}, {Qt::Key_Right, "RIGHT"}, {Qt::Key_PageUp, "PGUP"},
        {Qt::Key_PageDown, "PGDOWN"}, {Qt::Key_Home, "HOME"}, {Qt::Key_End, "END"}, {Qt::Key_Insert, "INSERT"}, {Qt::Key_Delete, "DELETE"} };
    const bool pad = e->modifiers() & Qt::KeypadModifier;
    if(pad && e->key() == Qt::Key_Slash) return "DIVIDE";
    if(pad && e->key() == Qt::Key_Enter) return "NUMPADENTER";
    if(!pad && special.contains(e->key())) return special.value(e->key());
    //scan codes 1-88, the same in OIS, Windows and (+8) X11
    static const char *names[] = { "", "ESCAPE", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "MINUS", "EQUALS", "BACK", "TAB",
        "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "LBRACKET", "RBRACKET", "RETURN", "LCONTROL", "A", "S", "D", "F", "G", "H", "J", "K", "L",
        "SEMICOLON", "APOSTROPHE", "GRAVE", "LSHIFT", "BACKSLASH", "Z", "X", "C", "V", "B", "N", "M", "COMMA", "PERIOD", "SLASH", "RSHIFT", "MULTIPLY",
        "LMENU", "SPACE", "CAPITAL", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "NUMLOCK", "SCROLL",
        "NUMPAD7", "NUMPAD8", "NUMPAD9", "SUBTRACT", "NUMPAD4", "NUMPAD5", "NUMPAD6", "ADD", "NUMPAD1", "NUMPAD2", "NUMPAD3", "NUMPAD0", "DECIMAL",
        "", "", "OEM_102", "F11", "F12" };
    int code = int(e->nativeScanCode());
#ifndef Q_OS_WIN
    code -= 8;
#endif
    return code > 0 && code < int(sizeof(names)/sizeof(names[0])) ? QString::fromLatin1(names[code]) : QString();
}

/* Events with this default key, for example "CTRL+F1" */
static QStringList RoREventsOfKey(const QString &key, Qt::KeyboardModifiers mods)
{
    QStringList out;
    for(const RoRSyntax::InputEvent &e : RoRSyntax::InputEvents)
    {
        QStringList k = QString::fromLatin1(e.key).split('+', Qt::SkipEmptyParts);
        if(k.isEmpty() || k.takeLast() != key) continue;
        if(k.contains("CTRL") == bool(mods & Qt::ControlModifier) && k.contains("SHIFT") == bool(mods & Qt::ShiftModifier)
           && k.contains("ALT") == bool(mods & Qt::AltModifier)) out << QString::fromLatin1(e.name);
    }
    return out;
}
static QString RoREventText(const QString &name)
{
    const RoRSyntax::InputEvent *e = RoRSyntax::FindEvent(name);
    if(!e) return name;
    const QString key = QString::fromLatin1(e->key);
    return name + "  -  " + QString::fromUtf8(e->text).left(60) + (key.isEmpty() || key == "None" ? QString() : "  [" + key + "]");
}

/* "Press a key...": the event of that key (several: the user chooses) */
static QString RoRAskKey(QWidget *parent)
{
    struct KeyDialog : public QDialog
    {
        QStringList found;
        QLabel *label = nullptr;
        using QDialog::QDialog;
        bool event(QEvent *ev) override
        {
            if(ev->type() == QEvent::ShortcutOverride) { ev->accept(); return true; }
            if(ev->type() == QEvent::KeyPress) { keyPressEvent(static_cast<QKeyEvent*>(ev)); return true; }   //also Tab
            return QDialog::event(ev);
        }
        void keyPressEvent(QKeyEvent *e) override
        {
            const QString key = RoRKeyName(e);
            Qt::KeyboardModifiers mods = e->modifiers();
            const bool modifier = e->key() == Qt::Key_Shift || e->key() == Qt::Key_Control || e->key() == Qt::Key_Alt || e->key() == Qt::Key_AltGr;
            if(modifier) return;   //Ctrl, Shift, Alt belong to the next key
            found = RoREventsOfKey(key, mods);
            if(!found.isEmpty()) { accept(); return; }
            label->setText(tr("Rigs of Rods uses this key for nothing.\nPress another one, close the window to cancel."));
        }
    };
    KeyDialog d(parent);
    d.setWindowTitle(QObject::tr("Press a key"));
    QVBoxLayout *v = new QVBoxLayout(&d);
    v->setContentsMargins(24, 20, 24, 20);
    d.label = new QLabel(QObject::tr("Press the key as in the game, also with Ctrl, Shift or Alt.\n(standard keys of Rigs of Rods)"));
    v->addWidget(d.label);
    if(d.exec() != QDialog::Accepted) return QString();
    if(d.found.size() == 1) return d.found.first();
    QMenu menu(parent);
    for(const QString &n : d.found) menu.addAction(RoREventText(n))->setData(n);
    QAction *a = menu.exec(QCursor::pos());
    return a ? a->data().toString() : QString();
}

/* What moves the prop: all sources RoR knows, in groups, with a search */
static QString RoRAskSource(QWidget *parent, const QString &current)
{
    QDialog d(parent);
    d.setWindowTitle(QObject::tr("What moves the prop?"));
    QVBoxLayout *v = new QVBoxLayout(&d);
    QLineEdit *search = new QLineEdit;
    search->setPlaceholderText(QObject::tr("Search ..."));
    search->setClearButtonEnabled(true);
    v->addWidget(search);
    QHBoxLayout *columns = new QHBoxLayout;
    columns->setSpacing(18);
    v->addLayout(columns);
    v->addStretch();
    static const QVector<QStringList> order = { {"Driving", "Gauges"}, {"Gear lever", "Boat", "Other"}, {"Aircraft", "Aircraft engine"} };
    QString result;
    struct Entry { QPushButton *button; QString text; QLabel *head; };
    auto entries = std::make_shared<QVector<Entry>>();
    for(const QStringList &groups : order)
    {
        QVBoxLayout *col = new QVBoxLayout;
        col->setSpacing(1);
        for(const QString &g : groups)
        {
            QLabel *head = new QLabel("<b>" + QObject::tr(g.toUtf8().constData()) + "</b>");
            head->setStyleSheet("color: #1f5f99; border-bottom: 1px solid #d5d5d5; padding-top: 4px;");
            col->addWidget(head);
            for(const RoRSyntax::AnimSource &s : RoRSyntax::AnimSources())
            {
                if(s.group != g) continue;
                QPushButton *b = new QPushButton;
                const QString id = s.id + (s.numbered ? "1" : "");
                b->setText(s.label + "   (" + s.id + (s.numbered ? "1, 2, ..." : "") + ")");
                b->setFlat(true);
                b->setAutoDefault(false);
                b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                b->setCheckable(true);
                b->setChecked(id == current || (s.numbered && RoRSyntax::FindAnimSource(current) == &s));
                b->setProperty("source", id);
                b->setStyleSheet("QPushButton { text-align: left; padding: 3px 6px; border: none; } QPushButton:hover { background: #eef4fb; }"
                                 "QPushButton:checked { background: #dbe9f6; font-weight: 600; }");
                if(!s.loText.isEmpty()) b->setToolTip(QObject::tr("from: %1\nto: %2").arg(s.loText, s.hiText));
                col->addWidget(b);
                entries->append({b, (s.label + " " + s.id + " " + g).toLower(), head});
                QObject::connect(b, &QPushButton::clicked, &d, [&d, &result, id]() { result = id; d.accept(); });
            }
        }
        col->addStretch();
        columns->addLayout(col);
    }
    QObject::connect(search, &QLineEdit::textChanged, &d, [entries](const QString &t)
    {
        QHash<QLabel*, bool> any;
        for(const Entry &e : *entries)
        {
            const bool show = e.text.contains(t.trimmed().toLower());
            e.button->setVisible(show);
            any[e.head] = any.value(e.head) || show;
        }
        for(auto it = any.constBegin(); it != any.constEnd(); ++it) it.key()->setVisible(it.value());
    });
    d.exec();
    return result;
}

/* Choice that the mouse wheel does not change while the panel is scrolled */
struct PanelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };

/* The animations of one prop as a table and the selected one in detail */
void MainWindow::BuildAnimationBlock(QVBoxLayout *bl)
{
    NodeBeam *nb = CurrentNodeBeam;
    const QVector<int> props = RoRPropLines(nb);
    if(props.isEmpty())
    {
        QLabel *l = new QLabel(tr("The vehicle has no props yet: add one first (Prop)."));
        l->setStyleSheet("color: #555;");
        bl->addWidget(l);
        return;
    }
    AnimProp = qBound(0, AnimProp, int(props.size()) - 1);
    const int prop = props.at(AnimProp);
    const QVector<int> lines = nb->RoROwnedLines(prop, "add_animation");
    AnimIndex = qBound(0, AnimIndex, qMax(0, int(lines.size()) - 1));
    auto refresh = [this]() { QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); }); };
    auto select = [this](int prop, int index)
    {
        StopAnimPreview();
        AnimProp = prop; AnimIndex = index;
        QTimer::singleShot(0, this, [this]() { UpdateListPanel(ListTabIndex("Meshes")); });
    };

    //the prop
    QHBoxLayout *ph = new QHBoxLayout;
    ph->addWidget(new QLabel(tr("Prop")));
    QComboBox *choose = new PanelCombo;
    for(int i=0; i<props.size(); i++)
    {
        const int n = nb->RoROwnedLines(props.at(i), "add_animation").size();
        choose->addItem(QString("%1: %2%3").arg(i + 1).arg(RoRPropName(nb, props.at(i)), n ? "   (" + QString::number(n) + ")" : QString()));
    }
    choose->setCurrentIndex(AnimProp);
    choose->setMinimumWidth(230);
    choose->setToolTip(tr("All props of the file, in brackets how many animations they have (line %1)").arg(prop + 1));
    QObject::connect(choose, QOverload<int>::of(&QComboBox::activated), this, [select](int i) { select(i, 0); });
    ph->addWidget(choose);
    ph->addStretch();
    bl->addLayout(ph);

    //its animations
    if(!lines.isEmpty())
    {
        QGridLayout *g = new QGridLayout;
        g->setHorizontalSpacing(10);
        g->setVerticalSpacing(3);
        const QString heads[] = { "#", QString(), tr("Moves with"), tr("Movement"), tr("At full value") };
        for(int c=0; c<5; c++) g->addWidget(new QLabel("<b>" + heads[c] + "</b>"), 0, c);
        for(int r=0; r<lines.size(); r++)
        {
            const int line = lines.at(r);
            const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(nb->RoRLine(line));
            QToolButton *num = new QToolButton;
            num->setText(QString::number(r + 1));
            num->setFixedSize(28, 24);
            num->setCheckable(true);
            num->setChecked(r == AnimIndex);
            num->setToolTip(tr("Line %1: %2").arg(line + 1).arg(nb->RoRLine(line).trimmed()));
            const int now = AnimProp;
            QObject::connect(num, &QToolButton::clicked, this, [select, now, r]() { select(now, r); });
            g->addWidget(num, r + 1, 0);
            QToolButton *del = new QToolButton;
            del->setText(QString::fromUtf8("\xC3\x97"));
            del->setFixedSize(24, 24);
            del->setToolTip(tr("Remove this animation (Undo: Ctrl+Z)"));
            QObject::connect(del, &QToolButton::clicked, this, [this, line, refresh]() { StopAnimPreview(); CurrentNodeBeam->RoRRemoveLine(line); refresh(); });
            g->addWidget(del, r + 1, 1);
            const RoRSyntax::AnimSource *s = AnimMainSource(a);
            g->addWidget(new QLabel(AnimSourceText(a).toHtmlEscaped()), r + 1, 2);
            g->addWidget(new QLabel(AnimModeText(a)), r + 1, 3);
            g->addWidget(new QLabel(s ? AnimAmount(a, s->hi) : QString("-")), r + 1, 4);
        }
        g->setColumnStretch(5, 1);
        bl->addLayout(g);
    }

    //templates
    struct Template { const char *label, *tip; QStringList lines; };
    const Template templates[] = {
        {"Gauge needle", "Turns with the revs; for a speedometer choose Speed", {"add_animation 230, 0, 0, source: tacho, mode: y-rotation"}},
        {"Pedal", "Tilts when the brake is pressed", {"add_animation -18, 0, 0, source: brakes, mode: x-rotation"}},
        {"Steering wheel", "Turns with the steering", {"add_animation 450, 0, 0, source: steeringwheel, mode: z-rotation"}},
        {"Gear lever", "Two animations: left - right and forward - back", {"add_animation 15, 0, 0, source: shifterman1, mode: z-rotation", "add_animation 33, 0, 0, source: shifterman2, mode: x-rotation"}},
        {"Switch (key)", "Goes on and off with a key", {"add_animation 19, 0, 0, source: event, mode: x-rotation, eventlock, event: COMMANDS_10"}},
        {"Runs all the time", "Keeps turning, one turn per second", {"add_animation 0.18, 0, 0, source: permanent, mode: z-rotation, autoanimate"}}
    };
    QGridLayout *tg = new QGridLayout;
    tg->setSpacing(4);
    int n = 0;
    for(const Template &t : templates)
    {
        QPushButton *b = new QPushButton("+ " + tr(t.label));
        b->setToolTip(tr(t.tip) + "\n\n" + t.lines.join("\n"));
        const QStringList add = t.lines;
        QObject::connect(b, &QPushButton::clicked, this, [this, prop, add, refresh]()
        {
            NodeBeam *nb = CurrentNodeBeam;
            StopAnimPreview();
            const int first = nb->RoROwnedLines(prop, "add_animation").size();
            for(const QString &line : add) nb->RoRInsertOwned(prop, line);
            AnimIndex = first;
            refresh();
        });
        tg->addWidget(b, n/3, n%3);
        n++;
    }
    tg->setColumnStretch(3, 1);
    bl->addLayout(tg);
    if(lines.isEmpty()) return;

    //the selected animation
    const int line = lines.at(AnimIndex);
    const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(nb->RoRLine(line));
    const RoRSyntax::AnimSource *source = AnimMainSource(a);
    const QStringList sources = a.Option("source");
    const bool running = a.Has("autoanimate"), shift = a.Shifts() && !a.Turns();
    auto store = [this, line, refresh](const std::function<void(RoRSyntax::Animation&)> &change) -> bool
    {
        RoRSyntax::Animation x = RoRSyntax::Animation::Parse(CurrentNodeBeam->RoRLine(line));
        const QString before = x.Join();
        change(x);
        if(x.Join() == before) return true;
        const QString why = RoRStoreAnimation(CurrentNodeBeam, line, x);
        if(!why.isEmpty()) { ui->statusBar->showMessage(why, 8000); return false; }
        refresh();
        return true;
    };
    QFrame *rule = new QFrame;
    rule->setFrameShape(QFrame::HLine);
    rule->setStyleSheet("color: #dddddd;");
    bl->addWidget(rule);
    QGridLayout *f = new QGridLayout;
    f->setHorizontalSpacing(8);
    f->setVerticalSpacing(5);
    int row = 0;
    auto addRow = [f, &row](const QString &label, const QList<QWidget*> &widgets)
    {
        f->addWidget(new QLabel(label), row, 0);
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(6);
        for(QWidget *w : widgets) h->addWidget(w);
        h->addStretch();
        f->addLayout(h, row, 1);
        row++;
    };
    auto hint = [](const QString &t) { QLabel *l = new QLabel(t); l->setStyleSheet("color: #555;"); return l; };
    auto number = [this, store](int part, const QString &value, int width = 80) -> QLineEdit*
    {
        QLineEdit *e = new QLineEdit(value);
        e->setFixedSize(width, 24);
        QObject::connect(e, &QLineEdit::editingFinished, e, [this, e, store, part, value]()
        {
            const QString t = e->text().trimmed();
            if(t == value) return;
            bool ok = false;
            t.toDouble(&ok);
            if(!ok) { ui->statusBar->showMessage(tr("'%1' is not a number (the decimal point is a dot)").arg(t), 8000); e->setText(value); return; }
            if(!store([part, t](RoRSyntax::Animation &x) { x.SetNumber(part, t); })) e->setText(value);
        });
        return e;
    };

    QToolButton *pick = new QToolButton;
    pick->setText(AnimSourceText(a).left(44) + QString("   ") + QString(QChar(0x25BE)));
    pick->setMinimumWidth(230);
    pick->setFixedHeight(26);
    pick->setToolTip(tr("What moves the prop: click to choose\nsource: %1").arg(a.Text("source")));
    QObject::connect(pick, &QToolButton::clicked, this, [this, store, a]()
    {
        const QString s = RoRAskSource(this, a.Text("source"));
        if(!s.isEmpty() && s != a.Text("source")) store([s](RoRSyntax::Animation &x) { AnimSetSource(x, s); });
    });
    const QString range = source && !source->loText.isEmpty() ? tr("%1 to %2").arg(source->loText, source->hiText) : QString();
    addRow(tr("Moves with"), {pick, hint(sources.size() == 1 ? range : QString())});
    int count = 0;
    if(sources.size() == 1) RoRSyntax::FindAnimSource(sources.first(), &count);
    if(source && source->numbered && sources.size() == 1)
    {
        QSpinBox *sb = new QSpinBox;
        sb->setRange(1, 50);
        sb->setValue(count);
        sb->setKeyboardTracking(false);
        const QString id = source->id;
        QObject::connect(sb, QOverload<int>::of(&QSpinBox::valueChanged), this, [store, id](int v) { store([id, v](RoRSyntax::Animation &x) { x.SetOption("source", id + QString::number(v)); }); });
        addRow(id == "gear" ? tr("Gear") : tr("Engine"), {sb, hint(id == "gear" ? QString() : tr("number of the engine, from 1"))});
    }
    if(sources.contains("event"))
    {
        QComboBox *ev = new PanelCombo;
        ev->setEditable(true);
        ev->setInsertPolicy(QComboBox::NoInsert);
        for(const RoRSyntax::InputEvent &e : RoRSyntax::InputEvents) ev->addItem(RoREventText(QString::fromLatin1(e.name)), QString::fromLatin1(e.name));
        ev->completer()->setFilterMode(Qt::MatchContains);
        ev->completer()->setCompletionMode(QCompleter::PopupCompletion);
        const QString value = a.Text("event").toUpper();
        ev->setCurrentIndex(ev->findData(value));
        if(ev->currentIndex() < 0) ev->setEditText(value);
        ev->lineEdit()->setCursorPosition(0);
        ev->setFixedWidth(300);
        ev->setToolTip(tr("Input of Rigs of Rods with its standard key, type to search"));
        auto apply = [ev, store, value]()
        {
            const QString t = ev->currentText().section(' ', 0, 0).trimmed().toUpper();
            if(t == value) return;
            if(!store([t](RoRSyntax::Animation &x) { x.SetOption("event", t); })) ev->setEditText(value);
        };
        QObject::connect(ev, QOverload<int>::of(&QComboBox::activated), ev, apply);
        QObject::connect(ev->lineEdit(), &QLineEdit::editingFinished, ev, apply);
        QPushButton *press = new QPushButton(tr("Press a key ..."));
        QObject::connect(press, &QPushButton::clicked, this, [this, store]()
        {
            const QString t = RoRAskKey(this);
            if(!t.isEmpty()) store([t](RoRSyntax::Animation &x) { x.SetOption("event", t); });
        });
        addRow(tr("Key"), {ev, press});
        QCheckBox *lock = new QCheckBox(tr("Switches on and off (eventlock)"));
        lock->setChecked(a.Has("eventlock"));
        QObject::connect(lock, &QCheckBox::toggled, this, [store](bool on) { store([on](RoRSyntax::Animation &x) { x.Set("eventlock", on); }); });
        addRow(QString(), {lock, hint(tr("off: only while the key is held"))});
    }
    if(sources.contains("dashboard"))
    {
        QComboBox *link = new PanelCombo;
        link->setEditable(true);
        link->addItems(RoRDashboardLinks(nb));
        const QString value = a.Text("link");
        link->setCurrentIndex(link->findText(value));
        if(link->currentIndex() < 0) link->setEditText(value);
        link->completer()->setFilterMode(Qt::MatchContains);
        link->completer()->setCompletionMode(QCompleter::PopupCompletion);
        link->setFixedWidth(230);
        link->setToolTip(tr("Value of the dashboard: lights are 0 or 1, rpm, speedo_kph, ... have their number"));
        auto apply = [link, store, value]()
        {
            const QString t = link->currentText().trimmed();
            if(t == value) return;
            if(t.isEmpty() || !RoRSyntax::IsValue(t) || !store([t](RoRSyntax::Animation &x) { x.SetOption("link", t); })) link->setEditText(value);
        };
        QObject::connect(link, QOverload<int>::of(&QComboBox::activated), link, apply);
        QObject::connect(link->lineEdit(), &QLineEdit::editingFinished, link, apply);
        addRow(tr("Value"), {link});
    }
    {
        QList<QWidget*> w;
        for(int k=0; k<6; k++)
        {
            if(k == 0) w << hint(tr("Turn"));
            if(k == 3) w << hint("  " + tr("Shift"));
            const QString mode = RoRSyntax::AnimModes().at(k);
            QToolButton *b = new QToolButton;
            b->setText(mode.left(1).toUpper());
            b->setFixedSize(28, 24);
            b->setCheckable(true);
            b->setChecked(a.Option("mode").contains(mode));
            b->setStyleSheet("QToolButton:checked { border: 1px solid #2f7fc1; background: #dbe9f6; font-weight: 600; }");
            static const char *axis[] = { "red", "green", "blue" };
            b->setToolTip(k < 3 ? tr("Turn around the %1 axis of the mesh (%2)\nOne movement per animation, for a second one add another").arg(tr(axis[k]), mode)
                                : tr("Shift %1 (%2)\nOne movement per animation, for a second one add another")
                                  .arg(k == 3 ? tr("from the reference node towards the X node") : k == 4 ? tr("from the reference node towards the Y node") : tr("away from the plane of the nodes"), mode));
            QObject::connect(b, &QToolButton::clicked, this, [this, store, mode, b]()
            {
                bool other = false;
                store([mode, &other](RoRSyntax::Animation &x) { if(x.Text("mode") != mode) other = AnimSetMode(x, mode); });
                b->setChecked(true);
                if(other) ui->statusBar->showMessage(tr("Degrees and lengths are different values: set to a usual one, adjust it"), 8000);
            });
            w << b;
        }
        addRow(tr("Movement"), w);
    }
    {
        QString text;
        const double hi = source ? source->hi : 1.0;
        if(running)
        {
            const double speed = qAbs(a.Value(0)*hi*2000.0);
            text = AnimAmount(a, hi);
            if(!shift && speed > 0.0) text += tr(", one turn in %1 s").arg(AnimNumber(360.0/speed, 2));
        }
        else
        {
            text = AnimAmount(a, hi);
            if(shift && !a.Text("mode").startsWith('z')) text += tr(" x the distance of the nodes");
            else if(shift) text += " m";
            if(source && !source->hiText.isEmpty()) text = source->hiText + ": " + text;
        }
        QLineEdit *e = number(0, a.Number(0));
        e->setToolTip(tr("Ratio: the value of the source is multiplied with it. The other direction: the other sign"));
        addRow(running ? tr("Speed") : tr("Full value"), {e, hint(text)});
    }
    {
        QCheckBox *run = new QCheckBox(tr("Keeps running (autoanimate)"));
        run->setChecked(running);
        QObject::connect(run, &QCheckBox::toggled, this, [this, store](bool on)
        {
            if(store([on](RoRSyntax::Animation &x) { AnimSetRunning(x, on); }))
                ui->statusBar->showMessage(on ? tr("The value is a speed now: set to a usual one, adjust it") : tr("The value is the way now: set to a usual one, adjust it"), 8000);
        });
        addRow(QString(), {run, hint(running ? QString() : tr("the value is then a speed"))});
    }
    if(sources.contains("sequential") && !running)
    {
        QLineEdit *up = number(1, a.Number(1), 60), *down = number(2, a.Number(2), 60);
        addRow(tr("Command keys"), {up, hint(tr("up")), down, hint(tr("down;  0 and 0: the gears of the engine"))});
    }
    else if(running)
    {
        addRow(tr("Limits"), {number(1, a.Number(1), 60), hint(tr("to")), number(2, a.Number(2), 60),
                              hint(shift ? tr("0: -10 / 10") : tr("0: -180\xC2\xB0 / 180\xC2\xB0 (full turns)"))});
        QComboBox *end = new PanelCombo;
        end->addItems({tr("jumps to the other limit"), tr("stops (noflip)"), tr("turns round (noflip, bounce)")});
        end->setCurrentIndex(!a.Has("noflip") ? 0 : a.Has("bounce") ? 2 : 1);
        QObject::connect(end, QOverload<int>::of(&QComboBox::activated), this, [store](int i)
        { store([i](RoRSyntax::Animation &x) { x.Set("noflip", i > 0); x.Set("bounce", i == 2); }); });
        addRow(tr("At the limit"), {end});
    }
    else if(a.Value(1) != 0.0 || a.Value(2) != 0.0)
    {
        QPushButton *zero = new QPushButton(tr("Set to 0, 0"));
        QObject::connect(zero, &QPushButton::clicked, this, [store]() { store([](RoRSyntax::Animation &x) { x.SetNumber(1, "0"); x.SetNumber(2, "0"); }); });
        addRow(tr("Limits"), {hint(a.Number(1) + ", " + a.Number(2) + "   " + tr("work only with \"Keeps running\"")), zero});
    }
    f->setColumnStretch(1, 1);
    bl->addLayout(f);
    QLabel *text = new QLabel(nb->RoRLine(line).trimmed());
    text->setWordWrap(true);
    text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->setStyleSheet("background: #263033; color: #cfe3ee; padding: 5px; font-family: Consolas, 'DejaVu Sans Mono', monospace;");
    text->setToolTip(tr("Line %1 of the file").arg(line + 1));
    bl->addWidget(text);
    const QVector<RoRLineProblem> bad = RoRSyntax::LineProblems("add_animation", nb->RoRLine(line));
    if(!bad.isEmpty())
    {
        QStringList t;
        for(const RoRLineProblem &p : bad) t << p.Message();
        QLabel *l = new QLabel(t.join("\n"));
        l->setWordWrap(true);
        l->setStyleSheet("color: #b02020;");
        bl->addWidget(l);
    }
}

/* The bar "Try it" at the bottom of the 3D view: moves the prop with the
   selected animation as the game would; the file does not change */
void MainWindow::BuildAnimBar()
{
    GLWidget *view = glWidgetViews[0];
    QFrame *bar = new RoundedOverlayFrame(view);
    AnimBar = bar;
    bar->setObjectName("animBar");
    bar->setStyleSheet("QFrame#animBar { background: #ffffff; border: 1px solid #b0b0b0; border-radius: 5px; } QLabel { color: #333; background: transparent; border: none; }");
    QHBoxLayout *h = new QHBoxLayout(bar);
    h->setContentsMargins(10, 5, 10, 5);
    h->setSpacing(8);
    h->addWidget(new QLabel("<b>" + tr("Try it") + "</b>"));
    AnimLow = new QLabel;
    h->addWidget(AnimLow);
    AnimSlider = new QSlider(Qt::Horizontal);
    AnimSlider->setRange(0, 1000);
    AnimSlider->setMinimumWidth(120);
    h->addWidget(AnimSlider, 1);
    AnimHigh = new QLabel;
    h->addWidget(AnimHigh);
    AnimText = new QLabel;
    h->addWidget(AnimText);
    AnimPlay = new QPushButton(tr("Play"));
    AnimPlay->setCheckable(true);
    h->addWidget(AnimPlay);
    QPushButton *reset = new QPushButton(tr("Reset"));
    h->addWidget(reset);
    AnimTimer = new QTimer(this);
    AnimTimer->setInterval(30);
    QObject::connect(AnimSlider, &QSlider::valueChanged, this, [this]() { AnimOn = true; ShowAnimPreview(0.0); });
    QObject::connect(AnimPlay, &QPushButton::toggled, this, [this](bool on)
    {
        if(!on) { AnimTimer->stop(); return; }
        AnimOn = true;
        AnimUp = true;
        AnimClock.start();
        AnimTimer->start();
    });
    QObject::connect(reset, &QPushButton::clicked, this, [this]() { StopAnimPreview(); UpdateAnimBar(); });
    QObject::connect(AnimTimer, &QTimer::timeout, this, [this]()
    {
        const double seconds = qMin(0.1, AnimClock.restart()/1000.0);
        const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(CurrentNodeBeam->RoRLine(CurrentAnimLine()));
        if(!a.Has("autoanimate"))
        {
            //there and back in 3 seconds each
            int v = AnimSlider->value() + (AnimUp ? 1 : -1)*qRound(seconds*1000.0/3.0);
            if(v >= 1000) { v = 1000; AnimUp = false; }
            if(v <= 0) { v = 0; AnimUp = true; }
            const QSignalBlocker b(AnimSlider);
            AnimSlider->setValue(v);
        }
        ShowAnimPreview(seconds);
    });
    struct Watcher : public QObject
    {
        std::function<void()> place;
        bool eventFilter(QObject *, QEvent *e) override { if(e->type() == QEvent::Resize || e->type() == QEvent::Show) place(); return false; }
    };
    Watcher *w = new Watcher;
    w->setParent(bar);
    w->place = [view, bar]()
    {
        const int width = qMin(view->width() - 16, 760), height = bar->sizeHint().height();
        bar->setGeometry((view->width() - width)/2, view->height() - height - 10, qMax(100, width), height);
        bar->raise();
    };
    view->installEventFilter(w);
    AnimBarPlace = w->place;
    bar->hide();
}

/* Line of the animation shown in the panel (-1: none) */
int MainWindow::CurrentAnimLine() const
{
    const QVector<int> props = RoRPropLines(CurrentNodeBeam);
    if(AnimProp < 0 || AnimProp >= props.size()) return -1;
    return CurrentNodeBeam->RoROwnedLines(props.at(AnimProp), "add_animation").value(AnimIndex, -1);
}

void MainWindow::StopAnimPreview()
{
    AnimOn = false;
    if(AnimTimer) AnimTimer->stop();
    if(AnimPlay) { const QSignalBlocker b(AnimPlay); AnimPlay->setChecked(false); }
    AnimMotion = RoRSyntax::AnimState();
    AnimRest = true;
    if(CurrentNodeBeam && CurrentNodeBeam->RoRPreviewLine >= 0) { CurrentNodeBeam->RoRPreviewLine = -1; RefreshGLViews(); }
}

/* Texts and place of the bar for the animation in the panel; without one
   (or another tab on top) it is hidden */
void MainWindow::UpdateAnimBar()
{
    if(!AnimBar) return;
    const int which = ListTabIndex("Meshes");
    const int line = LeftStackWidget && LeftStackWidget->currentWidget() == ListViews[which] ? CurrentAnimLine() : -1;
    if(line < 0) { StopAnimPreview(); AnimBar->hide(); return; }
    const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(CurrentNodeBeam->RoRLine(line));
    const RoRSyntax::AnimSource *s = AnimMainSource(a);
    AnimLow->setText(s ? s->loText : QString());
    AnimHigh->setText(s ? s->hiText : QString());
    const bool fixed = !s || s->lo == s->hi;       //permanent: nothing to slide
    AnimSlider->setVisible(!fixed);
    AnimPlay->setVisible(!fixed || a.Has("autoanimate"));
    if(AnimRest)
    {
        //the place where the source does nothing, "keeps running": full
        const QSignalBlocker b(AnimSlider);
        const double rest = fixed ? 0.0 : a.Has("autoanimate") ? 1.0 : qBound(0.0, -s->lo/(s->hi - s->lo), 1.0);
        AnimSlider->setValue(qRound(rest*1000.0));
        AnimRest = false;
    }
    ShowAnimPreview(0.0);
    AnimBar->show();
    if(AnimBarPlace) AnimBarPlace();
}

/* Where the prop is with the value of the slider, seconds after the last call */
void MainWindow::ShowAnimPreview(double seconds)
{
    NodeBeam *nb = CurrentNodeBeam;
    const int line = CurrentAnimLine();
    if(line < 0) { StopAnimPreview(); return; }
    const RoRSyntax::Animation a = RoRSyntax::Animation::Parse(nb->RoRLine(line));
    const RoRSyntax::AnimSource *s = AnimMainSource(a);
    const double value = s ? s->lo + (s->hi - s->lo)*AnimSlider->value()/1000.0 : 0.0;
    AnimText->setText("<b>" + AnimAmount(a, value) + "</b>");
    if(!AnimOn) { if(nb->RoRPreviewLine >= 0) { nb->RoRPreviewLine = -1; RefreshGLViews(); } return; }
    const int prop = RoRPropLines(nb).value(AnimProp, -1);
    for(const RoRMeshMarker &m : nb->RoRExtra.MeshMarkers)
    {
        if(m.Flexbody || m.Line != prop) continue;
        const double rot0[3] = { m.RotX, m.RotY, m.RotZ }, off0[3] = { m.OffsetX, m.OffsetY, m.OffsetZ };
        double rot[3], off[3];
        RoRSyntax::Animate(a, value, seconds, rot0, off0, AnimMotion, rot, off);
        for(int k=0; k<3; k++) { nb->RoRPreviewRotation[k] = float(rot[k]); nb->RoRPreviewOffset[k] = float(off[k]); }
        nb->RoRPreviewLine = prop;
    }
    RefreshGLViews();
}

void MainWindow::ShowListBlock(int which, const QString &key)
{
    ListHighlight[which] = key;
    setProperty(QString("listScroll%1").arg(which).toLatin1().constData(), true);
    QWidget *top = ListTopPages[which];
    if(top && ui->EditorTab->currentWidget() != top)
    {
        const int i = ui->EditorTab->indexOf(top);
        if(i >= 0 && ui->EditorTab->isTabVisible(i)) ui->EditorTab->setCurrentIndex(i);
    }
    if(LeftStackWidget && ListViews[which]) LeftStackWidget->setCurrentWidget(ListViews[which]);
    UpdateListPanel(which);
}

void MainWindow::UpdateListPanel(int which)
{
    QScrollArea *view = ListViews[which];
    if(!view) return;
    //only while it is shown (cheap otherwise)
    if(!LeftStackWidget || LeftStackWidget->currentWidget() != view) return;
    NodeBeam *nb = CurrentNodeBeam;
    const QString tab = ListTabName(which);
    const int scroll = view->verticalScrollBar()->value();
    QWidget *page = new QWidget;
    QVBoxLayout *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);
    if(nb->RoRExtra.Info.WorkText.isEmpty())
    {
        QLabel *l = new QLabel(tr("No Rigs of Rods vehicle open.\n\nFile > Open Rigs of Rods ..."));
        l->setStyleSheet("color: #555;");
        v->addWidget(l);
        v->addStretch();
        view->setWidget(page);
        return;
    }
    auto refresh = [this]() { QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); }); };
    QFrame *marked = nullptr;
    int shownBlocks = 0;
    //the movement directly below the props it belongs to
    QVector<ListDef> blocks = ListDefs(which);
    for(int i=2; i<blocks.size(); i++) if(blocks.at(i).key == "animations") blocks.move(i, 1);
    for(const ListDef &d : blocks)
    {
        const bool buoy = d.key == "buoyancy";
        const auto lines = buoy ? QVector<QPair<int, QString>>() : ListLines(nb, d);
        const int buoyant = buoy ? BuoyantTriangles(nb) : 0;
        const bool present = buoy ? buoyant > 0 : !lines.isEmpty();
        //Hydraulics ... Meshes: a missing type only after its button was clicked
        if(which >= 2 && !present && ListHighlight[which] != d.key) continue;
        shownBlocks++;
        QFrame *box = new QFrame;
        box->setObjectName("lsBlock");
        const bool mark = ListHighlight[which] == d.key;
        if(mark) marked = box;
        box->setStyleSheet(QString("QFrame#lsBlock { background: %1; border: %2; border-radius: 5px; }")
                           .arg(present ? "#ffffff" : "#fbfbfb", mark ? "2px solid #2f7fc1" : (present ? "1px solid #c9c9c9" : "1px solid #d4d4d4")));
        QVBoxLayout *bl = new QVBoxLayout(box);
        bl->setContentsMargins(9, 6, 9, 8);
        bl->setSpacing(4);
        QHBoxLayout *head = new QHBoxLayout;
        head->addWidget(new QLabel("<b>" + tr(d.title.toUtf8().constData()).toHtmlEscaped() + "</b>"));
        QLabel *badge = new QLabel(present ? (buoy ? tr("%1 triangles").arg(buoyant) : tr("%1 in the vehicle").arg(lines.size())) : tr("not in the vehicle"));
        badge->setStyleSheet(present ? "color: #1e6b34; background: #dff3e5; border: 1px solid #9fd3ae; border-radius: 8px; padding: 0 6px;"
                                     : "color: #555; background: #eeeeee; border: 1px solid #d0d0d0; border-radius: 8px; padding: 0 6px;");
        head->addWidget(badge);
        head->addStretch();
        bl->addLayout(head);
        if(buoy)
        {
            QLabel *info = new QLabel(tr("Skin triangles with the option b float (buoyancy and drag); p and u are further RoR buoyancy options.\n"
                                         "The buttons work on the triangles whose 3 nodes are selected."));
            info->setWordWrap(true);
            info->setStyleSheet("color: #555;");
            bl->addWidget(info);
            QHBoxLayout *bb = new QHBoxLayout;
            QPushButton *make = new QPushButton(tr("Make buoyant (b)"));
            QPushButton *unmake = new QPushButton(tr("Remove buoyancy"));
            QPushButton *show = new QPushButton(tr("Show buoyant skin"));
            show->setCheckable(true);
            show->setChecked(nb->RoRView.Buoyancy);
            bb->addWidget(make); bb->addWidget(unmake); bb->addWidget(show); bb->addStretch();
            bl->addLayout(bb);
            auto change = [this, refresh](bool on)
            {
                NodeBeam *nb = CurrentNodeBeam;
                QSet<QString> sel;
                for(int i : nb->SelectedNodes) if(i >= 0 && i < nb->Nodes.size()) sel.insert(nb->Nodes.at(i).NodeName);
                if(sel.isEmpty()) { ui->statusBar->showMessage(tr("Select the nodes of the skin triangles first"), 8000); return; }
                int changed = 0;
                for(int l : nb->RoRSectionLineNumbers("cab"))
                {
                    RoRTokenLine t = RoRTokenize(nb->RoRLine(l));
                    if(t.tok.size() < 3) continue;
                    bool all = true;
                    for(int k=0; k<3; k++) { QString n = t.tok.at(k); if(n.startsWith('-')) n.remove(0, 1); if(!sel.contains(n)) all = false; }
                    if(!all) continue;
                    QString o = t.tok.value(3);
                    if(o == "n") o.clear();
                    if(on) { if(o.contains('b')) continue; o += 'b'; }
                    else { const QString before = o; o.remove('b'); o.remove('p'); o.remove('u'); if(o == before) continue; }
                    RoRSetToken(t, 3, o.isEmpty() ? QString("n") : o);
                    nb->RoRReplaceLine(l, RoRJoin(t), false);
                    changed++;
                }
                nb->ReparseRoRElements();
                ui->statusBar->showMessage(on ? tr("%1 triangles buoyant").arg(changed) : tr("Buoyancy removed from %1 triangles").arg(changed), 8000);
                refresh();
            };
            QObject::connect(make, &QPushButton::clicked, this, [change]() { change(true); });
            QObject::connect(unmake, &QPushButton::clicked, this, [change]() { change(false); });
            QObject::connect(show, &QPushButton::toggled, this, [this](bool on) { CurrentNodeBeam->RoRView.Buoyancy = on; SaveRoRViewOptions(); RefreshGLViews(); });
            v->addWidget(box);
            continue;
        }
        if(d.key == "animations")
        {
            BuildAnimationBlock(bl);
            v->addWidget(box);
            continue;
        }
        if(d.cols.isEmpty())   //skin: too many lines for a table
        {
            QLabel *info = new QLabel(tr("%1 skin triangles. Options of the triangles: Beams and Boat tab; the triangles are drawn in the 3D view.").arg(lines.size()));
            info->setWordWrap(true);
            info->setStyleSheet("color: #555;");
            bl->addWidget(info);
            QHBoxLayout *ab = new QHBoxLayout;
            QPushButton *add = new QPushButton(tr("+ Triangle (pick 3 nodes)"));
            ab->addWidget(add);
            ab->addStretch();
            bl->addLayout(ab);
            const QString key = d.key;
            QObject::connect(add, &QPushButton::clicked, this, [this, which, key, tab]()
            {
                ListHighlight[which] = key;
                StartRoRCreate(ListSpecIndex(tab, ListDefOf(which, key).spec));
            });
            v->addWidget(box);
            continue;
        }
        QGridLayout *g = new QGridLayout;
        g->setHorizontalSpacing(6);
        g->setVerticalSpacing(3);
        if(!lines.isEmpty())
        {
            g->addWidget(new QLabel("<b>#</b>"), 0, 0);
            for(int c=0; c<d.cols.size(); c++)
                if(d.cols.at(c).kind != 'n') g->addWidget(new QLabel("<b>" + tr(d.cols.at(c).header.toUtf8().constData()) + "</b>"), 0, c + 2);
        }
        for(int r=0; r<lines.size(); r++)
        {
            const int line = lines.at(r).first;
            const QString sec = lines.at(r).second;
            const QStringList tok = RoRTokenize(nb->RoRLine(line)).tok;
            QToolButton *num = new QToolButton;
            num->setText(QString::number(r + 1));
            num->setFixedSize(28, 24);
            num->setCheckable(true);
            num->setChecked(nb->RoRGlowLine == line);
            num->setToolTip(tr("Light it up in 3D and select its nodes (line %1); click again: off").arg(line + 1));
            g->addWidget(num, r + 1, 0);
            int nodeCount = 0, nodeFirst = 0;
            num->setToolTip(tr("Line %1: %2").arg(line + 1).arg(nb->RoRLine(line).trimmed()));
            QVector<QPair<QString, QString>> newValues;   //values for new entries from this row
            for(int c=0; c<d.cols.size(); c++)
            {
                const ListCol &col = d.cols.at(c);
                if(col.kind == 'n')
                {
                    //nodes: in the tooltip of the number (keeps the table narrow)
                    nodeCount = col.tok;
                    nodeFirst = col.width;
                    num->setToolTip(tr("Nodes: %1\nClick: light it up in 3D and select its nodes (line %2); again: off")
                                    .arg(tok.mid(nodeFirst, col.tok).join(", ")).arg(line + 1));
                    continue;
                }
                if(col.kind == 'a')
                {
                    const int n = nb->RoROwnedLines(line, "add_animation").size();
                    QToolButton *b = new QToolButton;
                    b->setText(n ? QString::number(n) : QString("+"));
                    b->setFixedSize(32, 24);
                    b->setToolTip(n ? tr("Animations of this prop: show them") : tr("The prop does not move: add an animation"));
                    if(n) b->setStyleSheet("QToolButton { border: 1px solid #2f7fc1; background: #dbe9f6; border-radius: 3px; font-weight: 600; }");
                    QObject::connect(b, &QToolButton::clicked, this, [this, line, which]()
                    {
                        StopAnimPreview();
                        AnimProp = qMax(0, int(RoRPropLines(CurrentNodeBeam).indexOf(line)));
                        AnimIndex = 0;
                        QTimer::singleShot(0, this, [this, which]() { ShowListBlock(which, "animations"); });
                    });
                    g->addWidget(b, r + 1, c + 2);
                    continue;
                }
                const int k = ListColTok(col, sec);
                const bool group = col.kind == 'g';
                const bool rest = col.kind == 'r';
                const int detacher = group ? nb->RoRLineDetacher(line) : 0;
                const QString value = group ? (detacher ? QString::number(detacher) : QString()) : rest ? RoRRest(RoRTokenize(nb->RoRLine(line)), k) : tok.value(k);
                if(!col.field.isEmpty() && !value.isEmpty()) newValues << qMakePair(col.field, value);
                auto store = [this, line, k, value, rest, group, refresh](const QString &text) -> bool
                {
                    const QString t = text.trimmed();
                    if(t == value) return true;
                    if(group)
                    {
                        bool ok = true;
                        const int g = t.isEmpty() ? 0 : t.toInt(&ok);
                        if(!ok) { ui->statusBar->showMessage(tr("'%1': a detacher group is a whole number").arg(t), 8000); return false; }
                        CurrentNodeBeam->RoRSetLineDetacher(line, g);
                        refresh();
                        return true;
                    }
                    const QString why = rest ? RoRChangeRest(CurrentNodeBeam, line, k, t) : RoRChangeValue(CurrentNodeBeam, line, k, t);
                    if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(t, why), 8000); return false; }
                    refresh();
                    return true;
                };
                const RoRSectionDef def = RoRSyntax::Section(RoRLineSection(nb, line), tok);
                const QString fieldTip = group ? RoRDetacherTip() : rest ? def.restLabel + ":\n" + def.words.join(", ")
                                              : (k >= 0 && k < def.fields.size() ? RoRFieldTip(def.fields.at(k)) : QString());
                if(col.kind == 'c')
                {
                    struct NoWheelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };
                    QComboBox *cb = new NoWheelCombo;
                    cb->setEditable(true);
                    cb->addItems(col.options);
                    int idx = -1;
                    for(int o=0; o<cb->count(); o++) if(cb->itemText(o).section(' ', 0, 0) == value) idx = o;
                    if(idx >= 0) cb->setCurrentIndex(idx); else cb->setEditText(value);
                    cb->setFixedSize(col.width + 24, 24);
                    cb->setToolTip(fieldTip);
                    auto apply = [cb, store, value]()
                    {
                        const QString t = cb->currentText().section(' ', 0, 0);
                        if(!store(t)) { cb->setEditText(value); }
                    };
                    QObject::connect(cb, QOverload<int>::of(&QComboBox::activated), cb, apply);
                    QObject::connect(cb->lineEdit(), &QLineEdit::editingFinished, cb, apply);
                    g->addWidget(cb, r + 1, c + 2);
                }
                else
                {
                    QLineEdit *le = new QLineEdit(value);
                    le->setCursorPosition(0);   //a longer value: its beginning
                    le->setFixedSize(col.width + 10, 24);
                    le->setToolTip(value.size() > 5 ? value + "\n" + fieldTip : fieldTip);
                    QObject::connect(le, &QLineEdit::editingFinished, le, [le, value, store]()
                    {
                        if(!store(le->text())) { le->setText(value); }
                    });
                    g->addWidget(le, r + 1, c + 2);
                }
            }
            //select the nodes of the row (only node names: rail groups list "up to 60")
            QStringList nodes;
            for(QString n : tok.mid(nodeFirst, nodeCount)) { if(n.startsWith('-')) n.remove(0, 1); if(!n.isEmpty()) nodes << n; }
            QObject::connect(num, &QToolButton::clicked, this, [this, nodes, line, which, newValues]()
            {
                NodeBeam *nb = CurrentNodeBeam;
                //new entries take the values of this row
                for(const auto &f : newValues) if(QLineEdit *e = RoRCreateValues.value(f.first)) e->setText(f.second);
                //its animations in the block below
                const int prop = RoRPropLines(nb).indexOf(line);
                if(prop >= 0 && prop != AnimProp) { StopAnimPreview(); AnimProp = prop; AnimIndex = 0; }
                //light it up in 3D (click again: off)
                const bool off = nb->RoRGlowLine == line;
                nb->RoRGlowLine = off ? -1 : line;
                nb->RoRGlowNodes.clear();
                nb->RoRGlowShape = 0;
                if(!off) for(QString n : nodes) { if(n.startsWith('-')) n.remove(0, 1); nb->RoRGlowNodes << n; }
                QTimer::singleShot(0, this, [this, which]() { UpdateListPanel(which); });
                nb->SelectedNodes.clear();
                if(off) { UpdateSelection(); RefreshGLViews(); return; }
                for(QString n : nodes)
                {
                    if(n.startsWith('-')) n.remove(0, 1);
                    for(int i=0; i<nb->Nodes.size(); i++) if(nb->Nodes.at(i).NodeName == n) { nb->SelectedNodes << i; break; }
                }
                UpdateSelection();
                RefreshGLViews();
            });
            QToolButton *del = new QToolButton;
            del->setText(QString::fromUtf8("\xC3\x97"));   //multiplication sign
            del->setFixedSize(24, 24);
            del->setToolTip(tr("Remove this line (Undo: Ctrl+Z)"));
            g->addWidget(del, r + 1, 1);   //next to the number: always in view
            QObject::connect(del, &QToolButton::clicked, this, [this, line]()
            {
                CurrentNodeBeam->RoRGlowLine = -1;
                CurrentNodeBeam->RoRGlowNodes.clear();
                StopAnimPreview();
                CurrentNodeBeam->RoRRemoveLine(line);   //with the lines that belong to it (forset, add_animation)
                QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); });
            });
        }
        g->setColumnStretch(d.cols.size() + 3, 1);
        bl->addLayout(g);
        const QStringList specs = ListSpecNames(d);
        const QString key = d.key;
        QGridLayout *ab = new QGridLayout;
        ab->setSpacing(4);
        for(int n=0; n<specs.size(); n++)
        {
            const int index = ListSpecIndex(tab, specs.at(n));
            if(index < 0) { continue; }
            const RoRCreateSpec spec = RoRCreateSpecs().value(index);
            QPushButton *add = new QPushButton(specs.size() > 1 ? "+ " + tr(spec.label.toUtf8().constData()) : spec.steps.isEmpty() ? tr("+ Add") : spec.steps.size() == 1 ? tr("+ Add (pick 1 node)")
                                                                    : tr("+ Add (pick %1 nodes)").arg(spec.steps.size()));
            add->setToolTip(spec.tip + (spec.steps.isEmpty() ? QString() : "\n" + tr("Click: %1").arg(spec.steps.join(", "))));
            ab->addWidget(add, n/4, n%4);
            QObject::connect(add, &QPushButton::clicked, this, [this, which, key, index]()
            {
                ListHighlight[which] = key;
                StartRoRCreate(index);
            });
        }
        ab->setColumnStretch(4, 1);
        bl->addLayout(ab);
        v->addWidget(box);
    }
    if(!shownBlocks)
    {
        QLabel *l = new QLabel(tr("The vehicle has none of these yet.\n\nClick a type above, then the nodes in the 3D view."));
        l->setWordWrap(true);
        l->setStyleSheet("color: #555;");
        v->addWidget(l);
    }
    v->addStretch();
    view->setWidget(page);
    if(tab == "Meshes") UpdateAnimBar();
    //wide enough for the tables (the splitter gives the left side that much)
    const int need = qMin(page->sizeHint().width() + view->verticalScrollBar()->sizeHint().width() + 12, 760);
    QTimer::singleShot(0, this, [this, need]()
    {
        QSplitter *splitter = qobject_cast<QSplitter*>(ui->frame->parentWidget());
        if(!splitter || splitter->count() < 2) return;
        QList<int> sizes = splitter->sizes();
        const int total = sizes.at(0) + sizes.at(1);
        const int want = qMin(need, total*55/100);
        if(sizes.at(0) >= want) return;
        splitter->setSizes(QList<int>() << want << total - want);
    });
    view->verticalScrollBar()->setValue(scroll);
    const QByteArray propName = QString("listScroll%1").arg(which).toLatin1();
    const char *prop = propName.constData();
    if(property(prop).toBool() && marked)
    {
        setProperty(prop, false);
        QPointer<QFrame> box = marked;
        QTimer::singleShot(0, this, [view, box]()
        {
            if(!box) return;
            view->ensureWidgetVisible(box, 0, 12);
            view->horizontalScrollBar()->setValue(0);   //only up/down
        });
    }
}

/* ===== Wheels tab (RoR mode): wheels and axles as tables on the left =====
   One block per wheel section of the file, edited in place; click the number:
   the wheel lights up, its nodes are selected and new wheels take its values */
void MainWindow::UpdateWheelsPanel()
{
    QScrollArea *view = RoRWheelsView;
    if(!view || !LeftStackWidget || LeftStackWidget->currentWidget() != view) return;
    NodeBeam *nb = CurrentNodeBeam;
    const int scroll = view->verticalScrollBar()->value();
    QWidget *page = new QWidget;
    QVBoxLayout *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);
    if(nb->RoRExtra.Info.WorkText.isEmpty())
    {
        QLabel *l = new QLabel(tr("No Rigs of Rods vehicle open.\n\nFile > Open Rigs of Rods ..."));
        l->setStyleSheet("color: #555;");
        v->addWidget(l);
        v->addStretch();
        view->setWidget(page);
        return;
    }
    auto refresh = [this]() { QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); }); };
    //RoR wheel number (all wheel sections in file order) of a line
    QHash<int, int> wheelOfLine;
    for(int i=0; i<nb->RoRElementCount(RoRWheelKind); i++) wheelOfLine.insert(nb->RoRElementLine(RoRWheelKind, i), i);
    QFrame *marked = nullptr;
    auto block = [&](const QString &key, const QString &title, int count) -> QVBoxLayout*
    {
        QFrame *box = new QFrame;
        box->setObjectName("whBlock");
        const bool mark = WheelsHighlight == key;
        if(mark) marked = box;
        box->setStyleSheet(QString("QFrame#whBlock { background: %1; border: %2; border-radius: 5px; }")
                           .arg(count ? "#ffffff" : "#fbfbfb", mark ? "2px solid #2f7fc1" : (count ? "1px solid #c9c9c9" : "1px solid #d4d4d4")));
        QVBoxLayout *bl = new QVBoxLayout(box);
        bl->setContentsMargins(9, 6, 9, 8);
        bl->setSpacing(4);
        QHBoxLayout *head = new QHBoxLayout;
        head->addWidget(new QLabel("<b>" + title.toHtmlEscaped() + "</b>"));
        QLabel *badge = new QLabel(count ? tr("%1 in the vehicle").arg(count) : tr("not in the vehicle"));
        badge->setStyleSheet(count ? "color: #1e6b34; background: #dff3e5; border: 1px solid #9fd3ae; border-radius: 8px; padding: 0 6px;"
                                   : "color: #555; background: #eeeeee; border: 1px solid #d0d0d0; border-radius: 8px; padding: 0 6px;");
        head->addWidget(badge);
        head->addStretch();
        bl->addLayout(head);
        v->addWidget(box);
        return bl;
    };
    auto removeButton = [this](int line) -> QToolButton*
    {
        QToolButton *del = new QToolButton;
        del->setText(QString::fromUtf8("\xC3\x97"));   //multiplication sign
        del->setFixedSize(24, 24);
        del->setToolTip(tr("Remove this line (Undo: Ctrl+Z)"));
        QObject::connect(del, &QToolButton::clicked, this, [this, line]()
        {
            CurrentNodeBeam->RoRGlowLine = -1;
            CurrentNodeBeam->RoRGlowNodes.clear();
            CurrentNodeBeam->RoRSelectedKind = RoRNone;
            CurrentNodeBeam->RoRRemoveLines(QVector<int>() << line);
            QTimer::singleShot(0, this, [this]() { UpdateRoRAll(); RefreshGLViews(); UndoCheckpoint(); });
        });
        return del;
    };
    //light up / select an element (click again: off)
    auto lightUp = [this](int line, const QStringList &nodes, int shape, int kind, int index)
    {
        NodeBeam *nb = CurrentNodeBeam;
        const bool off = nb->RoRGlowLine == line;
        nb->RoRGlowLine = off ? -1 : line;
        nb->RoRGlowNodes = off ? QStringList() : nodes;
        nb->RoRGlowShape = shape;
        if(off)
        {
            nb->RoRSelectedKind = RoRNone;
            nb->SelectedNodes.clear();
            UpdateSelection();
            RefreshGLViews();
        }
        else SelectRoRElement(kind, index, true);   //selects its nodes; a wheel: values for new wheels
        QTimer::singleShot(0, this, [this]() { UpdateWheelsPanel(); });
    };

    /* wheel sections */
    const QStringList types = {"wheels", "wheels2", "meshwheels", "meshwheels2", "flexbodywheels"};
    for(const QString &sec : types)
    {
        const QVector<int> lines = nb->RoRSectionLineNumbers(sec);
        if(lines.isEmpty() && WheelsHighlight != sec) continue;   //missing: only after its button was clicked
        QVBoxLayout *bl = block(sec, sec, lines.size());
        const RoRWheelFields w = RoRWheelLayout(sec);
        struct Col { QString head; int tok; int width; QStringList options; };
        QVector<Col> cols;
        cols << Col{tr("Radius"), w.radius, 40, {}};
        if(w.rim >= 0) cols << Col{tr("Rim"), w.rim, 40, {}};
        cols << Col{tr("Width"), w.width, 40, {}} << Col{tr("Rays"), w.rays, 28, {}}
             << Col{tr("Brake"), w.braking, 70, {"0 none", "1 braked", "2 left", "3 right", "4 no parking"}}
             << Col{tr("Drive"), w.propulsion, 60, {"0 none", "1 forward", "2 backward"}}
             << Col{tr("Mass"), w.mass, 44, {}};
        if(w.side >= 0) cols << Col{tr("Side"), w.side, 34, {"l", "r"}};
        QGridLayout *g = new QGridLayout;
        g->setHorizontalSpacing(6);
        g->setVerticalSpacing(3);
        if(!lines.isEmpty())
        {
            g->addWidget(new QLabel("<b>#</b>"), 0, 0);
            for(int c=0; c<cols.size(); c++) g->addWidget(new QLabel("<b>" + cols.at(c).head + "</b>"), 0, c + 2);
        }
        for(int r=0; r<lines.size(); r++)
        {
            const int line = lines.at(r);
            const QStringList tok = RoRTokenize(nb->RoRLine(line)).tok;
            const int index = wheelOfLine.value(line, -1);
            QToolButton *num = new QToolButton;
            num->setText(QString::number(index + 1));
            num->setFixedSize(28, 24);
            num->setCheckable(true);
            num->setChecked(nb->RoRGlowLine == line);
            const QString n1 = tok.value(w.n1), n2 = tok.value(w.n2);
            num->setToolTip(tr("Wheel %1 (RoR wheel id %2), nodes %3 / %4, arm %5\n"
                               "Click: light it up, select its nodes, new wheels take its values; again: off")
                            .arg(index + 1).arg(index).arg(n1, n2, tok.value(w.arm)));
            g->addWidget(num, r + 1, 0);
            g->addWidget(removeButton(line), r + 1, 1);
            QObject::connect(num, &QToolButton::clicked, this, [lightUp, line, n1, n2, index]()
            {
                lightUp(line, QStringList() << n1 << n2, 0, RoRWheelKind, index);
            });
            for(int c=0; c<cols.size(); c++)
            {
                const int k = cols.at(c).tok;
                const QString value = tok.value(k);
                auto store = [this, line, k, value, refresh](const QString &text) -> bool
                {
                    const QString t = text.trimmed();
                    if(t == value) return true;
                    const QString why = RoRChangeValue(CurrentNodeBeam, line, k, t);
                    if(!why.isEmpty()) { ui->statusBar->showMessage(tr("'%1': %2").arg(t, why), 8000); return false; }
                    refresh();
                    return true;
                };
                if(!cols.at(c).options.isEmpty())
                {
                    struct NoWheelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };
                    QComboBox *cb = new NoWheelCombo;
                    cb->addItems(cols.at(c).options);
                    int idx = -1;
                    for(int o=0; o<cb->count(); o++) if(cb->itemText(o).section(' ', 0, 0).compare(value, Qt::CaseInsensitive) == 0) idx = o;
                    if(idx < 0) { cb->addItem(value); idx = cb->count() - 1; }
                    cb->setCurrentIndex(idx);
                    cb->setFixedSize(cols.at(c).width + 24, 24);
                    const QStringList options = cols.at(c).options;
                    QObject::connect(cb, QOverload<int>::of(&QComboBox::activated), cb, [this, cb, store, options]()
                    {
                        const QString t = cb->currentText().section(' ', 0, 0);
                        store(t);
                    });
                    g->addWidget(cb, r + 1, c + 2);
                }
                else
                {
                    QLineEdit *le = new QLineEdit(value);
                    le->setFixedSize(cols.at(c).width + 10, 24);
                    QObject::connect(le, &QLineEdit::editingFinished, le, [le, value, store]()
                    {
                        const QString t = le->text().trimmed();
                        if(t == value) return;
                        bool ok = true;
                        t.toDouble(&ok);
                        if(!ok || !store(t)) le->setText(value);
                    });
                    g->addWidget(le, r + 1, c + 2);
                }
            }
        }
        g->setColumnStretch(cols.size() + 3, 1);
        bl->addLayout(g);
        QHBoxLayout *ab = new QHBoxLayout;
        QPushButton *add = new QPushButton(tr("+ Wheel (pick node 1, node 2, arm node)"));
        add->setToolTip(tr("New wheels take the values of the wheel marked with its number"));
        ab->addWidget(add);
        ab->addStretch();
        bl->addLayout(ab);
        QObject::connect(add, &QPushButton::clicked, this, [this, sec]() { WheelsHighlight = sec; StartRoRAdd(sec); });
        if(!lines.isEmpty())
        {
            QLabel *hint = new QLabel(tr("Number: light up in 3D, new wheels take these values. Nodes in its tooltip."));
            hint->setStyleSheet("color: #666;");
            hint->setWordWrap(true);
            bl->addWidget(hint);
        }
    }

    if(nb->RoRExtra.Wheels.isEmpty() && WheelsHighlight.isEmpty())
    {
        QLabel *l = new QLabel(tr("The vehicle has no wheels yet.\n\nClick a wheel type above, then node 1, node 2 and the arm node in the 3D view."));
        l->setWordWrap(true);
        l->setStyleSheet("color: #555;");
        v->addWidget(l);
    }

    /* axles: w1(n1 n2), w2(n3 n4), d(...) */
    const QVector<RoRAxle> &axles = nb->RoRExtra.Axles;
    if(!axles.isEmpty() || WheelsHighlight == "axles" || nb->RoRExtra.Wheels.size() >= 2)
    {
        QVBoxLayout *bl = block("axles", "axles", axles.size());
        QGridLayout *g = new QGridLayout;
        g->setHorizontalSpacing(6);
        g->setVerticalSpacing(3);
        if(!axles.isEmpty())
        {
            g->addWidget(new QLabel("<b>#</b>"), 0, 0);
            g->addWidget(new QLabel("<b>" + tr("Wheel A") + "</b>"), 0, 2);
            g->addWidget(new QLabel("<b>" + tr("Wheel B") + "</b>"), 0, 3);
            g->addWidget(new QLabel("<b>" + tr("Differential") + "</b>"), 0, 4);
            g->addWidget(new QLabel("<b>" + tr("Modes in the game (switched in this order)") + "</b>"), 0, 5);
        }
        auto wheelOf = [nb](const QString &a, const QString &b) -> QString
        {
            for(int i=0; i<nb->RoRExtra.Wheels.size(); i++)
            {
                const RoRWheel &w = nb->RoRExtra.Wheels.at(i);
                if((w.Node1 == a && w.Node2 == b) || (w.Node1 == b && w.Node2 == a)) return QString::number(i + 1);
            }
            return QString("%1 / %2").arg(a, b);
        };
        for(int r=0; r<axles.size(); r++)
        {
            const RoRAxle &ax = axles.at(r);
            const int line = ax.Line;
            QToolButton *num = new QToolButton;
            num->setText(QString::number(r + 1));
            num->setFixedSize(28, 24);
            num->setCheckable(true);
            num->setChecked(nb->RoRGlowLine == line);
            num->setToolTip(tr("Click: light up both wheels of the axle; again: off"));
            g->addWidget(num, r + 1, 0);
            g->addWidget(removeButton(line), r + 1, 1);
            const QStringList nodes = QStringList() << ax.Wheel1[0] << ax.Wheel1[1] << ax.Wheel2[0] << ax.Wheel2[1];
            QObject::connect(num, &QToolButton::clicked, this, [lightUp, line, nodes, r]() { lightUp(line, nodes, 1, RoRAxleKind, r); });
            QLabel *wa = new QLabel(wheelOf(ax.Wheel1[0], ax.Wheel1[1]));
            QLabel *wb = new QLabel(wheelOf(ax.Wheel2[0], ax.Wheel2[1]));
            wa->setToolTip(tr("Nodes %1 / %2").arg(ax.Wheel1[0], ax.Wheel1[1]));
            wb->setToolTip(tr("Nodes %1 / %2").arg(ax.Wheel2[0], ax.Wheel2[1]));
            g->addWidget(wa, r + 1, 2);
            g->addWidget(wb, r + 1, 3);
            //differential: the letters inside d( ), in the order RoR tries them
            const QString text = nb->RoRLine(line);
            const QRegularExpressionMatch m = QRegularExpression("d\\(([^)]*)\\)").match(text);
            const QString value = m.hasMatch() ? m.captured(1).trimmed() : QString();
            struct NoWheelCombo : public QComboBox { void wheelEvent(QWheelEvent *ev) override { ev->ignore(); } };
            QComboBox *cb = new NoWheelCombo;
            cb->setEditable(true);
            cb->addItems({"o", "ol", "ols", "l", "s", "v"});
            cb->setEditText(value);
            cb->setFixedSize(110, 24);
            cb->setToolTip(tr("Differential modes RoR switches through: o open, l locked, s split, v viscous"));
            auto apply = [this, cb, line, value, refresh]()
            {
                const QString t = RoRDiffModes(cb->currentText());   //as RoR reads it: letters only
                if(t == value || !RoRDiffModesValid(t)) return;
                QString text = CurrentNodeBeam->RoRLine(line);
                const QRegularExpression rx("d\\([^)]*\\)");
                if(text.contains(rx)) text.replace(rx, t.isEmpty() ? QString() : QString("d(%1)").arg(t));
                else if(!t.isEmpty())
                {
                    const int c = text.indexOf(';');
                    const QString body = (c >= 0 ? text.left(c) : text).trimmed();
                    text = body + ", d(" + t + ")" + (c >= 0 ? " " + text.mid(c) : QString());
                }
                text.replace(QRegularExpression(",\\s*,"), ",");
                text.replace(QRegularExpression(",\\s*$"), "");
                CurrentNodeBeam->RoRReplaceLine(line, text);
                refresh();
            };
            QObject::connect(cb, QOverload<int>::of(&QComboBox::activated), cb, apply);
            QObject::connect(cb->lineEdit(), &QLineEdit::editingFinished, cb, apply);
            g->addWidget(cb, r + 1, 4);
            g->addWidget(RoRDiffMeaning(cb, value, "ol"), r + 1, 5);
        }
        g->setColumnStretch(6, 1);
        bl->addLayout(g);
        QHBoxLayout *ab = new QHBoxLayout;
        QPushButton *add = new QPushButton(tr("+ Axle (click two wheels)"));
        ab->addWidget(add);
        ab->addStretch();
        bl->addLayout(ab);
        QObject::connect(add, &QPushButton::clicked, this, [this]() { WheelsHighlight = "axles"; StartRoRAdd("axles"); });
    }
    v->addStretch();
    view->setWidget(page);
    //wide enough for the tables
    const int need = qMin(page->sizeHint().width() + view->verticalScrollBar()->sizeHint().width() + 12, 760);
    QTimer::singleShot(0, this, [this, need]()
    {
        QSplitter *splitter = qobject_cast<QSplitter*>(ui->frame->parentWidget());
        if(!splitter || splitter->count() < 2) return;
        QList<int> sizes = splitter->sizes();
        const int total = sizes.at(0) + sizes.at(1);
        const int want = qMin(need, total*55/100);
        if(sizes.at(0) >= want) return;
        splitter->setSizes(QList<int>() << want << total - want);
    });
    view->verticalScrollBar()->setValue(scroll);
    if(WheelsScrollTo && marked)
    {
        WheelsScrollTo = false;
        QPointer<QFrame> box = marked;
        QTimer::singleShot(0, this, [view, box]() { if(box) { view->ensureWidgetVisible(box, 0, 12); view->horizontalScrollBar()->setValue(0); } });
    }
}

/* ===== New project: which kind of vehicle ===== */
bool MainWindow::AskVehicleType()
{
    struct Type { QString ext, label, icon; };
    const QVector<Type> types = { {"truck", tr("Truck / Car"), "v_truck"}, {"trailer", tr("Trailer"), "v_trailer"}, {"boat", tr("Boat"), "v_boat"},
                                  {"airplane", tr("Airplane"), "v_airplane"}, {"train", tr("Train"), "v_train"}, {"load", tr("Load"), "v_load"},
                                  {"fixed", tr("Fixed"), "v_fixed"} };
    QDialog dialog(this);
    dialog.setWindowTitle(tr("New project"));
    QVBoxLayout *v = new QVBoxLayout(&dialog);
    v->addWidget(new QLabel(tr("What kind of vehicle will it be?")));
    QGridLayout *grid = new QGridLayout;
    QButtonGroup *group = new QButtonGroup(&dialog);
    group->setExclusive(true);
    const QString last = AppSettings->appsett->value("new_vehicle_type", "truck").toString();
    for(int i=0; i<types.size(); i++)
    {
        QToolButton *b = new QToolButton;
        b->setText(types.at(i).label + "\n." + types.at(i).ext);
        b->setIcon(RoRCreateIcon(types.at(i).icon));
        b->setIconSize(QSize(36, 36));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setFixedSize(112, 86);
        b->setStyleSheet("QToolButton { border: 1px solid #cfcfcf; background: #fff; border-radius: 6px; }"
                         "QToolButton:checked { border: 2px solid #2f7fc1; background: #dbe9f6; }");
        b->setChecked(types.at(i).ext == last);
        group->addButton(b, i);
        grid->addWidget(b, i/4, i%4);
    }
    if(!group->checkedButton()) group->button(0)->setChecked(true);
    v->addLayout(grid);
    QHBoxLayout *nameRow = new QHBoxLayout;
    nameRow->addWidget(new QLabel(tr("Name")));
    QLineEdit *name = new QLineEdit("new-vehicle");
    nameRow->addWidget(name);
    QLabel *file = new QLabel;
    file->setStyleSheet("color: #555;");
    nameRow->addWidget(file);
    v->addLayout(nameRow);
    auto preview = [&]() { file->setText(QString::fromUtf8("\xE2\x86\x92 ") + name->text().trimmed() + "." + types.at(qMax(0, group->checkedId())).ext); };
    QObject::connect(name, &QLineEdit::textChanged, &dialog, preview);
    QObject::connect(group, &QButtonGroup::idClicked, &dialog, preview);
    preview();
    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(tr("Create"));
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(box);
    if(dialog.exec() != QDialog::Accepted) return false;
    const Type t = types.at(qMax(0, group->checkedId()));
    AppSettings->appsett->setValue("new_vehicle_type", t.ext);
    QString n = name->text().trimmed();
    n.remove(QRegularExpression("[\\\\/:*?\"<>|]"));
    if(n.isEmpty()) n = "new-vehicle";
    QString dir = AppSettings->appsett->value("last_ror_import_dir").toString();
    if(dir.isEmpty() || !QDir(dir).exists()) dir = QDir::homePath();
    //a minimal vehicle: title, globals, end (nodes and beams come from the editor)
    const QString text = n + "\n\nglobals\n1000, 0, tracks/semi_white\n\nend\n";
    OpenRoRFile(QDir(dir).filePath(n + "." + t.ext), &text);
    return true;
}

/* ===== Start page: no vehicle open, no tabs ===== */

void MainWindow::AddRecentFile(const QString &fileName)
{
    const QString path = QFileInfo(fileName).absoluteFilePath();
    QStringList recent = AppSettings->appsett->value("ror_recent").toStringList();
    QStringList times = AppSettings->appsett->value("ror_recent_times").toStringList();
    while(times.size() < recent.size()) times << QString();
    const int old = recent.indexOf(path);
    if(old >= 0) { recent.removeAt(old); times.removeAt(old); }
    recent.prepend(path);
    times.prepend(QDateTime::currentDateTime().toString(Qt::ISODate));
    while(recent.size() > RecentMax()) { recent.removeLast(); times.removeLast(); }
    AppSettings->appsett->setValue("ror_recent", recent);
    AppSettings->appsett->setValue("ror_recent_times", times);
}

void MainWindow::OpenRecentFile(const QString &path)
{
    if(!QFileInfo::exists(path))
    {
        QMessageBox::warning(this, tr("Open"), tr("%1 does not exist any more.").arg(path));
        return;
    }
    if(path.endsWith(".rorproj", Qt::CaseInsensitive)) OpenRoRProject(path);
    else OpenRoRFile(path);
}

void MainWindow::BuildStartPage()
{
    QWidget *page = new QWidget(centralWidget());
    StartPage = page;
    page->setObjectName("startPage");
    page->setStyleSheet("QWidget#startPage { background: #ececec; }"
                        "QPushButton#startBig { text-align: left; border: 1px solid #cfcfcf; background: #ffffff; border-radius: 6px; padding: 10px 12px; }"
                        "QPushButton#startBig:hover { background: #eef4fb; border-color: #9cc3e6; }"
                        "QListWidget { background: #ffffff; border: none; }"
                        "QListWidget::item { border-bottom: 1px solid #eeeeee; padding: 4px 2px; }"
                        "QListWidget::item:selected { background: #dbe9f6; color: #1d1d1d; }"
                        "QListWidget::item:hover { background: #eef4fb; }");
    QHBoxLayout *outer = new QHBoxLayout(page);
    outer->setContentsMargins(20, 40, 20, 20);
    outer->addStretch(1);
    QVBoxLayout *left = new QVBoxLayout;
    left->setSpacing(10);
    QLabel *title = new QLabel(tr("NodeBeam Editor"));
    QFont tf = title->font(); tf.setPointSizeF(tf.pointSizeF()*1.7); tf.setBold(true); title->setFont(tf);
    left->addWidget(title);
    auto big = [this, left](const QString &icon, const QString &text, const QString &sub) -> QPushButton*
    {
        QPushButton *b = new QPushButton(text + "\n" + sub);
        b->setObjectName("startBig");
        b->setIcon(RoRCreateIcon(icon));
        b->setIconSize(QSize(34, 34));
        b->setMinimumWidth(320);
        b->setCursor(Qt::PointingHandCursor);
        left->addWidget(b);
        return b;
    };
    QPushButton *newVehicle = big("v_truck", tr("New vehicle ..."), tr("asks the kind of vehicle (truck, boat, airplane, ...)"));
    QPushButton *openRoR = big("v_truck", tr("Open Rigs of Rods ..."), ".truck .car .airplane .boat .trailer .train .load .fixed");
    QPushButton *openProject = big("project", tr("Open project ..."), tr(".rorproj with settings and text"));
    QLabel *drop = new QLabel(tr("or drag a file here"));
    drop->setStyleSheet("color: #666;");
    left->addWidget(drop);
    left->addStretch();
    outer->addLayout(left);
    outer->addSpacing(22);

    QFrame *box = new QFrame;
    box->setStyleSheet("QFrame#recentBox { background: #ffffff; border: 1px solid #cfcfcf; border-radius: 6px; }");
    box->setObjectName("recentBox");
    box->setMinimumWidth(460);
    box->setMaximumWidth(620);
    QVBoxLayout *bv = new QVBoxLayout(box);
    bv->setContentsMargins(0, 0, 0, 0);
    bv->setSpacing(0);
    QHBoxLayout *head = new QHBoxLayout;
    head->setContentsMargins(12, 8, 12, 8);
    QLabel *ht = new QLabel("<b>" + tr("Recently opened") + "</b>");
    head->addWidget(ht);
    head->addStretch();
    QLabel *hn = new QLabel(tr("up to %1").arg(RecentMax()));
    hn->setStyleSheet("color: #777;");
    head->addWidget(hn);
    bv->addLayout(head);
    QFrame *line = new QFrame; line->setFrameShape(QFrame::HLine); line->setStyleSheet("color: #dddddd;");
    bv->addWidget(line);
    QListWidget *list = new QListWidget;
    list->setIconSize(QSize(30, 30));
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setMinimumHeight(420);
    bv->addWidget(list);
    QLabel *hint = new QLabel(tr("Click: open  -  right click: show folder, remove from the list"));
    hint->setStyleSheet("color: #777; padding: 6px 10px;");
    bv->addWidget(hint);
    QVBoxLayout *rightCol = new QVBoxLayout;
    rightCol->addWidget(box);
    rightCol->addStretch();
    outer->addLayout(rightCol);
    outer->addStretch(1);

    StartPageRefresh = [this, list]()
    {
        list->clear();
        const QStringList recent = AppSettings->appsett->value("ror_recent").toStringList();
        const QStringList times = AppSettings->appsett->value("ror_recent_times").toStringList();
        for(int i=0; i<recent.size() && i<10; i++)
        {
            const QFileInfo fi(recent.at(i));
            QString ext = fi.suffix().toLower();
            if(ext == "car") ext = "truck";
            QString icon = ext == "rorproj" ? QString("project") : "v_" + ext;
            static const QStringList known = {"v_truck", "v_trailer", "v_boat", "v_airplane", "v_train", "v_load", "v_fixed", "project"};
            if(!known.contains(icon)) icon = "v_truck";
            QString when;
            const QDateTime t = QDateTime::fromString(times.value(i), Qt::ISODate);
            if(t.isValid())
            {
                const qint64 days = t.date().daysTo(QDate::currentDate());
                when = days == 0 ? tr("today %1").arg(t.toString("HH:mm")) : days == 1 ? tr("yesterday") : t.toString("dd.MM.yyyy");
            }
            const bool exists = fi.exists();
            QListWidgetItem *item = new QListWidgetItem(RoRCreateIcon(icon),
                fi.fileName() + (when.isEmpty() ? QString() : "      " + when) + "\n" + QDir::toNativeSeparators(fi.absolutePath())
                + (exists ? QString() : "   " + tr("(not found)")));
            item->setData(Qt::UserRole, recent.at(i));
            if(!exists) item->setForeground(QColor(150, 150, 150));
            list->addItem(item);
        }
        if(list->count() == 0)
        {
            QListWidgetItem *item = new QListWidgetItem(tr("No files opened yet"));
            item->setFlags(Qt::NoItemFlags);
            list->addItem(item);
        }
    };
    QObject::connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item)
    {
        const QString path = item->data(Qt::UserRole).toString();
        if(!path.isEmpty()) OpenRecentFile(path);
    });
    QObject::connect(list, &QListWidget::customContextMenuRequested, this, [this, list](const QPoint &pos)
    {
        QListWidgetItem *item = list->itemAt(pos);
        if(!item) return;
        const QString path = item->data(Qt::UserRole).toString();
        if(path.isEmpty()) return;
        QMenu menu(this);
        QAction *open = menu.addAction(tr("Open"));
        QAction *folder = menu.addAction(tr("Show folder"));
        QAction *remove = menu.addAction(tr("Remove from the list"));
        QAction *chosen = menu.exec(list->viewport()->mapToGlobal(pos));
        if(chosen == open) OpenRecentFile(path);
        else if(chosen == folder) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        else if(chosen == remove)
        {
            QStringList recent = AppSettings->appsett->value("ror_recent").toStringList();
            QStringList times = AppSettings->appsett->value("ror_recent_times").toStringList();
            const int i = recent.indexOf(path);
            if(i >= 0) { recent.removeAt(i); if(i < times.size()) times.removeAt(i); }
            AppSettings->appsett->setValue("ror_recent", recent);
            AppSettings->appsett->setValue("ror_recent_times", times);
            StartPageRefresh();
        }
    });
    QObject::connect(newVehicle, &QPushButton::clicked, this, [this]()
    {
        if(PreferRoR()) AskVehicleType();
        else { on_actionNew_triggered(); ShowStartPage(false); }
    });
    QObject::connect(openRoR, &QPushButton::clicked, this, [this]() { on_actionImport_Rigs_of_Rods_triggered(); });
    QObject::connect(openProject, &QPushButton::clicked, this, [this]() { on_actionOpen_triggered(); });

    centralWidget()->layout()->addWidget(page);
    page->hide();
    //after the window is built (the views move into splitters later); not when a file was opened meanwhile
    QTimer::singleShot(0, this, [this]() { if(!StartPageLeft) ShowStartPage(true); });
    //Settings > General: open the last vehicle or project at the start
    if(AppSettings->appsett->value("start_open_last", false).toBool())
    {
        const QStringList recent = AppSettings->appsett->value("ror_recent").toStringList();
        if(!recent.isEmpty() && QFileInfo::exists(recent.first()))
        {
            const QString last = recent.first();
            QTimer::singleShot(100, this, [this, last]() { if(!StartPageLeft) OpenRecentFile(last); });
        }
    }
}

/* Start page instead of the tabs and views (no vehicle open) */
void MainWindow::ShowStartPage(bool on)
{
    if(!StartPage) return;
    //everything else in the central area (also in nested layouts)
    std::function<void(QLayout*)> walk = [&](QLayout *layout)
    {
        for(int i=0; i<layout->count(); i++)
        {
            QLayoutItem *item = layout->itemAt(i);
            if(QWidget *w = item->widget()) { if(w != StartPage) w->setVisible(!on); }
            else if(QLayout *l = item->layout()) walk(l);
        }
    };
    walk(centralWidget()->layout());
    if(on && StartPageRefresh) StartPageRefresh();
    if(!on && StartPageShown) ui->EditorTab->setCurrentIndex(0);   //a new / opened vehicle starts on Nodes
    StartPage->setVisible(on);
    StartPageShown = on;
    //nothing open: no Edit menu (nothing to work on), no mode marker
    ui->menuEdit->menuAction()->setVisible(!on);
    if(RoRModeChip) RoRModeChip->setVisible(!on && !RoRMode);   //BeamNG marker
    if(!on) StartPageLeft = true;
    if(!on)
    {
        //tabs shown/hidden while the tab bars were hidden: let them lay out again
        QTimer::singleShot(0, this, [this]()
        {
            for(QTabWidget *tw : { ui->EditorTab, ui->tabWidget })
            {
                QTabBar *bar = tw->tabBar();
                const int current = tw->currentIndex();
                const QSignalBlocker block(tw);   //no tab handlers (Section, panels): only the layout
                for(int i=0; i<bar->count(); i++)
                {
                    const bool visible = bar->isTabVisible(i);
                    bar->setTabVisible(i, !visible);
                    bar->setTabVisible(i, visible);
                }
                tw->setCurrentIndex(current);
            }
        });
    }
}

/* ===== Top tab "Blueprints": one picture per side of the vehicle ===== */

static QString BlueprintSlotName(int s)
{
    static const char *names[] = { QT_TRANSLATE_NOOP("MainWindow", "Left side"), QT_TRANSLATE_NOOP("MainWindow", "Right side"),
                                   QT_TRANSLATE_NOOP("MainWindow", "Front"), QT_TRANSLATE_NOOP("MainWindow", "Back"),
                                   QT_TRANSLATE_NOOP("MainWindow", "Top"), QT_TRANSLATE_NOOP("MainWindow", "Bottom") };
    return QCoreApplication::translate("MainWindow", names[qBound(0, s, 5)]);
}

/* Blueprints and construction planes in the RoR project (JSON). Picture
   files are kept by name relative to the project (else absolute). */
QJsonObject MainWindow::ConstructionToJson(const QString &projectFile) const
{
    QJsonObject o;
    QJsonArray show, offset;
    for(int a=0; a<3; a++) { show.append(WorkPlanes.Show[a]); offset.append(qRound64(double(WorkPlanes.Offset[a])*10000.0)/10000.0); }
    QJsonObject planes;
    planes["show"] = show; planes["offset"] = offset;
    planes["symmetric"] = WorkPlanes.Symmetric; planes["work"] = WorkPlanes.Work;
    o["planes"] = planes;
    const QDir dir = QFileInfo(projectFile).absoluteDir();
    QJsonArray prints;
    for(int s=0; s<BlueprintSlots; s++)
    {
        const PlaneBlueprint &bp = WorkPlanes.Prints[s];
        QJsonObject b;
        if(!bp.File.isEmpty())
        {
            b["file"] = dir.relativeFilePath(bp.File);
            b["file_absolute"] = QFileInfo(bp.File).absoluteFilePath();
            auto r = [](float v) { return qRound64(double(v)*10000.0)/10000.0; };   //no float noise in the file
            b["show"] = bp.Show; b["width"] = r(bp.Width); b["center_h"] = r(bp.CenterH); b["center_v"] = r(bp.CenterV);
            b["depth"] = r(bp.Depth); b["opacity"] = r(bp.Opacity); b["rotate"] = bp.Rotate; b["angle"] = r(bp.Angle);
            b["mirror"] = bp.Mirror; b["mirror_v"] = bp.MirrorV; b["locked"] = bp.Locked;
        }
        prints.append(b);
    }
    o["blueprints"] = prints;
    o["blueprint_selected"] = WorkPlanes.PrintSelected;
    return o;
}

QString MainWindow::ConstructionFromJson(const QJsonObject &o, const QString &projectFile)
{
    const QJsonObject planes = o.value("planes").toObject();
    const QJsonArray show = planes.value("show").toArray(), offset = planes.value("offset").toArray();
    for(int a=0; a<3; a++) { WorkPlanes.Show[a] = show.at(a).toBool(false); WorkPlanes.Offset[a] = float(offset.at(a).toDouble(0.0)); }
    WorkPlanes.Symmetric = qBound(-1, planes.value("symmetric").toInt(-1), 2);
    WorkPlanes.Work = qBound(-1, planes.value("work").toInt(-1), 2);
    const QDir dir = QFileInfo(projectFile).absoluteDir();
    const QJsonArray prints = o.value("blueprints").toArray();
    QStringList missing;
    for(int s=0; s<BlueprintSlots; s++)
    {
        const QJsonObject b = prints.at(s).toObject();
        PlaneBlueprint bp;
        QString file = b.value("file").toString();
        if(!file.isEmpty())
        {
            file = dir.absoluteFilePath(file);
            if(!QFileInfo::exists(file)) file = b.value("file_absolute").toString();
            bp.File = file;
            bp.Image = QImage(file);
            if(bp.Image.isNull()) missing << QFileInfo(file).fileName();
            bp.Show = b.value("show").toBool(true); bp.Width = float(b.value("width").toDouble(4.0));
            bp.CenterH = float(b.value("center_h").toDouble()); bp.CenterV = float(b.value("center_v").toDouble());
            bp.Depth = float(b.value("depth").toDouble()); bp.Opacity = float(b.value("opacity").toDouble(0.6));
            bp.Rotate = b.value("rotate").toInt(); bp.Angle = float(b.value("angle").toDouble());
            bp.Mirror = b.value("mirror").toBool(); bp.MirrorV = b.value("mirror_v").toBool(); bp.Locked = b.value("locked").toBool();
        }
        WorkPlanes.Prints[s] = bp;
    }
    WorkPlanes.PrintSelected = qBound(0, o.value("blueprint_selected").toInt(0), int(BlueprintSlots) - 1);
    WorkPlanes.PrintCalib = 0;
    for(auto &f : ViewBarRefresh) f();
    UpdateBlueprintsUI();
    return missing.join(", ");
}

void MainWindow::OpenBlueprintsTab(int slot)
{
    WorkPlanes.PrintSelected = qBound(0, slot, int(BlueprintSlots) - 1);
    const int index = ui->EditorTab->indexOf(BlueprintsTopPage);
    if(index >= 0) ui->EditorTab->setCurrentIndex(index);
    UpdateBlueprintsUI();
}

void MainWindow::LoadBlueprintPicture(int slot)
{
    PlaneBlueprint &bp = WorkPlanes.Prints[slot];
    const QString start = bp.File.isEmpty() ? AppSettings->appsett->value("last_blueprint_dir").toString() : QFileInfo(bp.File).absolutePath();
    const QString file = QFileDialog::getOpenFileName(this, tr("Blueprint: %1").arg(BlueprintSlotName(slot)), start,
                                                      tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.tga *.dds);;All files (*.*)"));
    if(file.isEmpty()) return;
    AppSettings->appsett->setValue("last_blueprint_dir", QFileInfo(file).absolutePath());
    QImage img(file);
    if(img.isNull()) { QMessageBox::warning(this, tr("Blueprint"), tr("Cannot read %1").arg(file)); return; }
    const bool first = bp.Image.isNull();
    bp.File = file;
    bp.Image = img;
    bp.Show = true;
    if(first) BlueprintFit(slot);
    WorkPlanes.PrintSelected = slot;
    statusBar()->showMessage(tr("Blueprints are saved with the project (File > Save project), not in the vehicle file"), 10000);
    UpdateBlueprintsUI();
    RefreshGLViews();
}

/* The list on the left and the fields of the selected picture */
void MainWindow::UpdateBlueprintsUI()
{
    if(!BlueprintList) return;
    const QSignalBlocker block(BlueprintList);
    const int sel = qBound(0, WorkPlanes.PrintSelected, int(BlueprintSlots) - 1);
    static const char *axes = "XYZ";
    for(int s=0; s<BlueprintSlots; s++)
    {
        QListWidgetItem *it = BlueprintList->item(s);
        if(!it) continue;
        const PlaneBlueprint &bp = WorkPlanes.Prints[s];
        const QString plane = tr("plane %1").arg(QChar(axes[WorkPlane::SlotAxis(s)]));
        QPixmap pm(64, 34);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if(bp.Image.isNull())
        {
            p.setPen(QPen(QColor(180, 180, 180), 1, Qt::DashLine));
            p.drawRoundedRect(QRectF(0.5, 0.5, 63, 33), 3, 3);
            QFont f = p.font(); f.setPixelSize(18); f.setBold(true); p.setFont(f);
            p.setPen(QColor(47, 127, 193));
            p.drawText(pm.rect(), Qt::AlignCenter, "+");
            it->setText(QString("%1  ·  %2\n%3").arg(BlueprintSlotName(s), plane, tr("load a picture ...")));
            it->setForeground(QColor(120, 120, 120));
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            it->setData(Qt::CheckStateRole, QVariant());
        }
        else
        {
            p.fillRect(pm.rect(), Qt::white);
            const QImage img = bp.Image.scaled(62, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            p.drawImage(QPoint((64 - img.width())/2, (34 - img.height())/2), img);
            p.setPen(QColor(190, 190, 190));
            p.drawRect(QRectF(0.5, 0.5, 63, 33));
            it->setText(QString("%1  ·  %2\n%3  ·  %4 m  ·  %5 %6 m").arg(BlueprintSlotName(s), plane, QFileInfo(bp.File).fileName())
                        .arg(bp.Width, 0, 'f', 2).arg(tr("at")).arg(bp.Depth, 0, 'f', 2));
            it->setForeground(QColor(20, 20, 20));
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            it->setCheckState(bp.Show ? Qt::Checked : Qt::Unchecked);
        }
        p.end();
        it->setIcon(QIcon(pm));
    }
    BlueprintList->setCurrentRow(sel);
    if(BlueprintFieldsRefresh) BlueprintFieldsRefresh();
}

void MainWindow::BuildBlueprintsTab()
{
    /* ---- tab on top ---- */
    BlueprintsTopPage = new QWidget;
    QHBoxLayout *row = new QHBoxLayout(BlueprintsTopPage);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(6);
    auto tool = [this](const QString &key, const QString &text, const QString &icon, const QString &tip, bool checkable) -> QToolButton*
    {
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setIcon(RoRCreateIcon(icon));
        b->setIconSize(QSize(30, 30));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(checkable);
        b->setMinimumWidth(qMax(62, b->fontMetrics().horizontalAdvance(text) + 14));
        b->setToolTip(tip);
        BlueprintButtons.insert(key, b);
        return b;
    };
    auto group = [row](const QString &title, const QList<QWidget*> &widgets, QLayout *extra = nullptr)
    {
        QVBoxLayout *g = new QVBoxLayout;
        g->setSpacing(1);
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(3);
        for(QWidget *w : widgets) h->addWidget(w);
        if(extra) h->addLayout(extra);
        g->addLayout(h);
        QLabel *l = new QLabel(title);
        l->setAlignment(Qt::AlignCenter);
        l->setStyleSheet("color: #666; border-top: 1px solid #d6d6d6;");
        g->addWidget(l);
        row->addLayout(g);
        QFrame *sep = new QFrame;
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        row->addWidget(sep);
    };
    group(tr("Picture"), {
        tool("load", tr("Load"), "bpload", tr("Load a picture for a side of the vehicle"), false),
        tool("replace", tr("Replace"), "bprepl", tr("Other picture for the selected side"), false),
        tool("remove", tr("Remove"), "bpdel", tr("Remove the selected picture"), false) });
    group(tr("Scale"), {
        tool("fit", tr("Vehicle"), "bpfit", tr("As large as the vehicle, centred on it"), false),
        tool("calib", tr("2 points"), "bpcal", tr("Click two points of a known length on the picture, then enter the length"), true),
        tool("mirror", tr("Mirror"), "bpmir", tr("Mirror the picture left/right"), false) });
    group(tr("Move"), {
        tool("hand", tr("Hand"), "bphand", tr("Drag the picture; corners: size, orange arrow: along the axis"), true),
        tool("plane", tr("In plane"), "bpplane", tr("Dragging moves the picture in its plane"), true),
        tool("axis", tr("Along axis"), "bpaxis", tr("Dragging moves the picture along its axis"), true),
        tool("rotate", tr("Rotate"), "bprot", tr("Dragging turns the picture about its centre"), true) });
    QButtonGroup *modes = new QButtonGroup(BlueprintsTopPage);
    modes->setExclusive(true);
    const char *modeKeys[] = { "hand", "plane", "axis", "rotate" };
    for(int m=0; m<4; m++) modes->addButton(BlueprintButtons.value(modeKeys[m]), m);
    BlueprintButtons.value(modeKeys[qBound(0, WorkPlanes.PrintMode, 3)])->setChecked(true);
    QObject::connect(modes, &QButtonGroup::idClicked, this, [this](int m)
    {
        WorkPlanes.PrintMode = m;
        RefreshGLViews();
    });
    //display
    QGridLayout *disp = new QGridLayout;
    disp->setHorizontalSpacing(10);
    disp->setVerticalSpacing(0);
    auto check = [this, disp](const QString &text, bool *value, int r, int c, const QString &tip)
    {
        QCheckBox *b = new QCheckBox(text);
        b->setChecked(*value);
        b->setToolTip(tip);
        disp->addWidget(b, r, c);
        QObject::connect(b, &QCheckBox::toggled, this, [this, value](bool on) { *value = on; SaveWorkPlanes(); RefreshGLViews(); });
    };
    check(tr("All blueprints"), &WorkPlanes.PrintsAll, 0, 0, tr("Show the blueprints at all"));
    check(tr("In 3D view"), &WorkPlanes.Prints3D, 1, 0, tr("Show them in the 3D views"));
    check(tr("In ortho views"), &WorkPlanes.PrintsOrtho, 2, 0, tr("Show them in the orthographic views"));
    check(tr("Behind the model"), &WorkPlanes.PrintsBehind, 0, 1, tr("Behind the vehicle; off: over it"));
    check(tr("Only in its own view"), &WorkPlanes.PrintsOwnView, 1, 1, tr("A picture only shows when looking at its side"));
    QHBoxLayout *opa = new QHBoxLayout;
    opa->addWidget(new QLabel(tr("Opacity all")));
    QSpinBox *opacityAll = new QSpinBox;
    opacityAll->setRange(5, 100);
    opacityAll->setSuffix(" %");
    opacityAll->setValue(qRound(WorkPlanes.PrintsOpacity*100.0f));
    opa->addWidget(opacityAll);
    opa->addStretch();
    disp->addLayout(opa, 2, 1);
    QObject::connect(opacityAll, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v)
    {
        WorkPlanes.PrintsOpacity = v/100.0f;
        SaveWorkPlanes();
        RefreshGLViews();
    });
    group(tr("Display"), {}, disp);
    row->addStretch();
    ui->EditorTab->addTab(BlueprintsTopPage, tr("Blueprints"));

    /* ---- panel on the left: list and the fields of the selected picture ---- */
    QScrollArea *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    QWidget *page = new QWidget;
    QVBoxLayout *v = new QVBoxLayout(page);
    v->setContentsMargins(6, 6, 6, 6);
    QGroupBox *listBox = new QGroupBox(tr("Blueprints of the vehicle"));
    QVBoxLayout *lv = new QVBoxLayout(listBox);
    BlueprintList = new QListWidget;
    BlueprintList->setIconSize(QSize(64, 34));
    BlueprintList->setSpacing(2);
    BlueprintList->setStyleSheet("QListWidget::item { border: 1px solid #d0d0d0; border-radius: 3px; padding: 2px; }"
                                 "QListWidget::item:selected { border: 2px solid #2f7fc1; background: #e8f1fa; color: black; }");
    for(int s=0; s<BlueprintSlots; s++) BlueprintList->addItem(new QListWidgetItem);
    BlueprintList->setFixedHeight(6*46 + 8);
    lv->addWidget(BlueprintList);
    QLabel *hint = new QLabel(tr("Click: select, check box: show/hide, double click: load a picture or look at that side"));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #666;");
    lv->addWidget(hint);
    v->addWidget(listBox);

    QGroupBox *props = new QGroupBox;
    QFormLayout *f = new QFormLayout(props);
    auto spin = [](double mn, double mx, double step, int dec, const QString &suffix)
    {
        QDoubleSpinBox *s = new QDoubleSpinBox;
        s->setRange(mn, mx); s->setDecimals(dec); s->setSingleStep(step); s->setSuffix(suffix);
        s->setKeyboardTracking(false);
        return s;
    };
    QLabel *file = new QLabel;
    file->setStyleSheet("color: #444;");
    QPushButton *browse = new QPushButton("...");
    browse->setFixedWidth(30);
    QHBoxLayout *fileRow = new QHBoxLayout;
    fileRow->addWidget(file, 1);
    fileRow->addWidget(browse);
    f->addRow(tr("File"), fileRow);
    QDoubleSpinBox *width = spin(0.01, 1000, 0.05, 3, " m"), *height = spin(0.01, 1000, 0.05, 3, " m");
    QHBoxLayout *sizeRow = new QHBoxLayout;
    sizeRow->addWidget(width); sizeRow->addWidget(new QLabel("x")); sizeRow->addWidget(height);
    f->addRow(tr("Width / height"), sizeRow);
    QDoubleSpinBox *ch = spin(-1000, 1000, 0.05, 3, " m"), *cv = spin(-1000, 1000, 0.05, 3, " m");
    QLabel *chLabel = new QLabel, *cvLabel = new QLabel;
    QHBoxLayout *centreRow = new QHBoxLayout;
    centreRow->addWidget(chLabel); centreRow->addWidget(ch); centreRow->addWidget(cvLabel); centreRow->addWidget(cv);
    f->addRow(tr("In the plane"), centreRow);
    //along the axis: by value, by step, to the vehicle's edges or a node
    QFrame *axisBox = new QFrame;
    axisBox->setObjectName("axisBox");
    axisBox->setStyleSheet("QFrame#axisBox { border: 1px solid #e07b00; background: #fff7ec; border-radius: 4px; }");
    QVBoxLayout *av = new QVBoxLayout(axisBox);
    av->setContentsMargins(6, 4, 6, 4);
    av->setSpacing(3);
    QHBoxLayout *ah = new QHBoxLayout;
    QLabel *axisLabel = new QLabel;
    axisLabel->setStyleSheet("color: #8a4a00; font-weight: 600; border: none; background: transparent;");
    QPushButton *minus = new QPushButton(QString(QChar(0x2212))), *plus = new QPushButton("+");
    minus->setFixedWidth(26); plus->setFixedWidth(26);
    QDoubleSpinBox *depth = spin(-1000, 1000, 0.05, 3, " m"), *step = spin(0.001, 10, 0.01, 3, " m");
    step->setValue(0.05);
    QLabel *stepLabel = new QLabel(tr("step"));
    stepLabel->setStyleSheet("border: none; background: transparent;");
    ah->addWidget(axisLabel); ah->addWidget(minus); ah->addWidget(depth, 1); ah->addWidget(plus); ah->addWidget(stepLabel); ah->addWidget(step);
    av->addLayout(ah);
    QHBoxLayout *quick = new QHBoxLayout;
    quick->setSpacing(3);
    QPushButton *toZero = new QPushButton(tr("Centre (0)")), *toLow = new QPushButton, *toHigh = new QPushButton;
    QPushButton *toNode = new QPushButton(tr("At node"));
    toNode->setToolTip(tr("To the first selected node"));
    for(QPushButton *b : { toZero, toLow, toHigh, toNode }) quick->addWidget(b);
    av->addLayout(quick);
    QLabel *dragHint = new QLabel(tr("By hand: drag the orange arrow in the 3D view (Ctrl: grid, Shift: fine)"));
    dragHint->setWordWrap(true);
    dragHint->setStyleSheet("color: #666; border: none; background: transparent;");
    av->addWidget(dragHint);
    f->addRow(axisBox);
    //rotation, mirror, opacity, lock
    QHBoxLayout *rotRow = new QHBoxLayout;
    rotRow->setSpacing(3);
    QButtonGroup *rot = new QButtonGroup(props);
    for(int k=0; k<4; k++)
    {
        QPushButton *b = new QPushButton(QString("%1").arg(k*90) + QChar(0xB0));
        b->setCheckable(true);
        b->setMinimumWidth(b->fontMetrics().horizontalAdvance(b->text()) + 18);
        rot->addButton(b, k);
        rotRow->addWidget(b);
    }
    QDoubleSpinBox *angle = spin(-180, 180, 0.5, 1, QString(QChar(0xB0)));
    rotRow->addWidget(angle);
    f->addRow(tr("Rotation"), rotRow);
    QHBoxLayout *mirRow = new QHBoxLayout;
    QPushButton *mirH = new QPushButton(tr("horizontal")), *mirV = new QPushButton(tr("vertical"));
    mirH->setCheckable(true); mirV->setCheckable(true);
    mirRow->addWidget(mirH); mirRow->addWidget(mirV); mirRow->addStretch();
    f->addRow(tr("Mirror"), mirRow);
    QHBoxLayout *opRow = new QHBoxLayout;
    QSlider *opacity = new QSlider(Qt::Horizontal);
    opacity->setRange(5, 100);
    QSpinBox *opacityValue = new QSpinBox;
    opacityValue->setRange(5, 100);
    opacityValue->setSuffix(" %");
    opRow->addWidget(opacity, 1); opRow->addWidget(opacityValue);
    f->addRow(tr("Opacity"), opRow);
    QCheckBox *locked = new QCheckBox(tr("Locked (not moved by dragging)"));
    f->addRow(QString(), locked);
    v->addWidget(props);
    v->addStretch();
    scroll->setWidget(page);
    BlueprintsLeftPage = scroll;
    LeftStackWidget->addWidget(BlueprintsLeftPage);

    auto current = [this]() -> PlaneBlueprint& { return WorkPlanes.Prints[qBound(0, WorkPlanes.PrintSelected, int(BlueprintSlots) - 1)]; };
    auto changed = [this]()
    {
        RefreshGLViews();
        UpdateBlueprintsUI();
    };
    //vehicle extent along an axis (for the edge buttons)
    auto extent = [this](int a, float &lo, float &hi)
    {
        NodeBeam *nb = CurrentNodeBeam;
        if(nb->Nodes.isEmpty()) return false;
        lo = 1e30f; hi = -1e30f;
        for(const Node &n : nb->Nodes) { const float p = WorkPlane::Pos(n)[a]; lo = qMin(lo, p); hi = qMax(hi, p); }
        return true;
    };

    BlueprintFieldsRefresh = [=]()
    {
        const int s = qBound(0, WorkPlanes.PrintSelected, int(BlueprintSlots) - 1);
        const PlaneBlueprint &bp = WorkPlanes.Prints[s];
        const bool has = !bp.Image.isNull();
        static const char *axes = "XYZ";
        const int a = WorkPlane::SlotAxis(s);
        props->setTitle(tr("%1 - settings").arg(BlueprintSlotName(s)));
        props->setEnabled(has);
        file->setText(has ? QString("%1  (%2 x %3 px)").arg(QFileInfo(bp.File).fileName()).arg(bp.Image.width()).arg(bp.Image.height()) : tr("no picture"));
        file->setToolTip(bp.File);
        chLabel->setText(QString(QChar(axes[WorkPlane::HAxis(a)])));
        cvLabel->setText(QString(QChar(axes[WorkPlane::VAxis(a)])));
        axisLabel->setText(tr("Along %1").arg(QChar(axes[a])));
        //edge names for RoR axes: left +X, front -Y, top +Z
        static const char *low[] = { QT_TRANSLATE_NOOP("MainWindow", "Right edge"), QT_TRANSLATE_NOOP("MainWindow", "Front edge"), QT_TRANSLATE_NOOP("MainWindow", "Bottom") };
        static const char *high[] = { QT_TRANSLATE_NOOP("MainWindow", "Left edge"), QT_TRANSLATE_NOOP("MainWindow", "Back edge"), QT_TRANSLATE_NOOP("MainWindow", "Top") };
        toLow->setText(tr(low[a]));
        toHigh->setText(tr(high[a]));
        const QSignalBlocker b1(width), b2(height), b3(ch), b4(cv), b5(depth), b6(angle), b7(opacity), b8(opacityValue), b9(locked), b10(mirH), b11(mirV), b12(rot);
        width->setValue(bp.Width);
        height->setValue(qMax(0.01f, WorkPlane::BlueprintHeight(bp)));
        ch->setValue(bp.CenterH);
        cv->setValue(bp.CenterV);
        depth->setValue(bp.Depth);
        angle->setValue(bp.Angle);
        opacity->setValue(qRound(bp.Opacity*100.0f));
        opacityValue->setValue(qRound(bp.Opacity*100.0f));
        locked->setChecked(bp.Locked);
        mirH->setChecked(bp.Mirror);
        mirV->setChecked(bp.MirrorV);
        if(QAbstractButton *r = rot->button((bp.Rotate/90) % 4)) r->setChecked(true);
        for(const char *k : { "replace", "remove", "fit", "calib", "mirror" }) BlueprintButtons.value(k)->setEnabled(has);
        {
            const QSignalBlocker bc(BlueprintButtons.value("calib"));
            BlueprintButtons.value("calib")->setChecked(WorkPlanes.PrintCalib > 0);
        }
    };

    /* fields -> picture */
    auto field = [=](QDoubleSpinBox *box, std::function<void(PlaneBlueprint&, double)> set)
    {
        QObject::connect(box, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [=](double val)
        {
            if(current().Image.isNull()) return;
            set(current(), val);
            changed();
        });
    };
    field(width, [](PlaneBlueprint &bp, double val) { bp.Width = float(val); });
    field(height, [](PlaneBlueprint &bp, double val)
    {
        const float h = WorkPlane::BlueprintHeight(bp);
        if(h > 1e-6f) bp.Width = float(val)*bp.Width/h;
    });
    field(ch, [](PlaneBlueprint &bp, double val) { bp.CenterH = float(val); });
    field(cv, [](PlaneBlueprint &bp, double val) { bp.CenterV = float(val); });
    field(depth, [](PlaneBlueprint &bp, double val) { bp.Depth = float(val); });
    field(angle, [](PlaneBlueprint &bp, double val) { bp.Angle = float(val); });
    QObject::connect(step, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [depth](double val) { depth->setSingleStep(val); });
    QObject::connect(minus, &QPushButton::clicked, this, [=]() { depth->setValue(depth->value() - step->value()); });
    QObject::connect(plus, &QPushButton::clicked, this, [=]() { depth->setValue(depth->value() + step->value()); });
    QObject::connect(toZero, &QPushButton::clicked, this, [=]() { depth->setValue(0.0); });
    QObject::connect(toLow, &QPushButton::clicked, this, [=]()
    {
        float lo, hi;
        if(extent(WorkPlane::SlotAxis(WorkPlanes.PrintSelected), lo, hi)) depth->setValue(lo);
    });
    QObject::connect(toHigh, &QPushButton::clicked, this, [=]()
    {
        float lo, hi;
        if(extent(WorkPlane::SlotAxis(WorkPlanes.PrintSelected), lo, hi)) depth->setValue(hi);
    });
    QObject::connect(toNode, &QPushButton::clicked, this, [=]()
    {
        NodeBeam *nb = CurrentNodeBeam;
        if(nb->SelectedNodes.isEmpty() || nb->SelectedNodes.first() < 0 || nb->SelectedNodes.first() >= nb->Nodes.size())
        {
            statusBar()->showMessage(tr("Select a node first: the picture goes to its position"), 6000);
            return;
        }
        depth->setValue(WorkPlane::Pos(nb->Nodes.at(nb->SelectedNodes.first()))[WorkPlane::SlotAxis(WorkPlanes.PrintSelected)]);
    });
    QObject::connect(rot, &QButtonGroup::idClicked, this, [=](int k)
    {
        if(current().Image.isNull()) return;
        current().Rotate = k*90;
        changed();
    });
    QObject::connect(mirH, &QPushButton::toggled, this, [=](bool on) { if(current().Image.isNull()) return; current().Mirror = on; changed(); });
    QObject::connect(mirV, &QPushButton::toggled, this, [=](bool on) { if(current().Image.isNull()) return; current().MirrorV = on; changed(); });
    QObject::connect(locked, &QCheckBox::toggled, this, [=](bool on) { if(current().Image.isNull()) return; current().Locked = on; changed(); });
    QObject::connect(opacity, &QSlider::valueChanged, this, [=](int val)
    {
        if(current().Image.isNull()) return;
        { const QSignalBlocker b(opacityValue); opacityValue->setValue(val); }
        current().Opacity = val/100.0f;
        RefreshGLViews();
    });
    QObject::connect(opacityValue, QOverload<int>::of(&QSpinBox::valueChanged), opacity, &QSlider::setValue);
    QObject::connect(browse, &QPushButton::clicked, this, [this]() { LoadBlueprintPicture(WorkPlanes.PrintSelected); });

    /* list */
    QObject::connect(BlueprintList, &QListWidget::currentRowChanged, this, [this](int r)
    {
        if(r < 0) return;
        WorkPlanes.PrintSelected = r;
        WorkPlanes.PrintCalib = 0;
        if(BlueprintFieldsRefresh) BlueprintFieldsRefresh();
        RefreshGLViews();
    });
    QObject::connect(BlueprintList, &QListWidget::itemChanged, this, [this](QListWidgetItem *it)
    {
        const int s = BlueprintList->row(it);
        if(s < 0 || WorkPlanes.Prints[s].Image.isNull()) return;
        WorkPlanes.Prints[s].Show = it->checkState() == Qt::Checked;
        RefreshGLViews();
    });
    QObject::connect(BlueprintList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it)
    {
        const int s = BlueprintList->row(it);
        if(s < 0) return;
        if(WorkPlanes.Prints[s].Image.isNull()) { LoadBlueprintPicture(s); return; }
        //look at that side (tilt, heading as in the views menu of the 3D view)
        static const int dir[6][2] = { {270*16, 270*16}, {270*16, 90*16}, {270*16, 0}, {270*16, 180*16}, {0, 180*16}, {180*16, 0} };
        for(int i=0; i<2; i++) glWidgetViews[i]->SetViewDirection(dir[s][0], dir[s][1]);
    });

    /* tools on top */
    QObject::connect(BlueprintButtons.value("load"), &QToolButton::clicked, this, [this]()
    {
        //empty selected side: load there; else choose the side
        if(WorkPlanes.Prints[WorkPlanes.PrintSelected].Image.isNull()) { LoadBlueprintPicture(WorkPlanes.PrintSelected); return; }
        QMenu menu(this);
        for(int s=0; s<BlueprintSlots; s++)
        {
            QAction *act = menu.addAction(BlueprintSlotName(s) + (WorkPlanes.Prints[s].Image.isNull() ? QString() : tr("  (replace)")));
            act->setData(s);
        }
        QToolButton *b = static_cast<QToolButton*>(BlueprintButtons.value("load"));
        QAction *chosen = menu.exec(b->mapToGlobal(QPoint(0, b->height())));
        if(chosen) LoadBlueprintPicture(chosen->data().toInt());
    });
    QObject::connect(BlueprintButtons.value("replace"), &QToolButton::clicked, this, [this]() { LoadBlueprintPicture(WorkPlanes.PrintSelected); });
    QObject::connect(BlueprintButtons.value("remove"), &QToolButton::clicked, this, [this]()
    {
        WorkPlanes.Prints[WorkPlanes.PrintSelected] = PlaneBlueprint();
        WorkPlanes.PrintCalib = 0;
        UpdateBlueprintsUI();
        RefreshGLViews();
    });
    QObject::connect(BlueprintButtons.value("fit"), &QToolButton::clicked, this, [=]()
    {
        BlueprintFit(WorkPlanes.PrintSelected);
        changed();
    });
    QObject::connect(BlueprintButtons.value("mirror"), &QToolButton::clicked, this, [=]()
    {
        current().Mirror = !current().Mirror;
        changed();
    });
    QObject::connect(BlueprintButtons.value("calib"), &QToolButton::toggled, this, [this](bool on)
    {
        WorkPlanes.PrintCalib = on ? 1 : 0;
        if(on) statusBar()->showMessage(tr("2 points: click two points of a known length on the picture in the 3D view"), 10000);
        RefreshGLViews();
    });

    /* the 3D views: dragging, picking, the two points */
    for(int i=0; i<2; i++)
    {
        QObject::connect(glWidgetViews[i], &GLWidget::BlueprintChanged, this, [this](bool done)
        {
            if(BlueprintFieldsRefresh) BlueprintFieldsRefresh();
            for(int k=0; k<2; k++) glWidgetViews[k]->update();
            if(done) { UpdateBlueprintsUI(); RefreshGLViews(); }
        });
        QObject::connect(glWidgetViews[i], &GLWidget::BlueprintPicked, this, [this](int) { UpdateBlueprintsUI(); RefreshGLViews(); });
        QObject::connect(glWidgetViews[i], &GLWidget::BlueprintCalibrated, this, [=](QVector3D p1, QVector3D p2)
        {
            PlaneBlueprint &bp = current();
            const double d = (p2 - p1).length();
            if(d < 1e-6) return;
            bool ok = false;
            const double real = QInputDialog::getDouble(this, tr("2 points"), tr("Real length between the two points (m):"), d, 0.001, 10000, 3, &ok);
            if(!ok || real <= 0.0) { UpdateBlueprintsUI(); RefreshGLViews(); return; }
            const float factor = float(real/d);
            const int a = WorkPlane::SlotAxis(WorkPlanes.PrintSelected), H = WorkPlane::HAxis(a), V = WorkPlane::VAxis(a);
            bp.Width *= factor;
            bp.CenterH = p1[H] + (bp.CenterH - p1[H])*factor;   //the first point stays where it is
            bp.CenterV = p1[V] + (bp.CenterV - p1[V])*factor;
            statusBar()->showMessage(tr("Scaled by %1").arg(factor, 0, 'f', 4), 6000);
            changed();
        });
    }
    //tab open: handles in the 3D view
    QObject::connect(ui->EditorTab, &QTabWidget::currentChanged, this, [this](int)
    {
        const bool on = ui->EditorTab->currentWidget() == BlueprintsTopPage;
        if(on == WorkPlanes.PrintTool) return;
        WorkPlanes.PrintTool = on;
        if(!on) WorkPlanes.PrintCalib = 0;
        if(on) UpdateBlueprintsUI();
        RefreshGLViews();
    });
    UpdateBlueprintsUI();
}

/* ===== Structure tab, RoR mode: beam options and beam defaults ===== */

static QString RoRBeamDefsShort(const QString &args)
{
    const QStringList f = RoRBeamFields(args);
    QStringList v;
    for(int k=0; k<qMin(2, f.size()); k++) v << f.at(k);
    return v.join(" / ");
}

/* Counts of the options in the selection, the blocks in the list */
void MainWindow::UpdateRoRBeamTools(bool force)
{
    if(!RoRMode || !RoRBeamOptTitle || RoRBeamTools.isEmpty()) return;
    if(!force && ui->EditorTab->currentWidget() != ui->tab) return;
    NodeBeam *nb = CurrentNodeBeam;
    const QVector<const RoRBeamAttr*> attrs = nb->RoRAttrList();
    int count[4] = {0, 0, 0, 0}, sel = 0;
    QString limit;
    bool sameLimit = true, anyS = false;
    int detacher = 0;
    for(int i : nb->SelectedBeams)
    {
        if(i < 0 || i >= attrs.size()) continue;
        if(!sel) detacher = attrs.at(i) ? attrs.at(i)->Detacher : 0;
        sel++;
        const QStringList f = attrs.at(i) ? RoRBeamFields(attrs.at(i)->Props) : QStringList();
        const QString o = f.isEmpty() ? QString() : f.first();
        if(o.contains('r')) count[2]++;
        else if(o.contains('s')) count[3]++;
        else count[0]++;
        if(o.contains('i')) count[1]++;
        if(o.contains('s'))
        {
            const QString l = f.size() > 1 ? f.at(1) : QString();
            if(!anyS) limit = l; else if(l != limit) sameLimit = false;
            anyS = true;
        }
    }
    QString defs;
    for(const RoRBeamDefaults &d : nb->RoRExtra.Info.BeamDefaults) defs += d.Args + (d.Deleted ? "x" : "") + "|";
    const QString sig = QString("%1;%2,%3,%4,%5;%6;%7;%8").arg(sel).arg(count[0]).arg(count[1]).arg(count[2]).arg(count[3]).arg(limit).arg(defs).arg(nb->RoRNewBeamBlock) + QString(";%1").arg(detacher);
    if(!force && sig == RoRBeamToolsSig) return;
    RoRBeamToolsSig = sig;
    RoRBeamOptTitle->setText("<b style='color:#8a4a00'>" + tr("Options") + "</b> <span style='color:#666'>" +
                             (sel ? tr("(%n selected)", nullptr, sel) : tr("(no beam selected)")) + "</span>");
    for(int c=0; c<4; c++)
    {
        QToolButton *b = RoRBeamChip[c];
        b->setText(b->property("chipText").toString() + (count[c] ? QString(" %1").arg(count[c]) : QString()));
        const QSignalBlocker block(b);
        b->setChecked(sel > 0 && count[c] == sel);
        b->setEnabled(sel > 0);
    }
    {
        const QSignalBlocker block(RoRSupportLimit);
        RoRSupportLimit->setEnabled(anyS);
        RoRSupportLimit->setValue(anyS && sameLimit ? limit.toDouble() : 0.0);
    }
    {
        const QSignalBlocker block(RoRDetacherSpin);
        if(sel) RoRDetacherSpin->setValue(detacher);      //of the first one; without a selection it stays for "Select group"
    }
    const QSignalBlocker block(RoRBeamDefCombo);
    RoRBeamDefCombo->clear();
    const QVector<RoRBeamDefaults> &d = nb->RoRExtra.Info.BeamDefaults;
    RoRBeamDefCombo->addItem(tr("#0  RoR defaults"), 0);
    for(int b=1; b<d.size(); b++)
        if(!d.at(b).Deleted) RoRBeamDefCombo->addItem(QString("#%1  %2").arg(b).arg(RoRBeamDefsShort(d.at(b).Args)), b);
    const int at = RoRBeamDefCombo->findData(nb->RoRBeamBlock(nb->RoRNewBeamBlock));
    RoRBeamDefCombo->setCurrentIndex(qMax(0, at));
}

/* Chip clicked: normal / rope / support for all selected beams, invisible on or off */
void MainWindow::ApplyRoRBeamChip(int chip)
{
    NodeBeam *nb = CurrentNodeBeam;
    if(nb->SelectedBeams.isEmpty()) return;
    //all selected have it already: rope/support -> normal, invisible -> off
    bool all = true;
    for(int i : nb->SelectedBeams)
    {
        const RoRBeamAttr *a = nb->RoRAttrOf(i);
        const QStringList f = a ? RoRBeamFields(a->Props) : QStringList();
        const QString o = f.isEmpty() ? QString() : f.first();
        const bool has = chip == 0 ? !(o.contains('r') || o.contains('s')) : o.contains(chip == 1 ? 'i' : chip == 2 ? 'r' : 's');
        if(!has) all = false;
    }
    for(int i : nb->SelectedBeams)
    {
        RoRBeamAttr *a = nb->RoRAttrOf(i, true);
        if(!a) continue;
        QStringList f = RoRBeamFields(a->Props);
        QString o = f.isEmpty() ? QString() : f.first();
        o.remove('v');
        if(chip == 1) { if(all) o.remove('i'); else if(!o.contains('i')) o += 'i'; }
        else
        {
            o.remove('r'); o.remove('s'); o.remove('n');
            if(!all && chip == 2) o.prepend('r');
            if(!all && chip == 3) o.prepend('s');
        }
        if(f.isEmpty()) f << QString();
        f[0] = o;
        if(!o.contains('s') && f.size() > 1) f = f.mid(0, 1) + f.mid(2);   //the limit only goes with support beams
        if(f.size() > 1 && f.first().isEmpty()) f[0] = "v";               //RoR needs an option in front of the limit
        while(!f.isEmpty() && f.last().isEmpty()) f.removeLast();
        a->Props = f.join(", ");
    }
    RoRBeamsChanged();
}

/* After a change of beam options or defaults: lists, views, undo */
void MainWindow::RoRBeamsChanged()
{
    UpdateRoRBeamTools(true);
    //the labels of the beams list (the selection stays)
    const QVector<const RoRBeamAttr*> attrs = CurrentNodeBeam->RoRAttrList();
    for(QTreeWidgetItemIterator it(ui->treeWidget_2); *it; ++it)
    {
        if((*it)->type() != 1100) continue;
        const int i = (*it)->text(4).toInt();
        if(i < 0 || i >= CurrentNodeBeam->Beams.size()) continue;
        QString t = CurrentNodeBeam->Beams.at(i).Node1Name + ", " + CurrentNodeBeam->Beams.at(i).Node2Name;
        if(i < attrs.size() && attrs.at(i))
        {
            if(!attrs.at(i)->Props.isEmpty()) t += "   [" + attrs.at(i)->Props + "]";
            if(attrs.at(i)->Block > 0) t += QString("   #%1").arg(attrs.at(i)->Block);
        }
        (*it)->setText(0, t);
    }
    RefreshGLViews();
    UndoCheckpoint();
}

/* Table of the set_beam_defaults blocks: values, new, delete */
void MainWindow::RoRBeamDefaultsDialog()
{
    NodeBeam *nb = CurrentNodeBeam;
    QVector<RoRBeamDefaults> defs = nb->RoRExtra.Info.BeamDefaults;
    if(defs.isEmpty()) defs.append(RoRBeamDefaults());
    QHash<QString, QVector<RoRBeamAttr>> attrs = nb->RoRExtra.Info.BeamAttrs;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Beam defaults (set_beam_defaults)"));
    dialog.resize(820, 360);
    QVBoxLayout *v = new QVBoxLayout(&dialog);
    QTableWidget *table = new QTableWidget(&dialog);
    const QStringList heads = { "#", tr("Spring"), tr("Damp"), tr("Deform"), tr("Break"), tr("Diameter"), tr("Material"), tr("Plastic"), tr("Beams") };
    table->setColumnCount(heads.size());
    table->setHorizontalHeaderLabels(heads);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    v->addWidget(table);
    QLabel *note = new QLabel(tr("The beams after a set_beam_defaults line use its values; -1 or empty: RoR default. "
                                 "Saved in the vehicle file exactly where RoR reads them."));
    note->setWordWrap(true);
    note->setStyleSheet("color: #555;");
    v->addWidget(note);
    static const char *ror[] = { "9000000", "12000", "400000", "1000000", "0.05", "tracks/beam", "0" };
    auto beamsIn = [&attrs](int b)
    {
        int n = 0;
        for(const QVector<RoRBeamAttr> &l : attrs) for(const RoRBeamAttr &a : l) if(a.Block == b) n++;
        return n;
    };
    std::function<void()> fill = [&]()
    {
        table->setRowCount(0);
        for(int b=0; b<defs.size(); b++)
        {
            if(defs.at(b).Deleted) continue;
            const int r = table->rowCount();
            table->insertRow(r);
            const QStringList f = RoRBeamFields(defs.at(b).Args);
            QTableWidgetItem *id = new QTableWidgetItem(b == 0 ? tr("0 (RoR)") : QString::number(b));
            id->setData(Qt::UserRole, b);
            id->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            table->setItem(r, 0, id);
            for(int c=0; c<7; c++)
            {
                QTableWidgetItem *it = new QTableWidgetItem(b == 0 ? QString(ror[c]) : (c < f.size() ? f.at(c) : QString()));
                if(b == 0) { it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable); it->setForeground(QColor(120, 120, 120)); }
                table->setItem(r, c + 1, it);
            }
            QTableWidgetItem *n = new QTableWidgetItem(QString::number(beamsIn(b)));
            n->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            table->setItem(r, 8, n);
        }
    };
    auto collect = [&]()
    {
        for(int r=0; r<table->rowCount(); r++)
        {
            const int b = table->item(r, 0)->data(Qt::UserRole).toInt();
            if(b <= 0) continue;
            QStringList f;
            for(int c=1; c<=7; c++) f << table->item(r, c)->text().trimmed();
            while(!f.isEmpty() && f.last().isEmpty()) f.removeLast();
            for(QString &x : f) if(x.isEmpty()) x = "-1";
            defs[b].Args = f.join(", ");
        }
    };
    fill();
    QHBoxLayout *buttons = new QHBoxLayout;
    QPushButton *add = new QPushButton(tr("New block"));
    add->setToolTip(tr("A new set_beam_defaults with the values of the selected one"));
    QPushButton *del = new QPushButton(tr("Delete (beams to the block before)"));
    buttons->addWidget(add);
    buttons->addWidget(del);
    buttons->addStretch();
    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->addWidget(box);
    v->addLayout(buttons);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&]()
    {
        collect();
        const QList<QTableWidgetItem*> s = table->selectedItems();
        const int from = s.isEmpty() ? 0 : table->item(s.first()->row(), 0)->data(Qt::UserRole).toInt();
        RoRBeamDefaults d;
        d.Args = from > 0 ? defs.at(from).Args : QString("9000000, 12000, 400000, 1000000, 0.05");
        defs.append(d);   //OrigArgs empty: new in the file
        fill();
        table->selectRow(table->rowCount() - 1);
    });
    QObject::connect(del, &QPushButton::clicked, &dialog, [&]()
    {
        collect();
        const QList<QTableWidgetItem*> s = table->selectedItems();
        if(s.isEmpty()) return;
        const int b = table->item(s.first()->row(), 0)->data(Qt::UserRole).toInt();
        if(b <= 0) return;
        defs[b].Deleted = true;
        int to = b - 1;
        while(to > 0 && defs.at(to).Deleted) to--;
        for(QVector<RoRBeamAttr> &l : attrs) for(RoRBeamAttr &a : l) if(a.Block == b) a.Block = to;
        fill();
    });
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, [&]()
    {
        for(int r=0; r<table->rowCount(); r++)
            for(int c=1; c<=7 && table->item(r, 0)->data(Qt::UserRole).toInt() > 0; c++)
            {
                const QString value = table->item(r, c)->text().trimmed();
                const QString why = RoRSyntax::ValueProblem({QString(), c == 6 ? 's' : 'n', QString(), {}, QString()}, value);   //6: material
                if(why.isEmpty()) { continue; }
                table->setCurrentCell(r, c);
                QMessageBox::warning(&dialog, dialog.windowTitle(), tr("'%1': %2").arg(value, why));
                return;
            }
        dialog.accept();
    });
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if(dialog.exec() != QDialog::Accepted) return;
    collect();
    nb->RoRExtra.Info.BeamDefaults = defs;
    nb->RoRExtra.Info.BeamAttrs = attrs;
    nb->RoRNewBeamBlock = nb->RoRBeamBlock(nb->RoRNewBeamBlock);
    RoRBeamsChanged();
}
