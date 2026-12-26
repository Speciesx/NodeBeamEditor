#include <QString>
#include <QVector>
#include <QApplication>
#include <qmath.h>

#include <qopengl.h>
#include <QMatrix4x4>
#include <QVector3D>
#include <QQuaternion>
#include <QFile>
#include <QTime>
#include <QElapsedTimer>
#include <QXmlStreamWriter>

#include "NodeBeam.h"
#include "EditorPrefs.h"
#include "RoRSyntax.h"
#include "RoRTexture.h"
#include <QRegularExpression>
#include <QHash>
#include <QSet>
#include <QSaveFile>
#include <cstring>
#include <QDir>
#include <QFileInfo>
#include <QDirIterator>
#include <QPair>

#include <QJsonValue>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include "LuaBridge/LuaBridge.h"
#include "LuaBridge/RefCountedPtr.h"
#include "LuaBridge/RefCountedObject.h"

void Node::clear()
{
    GroupID = 0;
}

void Node::CalcUID()
{
    UID = 0.5f*(green+blue)*(green+blue+1)+blue;
}

void Beam::clear()
{
    BeamGroupID = 0;
    HasBeamDefs=0;
    draw = 0;
}

NodeBeam::NodeBeam(QObject *parent): QObject(parent)
{
    VehicleName = "";
    VehicleInGameName = "";
    VehicleAuthors.resize(1);
    VehicleAuthors[0] = "";
    green=0;
    blue=0;
    ActiveNodeGroup=-1;
    ActiveBeamGroup=-1;
    TextBoxoutdated = 0;

    DefaultPrefixCalculator=0;
    LuaComment=0;
    TempNode.clear();
    TempBeam.clear();

    /*
    //Add hydros in list types
    JBEAM_ListType ListType;
    ListType.drawtype = ListType.BEAM;
    ListType.keyword = "hydros";
    ListType.nodeamount = 2;
    ListType.nodenames.append(tr("Choose 1st hydro node"));
    ListType.nodenames.append(tr("Choose 2nd hydro node"));
    ListType.JBEAM_template = "\"%1\", \"%2\", 0.5";
    ListType.JBEAM_tableheader = "[\"id1:\",\"id2:\"],";
    ListTypes.append(ListType);*/

    Load_ListTypes();
}

NodeBeam::~NodeBeam(void)
{

}

/* Rigs of rods importer */
void NodeBeam::ImportNBFile(const QString &fileName, const QString *text)
{
    QFile file(fileName);
    //Binary: keeps the original line endings for Save As (readLine() handles both)
    if (!text && !file.open(QFile::ReadOnly)) {
//        QMessageBox::warning(this, tr("Application"),
//                             tr("Cannot read file %1:\n%2.")
//                             .arg(fileName)
//                             .arg(file.errorString()));
//        return;
    }

    //Keep the original text for Save As
    bool utf8 = true;
    const QString SourceText = text ? *text : RoRSyntax::DecodeFile(file.readAll(), utf8);
    if(!text) file.close();

    #ifndef QT_NO_CURSOR
        QApplication::setOverrideCursor(Qt::WaitCursor);
    #endif

    ClearRoRVisuals();
    RoRSelectedKind = RoRNone;
    RoRSelectedIndex = -1;
    SelectedCinecams.clear();
    RoRExtra.Info.SourceFile = fileName;
    RoRExtra.Info.SourceText = SourceText;
    RoRExtra.Info.SourceUtf8 = utf8;
    RoRExtra.Info.WorkText = SourceText;
    RoRExtra.Info.SourceEditorMode = EditorMode;
    ParseRoRText(SourceText, true);

    #ifndef QT_NO_CURSOR
        QApplication::restoreOverrideCursor();
    #endif
}

/* Parse a RoR text line by line. CurrentRoRLine is the line number (0 =
   title), so every element knows where it came from. */
void NodeBeam::ParseRoRText(const QString &text, bool structure)
{
    /* Lines, blocks and keywords as RoR's parser sees them (RoRSyntax.h):
       comments start with ';' or '/', keywords are case insensitive and
       directives (set_..., enable_advanced_deformation, submesh, ...) do not
       change the block. CurrentRoRLine is the line number in the text. */
    QStringList lines = text.split('\n');
    for(int i=0; i<lines.size(); i++) if(lines[i].endsWith('\r')) lines[i].chop(1);
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    ParsingStructure = structure;
    CurrentRoRLine = 0;
    if(structure) { RoRExtra.Info.BeamDefaults = { RoRBeamDefaults() }; RoRExtra.Info.BeamAttrs.clear(); RoRParseBlock = 0; RoRParseDetacher = 0; }
    if(structure) VehicleName = lines.isEmpty() ? QString() : lines.first().trimmed();

    int ParsingMode = 0;
    int SubmeshStart = 0; //First cab triangle of the current submesh
    int FileNodes = 0;    //nodes in file order as RoR numbers them (with generated ones)

    //Blocks the editor reads (ParseLine, ParseRoRExtra, ParseRoRInfo)
    static const QHash<QString, int> Modes = {
        {"nodes", 1}, {"beams", 2}, {"nodes2", 3}, {"globals", 4}, {"description", 5}, {"engine", 7},
        {"engoption", 8}, {"torquecurve", 9}, {"minimass", 10}, {"brakes", 11}, {"managedmaterials", 13},
        {"cameras", 14}, {"cinecam", 15}, {"cab", 21}, {"texcoords", 22},
        {"wheels", 30}, {"wheels2", 31}, {"meshwheels", 32}, {"meshwheels2", 33},
        {"flexbodywheels", 34}, {"axles", 35},
        {"wings", 40}, {"turboprops", 41}, {"turboprops2", 42}, {"pistonprops", 43},
        {"turbojets", 44}, {"fusedrag", 45}, {"screwprops", 46},
        {"props", 50}, {"flexbodies", 51}, {"flares", 52}, {"flares2", 53}, {"flares3", 53},
        //sections that connect two nodes like a beam (first two fields)
        {"shocks", 60}, {"shocks2", 61}, {"shocks3", 62}, {"hydros", 63}, {"commands", 64},
        {"commands2", 65}, {"animators", 66}, {"triggers", 67}, {"ropes", 68}
    };

    for(int i=0; i<lines.size(); i++)
    {
        CurrentRoRLine = i;
        const QString CurrentLine = lines.at(i).trimmed();
        const RoRSyntax::LineInfo &l = info.at(i);
        if(CurrentLine.isEmpty()) continue;
        if(l.title)
        {
            if(structure) VehicleName = CurrentLine;
            continue;
        }
        if(l.comment)
        {
            //";grp:" comments are the node and beam groups of the editor
            if(CurrentLine.startsWith(";grp:") && structure && (ParsingMode == 1 || ParsingMode == 2 || ParsingMode == 3))
                ParseLine(CurrentLine, ParsingMode == 3 ? 1 : ParsingMode);
            continue;
        }
        if(l.kind == RoRSyntax::Block)
        {
            ParsingMode = Modes.value(l.keyword, 0);
            continue;
        }
        if(l.kind == RoRSyntax::EndBlock) { ParsingMode = 0; continue; }
        if(l.kind == RoRSyntax::Ignored) continue;
        if(l.kind == RoRSyntax::Directive)
        {
            const QStringList a = RoRSyntax::Args(CurrentLine);
            if(structure) RoRParseDetacher = RoRSyntax::DetacherAfter(CurrentLine, RoRParseDetacher);
            if(l.keyword == "author") RoRExtra.Info.Authors.append(CurrentLine.mid(6).simplified());
            else if(l.keyword == "fileinfo") RoRExtra.Info.FileInfo = CurrentLine.mid(8).simplified();
            else if(l.keyword == "submesh") { SubmeshStart = RoRCab.size(); RoRExtra.CabTexcoords.append(QHash<QString, QPointF>()); }
            else if(l.keyword == "backmesh") { for(int k=SubmeshStart; k<RoRCab.size(); k++) RoRCab[k].BackMesh = true; }
            else if(l.keyword == "set_beam_defaults" && structure)
            {
                RoRBeamDefaults d;
                d.Args = d.OrigArgs = a.mid(1).join(", ");
                RoRExtra.Info.BeamDefaults.append(d);
                RoRParseBlock = RoRExtra.Info.BeamDefaults.size() - 1;
            }
            else if(l.keyword == "set_node_defaults" && structure && a.size() > 1)
            {
                //set_node_defaults loadweight, friction, volume, surface, options (-1 = RoR default)
                const float w = a.at(1).toFloat();
                RoRExtra.Info.DefaultLoadWeight = w < 0.0f ? -1.0f : w;
            }
            continue;
        }
        //Free text of the description section
        if(ParsingMode == 5)
        {
            RoRExtra.Info.Description += CurrentLine + "\n";
            continue;
        }
        //Count the nodes like RoR (nodes, nodes2, cinecam, wheels in file order)
        if(ParsingMode == 1 || ParsingMode == 3)
            if(RoRSyntax::Args(CurrentLine).size() >= 4) FileNodes++;
        const int wheelsBefore = RoRExtra.Wheels.size(), cinecamsBefore = RoRExtra.Cinecams.size();
        //nodes and beams only when the structure is parsed
        if(structure || ParsingMode < 1 || ParsingMode > 3) ParseLine(CurrentLine, ParsingMode == 3 ? 1 : ParsingMode);
        if(RoRExtra.Cinecams.size() > cinecamsBefore)
            RoRExtra.GeneratedNodes.insert(QString::number(FileNodes++), qMakePair(-cinecamsBefore - 1, 0));
        if(RoRExtra.Wheels.size() > wheelsBefore)
        {
            const RoRWheel &w = RoRExtra.Wheels.last();
            const bool rim = (w.Kind == "wheels2" || w.Kind == "flexbodywheels");
            const int count = qBound(0, w.Rays, 1000)*(rim ? 4 : 2);
            for(int k=0; k<count; k++) RoRExtra.GeneratedNodes.insert(QString::number(FileNodes++), qMakePair(wheelsBefore, k));
        }
    }
    //new beams: in the beam defaults that are active at the end of the file
    if(structure) RoRNewBeamBlock = RoRParseBlock;
    ParsingStructure = true;
}

/* ===== Editing the RoR text (WorkText) ===== */

QStringList NodeBeam::RoRWorkLines() const
{
    QStringList lines = RoRExtra.Info.WorkText.split('\n');
    for(int i=0; i<lines.size(); i++) if(lines[i].endsWith('\r')) lines[i].chop(1);
    return lines;
}

void NodeBeam::SetRoRWorkLines(const QStringList &lines)
{
    const QString eol = RoRExtra.Info.WorkText.contains("\r\n") ? "\r\n" : "\n";
    RoRExtra.Info.WorkText = lines.join(eol);
}

/* Parse the RoR elements again from WorkText; nodes, beams and the
   information from the nodes section stay as they are */
void NodeBeam::ReparseRoRElements()
{
    const RoRInfo keep = RoRExtra.Info;
    const int mode = EditorMode;
    EditorMode = keep.SourceEditorMode;
    RoRCab.clear();
    RoRExtra.clear();
    ParseRoRText(keep.WorkText, false);
    static_cast<RoRFileState&>(RoRExtra.Info) = keep;   //options, defaults, texts: nothing to list here
    EditorMode = mode;
    if(RoRSelectedIndex >= RoRElementCount(RoRSelectedKind)) { RoRSelectedKind = RoRNone; RoRSelectedIndex = -1; }
    for(int i=SelectedCinecams.size()-1; i>=0; i--)
        if(SelectedCinecams.at(i) >= RoRExtra.Cinecams.size()) SelectedCinecams.remove(i);
}

QString NodeBeam::RoRLine(int line) const
{
    const QStringList lines = RoRWorkLines();
    return (line >= 0 && line < lines.size()) ? lines.at(line) : QString();
}

bool NodeBeam::RoRReplaceLine(int line, const QString &text, bool reparse)
{
    QStringList lines = RoRWorkLines();
    if(line < 0 || line >= lines.size()) return false;
    lines[line] = text;
    SetRoRWorkLines(lines);
    if(reparse) ReparseRoRElements();
    return true;
}

/* Block of every line, as RoR's parser sees it ("" before the first one) */
static QStringList RoRSectionMap(const QStringList &lines)
{
    QStringList map;
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    for(int i=0; i<info.size(); i++) map << info.at(i).block;
    return map;
}

/* A line with values (not empty, no comment, no keyword or directive) */
static bool RoRIsDataLine(const QString &line)
{
    const QString t = line.trimmed();
    if(t.isEmpty() || RoRSyntax::IsComment(t)) return false;
    return RoRSyntax::Keyword(t) == RoRSyntax::NoKeyword;
}

/* Sections that became empty because lines of them were removed: their
   header goes too (with the comment lines right below it and the blank line
   above it). A submesh without cab triangles goes with its texcoords and
   backmesh. headers: the header lines of the blocks lines were removed
   from; gone: lines already removed. Sections that were empty before are
   left alone. Returns the further lines to remove. */
static QVector<int> RoRDropEmptyBlocks(const QStringList &lines, const QSet<int> &headers, const QSet<int> &gone, bool hadData = false)
{
    QSet<int> drop;
    auto blockKw = [&lines](int i) -> QString
    {
        QString kw;
        const RoRSyntax::KeywordKind k = RoRSyntax::Keyword(lines.at(i).trimmed(), &kw);
        return k == RoRSyntax::Block ? kw : QString();
    };
    auto isEnd = [&lines](int i) -> bool
    {
        const RoRSyntax::KeywordKind k = RoRSyntax::Keyword(lines.at(i).trimmed());
        return k == RoRSyntax::Block || k == RoRSyntax::EndBlock;
    };
    auto kept = [&](int i) { return !gone.contains(i) && !drop.contains(i); };
    //end of the block of a header: the next block or end
    auto regionEnd = [&](int h) -> int { int e = h + 1; while(e < lines.size() && !isEnd(e)) e++; return e; };
    auto hasData = [&](int h) -> bool
    {
        for(int i=h+1, e=regionEnd(h); i<e; i++) if(kept(i) && RoRIsDataLine(lines.at(i))) return true;
        return false;
    };
    auto dropHeader = [&](int h)
    {
        drop.insert(h);
        for(int i=h+1, e=regionEnd(h); i<e; i++)
        {
            const QString t = lines.at(i).trimmed();
            if(gone.contains(i)) continue;
            if(!t.isEmpty() && RoRSyntax::IsComment(t)) drop.insert(i); //column legend of the block
            else break;
        }
        //one blank line above, if the block is followed by a blank line or the end anyway
        int above = h - 1;
        while(above > 0 && gone.contains(above)) above--;
        if(above > 0 && lines.at(above).trimmed().isEmpty() && !drop.contains(above)) drop.insert(above);
    };
    for(int h : headers)
    {
        if(h <= 0 || h >= lines.size()) continue;
        const QString kw = blockKw(h);
        if(kw.isEmpty() || kw == "nodes" || kw == "nodes2" || kw == "description") continue;
        //was it empty before? then it stays
        bool before = hadData;   //hadData: the caller already took lines out of these blocks
        for(int i=h+1, e=regionEnd(h); i<e && !before; i++) if(RoRIsDataLine(lines.at(i))) before = true;
        if(!before || hasData(h)) continue;
        dropHeader(h);
        if(kw != "cab") continue;
        //the submesh of these cab triangles
        int sub = -1;
        for(int i=h-1; i>0 && sub<0; i--)
        {
            QString d;
            if(RoRSyntax::Keyword(lines.at(i).trimmed(), &d) == RoRSyntax::Directive && d == "submesh") sub = i;
            else if(!blockKw(i).isEmpty() && blockKw(i) != "texcoords" && blockKw(i) != "cab") break;
        }
        if(sub < 0) continue;
        int end = sub + 1;
        bool cabLeft = false;
        for(; end<lines.size(); end++)
        {
            QString d;
            const RoRSyntax::KeywordKind k = RoRSyntax::Keyword(lines.at(end).trimmed(), &d);
            if(k == RoRSyntax::Directive && d == "submesh") break;
            if(k == RoRSyntax::EndBlock || (k == RoRSyntax::Block && d != "cab" && d != "texcoords")) break;
            if(k == RoRSyntax::Block && d == "cab" && end != h && hasData(end)) cabLeft = true;
        }
        if(cabLeft) continue;
        drop.insert(sub);
        for(int i=sub+1; i<end; i++)
        {
            QString d;
            const RoRSyntax::KeywordKind k = RoRSyntax::Keyword(lines.at(i).trimmed(), &d);
            if(k == RoRSyntax::Block && d == "texcoords") dropHeader(i);
            else if(k == RoRSyntax::Directive && d == "backmesh") drop.insert(i);
            else if(RoRIsDataLine(lines.at(i))) drop.insert(i); //texcoords of the submesh
        }
    }
    QVector<int> out = drop.values().toVector();
    std::sort(out.begin(), out.end());
    return out;
}

/* Header line of the block a line is in (-1: none) */
static int RoRBlockHeader(const QStringList &lines, int line)
{
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    if(line <= 0 || line >= info.size() || info.at(line).block.isEmpty()) return -1;
    for(int i=line; i>0; i--)
    {
        QString kw;
        if(RoRSyntax::Keyword(lines.at(i).trimmed(), &kw) == RoRSyntax::Block)
            return kw == info.at(line).block ? i : -1;
    }
    return -1;
}

/* Numbers that name the n-th flare, wheel or axle after lines were added or
   removed: they name the same element as before. map: old line -> line in
   after, -1 removed. after gets the new numbers; returned are its lines
   whose element is gone (transfercase: stays, the Checks report it). */
static QVector<int> RoRFollowNumbers(const QStringList &before, const QVector<int> &map, QStringList &after)
{
    QVector<int> orphans;
    const QStringList old = before;       //before and after may be the same list
    const QVector<RoRSyntax::LineInfo> oldInfo = RoRSyntax::Classify(old), newInfo = RoRSyntax::Classify(after);
    for(const RoRSyntax::NumberedRef &ref : RoRSyntax::NumberedRefs())
    {
        QVector<int> users;
        for(int i=0; i<old.size(); i++) if(oldInfo.at(i).data && oldInfo.at(i).block == ref.section && map.value(i, -1) >= 0) users << i;
        if(users.isEmpty()) continue;
        const QVector<int> was = RoRSyntax::NumberedLines(oldInfo, ref);
        QVector<int> now = RoRSyntax::NumberedLines(newInfo, ref);
        //same list: without the lines that are being removed
        QSet<int> kept;
        for(int l : map) if(l >= 0) kept.insert(l);
        if(old.size() == after.size()) { QVector<int> k; for(int l : now) if(kept.contains(l)) k << l; now = k; }
        for(int i : users)
        {
            RoRSyntax::Tokens t = RoRSyntax::Tokenize(after.at(map.at(i)));
            bool changed = false, orphan = false;
            for(int k : ref.values)
            {
                bool ok = false;
                const int n = t.tok.value(k).toInt(&ok) - ref.first;
                if(!ok || n < 0 || n >= was.size()) continue;      //none, or wrong before
                const int line = map.at(was.at(n));
                if(line < 0) { orphan = true; continue; }
                const int m = now.indexOf(line);
                if(m >= 0 && m != n) { t.tok[k] = QString::number(m + ref.first); changed = true; }
            }
            if(orphan && ref.section != "transfercase") orphans << map.at(i);
            else if(changed) after[map.at(i)] = t.Join();
        }
    }
    return orphans;
}

/* Lines of a text that got lines added: old line -> new line */
static QVector<int> RoRAddedMap(const QStringList &before, const QStringList &after)
{
    QVector<int> map(before.size(), -1);
    for(int i=0, k=0; i<before.size(); i++)
    {
        while(k < after.size() && after.at(k) != before.at(i)) k++;
        if(k < after.size()) map[i] = k++;
    }
    return map;
}

bool NodeBeam::RoRRemoveLines(const QVector<int> &remove, bool reparse)
{
    QStringList lines = RoRWorkLines();
    QSet<int> gone, headers;
    for(int l : remove)
        if(l > 0 && l < lines.size())
        {
            gone.insert(l);
            const int h = RoRBlockHeader(lines, l);
            if(h >= 0) headers.insert(h);
        }
    if(gone.isEmpty()) return false;
    //the lines that belong to a removed prop or flexbody go with it, else RoR gives them to the one before
    {
        const QVector<int> owners = RoRSyntax::Owners(lines);
        for(int i=0; i<lines.size(); i++) if(owners.at(i) >= 0 && gone.contains(owners.at(i))) gone.insert(i);
    }
    //what names a removed flare, wheel or axle goes with it, the others follow their element
    {
        QVector<int> map(lines.size());
        for(int i=0; i<lines.size(); i++) map[i] = gone.contains(i) ? -1 : i;
        for(int l : RoRFollowNumbers(lines, map, lines))
        {
            if(gone.contains(l)) continue;
            gone.insert(l);
            const int h = RoRBlockHeader(lines, l);
            if(h >= 0) headers.insert(h);
        }
    }
    for(int l : RoRDropEmptyBlocks(lines, headers, gone)) gone.insert(l);
    QVector<int> all = gone.values().toVector();
    std::sort(all.begin(), all.end());
    for(int k=all.size()-1; k>=0; k--) lines.removeAt(all.at(k));
    SetRoRWorkLines(lines);
    if(reparse) ReparseRoRElements();
    return true;
}

bool NodeBeam::RoRRemoveLine(int line, bool reparse)
{
    return RoRRemoveLines(QVector<int>() << line, reparse);
}


QString NodeBeam::RoRSectionOfLine(int line) const
{
    const QStringList map = RoRSectionMap(RoRWorkLines());
    return (line >= 0 && line < map.size()) ? map.at(line) : QString();
}

QVector<int> NodeBeam::RoRSectionLineNumbers(const QString &section) const
{
    QVector<int> result;
    const QStringList lines = RoRWorkLines();
    const QStringList map = RoRSectionMap(lines);
    for(int i=0; i<lines.size(); i++)
        if(i > 0 && map.at(i) == section && RoRIsDataLine(lines.at(i))) result << i;
    return result;
}

QStringList NodeBeam::RoRSectionLines(const QString &section) const
{
    QStringList result;
    const QVector<int> numbers = RoRSectionLineNumbers(section);
    for(int i=0; i<numbers.size(); i++) result << RoRLine(numbers.at(i));
    return result;
}

/* Order of the sections in a vehicle file, like the RoR documentation and
   most vehicles have them. A new section goes behind the nearest one before
   it in this order that the file has (engturbo behind engine/engoption). */
static const QStringList &RoRSectionOrder()
{
    static const QStringList order = {
        "globals", "managedmaterials", "nodes", "nodes2", "beams", "cameras", "cinecam",
        "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2", "animators", "triggers",
        "rotators", "rotators2", "slidenodes", "railgroups", "lockgroups",
        "wheels", "wheels2", "meshwheels", "meshwheels2", "flexbodywheels", "axles", "interaxles", "transfercase", "wheeldetachers",
        "engine", "engoption", "engturbo", "torquecurve", "brakes",
        "ropes", "ropables", "ties", "hooks", "fixes", "contacters", "minimass", "collisionboxes",
        "wings", "airbrakes", "turboprops", "turboprops2", "pistonprops", "turbojets", "fusedrag", "screwprops",
        "particles", "exhausts", "flares", "flares2", "flares3", "materialflarebindings", "flaregroups_no_import",
        "props", "flexbodies", "soundsources", "soundsources2", "videocamera", "camerarail", "description"
    };
    return order;
}

/* Directives that go with the drivetrain (behind brakes / engine) */
static bool RoRDrivetrainDirective(const QString &kw)
{
    return kw == "antilockbrakes" || kw == "tractioncontrol" || kw == "cruisecontrol" || kw == "speedlimiter";
}

/* Last line of a section (header, values, the directives that belong to its
   elements); not the comments, blank lines and *_defaults behind it, they
   usually belong to what follows. -1: the file has no such section */
static int RoRSectionEnd(const QStringList &lines, const QStringList &map, const QString &section)
{
    int last = -1;
    for(int i=1; i<lines.size(); i++)
    {
        if(map.at(i) != section) continue;
        QString kw;
        const RoRSyntax::KeywordKind kind = RoRSyntax::Keyword(lines.at(i).trimmed(), &kw);
        if(kind == RoRSyntax::Block && kw == section) last = i;
        else if(RoRIsDataLine(lines.at(i))) last = i;
        else if(last >= 0 && kind == RoRSyntax::Directive
                && (RoRSyntax::OwnerKind(kw) || RoRDrivetrainDirective(kw))) last = i;
    }
    return last;
}

/* Lines of the last prop / flexbody of the file that are behind its section
   (in another block): directly behind it, where they mean the same */
static void RoRGatherOwned(QStringList &lines, const QString &section)
{
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    const QVector<int> owners = RoRSyntax::Owners(lines, info);
    int last = -1;
    for(int i=0; i<lines.size(); i++) if(info.at(i).data && info.at(i).block == section && RoRSyntax::Args(lines.at(i)).size() >= 10) last = i;
    if(last < 0) return;
    int to = last + 1;
    for(int i=last+1; i<lines.size(); i++)
    {
        if(owners.at(i) != last) continue;
        if(info.at(i).block == section) to = i + 1;
        else lines.insert(to++, lines.takeAt(i));      //to <= i: the lines behind i keep their place
    }
}

/* Lines that belong to a prop or flexbody (keyword: only these) */
QVector<int> NodeBeam::RoROwnedLines(int line, const QString &keyword) const
{
    QVector<int> out;
    const QStringList lines = RoRWorkLines();
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    const QVector<int> owners = RoRSyntax::Owners(lines, info);
    for(int i=0; i<lines.size(); i++)
        if(line >= 0 && owners.at(i) == line && (keyword.isEmpty() || info.at(i).keyword == keyword)) out << i;
    return out;
}

/* A new line for a prop or flexbody: behind those it has. Returns its number */
int NodeBeam::RoRInsertOwned(int line, const QString &text, bool reparse)
{
    QStringList lines = RoRWorkLines();
    if(line <= 0 || line >= lines.size()) return -1;
    QString kw;
    RoRSyntax::Keyword(text.trimmed(), &kw);
    const QVector<int> same = RoROwnedLines(line, kw);
    const int at = (same.isEmpty() ? line : same.last()) + 1;
    lines.insert(at, text);
    SetRoRWorkLines(lines);
    if(reparse) ReparseRoRElements();
    return at;
}

/* Insert a line at the end of a section (the last one of that name). A
   section the file has not yet is added at its place (RoRSectionOrder),
   cab and texcoords behind the last "submesh"; else in front of "end". */
int NodeBeam::RoRInsertLine(const QString &section, const QString &text, bool reparse)
{
    QStringList lines = RoRWorkLines();
    //a new prop or flexbody must not get in between the last one and its lines further down
    if(section == "props" || section == "flexbodies") RoRGatherOwned(lines, section);
    const QStringList original = lines;
    const QStringList map = RoRSectionMap(lines);
    int after = -1, header = -1;
    for(int i=0; i<lines.size(); i++)
    {
        if(map.at(i) != section) continue;
        QString kw;
        const RoRSyntax::KeywordKind kind = RoRSyntax::Keyword(lines.at(i).trimmed(), &kw);
        if(kind == RoRSyntax::Block && kw == section) header = i;
        else if(RoRIsDataLine(lines.at(i))) after = i;
        //lines that belong to the element before them (flexbody forset, prop add_animation)
        else if(after >= 0 && kind == RoRSyntax::Directive && RoRSyntax::OwnerKind(kw)) after = i;
    }
    int at;
    if(after >= 0) at = after + 1;
    else if(header >= 0) at = header + 1;
    else
    {
        int end = -1;
        for(int i=lines.size()-1; i>0; i--) if(lines.at(i).trimmed() == "end") { end = i; break; }
        if(end < 0) end = lines.size();
        //behind the section before it ...
        int behind = -1, before = -1;
        if(section == "cab" || section == "texcoords")
        {
            for(int i=1; i<lines.size(); i++)
            {
                QString kw;
                if(RoRSyntax::Keyword(lines.at(i).trimmed(), &kw) == RoRSyntax::Directive && kw == "submesh") behind = i;
            }
        }
        else
        {
            const QStringList &order = RoRSectionOrder();
            const int pos = order.indexOf(section);
            for(int k=pos-1; pos >= 0 && k>=0 && behind < 0; k--) behind = RoRSectionEnd(lines, map, order.at(k));
            //... or in front of the first one after it
            for(int k=pos+1; pos >= 0 && behind < 0 && k<order.size(); k++)
                for(int i=1; i<lines.size(); i++)
                {
                    QString kw;
                    if(RoRSyntax::Keyword(lines.at(i).trimmed(), &kw) == RoRSyntax::Block && kw == order.at(k)
                       && (before < 0 || i < before)) { before = i; break; }
                }
        }
        if(behind >= 0 && behind < end)
        {
            lines.insert(behind + 1, QString());
            lines.insert(behind + 2, section);
            at = behind + 3;
            if(at >= lines.size() || !lines.at(at).trimmed().isEmpty()) lines.insert(at, QString());
        }
        else if(before > 0 && before <= end)
        {
            //the comment lines right above the next section belong to it
            while(before > 1 && RoRSyntax::IsComment(lines.at(before - 1).trimmed()) && !lines.at(before - 1).trimmed().isEmpty()) before--;
            lines.insert(before, QString());
            lines.insert(before, section);
            at = before + 1;
        }
        else
        {
            lines.insert(end, QString());
            lines.insert(end, section);
            at = end + 1;
            lines.insert(at, QString()); //blank line after the new section
        }
    }
    lines.insert(at, text);
    //not into a detacher_group that is open there
    if(RoRSyntax::InDetacherGroup(section))
    {
        int group = 0;
        for(int i=0; i<at; i++) group = RoRSyntax::DetacherAfter(lines.at(i), group);
        if(group)
        {
            lines.insert(at + 1, RoRSyntax::DetacherLine(group));
            lines.insert(at, RoRSyntax::DetacherLine(0));
            at++;
        }
    }
    RoRFollowNumbers(original, RoRAddedMap(original, lines), lines);
    SetRoRWorkLines(lines);
    if(reparse) ReparseRoRElements();
    return at;
}

/* detacher_group a line is in */
int NodeBeam::RoRLineDetacher(int line) const
{
    const QStringList lines = RoRWorkLines();
    int group = 0;
    for(int i=0; i<line && i<lines.size(); i++) group = RoRSyntax::DetacherAfter(lines.at(i), group);
    return group;
}

/* Put one line into a detacher_group (0: none); its neighbours stay in theirs */
void NodeBeam::RoRSetLineDetacher(int line, int group)
{
    QStringList lines = RoRWorkLines();
    const int now = RoRLineDetacher(line);
    if(line <= 0 || line >= lines.size() || now == group) return;
    lines.insert(line + 1, RoRSyntax::DetacherLine(now));
    lines.insert(line, RoRSyntax::DetacherLine(group));
    //of the detacher_group lines that touch only the last counts, and only if it changes something
    auto isGroup = [&lines](int i) -> bool
    {
        QString kw;
        return i > 0 && i < lines.size() && RoRSyntax::Keyword(lines.at(i), &kw) == RoRSyntax::Directive && kw == "detacher_group";
    };
    for(int i=line+3; i>=qMax(1, line-1); i--)
    {
        if(!isGroup(i)) continue;
        int before = 0;
        for(int k=0; k<i; k++) before = RoRSyntax::DetacherAfter(lines.at(k), before);
        if(isGroup(i + 1) || RoRSyntax::DetacherAfter(lines.at(i), before) == before) lines.removeAt(i);
    }
    SetRoRWorkLines(lines);
    ReparseRoRElements();
}

/* All lines of a directive (set_inertia_defaults, ... may come several times) */
QVector<int> NodeBeam::RoRDirectiveLines(const QString &keyword) const
{
    QVector<int> out;
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(RoRWorkLines());
    for(int i=0; i<info.size(); i++) if(info.at(i).kind == RoRSyntax::Directive && info.at(i).keyword == keyword.toLower()) out << i;
    return out;
}

int NodeBeam::RoRFindDirective(const QString &keyword) const
{
    const QStringList lines = RoRWorkLines();
    for(int i=1; i<lines.size(); i++)
    {
        QString kw;
        if(RoRSyntax::Keyword(lines.at(i).trimmed(), &kw) != RoRSyntax::NoKeyword && kw == keyword.toLower()) return i;
    }
    return -1;
}

int NodeBeam::RoRInsertDirective(const QString &text, bool top, bool reparse)
{
    QStringList lines = RoRWorkLines();
    const int first = RoRSyntax::TitleLine(lines) + 1;   //never in front of the name: it would become the name
    int at = first;
    QString kw;
    RoRSyntax::Keyword(text.trimmed(), &kw);
    int behind = -1;
    if(!top && RoRDrivetrainDirective(kw))
    {
        //ABS, TC, cruise control, speed limiter: with the others, else behind brakes / engine
        for(int i=1; i<lines.size(); i++)
        {
            QString k;
            if(RoRSyntax::Keyword(lines.at(i).trimmed(), &k) == RoRSyntax::Directive && RoRDrivetrainDirective(k)) behind = i;
        }
        const QStringList map = RoRSectionMap(lines);
        for(const char *s : {"brakes", "torquecurve", "engturbo", "engoption", "engine"})
            if(behind < 0) behind = RoRSectionEnd(lines, map, s);
    }
    if(behind >= 0) at = behind + 1;
    else if(!top)
    {
        at = lines.size();
        for(int i=lines.size()-1; i>0; i--) if(lines.at(i).trimmed() == "end") { at = i; break; }
    }
    at = qBound(qMin(first, int(lines.size())), at, int(lines.size()));
    lines.insert(at, text);
    SetRoRWorkLines(lines);
    if(reparse) ReparseRoRElements();
    return at;
}

int NodeBeam::RoRElementCount(int kind) const
{
    const RoRExtras &e = RoRExtra;
    switch(kind)
    {
    case RoRWheelKind: return e.Wheels.size();
    case RoRAxleKind: return e.Axles.size();
    case RoRWingKind: return e.Wings.size();
    case RoRPropellerKind: return e.Propellers.size();
    case RoRTurbojetKind: return e.Turbojets.size();
    case RoRFuseDragKind: return e.FuseDrags.size();
    case RoRScrewpropKind: return e.Screwprops.size();
    case RoRMeshKind: return e.MeshMarkers.size();
    case RoRFlareKind: return e.Flares.size();
    case RoRCameraKind: return e.Cameras.size();
    case RoRCinecamKind: return e.Cinecams.size();
    case RoRConnectionKind: return e.Info.Connections.size();
    }
    return 0;
}

int NodeBeam::RoRElementLine(int kind, int index) const
{
    if(index < 0 || index >= RoRElementCount(kind)) return -1;
    const RoRExtras &e = RoRExtra;
    switch(kind)
    {
    case RoRWheelKind: return e.Wheels.at(index).Line;
    case RoRAxleKind: return e.Axles.at(index).Line;
    case RoRWingKind: return e.Wings.at(index).Line;
    case RoRPropellerKind: return e.Propellers.at(index).Line;
    case RoRTurbojetKind: return e.Turbojets.at(index).Line;
    case RoRFuseDragKind: return e.FuseDrags.at(index).Line;
    case RoRScrewpropKind: return e.Screwprops.at(index).Line;
    case RoRMeshKind: return e.MeshMarkers.at(index).Line;
    case RoRFlareKind: return e.Flares.at(index).Line;
    case RoRCameraKind: return e.Cameras.at(index).Line;
    case RoRCinecamKind: return e.Cinecams.at(index).Line;
    case RoRConnectionKind: return e.Info.ConnectionLines.value(index, -1);
    }
    return -1;
}

QString NodeBeam::RoRElementName(int kind, int index) const
{
    if(index < 0 || index >= RoRElementCount(kind)) return QString();
    const RoRExtras &e = RoRExtra;
    const QString n = QString::number(index + 1);
    switch(kind)
    {
    case RoRWheelKind: return QString("%1 %2").arg(e.Wheels.at(index).Kind, n);
    case RoRAxleKind: return "Axle " + n;
    case RoRWingKind: return "Wing " + n;
    case RoRPropellerKind: return QString("%1 %2").arg(e.Propellers.at(index).Kind, n);
    case RoRTurbojetKind: return "Turbojet " + n;
    case RoRFuseDragKind: return "Fusedrag " + n;
    case RoRScrewpropKind: return "Screwprop " + n;
    case RoRMeshKind: return QString("%1 %2 (%3)").arg(e.MeshMarkers.at(index).Flexbody ? "Flexbody" : "Prop", n, e.MeshMarkers.at(index).Mesh);
    case RoRFlareKind: return QString("Flare %1 (%2)").arg(n, QString(e.Flares.at(index).Type));
    case RoRCameraKind: return "Camera " + n;
    case RoRCinecamKind: return "Cinecam " + n;
    case RoRConnectionKind: return QString("%1 %2").arg(e.Info.ConnectionKinds.value(index), n);
    }
    return QString();
}

QStringList NodeBeam::RoRElementNodes(int kind, int index) const
{
    QStringList n;
    if(index < 0 || index >= RoRElementCount(kind)) return n;
    const RoRExtras &e = RoRExtra;
    switch(kind)
    {
    case RoRWheelKind: n << e.Wheels.at(index).Node1 << e.Wheels.at(index).Node2; break;
    case RoRAxleKind: n << e.Axles.at(index).Wheel1[0] << e.Axles.at(index).Wheel1[1] << e.Axles.at(index).Wheel2[0] << e.Axles.at(index).Wheel2[1]; break;
    case RoRWingKind: for(int i=0; i<8; i++) n << e.Wings.at(index).Node[i]; break;
    case RoRPropellerKind: n << e.Propellers.at(index).Ref << e.Propellers.at(index).Back; for(int i=0; i<4; i++) n << e.Propellers.at(index).Blade[i]; break;
    case RoRTurbojetKind: n << e.Turbojets.at(index).Front << e.Turbojets.at(index).Back << e.Turbojets.at(index).Side; break;
    case RoRFuseDragKind: n << e.FuseDrags.at(index).Front << e.FuseDrags.at(index).Back; break;
    case RoRScrewpropKind: n << e.Screwprops.at(index).Ref << e.Screwprops.at(index).Back << e.Screwprops.at(index).Top; break;
    case RoRMeshKind: n << e.MeshMarkers.at(index).Ref << e.MeshMarkers.at(index).X << e.MeshMarkers.at(index).Y; break;
    case RoRFlareKind: n << e.Flares.at(index).Ref << e.Flares.at(index).X << e.Flares.at(index).Y; break;
    case RoRCameraKind: n << e.Cameras.at(index).Center << e.Cameras.at(index).Back << e.Cameras.at(index).Left; break;
    case RoRCinecamKind: for(int i=0; i<8; i++) n << e.Cinecams.at(index).Node[i]; break;
    case RoRConnectionKind: n << e.Info.Connections.at(index).first << e.Info.Connections.at(index).second; break;
    }
    n.removeAll(QString());
    n.removeAll("9999");
    return n;
}

/* Rigs of Rods import, parse line
Takes as arguments the line, and integer that represents
the section, nodes, beams, etc. */
void NodeBeam::ParseLine(QString line, int ParsingMode)
{

    QString temp;
    if(ParsingMode==1)
    {
        //ParsingNodes
        qDebug() << "Parsing nodes ...";
        if(line.indexOf(";grp:",0)==0)
        {
            NodeGroups.resize(NodeGroups.size()+1);
            NodeGroups[NodeGroups.size()-1].NodeGroupID = NodeGroups.size()-1;
            NodeGroups[NodeGroups.size()-1].NodeGroupName = line.right(line.length()-5);
            NodeGroups[NodeGroups.size()-1].draw=1;
            qDebug()<<"New node group added: " << NodeGroups[NodeGroups.size()-1].NodeGroupName << ", " << NodeGroups[NodeGroups.size()-1].NodeGroupID;
        }
        else
        {
            //id, x, y, z, options, load weight (separators like RoR: blanks , : |)
            const QStringList fields = RoRSyntax::Args(line);
            if(fields.size() >= 4)
            {
                TempNode.NodeName = fields.at(0);
                TempNode.RoRNodeType = false;
                const float x = fields.at(1).toFloat();
                const float y = fields.at(2).toFloat();
                const float z = fields.at(3).toFloat();
                if(EditorMode == 1)
                {
                    //Rigs of Rods axises (set in the editor properties)
                    TempNode.locY = x;
                    TempNode.locZ = y;
                    TempNode.locX = z;
                }
                else
                {
                    TempNode.locX = x;
                    TempNode.locY = y;
                    TempNode.locZ = z;
                }
                TempNode.Properties = (fields.size() >= 5) ? fields.mid(4).join(", ") : QString();
                //Options and load weight, kept for the RoR checks and the center of gravity
                RoRExtra.Info.NodeOrder.append(TempNode.NodeName);
                const bool loaded = fields.size() >= 5 && fields.at(4).contains('l');
                if(loaded && fields.size() >= 6)
                {
                    RoRExtra.Info.LoadNodes.append(TempNode.NodeName);
                    RoRExtra.Info.NodeLoadWeight.insert(TempNode.NodeName, fields.at(5).toFloat());
                }
                else if(RoRExtra.Info.DefaultLoadWeight >= 0.0f)
                {
                    //set_node_defaults with a load weight: the node has this mass (RoR: override)
                    RoRExtra.Info.LoadNodes.append(TempNode.NodeName);
                    RoRExtra.Info.NodeLoadWeight.insert(TempNode.NodeName, RoRExtra.Info.DefaultLoadWeight);
                }
                else if(loaded) RoRExtra.Info.LoadNodes.append(TempNode.NodeName);
                AddNode();
            }
            grid_index=0;

        }
    }
    else if(ParsingMode == 2)
    {
        //ParsingBeams
        qDebug() << "Parsing beams ...";   

        if(line.indexOf(";grp:",0)==0)
        {
            BeamGroups.resize(BeamGroups.size()+1);
            BeamGroups[BeamGroups.size()-1].BeamGroupID = BeamGroups.size()-1;
            BeamGroups[BeamGroups.size()-1].BeamGroupName = line.right(line.length()-5);
            BeamGroups[BeamGroups.size()-1].draw=1;
            qDebug()<<"New beam group added: " << BeamGroups[BeamGroups.size()-1].BeamGroupName << ", " << BeamGroups[BeamGroups.size()-1].BeamGroupID;
        }
        else
        {
            //node1, node2, options (separators like RoR: blanks , : |)
            const QStringList fields = RoRSyntax::Args(line);
            if(fields.size() < 2) return;
            TempBeam.Node1Name = fields.at(0);
            TempBeam.Node2Name = fields.at(1);
            TempBeam.Properties = fields.mid(2).join(", ");
            grid_index = 0;

            bool Node1Found = 0;
            bool Node2Found = 0;
            for(int luku=0; luku<Nodes.size(); luku++)
            {
                if(Nodes[luku].NodeName == TempBeam.Node1Name)
                {
                    TempBeam.Node1GlobalID = Nodes[luku].GlobalID;
                    Node1Found=1;
                }
                if(Nodes[luku].NodeName == TempBeam.Node2Name)
                {
                    TempBeam.Node2GlobalID = Nodes[luku].GlobalID;
                    Node2Found=1;
                }
            }
            // Skip beams that reference unknown nodes (listed in the RoR checks)
            if(!Node1Found || !Node2Found)
            {
                RoRExtra.Info.SkippedBeams.append(TempBeam.Node1Name + ", " + TempBeam.Node2Name);
                return;
            }
            TempBeam.draw = 1;
            TempBeam.RoRBlock = RoRParseBlock;
            TempBeam.RoRDetacher = RoRParseDetacher;
            AddBeamT(1);
        }
    }
    if(ParsingMode==3)
    {

    }
    else if(ParsingMode >= 30)
    {
        RoRExtras &e = RoRExtra;
        const int sizes[] = { e.Wheels.size(), e.Axles.size(), e.Wings.size(), e.Propellers.size(), e.Turbojets.size(),
                              e.FuseDrags.size(), e.Screwprops.size(), e.MeshMarkers.size(), e.Flares.size(),
                              e.Info.Connections.size() };
        ParseRoRExtra(line, ParsingMode);
        //remember the line of each new element
        const int l = CurrentRoRLine;
        for(int i=sizes[0]; i<e.Wheels.size(); i++) e.Wheels[i].Line = l;
        for(int i=sizes[1]; i<e.Axles.size(); i++) e.Axles[i].Line = l;
        for(int i=sizes[2]; i<e.Wings.size(); i++) e.Wings[i].Line = l;
        for(int i=sizes[3]; i<e.Propellers.size(); i++) e.Propellers[i].Line = l;
        for(int i=sizes[4]; i<e.Turbojets.size(); i++) e.Turbojets[i].Line = l;
        for(int i=sizes[5]; i<e.FuseDrags.size(); i++) e.FuseDrags[i].Line = l;
        for(int i=sizes[6]; i<e.Screwprops.size(); i++) e.Screwprops[i].Line = l;
        for(int i=sizes[7]; i<e.MeshMarkers.size(); i++) e.MeshMarkers[i].Line = l;
        for(int i=sizes[8]; i<e.Flares.size(); i++) e.Flares[i].Line = l;
        for(int i=sizes[9]; i<e.Info.Connections.size(); i++) e.Info.ConnectionLines.append(l);
    }
    else if(ParsingMode == 4 || ParsingMode == 7 || ParsingMode == 8 || ParsingMode == 9
            || ParsingMode == 11 || ParsingMode == 14 || ParsingMode == 15)
    {
        const int cams = RoRExtra.Cameras.size(), cines = RoRExtra.Cinecams.size();
        ParseRoRInfo(line, ParsingMode);
        for(int i=cams; i<RoRExtra.Cameras.size(); i++) RoRExtra.Cameras[i].Line = CurrentRoRLine;
        for(int i=cines; i<RoRExtra.Cinecams.size(); i++) RoRExtra.Cinecams[i].Line = CurrentRoRLine;
    }
    else if(ParsingMode == 21)
    {
        //Cab triangle: node1, node2, node3[, options]
        const QStringList fields = RoRSyntax::Args(line);
        if(fields.size() >= 3)
        {
            RoRCabTriangle tri;
            for(int i=0; i<3; i++) tri.Node[i] = fields.at(i);
            tri.Options = (fields.size() >= 4) ? fields.at(3) : QString();
            tri.BackMesh = false;
            tri.Submesh = RoRExtra.CabTexcoords.size() - 1;
            RoRCab.append(tri);
        }
    }
    else if(ParsingMode == 22)
    {
        //texcoords: node, u, v (of the current submesh)
        const QStringList fields = RoRSyntax::Args(line);
        if(fields.size() >= 3 && !RoRExtra.CabTexcoords.isEmpty())
            RoRExtra.CabTexcoords.last().insert(fields.at(0), QPointF(fields.at(1).toDouble(), fields.at(2).toDouble()));
    }

}

/* Rigs of Rods import: wheels, aerodynamics, props/flexbodies and flares.
   Only what is needed for display is kept; references are node names. */
void NodeBeam::ParseRoRExtra(const QString &line, int ParsingMode)
{
    QString data = line.section(';', 0, 0).trimmed();
    data.replace('\t', ' ');
    if(data.isEmpty()) return;

    if(ParsingMode == 35)
    {
        //axles: w1(n1 n2), w2(n3 n4), d(...)
        QRegularExpression wheelRx("w([12])\\(\\s*([^\\s)]+)\\s+([^\\s)]+)\\s*\\)");
        RoRAxle axle;
        int found = 0;
        QRegularExpressionMatchIterator it = wheelRx.globalMatch(data);
        while(it.hasNext())
        {
            QRegularExpressionMatch m = it.next();
            QString *w = (m.captured(1) == "1") ? axle.Wheel1 : axle.Wheel2;
            w[0] = m.captured(2);
            w[1] = m.captured(3);
            found++;
        }
        if(found == 2) RoRExtra.Axles.append(axle);
        return;
    }

    //Values separated like RoR does it (blanks , : |); directives never get here
    QStringList f = RoRSyntax::Args(data);

    if(ParsingMode >= 60)
    {
        static const char *kinds[] = {"shocks", "shocks2", "shocks3", "hydros", "commands", "commands2", "animators", "triggers", "ropes"};
        if(f.size() >= 2)
        {
            RoRExtra.Info.Connections.append(qMakePair(f.at(0), f.at(1)));
            RoRExtra.Info.ConnectionKinds.append(kinds[ParsingMode-60]);
        }
        return;
    }
    auto num = [&f](int i) { return (i < f.size()) ? f.at(i).toFloat() : 0.0f; };
    auto str = [&f](int i) { return (i < f.size()) ? f.at(i) : QString(); };

    switch(ParsingMode)
    {
    case 30: //wheels: radius, width, rays, n1, n2, snode, braking, propulsion, arm, ...
    {
        if(f.size() < 9) return;
        RoRWheel w;
        w.Kind = "wheels";
        w.Radius = num(0); w.RimRadius = 0.0f; w.Width = num(1);
        w.Rays = int(num(2));
        w.Node1 = str(3); w.Node2 = str(4);
        w.Braking = int(num(6)); w.Propulsion = int(num(7)); w.Arm = str(8);
        RoRExtra.Wheels.append(w);
        break;
    }
    case 31: case 32: case 33: case 34:
    {
        //meshwheels(2), flexbodywheels: tire radius, rim radius, width, rays, n1, n2, snode, braking, propulsion, arm, ...
        //wheels2: rim radius first, then tire radius (RoR Parser::ParseWheel2)
        if(f.size() < 10) return;
        static const char *kinds[] = {"wheels2", "meshwheels", "meshwheels2", "flexbodywheels"};
        RoRWheel w;
        w.Kind = kinds[ParsingMode-31];
        const bool rimFirst = (ParsingMode == 31);
        w.Radius = num(rimFirst ? 1 : 0); w.RimRadius = num(rimFirst ? 0 : 1); w.Width = num(2);
        w.Rays = int(num(3));
        w.Node1 = str(4); w.Node2 = str(5);
        w.Braking = int(num(7)); w.Propulsion = int(num(8)); w.Arm = str(9);
        if(ParsingMode == 32 || ParsingMode == 33)
        {
            //..., mass, spring, damping, side, rim mesh, tire material
            w.Side = str(13).isEmpty() ? QChar('l') : str(13).at(0);
            w.RimMesh = str(14);
        }
        else if(ParsingMode == 34)
        {
            //..., mass, tire spring, tire damping, rim spring, rim damping, side, rim mesh, tire mesh
            w.Side = str(15).isEmpty() ? QChar('l') : str(15).at(0);
            w.RimMesh = str(16); w.TireMesh = str(17);
        }
        RoRExtra.Wheels.append(w);
        break;
    }
    case 40: //wings: 8 nodes, 8 texcoords, type, chord, min, max, airfoil
    {
        if(f.size() < 20) return;
        RoRWing w;
        for(int i=0; i<8; i++) w.Node[i] = str(i);
        w.Type = str(16).isEmpty() ? QChar('n') : str(16).at(0);
        w.Chord = num(17); w.MinDeflection = num(18); w.MaxDeflection = num(19);
        w.Airfoil = str(20);
        RoRExtra.Wings.append(w);
        break;
    }
    case 41: case 42: case 43:
    {
        //turboprops: ref, back, p1..p4, power, airfoil
        //turboprops2/pistonprops: ref, back, p1..p4, couplenode, power, ...
        if(f.size() < 7) return;
        static const char *kinds[] = {"turboprops", "turboprops2", "pistonprops"};
        RoRPropeller p;
        p.Kind = kinds[ParsingMode-41];
        p.Ref = str(0); p.Back = str(1);
        for(int i=0; i<4; i++) p.Blade[i] = str(2+i);
        p.Power = (ParsingMode == 41) ? num(6) : num(7);
        RoRExtra.Propellers.append(p);
        break;
    }
    case 44: //turbojets: front, back, side, reversable, dry thrust, wet thrust, front diam, back diam, nozzle
    {
        if(f.size() < 8) return;
        RoRTurbojet j;
        j.Front = str(0); j.Back = str(1); j.Side = str(2);
        j.DryThrust = num(4); j.FrontDiameter = num(6); j.BackDiameter = num(7);
        RoRExtra.Turbojets.append(j);
        break;
    }
    case 45: //fusedrag: front, back, width, airfoil
    {
        if(f.size() < 3) return;
        RoRFuseDrag d;
        d.Front = str(0); d.Back = str(1);
        d.Width = (str(2) == "autocalc") ? 0.0f : num(2);
        RoRExtra.FuseDrags.append(d);
        break;
    }
    case 46: //screwprops: ref, back, top, power
    {
        if(f.size() < 4) return;
        RoRScrewprop p;
        p.Ref = str(0); p.Back = str(1); p.Top = str(2); p.Power = num(3);
        RoRExtra.Screwprops.append(p);
        break;
    }
    case 50: case 51: //props/flexbodies: ref, x, y, offx, offy, offz, rotx, roty, rotz, mesh
    {
        if(f.size() < 10) return;
        RoRMeshMarker m;
        m.Flexbody = (ParsingMode == 51);
        m.Ref = str(0); m.X = str(1); m.Y = str(2);
        m.OffsetX = num(3); m.OffsetY = num(4); m.OffsetZ = num(5);
        m.RotX = num(6); m.RotY = num(7); m.RotZ = num(8);
        m.Mesh = str(9);
        RoRExtra.MeshMarkers.append(m);
        break;
    }
    case 52: case 53:
    {
        //flares: ref, x, y, offx, offy, type, ...
        //flares2: ref, x, y, offx, offy, offz, type, ...
        int typeField = (ParsingMode == 52) ? 5 : 6;
        if(f.size() < typeField) return;   //no type: headlight
        RoRFlare fl;
        fl.Ref = str(0); fl.X = str(1); fl.Y = str(2);
        fl.OffsetX = num(3); fl.OffsetY = num(4);
        fl.OffsetZ = (ParsingMode == 53) ? num(5) : 0.0f;
        fl.Type = str(typeField).isEmpty() ? QChar('f') : str(typeField).at(0);
        RoRExtra.Flares.append(fl);
        break;
    }
    }
}

/* Rigs of Rods import: globals, engine, engoption, torquecurve, brakes,
   cameras and cinecam */
void NodeBeam::ParseRoRInfo(const QString &line, int ParsingMode)
{
    QString data = line.section(';', 0, 0).trimmed();
    data.replace('\t', ' ');
    if(data.isEmpty()) return;
    const QStringList f = RoRSyntax::Args(data);
    if(f.isEmpty()) return;
    RoRInfo &info = RoRExtra.Info;

    switch(ParsingMode)
    {
    case 4: //globals: dry mass, cargo mass, material
        if(f.size() >= 2) { info.DryMass = f.at(0).toFloat(); info.CargoMass = f.at(1).toFloat(); }
        if(f.size() >= 3) info.Material = f.at(2);
        break;
    case 7: info.Engine = f.join(", "); break;
    case 8: info.EngOption = f.join(", "); break;
    case 9: //torquecurve: "rpm, torque" points or the name of a predefined curve
        if(f.size() >= 2) info.TorqueCurve.append(QPointF(f.at(0).toDouble(), f.at(1).toDouble()));
        else info.TorqueCurveName = f.at(0);
        break;
    case 11: info.Brakes = f.join(", "); break;
    case 14: //cameras: center, back, left
        if(f.size() >= 3)
        {
            RoRCamera c;
            c.Center = f.at(0); c.Back = f.at(1); c.Left = f.at(2);
            RoRExtra.Cameras.append(c);
        }
        break;
    case 15: //cinecam: x, y, z, 8 nodes, spring, damping
        if(f.size() >= 11)
        {
            RoRCinecam c;
            float x = f.at(0).toFloat(), y = f.at(1).toFloat(), z = f.at(2).toFloat();
            //Same axes as the nodes
            if(EditorMode == 1) c.Position = QVector3D(z, x, y);
            else c.Position = QVector3D(x, y, z);
            for(int i=0; i<8; i++) c.Node[i] = f.at(3+i);
            RoRExtra.Cinecams.append(c);
        }
        break;
    }
}

/* Approximate center of gravity of a RoR vehicle: the dry mass is spread
   over the nodes by the length of the attached beams, the cargo mass over
   the load nodes ("l", load weight or set_node_defaults). Without a dry
   mass every node counts the same. */
bool NodeBeam::RoRCenterOfGravity(QVector3D &cog, float &mass) const
{
    const int count = Nodes.size();
    if(count == 0) return false;
    QVector<double> weight(count, 0.0);
    double total = 0.0;
    for(int i=0; i<Beams.size(); i++)
    {
        int a = Beams.at(i).Node1GlobalID, b = Beams.at(i).Node2GlobalID;
        if(a < 0 || b < 0 || a >= count || b >= count) continue;
        double len = (QVector3D(Nodes.at(a).locX, Nodes.at(a).locY, Nodes.at(a).locZ)
                    - QVector3D(Nodes.at(b).locX, Nodes.at(b).locY, Nodes.at(b).locZ)).length();
        weight[a] += 0.5*len; weight[b] += 0.5*len;
        total += len;
    }
    const RoRInfo &info = RoRExtra.Info;
    QVector<double> m(count, 0.0);
    for(int i=0; i<count; i++)
        m[i] = (info.DryMass > 0.0f && total > 0.0) ? info.DryMass*weight.at(i)/total : 1.0;

    //Load nodes
    QHash<QString, int> index;
    for(int i=0; i<count; i++) index.insert(Nodes.at(i).NodeName, i);
    int withoutWeight = 0;
    for(int i=0; i<info.LoadNodes.size(); i++) if(!info.NodeLoadWeight.contains(info.LoadNodes.at(i))) withoutWeight++;
    for(int i=0; i<info.LoadNodes.size(); i++)
    {
        int id = index.value(info.LoadNodes.at(i), -1);
        if(id < 0) continue;
        if(info.NodeLoadWeight.contains(info.LoadNodes.at(i))) m[id] += info.NodeLoadWeight.value(info.LoadNodes.at(i));
        else if(info.DefaultLoadWeight >= 0.0f) m[id] += info.DefaultLoadWeight;
        else if(withoutWeight > 0) m[id] += info.CargoMass/withoutWeight;
    }

    double sum = 0.0; QVector3D p(0,0,0);
    for(int i=0; i<count; i++)
    {
        sum += m.at(i);
        p += QVector3D(Nodes.at(i).locX, Nodes.at(i).locY, Nodes.at(i).locZ)*float(m.at(i));
    }
    if(sum <= 0.0) return false;
    cog = p/float(sum);
    mass = (info.DryMass > 0.0f) ? float(sum) : 0.0f;
    return true;
}

/* Checks of the current vehicle. Uses the node/beam model and the data of
   the last RoR import. Severity: 0 info, 1 warning, 2 error. */
QVector<RoRIssue> NodeBeam::RunRoRChecks() const
{
    QVector<RoRIssue> issues;
    auto add = [&issues](int severity, const QString &category, const QString &text, const QStringList &nodes)
    {
        RoRIssue i; i.Severity = severity; i.Category = category; i.Text = text; i.Nodes = nodes;
        issues.append(i);
    };
    const int count = Nodes.size();
    QHash<QString, int> index;
    for(int i=0; i<count; i++) index.insert(Nodes.at(i).NodeName, i);
    auto P = [&](int i) { return QVector3D(Nodes.at(i).locX, Nodes.at(i).locY, Nodes.at(i).locZ); };
    auto missing = [&index, this](const QStringList &names)
    {
        QStringList m;
        for(int i=0; i<names.size(); i++)
            if(!names.at(i).isEmpty() && names.at(i) != "9999" && !index.contains(names.at(i))
               && !RoRExtra.GeneratedNodes.contains(names.at(i))) m.append(names.at(i));
        return m;
    };
    auto existing = [&index](const QStringList &names)
    {
        QStringList e;
        for(int i=0; i<names.size(); i++) if(index.contains(names.at(i))) e.append(names.at(i));
        return e;
    };
    const RoRInfo &info = RoRExtra.Info;

    /* --- Nodes --- */
    QHash<QString, int> seen;
    for(int i=0; i<count; i++)
    {
        const QString &name = Nodes.at(i).NodeName;
        if(seen.contains(name)) add(2, "Nodes", QString("Duplicate node name %1").arg(name), QStringList() << name);
        seen.insert(name, i);
    }
    //RoR needs node numbers 0, 1, 2, ... in order (named nodes are separate)
    bool numeric = !info.NodeOrder.isEmpty();
    for(int i=0; i<info.NodeOrder.size() && numeric; i++) { bool ok; info.NodeOrder.at(i).toInt(&ok); if(!ok) numeric = false; }
    if(numeric)
        for(int i=0; i<info.NodeOrder.size(); i++)
            if(info.NodeOrder.at(i).toInt() != i)
            {
                add(2, "Nodes", QString("Node numbering: node %1 found where %2 was expected (RoR needs 0, 1, 2, ... in order)")
                    .arg(info.NodeOrder.at(i)).arg(i), QStringList() << info.NodeOrder.at(i));
                break;
            }
    //Nodes at the same position
    QHash<QString, int> grid;
    for(int i=0; i<count; i++)
    {
        QString key = QString("%1|%2|%3").arg(qRound(Nodes.at(i).locX*1000.0f)).arg(qRound(Nodes.at(i).locY*1000.0f)).arg(qRound(Nodes.at(i).locZ*1000.0f));
        if(grid.contains(key))
        {
            int j = grid.value(key);
            add(1, "Nodes", QString("Nodes %1 and %2 are at the same position").arg(Nodes.at(j).NodeName, Nodes.at(i).NodeName),
                QStringList() << Nodes.at(j).NodeName << Nodes.at(i).NodeName);
        }
        else grid.insert(key, i);
    }

    //Connection (shock, hydro, ...) to unknown nodes
    auto refs0 = [&](const QStringList &names, const QString &label)
    {
        QStringList m = missing(names);
        if(!m.isEmpty()) add(2, "Beams", QString("%1: unknown node(s) %2").arg(label, m.join(", ")), existing(names));
        return m.isEmpty();
    };

    /* --- Beams --- */
    QVector<int> degree(count, 0);
    QHash<QPair<int,int>, int> pairs;
    for(int i=0; i<Beams.size(); i++)
    {
        int a = Beams.at(i).Node1GlobalID, b = Beams.at(i).Node2GlobalID;
        if(a < 0 || b < 0 || a >= count || b >= count) continue;
        degree[a]++; degree[b]++;
        QStringList nodes = QStringList() << Nodes.at(a).NodeName << Nodes.at(b).NodeName;
        QString pair = nodes.join(", ");
        if(a == b) { add(2, "Beams", QString("Beam %1 connects a node with itself").arg(pair), nodes); continue; }
        QPair<int,int> key(qMin(a,b), qMax(a,b));
        pairs[key]++;
        if(pairs.value(key) == 2) add(1, "Beams", QString("Duplicate beam %1").arg(pair), nodes);
        float len = (P(a) - P(b)).length();
        if(len < 0.001f) add(2, "Beams", QString("Beam %1 has zero length").arg(pair), nodes);
        else if(len < 0.02f) add(1, "Beams", QString("Beam %1 is very short (%2 mm)").arg(pair).arg(len*1000.0f, 0, 'f', 1), nodes);
        else if(len > 12.0f) add(0, "Beams", QString("Beam %1 is very long (%2 m)").arg(pair).arg(len, 0, 'f', 1), nodes);
    }
    for(int i=0; i<info.SkippedBeams.size(); i++)
        add(2, "Beams", QString("Beam %1 references an unknown node (not imported)").arg(info.SkippedBeams.at(i)),
            existing(info.SkippedBeams.at(i).split(", ")));
    //shocks, hydros, commands, ropes, ... also connect nodes
    for(int i=0; i<info.Connections.size(); i++)
    {
        QStringList n = QStringList() << info.Connections.at(i).first << info.Connections.at(i).second;
        if(refs0(n, QString("%1 %2").arg(info.ConnectionKinds.value(i)).arg(n.join(", ")))) 
        {
            degree[index.value(n.at(0))]++;
            degree[index.value(n.at(1))]++;
        }
    }
    int floating = 0;
    for(int i=0; i<count; i++)
        if(degree.at(i) == 0 && floating++ < 200)
            add(1, "Nodes", QString("Node %1 has no beams").arg(Nodes.at(i).NodeName), QStringList() << Nodes.at(i).NodeName);

    /* --- Components: references to unknown nodes and broken geometry --- */
    auto refs = [&](const QString &category, const QString &label, const QStringList &names)
    {
        QStringList m = missing(names);
        if(!m.isEmpty()) add(2, category, QString("%1: unknown node(s) %2").arg(label, m.join(", ")), existing(names));
        return m.isEmpty();
    };
    auto collinear = [&](const QString &category, const QString &label, const QString &r, const QString &x, const QString &y)
    {
        if(!index.contains(r) || !index.contains(x) || !index.contains(y)) return;
        QVector3D pr = P(index.value(r));
        if(QVector3D::crossProduct(P(index.value(x)) - pr, P(index.value(y)) - pr).length() < 1e-6f)
            add(1, category, QString("%1: reference nodes %2, %3, %4 are on one line (no orientation)").arg(label, r, x, y),
                QStringList() << r << x << y);
    };
    const RoRExtras &e = RoRExtra;
    for(int i=0; i<RoRCab.size(); i++)
    {
        const RoRCabTriangle &t = RoRCab.at(i);
        QStringList n = QStringList() << t.Node[0] << t.Node[1] << t.Node[2];
        QString label = QString("Skin triangle %1 (%2)").arg(i+1).arg(n.join(","));
        if(refs("Skin", label, n))
        {
            QVector3D a = P(index.value(t.Node[0])), b = P(index.value(t.Node[1])), c = P(index.value(t.Node[2]));
            if(QVector3D::crossProduct(b-a, c-a).length() < 1e-6f) add(1, "Skin", label + ": triangle has no area", n);
        }
    }
    for(int i=0; i<e.Wheels.size(); i++)
    {
        const RoRWheel &w = e.Wheels.at(i);
        QStringList n = QStringList() << w.Node1 << w.Node2 << w.Arm;
        QString label = QString("Wheel %1 (%2)").arg(i+1).arg(w.Kind);
        if(refs("Wheels", label, n) && (w.Node1 == w.Node2 || (P(index.value(w.Node1)) - P(index.value(w.Node2))).length() < 0.001f))
            add(2, "Wheels", label + ": axis nodes are at the same position", n);
        if(w.Radius <= 0.0f) add(2, "Wheels", label + ": radius is zero", n);
    }
    for(int i=0; i<e.Axles.size(); i++)
        refs("Wheels", QString("Axle %1").arg(i+1), QStringList() << e.Axles.at(i).Wheel1[0] << e.Axles.at(i).Wheel1[1] << e.Axles.at(i).Wheel2[0] << e.Axles.at(i).Wheel2[1]);
    //differential letters: RoR drops the whole axle / interaxle line it cannot read
    for(const char *section : {"axles", "interaxles"})
    {
        const QVector<int> lines = RoRSectionLineNumbers(section);
        for(int i=0; i<lines.size(); i++)
        {
            const QRegularExpressionMatch m = QRegularExpression("d\\s*\\(([^)]*)\\)").match(RoRLine(lines.at(i)));
            if(!m.hasMatch() || RoRDiffModesValid(m.captured(1))) { continue; }
            add(2, "Drivetrain", QString("%1 %2: d(%3) is ignored by RoR together with the whole line, write d(%4)")
                .arg(QString(section) == "axles" ? "Axle" : "Interaxle").arg(i+1).arg(m.captured(1), RoRDiffModes(m.captured(1))), QStringList());
        }
    }
    for(int i=0; i<e.Wings.size(); i++)
    {
        QStringList n;
        for(int k=0; k<8; k++) n << e.Wings.at(i).Node[k];
        refs("Aerodynamics", QString("Wing %1").arg(i+1), n);
    }
    for(int i=0; i<e.Propellers.size(); i++)
    {
        const RoRPropeller &p = e.Propellers.at(i);
        refs("Aerodynamics", QString("Propeller %1 (%2)").arg(i+1).arg(p.Kind), QStringList() << p.Ref << p.Back << p.Blade[0] << p.Blade[1] << p.Blade[2] << p.Blade[3]);
    }
    for(int i=0; i<e.Turbojets.size(); i++)
        refs("Aerodynamics", QString("Turbojet %1").arg(i+1), QStringList() << e.Turbojets.at(i).Front << e.Turbojets.at(i).Back << e.Turbojets.at(i).Side);
    for(int i=0; i<e.FuseDrags.size(); i++)
        refs("Aerodynamics", QString("Fusedrag %1").arg(i+1), QStringList() << e.FuseDrags.at(i).Front << e.FuseDrags.at(i).Back);
    for(int i=0; i<e.Screwprops.size(); i++)
        refs("Aerodynamics", QString("Screwprop %1").arg(i+1), QStringList() << e.Screwprops.at(i).Ref << e.Screwprops.at(i).Back << e.Screwprops.at(i).Top);
    for(int i=0; i<e.MeshMarkers.size(); i++)
    {
        const RoRMeshMarker &m = e.MeshMarkers.at(i);
        QString label = QString("%1 %2 (%3)").arg(m.Flexbody ? "Flexbody" : "Prop").arg(i+1).arg(m.Mesh);
        if(refs("Meshes and lights", label, QStringList() << m.Ref << m.X << m.Y)) collinear("Meshes and lights", label, m.Ref, m.X, m.Y);
    }
    //Mesh files (only after they were searched)
    for(auto it = RoRMeshes.constBegin(); it != RoRMeshes.constEnd(); ++it)
        if(!it.value().Loaded)
            add(0, "Meshes and lights", QString("Mesh %1: %2%3").arg(it.key(), it.value().Error,
                it.value().Error == "file not found" ? " (add the folder under Display > Mesh folders)" : ""), QStringList());
    for(int i=0; i<e.Flares.size(); i++)
    {
        const RoRFlare &fl = e.Flares.at(i);
        QString label = QString("Flare %1").arg(i+1);
        if(refs("Meshes and lights", label, QStringList() << fl.Ref << fl.X << fl.Y)) collinear("Meshes and lights", label, fl.Ref, fl.X, fl.Y);
    }
    for(int i=0; i<e.Cameras.size(); i++)
    {
        const RoRCamera &c = e.Cameras.at(i);
        if(refs("Cameras", QString("Camera %1").arg(i+1), QStringList() << c.Center << c.Back << c.Left))
            collinear("Cameras", QString("Camera %1").arg(i+1), c.Center, c.Back, c.Left);
    }
    for(int i=0; i<e.Cinecams.size(); i++)
    {
        QStringList n;
        for(int k=0; k<8; k++) n << e.Cinecams.at(i).Node[k];
        refs("Cameras", QString("Cinecam %1").arg(i+1), n);
    }

    /* --- Mass --- */
    if(info.DryMass <= 0.0f) add(1, "Mass", "globals: no dry mass set", QStringList());
    if(info.CargoMass > 0.0f && info.LoadNodes.isEmpty())
        add(1, "Mass", QString("globals: cargo mass %1 kg but no load nodes (option l)").arg(info.CargoMass), QStringList());
    QVector3D cog; float mass = 0.0f;
    if(RoRCenterOfGravity(cog, mass))
        add(0, "Mass", QString("Center of gravity (approx.) %1 / %2 / %3%4").arg(cog.x(), 0, 'f', 2).arg(cog.y(), 0, 'f', 2).arg(cog.z(), 0, 'f', 2)
            .arg(mass > 0.0f ? QString(", total mass %1 kg").arg(mass, 0, 'f', 0) : QString()), QStringList());

    return issues;
}

/* ===== Meshes for props and flexbodies (OGRE binary .mesh) ===== */

/* Raw deflate decoder (RFC 1951, after Mark Adler's puff) for .zip entries;
   Qt has no public zip API. Returns an empty array on error. */
namespace
{
struct RoRInflater
{
    const uchar *in; int inLen; int inPos = 0;
    quint32 bitBuf = 0; int bitCnt = 0; bool error = false; bool lastBlock = false;
    int maxOut = 256*1024*1024; //more output than the zip says means broken data
    QByteArray out;

    int bits(int need)
    {
        quint32 val = bitBuf;
        while(bitCnt < need)
        {
            if(inPos >= inLen) { error = true; return 0; }
            val |= quint32(in[inPos++]) << bitCnt;
            bitCnt += 8;
        }
        bitBuf = val >> need;
        bitCnt -= need;
        return int(val & ((1u << need) - 1));
    }
    struct Huffman { short count[16]; short symbol[288]; };
    int decode(const Huffman &h)
    {
        int code = 0, first = 0, index = 0;
        for(int len=1; len<=15; len++)
        {
            code |= bits(1);
            if(error) return -1;
            int count = h.count[len];
            if(code - count < first) return h.symbol[index + (code - first)];
            index += count; first += count; first <<= 1; code <<= 1;
        }
        error = true;
        return -1;
    }
    static void construct(Huffman &h, const short *length, int n)
    {
        for(int len=0; len<16; len++) h.count[len] = 0;
        for(int s=0; s<n; s++) h.count[length[s]]++;
        short offs[16]; offs[1] = 0;
        for(int len=1; len<15; len++) offs[len+1] = offs[len] + h.count[len];
        for(int s=0; s<n; s++) if(length[s] != 0) h.symbol[offs[length[s]]++] = short(s);
    }
    bool codes(const Huffman &lencode, const Huffman &distcode)
    {
        static const short lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static const short lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static const short dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static const short dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        for(;;)
        {
            int symbol = decode(lencode);
            if(symbol < 0 || error) return false;
            if(out.size() > maxOut) return false;
            if(symbol < 256) out.append(char(symbol));
            else if(symbol == 256) return true;
            else
            {
                symbol -= 257;
                if(symbol >= 29) return false;
                int len = lbase[symbol] + bits(lext[symbol]);
                int ds = decode(distcode);
                if(ds < 0 || ds >= 30 || error) return false;
                int dist = dbase[ds] + bits(dext[ds]);
                if(dist > out.size() || error) return false;
                int from = out.size() - dist;
                for(int i=0; i<len; i++) out.append(out.at(from + i));
            }
        }
    }
    bool block()
    {
        lastBlock = bits(1) != 0;
        int type = bits(2);
        if(error) return false;
        if(type == 0)
        {
            bitBuf = 0; bitCnt = 0;
            if(inPos + 4 > inLen) return false;
            int len = in[inPos] | (in[inPos+1] << 8);
            inPos += 4;
            if(inPos + len > inLen) return false;
            out.append(reinterpret_cast<const char*>(in + inPos), len);
            inPos += len;
        }
        else if(type == 1)
        {
            static Huffman lencode, distcode;
            static bool built = false;
            if(!built)
            {
                short lengths[288];
                int s = 0;
                for(; s<144; s++) lengths[s] = 8;
                for(; s<256; s++) lengths[s] = 9;
                for(; s<280; s++) lengths[s] = 7;
                for(; s<288; s++) lengths[s] = 8;
                construct(lencode, lengths, 288);
                for(s=0; s<30; s++) lengths[s] = 5;
                construct(distcode, lengths, 30);
                built = true;
            }
            if(!codes(lencode, distcode)) return false;
        }
        else if(type == 2)
        {
            static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
            if(error || nlen > 286 || ndist > 30) return false;
            short lengths[320] = {0};
            for(int i=0; i<ncode; i++) lengths[order[i]] = short(bits(3));
            Huffman lencode, distcode;
            construct(lencode, lengths, 19);
            int index = 0;
            while(index < nlen + ndist)
            {
                int symbol = decode(lencode);
                if(symbol < 0 || error) return false;
                if(symbol < 16) lengths[index++] = short(symbol);
                else
                {
                    short len = 0; int rep;
                    if(symbol == 16) { if(index == 0) return false; len = lengths[index-1]; rep = 3 + bits(2); }
                    else if(symbol == 17) rep = 3 + bits(3);
                    else rep = 11 + bits(7);
                    if(index + rep > nlen + ndist) return false;
                    while(rep--) lengths[index++] = len;
                }
            }
            construct(lencode, lengths, nlen);
            construct(distcode, lengths + nlen, ndist);
            if(!codes(lencode, distcode)) return false;
        }
        else return false;
        return true;
    }
};
}

static QByteArray RoRInflate(const QByteArray &raw, int expectedSize)
{
    RoRInflater inf;
    inf.in = reinterpret_cast<const uchar*>(raw.constData());
    inf.inLen = raw.size();
    inf.out.reserve(qBound(0, expectedSize, 64*1024*1024));
    inf.maxOut = qMax(expectedSize, 1024);
    do
    {
        if(!inf.block()) return QByteArray();
    } while(!inf.lastBlock);
    return inf.out;
}

/* One entry of a .zip file */
struct RoRZipEntry { QString Name; int Method; quint32 CompSize, Size, LocalOffset; };

static QVector<RoRZipEntry> RoRZipList(const QByteArray &zip)
{
    QVector<RoRZipEntry> list;
    auto u16 = [&zip](int p) { return quint32(uchar(zip.at(p))) | (quint32(uchar(zip.at(p+1))) << 8); };
    auto u32 = [&zip, &u16](int p) { return u16(p) | (u16(p+2) << 16); };
    int eocd = -1;
    for(int p = zip.size() - 22; p >= qMax(0, zip.size() - 22 - 65536); p--)
        if(u32(p) == 0x06054b50) { eocd = p; break; }
    if(eocd < 0) return list;
    int count = int(u16(eocd + 10));
    int p = int(u32(eocd + 16));
    for(int i=0; i<count; i++)
    {
        if(p < 0 || qint64(p) + 46 > zip.size() || u32(p) != 0x02014b50) break;
        RoRZipEntry e;
        e.Method = int(u16(p + 10));
        e.CompSize = u32(p + 20);
        e.Size = u32(p + 24);
        int nameLen = int(u16(p + 28)), extraLen = int(u16(p + 30)), commentLen = int(u16(p + 32));
        e.LocalOffset = u32(p + 42);
        if(p + 46 + nameLen > zip.size()) break;
        e.Name = QString::fromUtf8(zip.mid(p + 46, nameLen));
        list.append(e);
        p += 46 + nameLen + extraLen + commentLen;
    }
    return list;
}

static QByteArray RoRZipRead(const QByteArray &zip, const RoRZipEntry &e)
{
    int p = int(e.LocalOffset);
    if(p < 0 || qint64(p) + 30 > zip.size()) return QByteArray();
    auto u16 = [&zip](int q) { return int(uchar(zip.at(q))) | (int(uchar(zip.at(q+1))) << 8); };
    int start = p + 30 + u16(p + 26) + u16(p + 28);
    if(qint64(start) + e.CompSize > zip.size() || e.Size > 256u*1024u*1024u) return QByteArray();
    QByteArray data = zip.mid(start, int(e.CompSize));
    if(e.Method == 0) return data;
    if(e.Method == 8) return RoRInflate(data, int(e.Size));
    return QByteArray();
}

/* OGRE binary mesh (MeshSerializer v1.x): positions, normals and the
   triangle lists of all submeshes. Unknown chunks are skipped. */
static bool RoRReadOgreMesh(const QByteArray &data, RoRMesh &mesh)
{
    const uchar *d = reinterpret_cast<const uchar*>(data.constData());
    const int size = data.size();
    int p = 0;
    bool bigEndian = false, ok = true;
    auto u16 = [&]() -> quint32
    {
        if(p + 2 > size) { ok = false; return 0; }
        quint32 v = bigEndian ? (quint32(d[p]) << 8 | d[p+1]) : (quint32(d[p]) | quint32(d[p+1]) << 8);
        p += 2; return v;
    };
    auto u32 = [&]() -> quint32
    {
        if(p + 4 > size) { ok = false; return 0; }
        quint32 v = bigEndian ? (quint32(d[p]) << 24 | quint32(d[p+1]) << 16 | quint32(d[p+2]) << 8 | d[p+3])
                              : (quint32(d[p]) | quint32(d[p+1]) << 8 | quint32(d[p+2]) << 16 | quint32(d[p+3]) << 24);
        p += 4; return v;
    };
    auto boolean = [&]() -> bool { if(p + 1 > size) { ok = false; return false; } return d[p++] != 0; };
    auto string = [&]() -> QString
    {
        int start = p;
        while(p < size && d[p] != '\n') p++;
        QString s = QString::fromLatin1(reinterpret_cast<const char*>(d + start), p - start);
        if(p < size) p++;
        return s;
    };
    auto floatAt = [&](int q) -> float
    {
        quint32 v = bigEndian ? (quint32(d[q]) << 24 | quint32(d[q+1]) << 16 | quint32(d[q+2]) << 8 | d[q+3])
                              : (quint32(d[q]) | quint32(d[q+1]) << 8 | quint32(d[q+2]) << 16 | quint32(d[q+3]) << 24);
        float f; memcpy(&f, &v, 4); return f;
    };

    struct Element { int source, type, semantic, offset, index; };
    struct Geometry { quint32 count = 0; QVector<Element> elements; QHash<int, QPair<int, QByteArray>> buffers; int base = -1; };

    /* Read like OGRE's MeshSerializer: chunk by chunk in order, by their
       ids. The lengths of the outer chunks are not reliable in older
       versions (v1.41: the geometry lies behind the end of its submesh). */
    auto peek = [&](quint32 &id, quint32 &len) -> bool
    {
        if(p + 6 > size) return false;
        const int start = p;
        id = u16(); len = u32();
        p = start;
        return ok;
    };
    //Geometry: vertex count, declaration, buffers
    auto readGeometry = [&](Geometry &g)
    {
        g.count = u32();
        quint32 id = 0, len = 0;
        while(ok && peek(id, len))
        {
            if(id == 0x5100) //declaration with its elements
            {
                p += 6;
                while(ok && peek(id, len) && id == 0x5110)
                {
                    p += 6;
                    Element el;
                    el.source = int(u16()); el.type = int(u16()); el.semantic = int(u16()); el.offset = int(u16());
                    el.index = int(u16());
                    g.elements.append(el);
                }
            }
            else if(id == 0x5200) //buffer: bind index, vertex size, data
            {
                p += 6;
                const int bind = int(u16()), vsize = int(u16());
                if(!peek(id, len) || id != 0x5210) { ok = false; break; }
                p += 6;
                const qint64 bytes = qint64(g.count)*vsize;
                if(bytes < 0 || qint64(p) + bytes > size) { ok = false; break; }
                g.buffers.insert(bind, qMakePair(vsize, data.mid(p, int(bytes))));
                p += int(bytes);
            }
            else break;
        }
    };
    //Append the vertices of a geometry to the mesh (once), returns the first index
    auto addGeometry = [&](Geometry &g) -> int
    {
        if(g.base >= 0) return g.base;
        g.base = mesh.Positions.size()/3;
        const Element *pos = nullptr, *nrm = nullptr, *uv = nullptr;
        for(int i=0; i<g.elements.size(); i++)
        {
            if(g.elements.at(i).semantic == 1 && !pos) pos = &g.elements.at(i);
            if(g.elements.at(i).semantic == 4 && !nrm) nrm = &g.elements.at(i);
            //first texture coordinates (VES_TEXTURE_COORDINATES, set 0)
            if(g.elements.at(i).semantic == 7 && (!uv || g.elements.at(i).index < uv->index)) uv = &g.elements.at(i);
        }
        //VET_FLOAT3 = 2, VET_FLOAT4 = 3
        auto read = [&](const Element *el, QVector<float> &target) -> bool
        {
            if(!el || (el->type != 2 && el->type != 3) || !g.buffers.contains(el->source)) return false;
            const QPair<int, QByteArray> &buf = g.buffers[el->source];
            //stride and vertex count must fit into the buffer
            if(buf.first < 12 || qint64(g.count)*buf.first > buf.second.size()) return false;
            target.reserve(target.size() + int(g.count)*3);
            for(quint32 v=0; v<g.count; v++)
            {
                const qint64 q = qint64(v)*buf.first + el->offset;
                if(q < 0 || q + 12 > buf.second.size()) return false;
                const uchar *b = reinterpret_cast<const uchar*>(buf.second.constData()) + q;
                for(int k=0; k<3; k++)
                {
                    const uchar *dd = d; d = b; float f = floatAt(4*k); d = dd;
                    target.append(f);
                }
            }
            return true;
        };
        if(!read(pos, mesh.Positions)) { mesh.Error = "unsupported vertex position format"; ok = false; return g.base; }
        if(!read(nrm, mesh.Normals)) mesh.Normals.resize(mesh.Positions.size()); //computed later
        //u, v (VET_FLOAT2 = 1, also 3/4 floats: the first two)
        bool uvOk = uv && (uv->type == 1 || uv->type == 2 || uv->type == 3) && g.buffers.contains(uv->source);
        if(uvOk)
        {
            const QPair<int, QByteArray> &buf = g.buffers[uv->source];
            uvOk = buf.first >= 8 && qint64(g.count)*buf.first <= buf.second.size() && uv->offset + 8 <= buf.first;
            if(uvOk)
                for(quint32 v=0; v<g.count; v++)
                {
                    const uchar *b = reinterpret_cast<const uchar*>(buf.second.constData()) + qint64(v)*buf.first + uv->offset;
                    const uchar *dd = d; d = b;
                    mesh.UVs << floatAt(0) << floatAt(4);
                    d = dd;
                }
        }
        if(!uvOk) mesh.UVs.resize(mesh.Positions.size()/3*2);
        return g.base;
    };

    if(size < 2) { mesh.Error = "empty file"; return false; }
    quint32 header = quint32(d[0]) | quint32(d[1]) << 8;
    if(header == 0x0010) bigEndian = true;
    else if(header != 0x1000) { mesh.Error = "not an OGRE mesh"; return false; }
    p = 2;
    QString version = string();
    if(!version.startsWith("[MeshSerializer_v")) { mesh.Error = "unknown version " + version; return false; }

    quint32 id = 0, len = 0;
    if(!peek(id, len) || id != 0x3000) { mesh.Error = version + ": no mesh data"; return false; }
    p += 6;
    boolean(); //skeletally animated
    Geometry shared;
    while(ok && peek(id, len))
    {
        if(id == 0x5000) //shared geometry
        {
            p += 6;
            readGeometry(shared);
        }
        else if(id == 0x4000) //submesh
        {
            p += 6;
            const QString material = string();
            const bool useShared = boolean();
            const quint32 count = u32();
            const bool idx32 = boolean();
            if(!ok || qint64(count)*(idx32 ? 4 : 2) > qint64(size - p)) { ok = false; break; }
            QVector<quint32> idx;
            idx.reserve(int(count));
            for(quint32 i=0; ok && i<count; i++) idx.append(idx32 ? u32() : u16());
            Geometry local;
            if(!useShared)
            {
                if(!peek(id, len) || id != 0x5000) { ok = false; break; }
                p += 6;
                readGeometry(local);
            }
            int operation = 4; //triangle list
            //operation, bone assignments, texture aliases
            while(ok && peek(id, len) && (id == 0x4010 || id == 0x4100 || id == 0x4200))
            {
                if(id == 0x4010) { p += 6; operation = int(u16()); }
                else
                {
                    if(len < 6 || qint64(p) + len > size) { ok = false; break; }
                    p += int(len);
                }
            }
            if(!ok) break;
            const int base = addGeometry(useShared ? shared : local);
            if(!ok) break;
            RoRMesh::Part part;
            part.Material = material;
            part.First = mesh.Indices.size();
            if(operation == 4)
                for(int i=0; i+2<idx.size(); i+=3) mesh.Indices << base+idx[i] << base+idx[i+1] << base+idx[i+2];
            else if(operation == 5) //strip
                for(int i=0; i+2<idx.size(); i++)
                {
                    if(i % 2 == 0) mesh.Indices << base+idx[i] << base+idx[i+1] << base+idx[i+2];
                    else mesh.Indices << base+idx[i+1] << base+idx[i] << base+idx[i+2];
                }
            else if(operation == 6) //fan
                for(int i=1; i+1<idx.size(); i++) mesh.Indices << base+idx[0] << base+idx[i] << base+idx[i+1];
            part.Count = mesh.Indices.size() - part.First;
            if(part.Count > 0) mesh.Parts.append(part);
        }
        else if(id >= 0x6000 && id <= 0xF000 && (id & 0x0FFF) == 0)
        {
            //skeleton link, bone assignments, LOD, bounds, name table, edge lists, poses, animations, ...
            if(len < 6 || qint64(p) + len > size) break; //can't skip it: keep what was read
            p += int(len);
        }
        else break; //end of the mesh data
    }
    if(!ok && mesh.Error.isEmpty()) mesh.Error = QString("%1: cannot read the data at byte %2").arg(version.mid(1, version.size()-2)).arg(p);
    if(!ok || mesh.Positions.isEmpty() || mesh.Indices.isEmpty())
    {
        if(mesh.Error.isEmpty()) mesh.Error = "could not read the mesh";
        mesh.Positions.clear(); mesh.Normals.clear(); mesh.Indices.clear(); mesh.UVs.clear(); mesh.Parts.clear();
        return false;
    }
    if(mesh.UVs.size() != mesh.Positions.size()/3*2) mesh.UVs.resize(mesh.Positions.size()/3*2);
    //Indices outside the vertex data: the mesh can't be used
    const quint32 vcount = quint32(mesh.Positions.size()/3);
    for(int i=0; i<mesh.Indices.size(); i++)
        if(mesh.Indices.at(i) >= vcount)
        {
            mesh.Positions.clear(); mesh.Normals.clear(); mesh.Indices.clear(); mesh.UVs.clear(); mesh.Parts.clear();
            mesh.Error = "invalid indices";
            return false;
        }
    if(mesh.Normals.size() != mesh.Positions.size()) mesh.Normals.resize(mesh.Positions.size());
    //Normals missing: compute them from the triangles
    bool haveNormals = false;
    for(int i=0; i<mesh.Normals.size() && !haveNormals; i++) if(mesh.Normals.at(i) != 0.0f) haveNormals = true;
    if(!haveNormals)
    {
        mesh.Normals.fill(0.0f, mesh.Positions.size());
        for(int i=0; i+2<mesh.Indices.size(); i+=3)
        {
            quint32 a = mesh.Indices[i], b = mesh.Indices[i+1], c = mesh.Indices[i+2];
            if(int(qMax(a, qMax(b, c)))*3 + 2 >= mesh.Positions.size()) continue;
            QVector3D pa(mesh.Positions[a*3], mesh.Positions[a*3+1], mesh.Positions[a*3+2]);
            QVector3D pb(mesh.Positions[b*3], mesh.Positions[b*3+1], mesh.Positions[b*3+2]);
            QVector3D pc(mesh.Positions[c*3], mesh.Positions[c*3+1], mesh.Positions[c*3+2]);
            QVector3D n = QVector3D::crossProduct(pb - pa, pc - pa);
            for(quint32 v : {a, b, c}) { mesh.Normals[v*3] += n.x(); mesh.Normals[v*3+1] += n.y(); mesh.Normals[v*3+2] += n.z(); }
        }
    }
    mesh.Loaded = true;
    return true;
}

/* Nodes generated by RoR, positions as ActorSpawner builds them: the axis
   nodes are ordered by z in the file, the rays turn by -360/(2*rays) degrees
   around the axis, starting at Ogre's Vector3::perpendicular() of the axis
   (wheels2: at file +y), alternating between the planes of the axis nodes. */
bool NodeBeam::RoRGeneratedNodePos(const QString &name, const std::function<bool(const QString&, QVector3D&)> &pos, QVector3D &out) const
{
    auto it = RoRExtra.GeneratedNodes.constFind(name);
    if(it == RoRExtra.GeneratedNodes.constEnd()) return false;
    const int wi = it.value().first, k = it.value().second;
    if(wi < 0)
    {
        const int c = -wi - 1;
        if(c >= RoRExtra.Cinecams.size()) return false;
        out = RoRExtra.Cinecams.at(c).Position;
        return true;
    }
    if(wi >= RoRExtra.Wheels.size()) return false;
    const RoRWheel &w = RoRExtra.Wheels.at(wi);
    if(w.Rays <= 0) return false;
    QVector3D n0, n1;
    if(!pos(w.Node1, n0) || !pos(w.Node2, n1)) return false;
    const bool rorAxes = (RoRExtra.Info.SourceEditorMode == 1);
    auto toFile = [rorAxes](const QVector3D &p) { return rorAxes ? QVector3D(p.y(), p.z(), p.x()) : p; };
    auto fromFile = [rorAxes](const QVector3D &f) { return rorAxes ? QVector3D(f.z(), f.x(), f.y()) : f; };
    if(toFile(n0).z() > toFile(n1).z()) qSwap(n0, n1);
    QVector3D axis = n1 - n0;
    if(axis.lengthSquared() < 1e-12f) return false;
    axis.normalize();
    const QVector3D fa = toFile(axis);
    QVector3D perp = QVector3D::crossProduct(fa, QVector3D(1, 0, 0));
    if(perp.lengthSquared() < 1e-12f) perp = QVector3D::crossProduct(fa, QVector3D(0, 1, 0));
    perp = fromFile(perp.normalized());
    const QVector3D up = fromFile(QVector3D(0, 1, 0));
    const float step = 360.0f/(2.0f*w.Rays);
    const int ring = 2*w.Rays;
    float angle = 0.0f, radius = w.Radius;
    QVector3D start = perp;
    int j = k;
    if(w.Kind == "wheels2")
    {
        start = up;
        if(k < ring) { radius = w.RimRadius; angle = -(j/2)*2.0f*step; }
        else { j = k - ring; angle = -step - (j/2)*2.0f*step; }
    }
    else if(w.Kind == "flexbodywheels")
    {
        if(k < ring) { radius = w.RimRadius; angle = -j*step; }
        else { j = k - ring; angle = -(j + 1)*step; }
    }
    else angle = -j*step;
    const QVector3D v = QQuaternion::fromAxisAndAngle(axis, angle).rotatedVector(start*radius);
    out = ((j % 2) == 0 ? n0 : n1) + v;
    return true;
}

/* Load the meshes of all props and flexbodies. Search order: folder of the
   imported file (with subfolders), then the given folders (with subfolders);
   .zip files in these folders are searched as well. */
QString NodeBeam::LoadRoRMeshes(const QStringList &folders)
{
    RoRMeshes.clear();
    RoRTextures.clear();
    RoRTexturesGen++;
    QStringList needed;
    for(int i=0; i<RoRExtra.MeshMarkers.size(); i++)
    {
        QString name = RoRExtra.MeshMarkers.at(i).Mesh.toLower();
        if(name.endsWith(".mesh") && !needed.contains(name)) needed.append(name);
    }
    //rim and tire meshes of meshwheels and flexbodywheels
    for(int i=0; i<RoRExtra.Wheels.size(); i++)
        for(const QString &m : {RoRExtra.Wheels.at(i).RimMesh, RoRExtra.Wheels.at(i).TireMesh})
        {
            QString name = m.toLower();
            if(name.endsWith(".mesh") && !needed.contains(name)) needed.append(name);
        }
    QStringList roots;
    if(!RoRExtra.Info.SourceFile.isEmpty()) roots << QFileInfo(RoRExtra.Info.SourceFile).absolutePath();
    for(int i=0; i<folders.size(); i++) if(!folders.at(i).isEmpty() && !roots.contains(folders.at(i))) roots << folders.at(i);
    if(needed.isEmpty())
    {
        const QString textures = LoadRoRTextures(roots);
        return textures;
    }

    QStringList remaining = needed;
    for(int r=0; r<roots.size() && !remaining.isEmpty(); r++)
    {
        QDirIterator it(roots.at(r), QStringList() << "*.mesh" << "*.zip", QDir::Files, QDirIterator::Subdirectories);
        QStringList zips;
        while(it.hasNext() && !remaining.isEmpty())
        {
            QString path = it.next();
            QString lower = QFileInfo(path).fileName().toLower();
            if(lower.endsWith(".zip")) { zips << path; continue; }
            if(!remaining.contains(lower)) continue;
            QFile file(path);
            RoRMesh mesh;
            mesh.Source = path;
            if(file.open(QIODevice::ReadOnly)) RoRReadOgreMesh(file.readAll(), mesh);
            else mesh.Error = "cannot open file";
            RoRMeshes.insert(lower, mesh);
            remaining.removeAll(lower);
        }
        for(int z=0; z<zips.size() && !remaining.isEmpty(); z++)
        {
            QFile file(zips.at(z));
            if(!file.open(QIODevice::ReadOnly)) continue;
            //mapped, not read: mod archives can be large
            if(file.size() < 22 || file.size() > qint64(1500)*1024*1024) continue;
            uchar *mapped = file.map(0, file.size());
            if(!mapped) continue;
            const QByteArray zip = QByteArray::fromRawData(reinterpret_cast<const char*>(mapped), int(file.size()));
            QVector<RoRZipEntry> entries = RoRZipList(zip);
            for(int i=0; i<entries.size() && !remaining.isEmpty(); i++)
            {
                QString lower = entries.at(i).Name.section('/', -1).toLower();
                if(!remaining.contains(lower)) continue;
                RoRMesh mesh;
                mesh.Source = zips.at(z) + ":" + entries.at(i).Name;
                QByteArray data = RoRZipRead(zip, entries.at(i));
                if(data.isEmpty()) mesh.Error = "cannot unpack from zip";
                else RoRReadOgreMesh(data, mesh);
                RoRMeshes.insert(lower, mesh);
                remaining.removeAll(lower);
            }
        }
    }
    for(int i=0; i<remaining.size(); i++)
    {
        RoRMesh mesh;
        mesh.Error = "file not found";
        RoRMeshes.insert(remaining.at(i), mesh);
    }
    int loaded = 0;
    for(auto it = RoRMeshes.constBegin(); it != RoRMeshes.constEnd(); ++it) if(it.value().Loaded) loaded++;
    const QString textures = LoadRoRTextures(roots);
    return QString("Meshes: %1 of %2 loaded").arg(loaded).arg(needed.size()) + (textures.isEmpty() ? QString() : ", " + textures);
}

/* Textures of the materials the meshes and the skin (globals) use: the
   .material scripts and the images are searched like the meshes (folder of
   the file, then the mesh folders, also inside .zip). managedmaterials of
   the file define materials too. */
QString NodeBeam::LoadRoRTextures(const QStringList &roots)
{
    RoRTextures.clear();
    RoRTexturesGen++;
    QStringList materials;
    auto need = [&materials](const QString &m) { const QString l = m.trimmed().toLower(); if(!l.isEmpty() && !materials.contains(l)) materials << l; };
    for(auto it = RoRMeshes.constBegin(); it != RoRMeshes.constEnd(); ++it)
        for(const RoRMesh::Part &part : it.value().Parts) need(part.Material);
    if(!RoRCab.isEmpty()) need(RoRExtra.Info.Material);
    if(materials.isEmpty()) return QString();

    QHash<QString, RoRTexture::Material> all;
    //managedmaterials: name, effect, texture, ...
    const QStringList work = RoRWorkLines();
    for(int line : RoRSectionLineNumbers("managedmaterials"))
    {
        const QStringList a = RoRSyntax::Args(work.value(line));
        if(a.size() < 3) continue;
        RoRTexture::Material m;
        m.Texture = a.at(2);
        m.HasTexture = RoRTexture::IsImageName(m.Texture);
        m.AlphaTest = a.at(1).contains("transparent", Qt::CaseInsensitive);
        all.insert(a.at(0).toLower(), m);
    }
    auto resolved = [&]() -> bool
    {
        for(const QString &m : materials) if(!RoRTexture::Resolve(all, m).HasTexture) return false;
        return true;
    };
    /* Files of a root folder: by lower case name, and its .zip archives */
    auto forEachZip = [](const QString &path, const std::function<bool(const QByteArray &, const RoRZipEntry &)> &entry)
    {
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly) || file.size() < 22 || file.size() > qint64(1500)*1024*1024) return;
        uchar *mapped = file.map(0, file.size());
        if(!mapped) return;
        const QByteArray zip = QByteArray::fromRawData(reinterpret_cast<const char*>(mapped), int(file.size()));
        const QVector<RoRZipEntry> entries = RoRZipList(zip);
        for(int i=0; i<entries.size(); i++) if(!entry(zip, entries.at(i))) break;
    };
    struct Root { QHash<QString, QString> files; QStringList zips; };
    QVector<Root> list(roots.size());
    for(int r=0; r<roots.size(); r++)
    {
        QDirIterator it(roots.at(r), QStringList() << "*.material" << "*.zip" << "*.dds" << "*.png" << "*.jpg" << "*.jpeg" << "*.tga" << "*.bmp",
                        QDir::Files, QDirIterator::Subdirectories);
        while(it.hasNext())
        {
            const QString path = it.next();
            const QString lower = QFileInfo(path).fileName().toLower();
            if(lower.endsWith(".zip")) list[r].zips << path;
            else if(!list[r].files.contains(lower)) list[r].files.insert(lower, path);
        }
    }
    //materials: the scripts of the vehicle's folder first
    for(int r=0; r<roots.size() && !resolved(); r++)
    {
        for(auto it = list[r].files.constBegin(); it != list[r].files.constEnd(); ++it)
        {
            if(!it.key().endsWith(".material")) continue;
            QFile f(it.value());
            if(f.open(QIODevice::ReadOnly))
            {
                QHash<QString, RoRTexture::Material> found;
                RoRTexture::ParseMaterials(QString::fromUtf8(f.readAll()), found);
                for(auto m = found.constBegin(); m != found.constEnd(); ++m) if(!all.contains(m.key())) all.insert(m.key(), m.value());
            }
        }
        for(int z=0; z<list[r].zips.size() && !resolved(); z++)
            forEachZip(list[r].zips.at(z), [&](const QByteArray &zip, const RoRZipEntry &e) -> bool
            {
                if(!e.Name.toLower().endsWith(".material")) return true;
                QHash<QString, RoRTexture::Material> found;
                RoRTexture::ParseMaterials(QString::fromUtf8(RoRZipRead(zip, e)), found);
                for(auto m = found.constBegin(); m != found.constEnd(); ++m) if(!all.contains(m.key())) all.insert(m.key(), m.value());
                return true;
            });
    }
    //images: texture name -> materials that use it
    QHash<QString, QStringList> images;
    for(const QString &m : materials)
    {
        const RoRTexture::Material mat = RoRTexture::Resolve(all, m);
        if(!mat.HasTexture) continue;
        RoRMaterialTexture t;
        t.Texture = mat.Texture;
        t.AlphaTest = mat.AlphaTest;
        t.Blend = mat.Blend;
        RoRTextures.insert(m, t);
        images[mat.Texture.toLower()] << m;
    }
    QHash<QString, QImage> decoded;   //texture name -> image
    QHash<QString, QString> sources;
    auto missing = [&]() -> QStringList
    {
        QStringList out;
        for(auto it = images.constBegin(); it != images.constEnd(); ++it) if(!decoded.contains(it.key())) out << it.key();
        return out;
    };
    for(int r=0; r<roots.size() && !missing().isEmpty(); r++)
    {
        for(const QString &tex : missing())
            for(const QString &c : RoRTexture::Candidates(tex))
            {
                const QString path = list[r].files.value(c);
                if(path.isEmpty()) continue;
                QFile f(path);
                QImage img = f.open(QIODevice::ReadOnly) ? RoRTexture::Read(f.readAll(), c) : QImage();
                if(img.isNull()) continue;
                decoded.insert(tex, img); sources.insert(tex, path);
                break;
            }
        for(int z=0; z<list[r].zips.size() && !missing().isEmpty(); z++)
        {
            const QStringList want = missing();
            forEachZip(list[r].zips.at(z), [&](const QByteArray &zip, const RoRZipEntry &e) -> bool
            {
                const QString lower = e.Name.section('/', -1).toLower();
                if(!RoRTexture::IsImageName(lower)) return true;
                for(const QString &tex : want)
                {
                    if(decoded.contains(tex) || !RoRTexture::Candidates(tex).contains(lower)) continue;
                    QImage img = RoRTexture::Read(RoRZipRead(zip, e), lower);
                    if(img.isNull()) continue;
                    decoded.insert(tex, img); sources.insert(tex, list[r].zips.at(z) + ":" + e.Name);
                }
                return true;
            });
        }
    }
    int shown = 0;
    QHash<QString, QImage> opaque;    //texture name -> image without alpha, shared by its materials
    for(auto it = RoRTextures.begin(); it != RoRTextures.end(); ++it)
    {
        const QString tex = it.value().Texture.toLower();
        if(!decoded.contains(tex)) continue;
        it.value().Source = sources.value(tex);
        //opaque unless the material lets light through. Materials with the
        //same texture share one image, so the 3D view uploads it only once.
        if(!it.value().AlphaTest && !it.value().Blend)
        {
            if(!opaque.contains(tex))
                opaque.insert(tex, decoded.value(tex).convertToFormat(QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32));
            it.value().Image = opaque.value(tex);
        }
        else it.value().Image = decoded.value(tex);
        shown++;
    }
    for(auto it = RoRTextures.begin(); it != RoRTextures.end(); )
        if(it.value().Image.isNull()) it = RoRTextures.erase(it); else ++it;
    return QString("textures: %1 of %2 materials").arg(shown).arg(materials.size());
}

/* Short summary of the imported RoR elements, e.g. for the options dialog */
QString NodeBeam::RoRVisualSummary() const
{
    int props = 0, flexbodies = 0;
    for(int i=0; i<RoRExtra.MeshMarkers.size(); i++)
    {
        if(RoRExtra.MeshMarkers.at(i).Flexbody) flexbodies++;
        else props++;
    }
    return QString("Cab triangles: %1, wheels: %2, axles: %3, wings: %4, propellers: %5, "
                   "turbojets: %6, fusedrag: %7, screwprops: %8, props: %9, flexbodies: %10, flares: %11")
            .arg(RoRCab.size()).arg(RoRExtra.Wheels.size()).arg(RoRExtra.Axles.size())
            .arg(RoRExtra.Wings.size()).arg(RoRExtra.Propellers.size()).arg(RoRExtra.Turbojets.size())
            .arg(RoRExtra.FuseDrags.size()).arg(RoRExtra.Screwprops.size())
            .arg(props).arg(flexbodies).arg(RoRExtra.Flares.size());
}

/* Import nodes and beams from Wavefront OBJ file */
bool NodeBeam::ImportWavefrontOBJ(const QString &fileName)
{
    bool ImportComplete = 0;
    QFile file(fileName);
    if (file.open(QFile::ReadOnly | QFile::Text)) {
        ImportComplete = 1;
    }

    QTextStream in(&file);

    #ifndef QT_NO_CURSOR
        QApplication::setOverrideCursor(Qt::WaitCursor);
    #endif

    TempNodes.clear();
    TempBeams.clear();

    QString OBJfile = in.readAll();
    QStringList OBJfile_lines = OBJfile.split("\n");

    //nodes from the points, beams from the edges of the faces and lines; an
    //edge that several faces share is one beam
    QSet<QPair<int, int>> edges;
    for(int i=0; i< OBJfile_lines.length();i++)
    {
        const QStringList line = OBJfile_lines.at(i).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if(line.size() >= 4 && line.at(0) == "v")
        {
            Node node;
            node.locX = line.at(1).toFloat();
            node.locY = line.at(2).toFloat();
            node.locZ = line.at(3).toFloat();
            TempNodes.append(node);
        }
        else if(line.size() >= 3 && (line.at(0) == "f" || line.at(0) == "l"))
        {
            QVector<int> points;
            for(const QString &p : line.mid(1))
            {
                const int k = p.section('/', 0, 0).toInt();      //"1/2/3": point/texture/normal
                points << (k < 0 ? TempNodes.size() + k : k - 1);  //negative: counted from the last point
            }
            if(line.at(0) == "f" && points.size() > 2) { points << points.first(); }   //a face is closed
            for(int k=0; k+1<points.size(); k++)
            {
                const int a = qMin(points.at(k), points.at(k + 1)), b = qMax(points.at(k), points.at(k + 1));
                if(a < 0 || b >= TempNodes.size() || a == b || edges.contains(qMakePair(a, b))) { continue; }
                edges.insert(qMakePair(a, b));
                Beam beam;
                beam.Node1GlobalID = a;      //index in TempNodes
                beam.Node2GlobalID = b;
                TempBeams.append(beam);
            }
        }
    }

    #ifndef QT_NO_CURSOR
        QApplication::restoreOverrideCursor();
    #endif

    file.close();
    return ImportComplete;
}


/* BeamNG import: parsing number values */
void NodeBeam::ImportBeamNG_NumberValue(QString TempStr, int ParsingMode)
{
    /*
    Parsing modes
    nodes : 0

    */
    if(ParsingMode==0)
    {
        if(grid_index == 0)
        {
            qDebug()<< "Node locX: " << TempStr;
            Nodes[(Nodes.size()-1)].locZ = TempStr.toFloat();
            grid_index++;

        }
        else if(grid_index == 1)
        {
            qDebug()<< "Node locY: " << TempStr;
            Nodes[(Nodes.size()-1)].locX = TempStr.toFloat();
            grid_index++;
        }
        else if(grid_index == 2)
        {
            qDebug()<< "Node locZ: " << TempStr;
            Nodes[(Nodes.size()-1)].locY = TempStr.toFloat();
            grid_index=0;
        }
    }
    else
    {
        qDebug()<< "Saving number value: " << TempStr;
    }

}

void NodeBeam::ImportJSON(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly | QFile::Text))
    {
        // fail
    }

    QTextStream in(&file);
    #ifndef QT_NO_CURSOR
        QApplication::setOverrideCursor(Qt::WaitCursor);
    #endif

    QString CurrentLine;
    QString TempStr;


    while(!in.atEnd())
    {
        CurrentLine = in.readLine();
        for(int i=0; i<CurrentLine.length(); i++)
        {
            if(CurrentLine[i]== '{')
            {
                //new object
            }
            else if(CurrentLine[i]== '}')
            {
                //close object
            }
            else if(CurrentLine[i]== '"')
            {
                //string
            }
            else if(CurrentLine[i]== '[')
            {
                //array begin
            }
            else if(CurrentLine[i]== ']')
            {
                //array end
            }
            else if(CurrentLine[i]== '/')
            {
                //comment
            }
            else if(CurrentLine[i]== ',')
            {
                //comma
            }
            else if(CurrentLine[i]== ':')
            {
                //separator in object
            }
            else
            {

            }
        }
    }

    #ifndef QT_NO_CURSOR
        QApplication::restoreOverrideCursor();
    #endif
    file.close();

}

/* BeamNG import */
void NodeBeam::ImportBeamNG(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly | QFile::Text)) {
    // file open failed
    }

    QTextStream in(&file);

    #ifndef QT_NO_CURSOR
        QApplication::setOverrideCursor(Qt::WaitCursor);
    #endif

    QString CurrentLine;
    QString TempStr;

    int ParsingLevel=0;
    QVector <bool> KeywordContent;
    KeywordContent.resize(10);
    bool ParsingList = 0;
    int ListLevel = 0;
    bool ParsingNodes=0;
    bool ParsingBeams=0;
    bool SaveValue=0;
    bool ValueSaved=0;
    bool SaveNumberValue=0;

    bool ParsingNodeGroup=0;
    bool ParsingBeamGroup=0;
    int ListBeginSkip = 0;
    int CommentCheck = 0;

    while(!in.atEnd())
    {
        CommentCheck = 0;
        CurrentLine = in.readLine();
        qDebug()<<CurrentLine;
            for(int i=0; i<CurrentLine.length(); i++)
            {
                if(SaveValue==1)
                {
                    if(CurrentLine[i]=='"')
                    {
                        SaveValue=0;
                        //save value
                        if(KeywordContent[ParsingLevel-1]==0)
                        {
                            qDebug()<<"Saving keyword: " << TempStr;
                            if(QString::compare(TempStr,"nodes",Qt::CaseInsensitive) == 0)
                            {
                                ParsingNodes=1;
                                ParsingBeams=0;
                                qDebug()<< "Parsing Nodes" << TempStr;
                                TempStr="";
                                ListBeginSkip=0;
                                grid_index=0;
                            }
                            else if(QString::compare(TempStr,"beams",Qt::CaseInsensitive) == 0)
                            {
                                ParsingNodes=0;
                                ParsingBeams=1;
                                qDebug()<<"Parsing Beams" << TempStr;
                                TempStr="";
                                ListBeginSkip=0;
                                grid_index=0;
                            }
                            else if(QString::compare(TempStr,"group",Qt::CaseInsensitive) == 0)
                            {
                                if(ParsingNodes)
                                {
                                    ParsingNodeGroup=1;
                                    qDebug()<<"Parsing Node Group" << TempStr;
                                    TempStr="";
                                    grid_index=0;
                                }
                            }
//                            else if()
//                            {
//                                if(ParsingBeams)
//                                {
//                                    ParsingBeamGroup=1;
//                                    qDebug()<<"Parsing Beam DeformGroup" << TempStr;
//                                    TempStr="";
//                                    grid_index=0;
//                                }
//                            }
                            else
                            {
                                if(ParsingLevel == 2)
                                {
                                    ParsingNodes=0;
                                    ParsingBeams=0;
                                }
                            }

                            TempStr="";
                        }
                        else
                        {
                            ValueSaved=1;

                            if(ParsingNodes)
                            {
                                if(ListLevel == 2)
                                {
                                    if(ListBeginSkip == 4)
                                    {
                                        qDebug()<<"Saving nodename: " << TempStr;

                                        Nodes.resize(Nodes.size()+1);
                                        Nodes[(Nodes.size()-1)].GlobalID = (Nodes.size()-1);
                                        Nodes[(Nodes.size()-1)].NodeName = TempStr;

                                        //If node group exists, add in that
                                        if(NodeGroups.size() > 0)
                                        {
                                            Nodes[(Nodes.size()-1)].GroupID = NodeGroups.size()-1;
                                            NodeGroups[NodeGroups.size()-1].NodeAmount++;
                                            //qDebug()<<"Adding node to group :" << Nodes[(Nodes.size()-1)].GroupID << "Nodes in group: "<< NodeGroups[NodeGroups.size()-1].NodeAmount;
                                        }
                                        //else create empty group.
                                        else
                                        {
                                            qDebug()<<"Creating 1.st node group.";
                                            NodeGroups.resize(NodeGroups.size()+1);
                                            NodeGroups[NodeGroups.size()-1].NodeGroupName = "Node Group 1.";
                                            NodeGroups[NodeGroups.size()-1].NodeGroupID = 0;
                                            Nodes[(Nodes.size()-1)].GroupID = 0;
                                            NodeGroups[NodeGroups.size()-1].draw=1;
                                            NodeGroups[NodeGroups.size()-1].NodeAmount++;
                                        }

                                        //Setting node color for 3D picking feature
                                        Nodes[(Nodes.size()-1)].green=green;
                                        Nodes[(Nodes.size()-1)].blue=blue;

                                        if(green<255) green++;
                                        else
                                        {
                                            green=0;
                                            blue++;
                                        }


                                    }
                                    else
                                    {
                                        //Have to skip 4 text values before the list begins
                                        //in nodes section
                                        ListBeginSkip++;
                                    }
                                }
                                if(ParsingNodeGroup && ParsingLevel==3)
                                {
                                    qDebug()<<"Name of new group: " << TempStr;
                                    NodeGroups.resize(NodeGroups.size()+1);
                                    NodeGroups[NodeGroups.size()-1].NodeGroupID = NodeGroups.size()-1;
                                    NodeGroups[NodeGroups.size()-1].NodeGroupName = TempStr;
                                    NodeGroups[NodeGroups.size()-1].draw=1;
                                    qDebug()<<"New node group added: " << NodeGroups[NodeGroups.size()-1].NodeGroupName << ", " << NodeGroups[NodeGroups.size()-1].NodeGroupID;
                                    ParsingNodeGroup=0;
                                }
                            }
                            else if(ParsingBeams)
                            {
                                if(ListLevel == 2)
                                {
                                    if(ListBeginSkip == 2)
                                    {
                                        if(grid_index==0)
                                        {
                                            qDebug()<<"Saving beam 1: " << TempStr;

                                            Beams.resize(Beams.size()+1);
                                            Beams[Beams.size()-1].Node1Name = TempStr;

                                            //If beam group exists, add in that
                                            if(BeamGroups.size() > 0)
                                            {
                                                Beams[(Beams.size()-1)].BeamGroupID = BeamGroups.size()-1;
                                                BeamGroups[BeamGroups.size()-1].BeamAmount++;
                                                qDebug()<<"Adding beam to group :" << Beams[(Beams.size()-1)].BeamGroupID << "Beams in group: "<< BeamGroups[BeamGroups.size()-1].BeamAmount;
                                            }
                                            //else create empty group.
                                            else
                                            {
                                                qDebug()<<"Creating 1.st beam group.";
                                                BeamGroups.resize(BeamGroups.size()+1);
                                                BeamGroups[BeamGroups.size()-1].BeamGroupName = "Beam Group 1.";
                                                BeamGroups[BeamGroups.size()-1].BeamGroupID = 0;
                                                Beams[(Beams.size()-1)].BeamGroupID = 0;
                                                BeamGroups[BeamGroups.size()-1].draw=1;
                                                BeamGroups[BeamGroups.size()-1].BeamAmount++;
                                            }


                                            grid_index++;
                                        }
                                        else if(grid_index==1)
                                        {
                                            qDebug()<<"Saving beam 2: " << TempStr;
                                            Beams[Beams.size()-1].Node2Name = TempStr;
                                            grid_index=0;

                                            for(int luku=0; luku<Nodes.size(); luku++)
                                            {
                                                if(Nodes[luku].NodeName == Beams[Beams.size()-1].Node1Name)
                                                {
                                                    Beams[Beams.size()-1].Node1GlobalID = Nodes[luku].GlobalID;
                                                }
                                                if(Nodes[luku].NodeName == Beams[Beams.size()-1].Node2Name)
                                                {
                                                    Beams[Beams.size()-1].Node2GlobalID = Nodes[luku].GlobalID;
                                                }
                                            }

                                        }
                                    }
                                    else ListBeginSkip++;
                                }
                            }
                            else
                            {
                                qDebug()<<"Saving textvalue: " << TempStr;
                            }
                        }
                    }
                    else
                    {
                        TempStr.append(CurrentLine[i]);
                        //
                    }
                }
                else
                {
                    if(CurrentLine[i] == '{')
                    {
                        ParsingLevel++;
                        KeywordContent[ParsingLevel-1]=0;
                        qDebug()<<"Parsing level ++" << ParsingLevel;
                    }
                    else if(CurrentLine[i] == '}')
                    {
                        ParsingLevel=ParsingLevel-1;
                        if(ParsingLevel!=0) KeywordContent[ParsingLevel]=0;
                        qDebug()<<"Parsing level --" << ParsingLevel;
                    }
                    else if(CurrentLine[i]=='"')
                    {
                        SaveValue=1;
                        SaveNumberValue=0;
                        TempStr="";
                    }
                    else if(CurrentLine[i] == ':')
                    {
                        KeywordContent[ParsingLevel-1] = 1;
                        SaveNumberValue=1;
                        //qDebug()<<"Content";
                    }
                    else if((CurrentLine[i] == ',') && (ParsingList == 0))
                    {
                        KeywordContent[ParsingLevel-1] = 0;
                        //qDebug()<<"Keyword";
                        //Next value . . .

                        if(ValueSaved==0)
                        {
                            //Dot comes and text has not been saved means
                            //the value is a number and must be saved now.
                            qDebug()<< "Saving number value: " << TempStr;
                            SaveNumberValue=0;
                        }
                        ValueSaved=1;
                    }
                    else if((CurrentLine[i] == ',') && (ParsingList == 1))
                    {
                        if(ValueSaved==0)
                        {
                            if(ListLevel== 2)
                            {
                                if(ParsingNodes) ImportBeamNG_NumberValue(TempStr, 0);
                            }
                            TempStr="";
                        }
                        ValueSaved=1;
                        SaveNumberValue=1;
                        TempStr="";
                    }
                    else if((CurrentLine[i] == '/') && (ParsingList == 1))
                    {
                        if(CommentCheck>0)
                        {
                            QString subString = CurrentLine.mid((i+1),5);
                            // if a comment inside list has 5 first letters: "BNEG:", make a new group.
                            if(subString == "BNEG:")
                            {
                                QString BNGroupName = CurrentLine.mid((i+6),(CurrentLine.length()-(i+5)));
                                qDebug()<< "Make a group";
                                if(ParsingNodes)
                                {
                                    NodeGroups.resize(NodeGroups.size()+1);
                                    NodeGroups[NodeGroups.size()-1].NodeGroupName = BNGroupName;
                                    NodeGroups[NodeGroups.size()-1].NodeGroupID = NodeGroups.size()-1;
                                    NodeGroups[NodeGroups.size()-1].draw=1;
                                    NodeGroups[NodeGroups.size()-1].NodeAmount=0;
                                }
                                else if(ParsingBeams)
                                {
                                    BeamGroups.resize(BeamGroups.size()+1);
                                    BeamGroups[BeamGroups.size()-1].BeamGroupName = BNGroupName;
                                    BeamGroups[BeamGroups.size()-1].BeamGroupID = BeamGroups.size()-1;
                                    BeamGroups[BeamGroups.size()-1].draw=1;
                                }
                            }

                        }
                        CommentCheck++;
                    }
                    else if(CurrentLine[i] == '[')
                    {
                        if(ParsingList == 0)
                        {
                            //List begins
                            ParsingList = 1;
                            ListLevel++;
                            qDebug()<<"List begins" << ListLevel;
                            SaveNumberValue=0;
                        }
                        else{
                            ListLevel++;
                            qDebug()<<"List level++" << ListLevel;
                        }

                        SaveNumberValue = 1;
                        TempStr="";

                    }
                    else if(CurrentLine[i] == ']')
                    {
                        ListLevel=ListLevel-1;
                        if(ListLevel==0)
                        {
                            ParsingList=0;
                            KeywordContent[ParsingLevel-1]=0;
                        }
                        if(ValueSaved==0)
                        {
                            if(ListLevel== 1)
                            {
                                if(ParsingNodes) ImportBeamNG_NumberValue(TempStr, 0);
                            }
                            TempStr="";
                        }
                        ValueSaved=1;
                        qDebug()<<"ListLevel --" << ListLevel;

                    }
                    else if(CurrentLine[i] == ' ');
                    else
                    {
                        if(SaveNumberValue == 1)
                        {
                            TempStr.append(CurrentLine[i]);
                            ValueSaved=0;
                        }

                    }

                }
            }
    }

    #ifndef QT_NO_CURSOR
        QApplication::restoreOverrideCursor();
    #endif
    file.close();

}

/* Export function to BeamNG JBEAM format */
void NodeBeam::ExportBeamNG(const QString &fileName)
{
    /* Try and open a file for output */
    QString suffixi = fileName.right(6);
    QString FileName1 = fileName;
    if(QString::compare(suffixi,".jbeam",Qt::CaseInsensitive) != 0) FileName1.append(".jbeam");

    QFile outputFile(FileName1);
    outputFile.open(QIODevice::WriteOnly);

    /* Check it opened OK */
    if(!outputFile.isOpen()){
        qDebug() << "- Error, unable to open" << fileName << "for output";

    }
    else
    {
        /* Point a QTextStream object at the file */
        QTextStream outStream(&outputFile);

        /* JBeam Export begins */
        outStream << "{\r\n";
        outStream <<'"' << VehicleName << '"' << ": {\r\n";

        /* Writing information*/
        outStream <<"   "<<'"'<<"information"<<'"'<<":{";
        outStream << "\r\n";
        outStream <<"       "<<'"'<<"authors"<<'"'<<":";
        if(VehicleAuthors.size()<2) outStream<<'"' << VehicleAuthors[0] << '"' << ",\r\n";

        outStream <<"       "<<'"'<<"name"<<'"'<<":";
        outStream<<'"'<<VehicleInGameName<<'"'<<",\r\n";
        outStream <<"   }\r\n";

        /**/
        outStream <<"   "<<'"'<<"slotType"<<'"'<<" : "<<'"'<<"main"<<'"'<<",\r\n";
        outStream <<"   "<<'"'<<"slots"<<'"'<<" : [\r\n";
        outStream <<"       ["<<'"'<<"type"<<'"'<<", "<< '"'<<"default"<<'"'<<", "<<'"'<<"description"<<'"'<<"]\r\n";

        outStream <<"       ],\r\n";
        outStream <<"   "<<'"'<<"dragCoef"<<'"'<<" : 10,\r\n";
        outStream <<"   "<<'"'<<"scalebeamSpring"<<'"'<<" : 1.0,\r\n";
        outStream <<"   "<<'"'<<"scalebeamDamp"<<'"'<<" : 1.0,\r\n";
        outStream <<"   "<<'"'<<"scalebeamDeform"<<'"'<<" : 1.0,\r\n";
        outStream <<"   "<<'"'<<"scalebeamStrength"<<'"'<<" : 1.0,\r\n";


        /*Nodes export*/

        outStream <<"   "<<'"'<<"nodes"<<'"'<<" : [\r\n";
        outStream <<"       ["<<'"'<<"id"<<'"'<<", "<< '"'<<"posX"<<'"'<<", "<<'"'<<"posY"<<'"'<<", "<<'"'<<"posZ"<<'"'<<"],\r\n";
//        for(int i=0; i<Nodes.size();i++)
//        {
//            outStream <<"       ["<<'"'<<Nodes[i].NodeName<<'"'<<", "<<Nodes[i].locZ<<", "<<Nodes[i].locX<<", "<<Nodes[i].locY<<"],\r\n";
//        }
        int i3=0;
        for(int i=0; i<NodeGroups.size();i++)
        {
            if(BeamGroups[i].draw) outStream << "       //BNEG:"<< NodeGroups[i].NodeGroupName << "\r\n";
            for(int i2=0; i2<NodeGroups[i].NodeAmount; i2++)
            {
                if(NodeGroups[i].draw)
                {
                    outStream <<"       ["<<'"'<<Nodes[i3].NodeName<<'"'<<", "<<QString::number(Nodes[i3].locX,'f',6)<<", "<<QString::number(Nodes[i3].locY,'f',6)<<", "<<QString::number(Nodes[i3].locZ,'f',6)<<"],\r\n";
                }
                i3++;
            }
        }
        outStream <<"]\r\n";
        /*Beams export*/

        outStream <<"   "<<'"'<<"beams"<<'"'<<" : [\r\n";
        outStream <<"       ["<<'"'<<"id1:"<<'"'<<", "<< '"'<<"id2:"<<'"'<<"],\r\n";

//        for(int i=0; i<Beams.size();i++)
//        {
//            outStream <<"       ["<<'"'<<Beams[i].Node1Name<<'"'<<", "<<'"'<<Beams[i].Node2Name<<'"'<<"],\r\n";
//        }

        i3=0;
        int lastbeamdefs = -1;
        for(int i=0; i<BeamGroups.size();i++)
        {
            if(BeamGroups[i].draw) outStream << "       //BNEG:"<< BeamGroups[i].BeamGroupName << "\r\n";
            for(int i2=0; i2<BeamGroups[i].BeamAmount; i2++)
            {
                if(BeamGroups[i].draw)
                {
                    if(Beams[i3].HasBeamDefs)
                    {
                        if(lastbeamdefs != Beams[i3].BeamDefsID)
                        {
                            for(int n5=0; n5<BeamDefaults[Beams[i3].BeamDefsID].KeyValuePairs.size();n5++)
                            {
                                bool ok;
                                outStream << "       {" << '"' << BeamDefaults[Beams[i3].BeamDefsID].KeyValuePairs[n5].name << '"';
                                float value = BeamDefaults[Beams[i3].BeamDefsID].KeyValuePairs[n5].value.toFloat(&ok);
                                if(ok) outStream << ":" << BeamDefaults[Beams[i3].BeamDefsID].KeyValuePairs[n5].value <<"},\r\n";
                                else outStream << ":" << '"' << BeamDefaults[Beams[i3].BeamDefsID].KeyValuePairs[n5].value<< '"'<<"},\r\n";
                            }
                            lastbeamdefs = Beams[i3].BeamDefsID;
                        }
                    }
                    outStream <<"       ["<<'"'<<Beams[i3].Node1Name<<'"'<<", "<<'"'<<Beams[i3].Node2Name<<'"'<<"],\r\n";
                }
                i3++;
            }
        }

        outStream <<"]\r\n";


        if(Hubwheels.size()>0)
        {
        outStream <<"   "<<'"'<<"hubwheels"<<'"'<<" : [\r\n";
            for(int i=0; i<Hubwheels.size();i++)
            {
//                for(int i2=0; i<HWArguments[Hubwheels[i].arguments].KeyValuePairs.size();i2++)
//                {
//                    bool ok;
//                    outStream << "       {" << '"' << HWArguments[Hubwheels[i].arguments].KeyValuePairs[i2].name << '"';
//                    float value = HWArguments[Hubwheels[i].arguments].KeyValuePairs[i2].value.toFloat(&ok);
//                    if(ok) outStream << ":" << HWArguments[Hubwheels[i].arguments].KeyValuePairs[i2].value <<"},\r\n";
//                    else outStream << ":" << '"' << HWArguments[Hubwheels[i].arguments].KeyValuePairs[i2].value<< '"'<<"},\r\n";
//                }
                outStream <<"       ["<<'"'<<Hubwheels[i].name<<'"'<<", "<<'"'<<  Hubwheels[i].group  <<'"'<<", "<<'"'<<  Hubwheels[i].node1   <<'"'<<", "<<'"'<<   Hubwheels[i].node2    <<'"'<<", "<<'"'<<    Hubwheels[i].nodeArm <<'"'<<", "<<'"'<<    Hubwheels[i].nodeS <<'"'<<", "<<'"'<<    Hubwheels[i].wheelDir<<'"'<<"],\r\n";
            }


        outStream <<"]\r\n";

        }

        outStream <<"\r\n}\r\n";
        outStream <<"}\r\n";

//        else
//        {
//            for(int i=0; i<VehicleAuthors.size();i++)
//            {
//                outStream<<'"' << VehicleAuthors[i] << '"';
//            }
//        }
        /* Close the file */
        outputFile.close();
    }
}

/* Export function to Rigs of Rods format */
bool NodeBeam::SaveRoRAs(const QString &fileName, QString &summary, QString *textOnly, QHash<QString, QString> *fileNames)
{
    /* The opened file (with the edits of the RoR elements) stays as it is;
       only node positions, removed/added nodes and beams change. RoR counts
       numbered nodes and the nodes of wheels and cinecams in file order and
       a node number is an index, so removed nodes renumber the nodes after
       them and every reference to them (RoRSyntax::NodeRefs). New nodes are
       written as named nodes (nodes2) after the last node line: named nodes
       must be defined before they are used. */
    const QString source = RoRExtra.Info.WorkText.isEmpty() ? RoRExtra.Info.SourceText : RoRExtra.Info.WorkText;
    const bool elementsEdited = !RoRExtra.Info.WorkText.isEmpty() && RoRExtra.Info.WorkText != RoRExtra.Info.SourceText;
    if(source.isEmpty())
    {
        summary = "No Rigs of Rods file is open.";
        return false;
    }
    const bool rorAxes = (RoRExtra.Info.SourceEditorMode == 1);
    const QString eol = source.contains("\r\n") ? "\r\n" : "\n";
    QStringList lines = source.split('\n');
    for(int i=0; i<lines.size(); i++) if(lines[i].endsWith('\r')) lines[i].chop(1);
    const bool endsWithNewline = source.endsWith('\n');
    if(endsWithNewline && !lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);

    //Current editor state
    QHash<QString, int> nodeIndex;
    for(int i=0; i<Nodes.size(); i++) nodeIndex.insert(Nodes.at(i).NodeName, i);
    auto fileCoords = [&](const Node &n) -> QVector3D
    {
        return rorAxes ? QVector3D(n.locY, n.locZ, n.locX) : QVector3D(n.locX, n.locY, n.locZ);
    };
    //explicit QString: with QT_USE_QSTRINGBUILDER the lambda would return a builder of dead temporaries
    auto beamKey = [](const QString &a, const QString &b) -> QString { return a < b ? a + "\n" + b : b + "\n" + a; };
    //editor beams by their nodes (in editor order): the file's beam lines take them one by one
    QHash<QString, QList<int>> beamQueue;
    QStringList beamOrder;
    for(int i=0; i<Beams.size(); i++)
    {
        const QString k = beamKey(Beams.at(i).Node1Name, Beams.at(i).Node2Name);
        if(!beamQueue.contains(k)) beamOrder.append(k);
        beamQueue[k].append(i);
    }
    //RoR fields of each beam (options, limit, beam defaults); none: as in the file
    QVector<const RoRBeamAttr*> beamAttr(Beams.size(), nullptr);
    {
        QHash<QString, int> seen;
        for(int i=0; i<Beams.size(); i++)
        {
            const QString k = RoRBeamKey(Beams.at(i).Node1Name, Beams.at(i).Node2Name);
            const int occ = seen.value(k, 0);
            seen[k] = occ + 1;
            auto it = RoRExtra.Info.BeamAttrs.constFind(k);
            if(it != RoRExtra.Info.BeamAttrs.constEnd() && occ < it.value().size()) beamAttr[i] = &it.value().at(occ);
        }
    }

    /* All nodes of the file in RoR's order: numbered, named, generated */
    struct FileNode { QString name; bool numbered, named, deleted; int line; QVector3D pos; };
    QVector<FileNode> all;
    QSet<QString> fileNodes, namedNodes;
    int lastNodeLine = -1;
    for(int i=0; i<lines.size(); i++)
    {
        const RoRSyntax::LineInfo &l = info.at(i);
        if(!l.data) continue;
        const QStringList a = RoRSyntax::Args(lines.at(i));
        if(l.block == "nodes" || l.block == "nodes2")
        {
            if(a.size() < 4) continue;
            const bool named = (l.block == "nodes2");
            all.append({a.at(0), !named, named, !nodeIndex.contains(a.at(0)), i,
                        QVector3D(a.at(1).toFloat(), a.at(2).toFloat(), a.at(3).toFloat())});
            fileNodes.insert(a.at(0));
            if(named) namedNodes.insert(a.at(0));
            lastNodeLine = i;
        }
        else
            for(int k=RoRSyntax::GeneratedNodes(l.block, a); k>0; k--) all.append({QString(), false, false, false, i, QVector3D()});
    }
    //New nodes of the editor (named, after the last node line)
    QStringList newNodes, newNames;
    for(int i=0; i<Nodes.size(); i++)
    {
        const Node &n = Nodes.at(i);
        if(fileNodes.contains(n.NodeName)) continue;
        const QString why = RoRSyntax::NodeNameProblem(n.NodeName);
        if(!why.isEmpty())   //e.g. from a script or the JBEAM text: RoR would misread every line that uses it
        {
            summary = QString("Node '%1' cannot be saved: %2. Please rename it.").arg(n.NodeName, why);
            return false;
        }
        const QVector3D p = fileCoords(n);
        const int dec = qBound(1, Prefs().NodeDecimals, 6);   //Settings > Saving
        QString l = QString("%1, %2, %3, %4").arg(n.NodeName).arg(p.x(), 0, 'f', dec).arg(p.y(), 0, 'f', dec).arg(p.z(), 0, 'f', dec);
        const QString options = RoRExtra.Info.NodeOptions.value(n.NodeName);
        if(!options.isEmpty()) l += ", " + options;
        newNodes << l;
        newNames << n.NodeName;
    }
    const QSet<QString> newNameSet(newNames.begin(), newNames.end());
    //New numbers: removed nodes leave, the new ones come after the last node line
    QVector<int> newIndex(all.size(), -1);
    {
        int count = 0, lastEntry = -1;
        for(int k=0; k<all.size(); k++) if(all.at(k).line == lastNodeLine && (all.at(k).numbered || all.at(k).named)) lastEntry = k;
        for(int k=0; k<all.size(); k++)
        {
            if(!all.at(k).deleted) newIndex[k] = count++;
            if(k == lastEntry) count += newNodes.size();
        }
    }
    QHash<QString, QString> rename;          //old file name -> new file name (numbered nodes)
    for(int k=0; k<all.size(); k++)
        if(all.at(k).numbered && !all.at(k).deleted && newIndex.at(k) != all.at(k).name.toInt())
            rename.insert(all.at(k).name, QString::number(newIndex.at(k)));
    //Reference -> new reference ("" = the node was removed)
    auto remap = [&](const QString &ref, bool &removed) -> QString
    {
        removed = false;
        if(namedNodes.contains(ref))
        {
            if(!nodeIndex.contains(ref)) removed = true;
            return ref;
        }
        //RoR (legacy files) reads a negative number as the same node ("-7" = 7)
        const bool negative = ref.size() > 1 && ref.at(0) == '-' && RoRSyntax::IsNumber(ref.mid(1));
        if(newNameSet.contains(ref) || !(negative || RoRSyntax::IsNumber(ref))) return ref;
        const int old = negative ? ref.mid(1).toInt() : ref.toInt();
        if(old < 0 || old >= all.size()) return ref;          //not a node of the file (RoR reports it)
        if(newIndex.at(old) < 0) { removed = true; return ref; }
        return (negative ? "-" : "") + QString::number(newIndex.at(old));
    };

    /* A removed node that a wheel, prop, cinecam, ... still uses: the
       nearest node that stays (the line is listed in the summary) */
    QStringList replaced;
    auto nearest = [&](QString ref, const QStringList &used = QStringList()) -> QString
    {
        if(ref.size() > 1 && ref.at(0) == '-' && RoRSyntax::IsNumber(ref.mid(1))) ref.remove(0, 1);
        QVector3D at;
        bool found = false;
        for(int k=0; k<all.size() && !found; k++)
            if((all.at(k).named && all.at(k).name == ref) || (all.at(k).numbered && !namedNodes.contains(ref) && RoRSyntax::IsNumber(ref) && k == ref.toInt()))
            { at = all.at(k).pos; found = true; }
        int best = -1;
        float bestD = 1e30f;
        for(int k=0; k<all.size() && found; k++)
        {
            if(all.at(k).deleted || !(all.at(k).numbered || all.at(k).named)) continue;
            //not a node the line already uses (a prop needs three different nodes)
            if(used.contains(all.at(k).named ? all.at(k).name : QString::number(newIndex.at(k)))) continue;
            const float d = (all.at(k).pos - at).lengthSquared();
            if(d < bestD) { bestD = d; best = k; }
        }
        if(best < 0) return ref;
        return all.at(best).named ? all.at(best).name : QString::number(newIndex.at(best));
    };
    //Lines that are an element of their own and go with a removed node
    static const QSet<QString> removable = { "beams", "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2",
        "ropes", "triggers", "animators", "ties", "ropables", "hooks", "fixes", "contacters", "cab", "texcoords",
        "slidenodes", "exhausts", "particles", "soundsources", "soundsources2", "camerarail", "flares", "flares2",
        "flares3", "fusedrag" };
    static const QSet<QString> lists = { "railgroups", "lockgroups", "collisionboxes" };

    QStringList out;
    int moved = 0, changedOptions = 0, skippedBeams = 0, removedNodes = 0, removedBeams = 0, removedLines = 0, renumbered = 0;
    int outLastNodeLine = -1, outLastBeamLine = -1;
    /* set_beam_defaults blocks: the block of the line being written, the last
       beam line of each block in out, the beams that go to another block */
    const QVector<RoRBeamDefaults> &defs = RoRExtra.Info.BeamDefaults;
    int defsSeen = 0, curBlock = 0, blockAtLastBeam = 0, changedBeams = 0, movedBeams = 0;
    QHash<int, int> lastBeamOfBlock;
    struct NewLine { QString text; int group; };
    QMap<int, QVector<NewLine>> toBlock;
    /* detacher_group at the line being written and the one its beam belongs
       to; restoreAt: the line in out that ended the last group put around beams */
    int curGroup = 0, wantGroup = 0, restoreAt = -1, lastGroup = 0;
    auto groupOf = [&](int bi) -> int { return beamAttr.at(bi) ? beamAttr.at(bi)->Detacher : 0; };
    QVector<int> outLine(lines.size(), -1);  //line of the source -> its line in out
    auto beamLine = [&](int bi) -> QString
    {
        const Beam &b = Beams.at(bi);
        QString t = QString("%1, %2").arg(rename.value(b.Node1Name, b.Node1Name), rename.value(b.Node2Name, b.Node2Name));
        const QStringList f = beamAttr.at(bi) ? RoRBeamFields(beamAttr.at(bi)->Props) : QStringList();
        if(!f.isEmpty()) t += ", " + f.join(", ");
        return t;
    };
    auto beamWritten = [&]()
    {
        if(wantGroup != curGroup)
        {
            const QString beam = out.takeLast();
            if(restoreAt == out.size() - 1 && restoreAt >= 0 && lastGroup == wantGroup) out.removeLast();   //one group for beams in a row
            else out << RoRSyntax::DetacherLine(wantGroup);
            out << beam << RoRSyntax::DetacherLine(curGroup);
            restoreAt = out.size() - 1;
            lastGroup = wantGroup;
        }
        outLastBeamLine = out.size() - 1;
        lastBeamOfBlock[curBlock] = outLastBeamLine;
        blockAtLastBeam = curBlock;
    };
    const QString lastNodeBlock = lastNodeLine >= 0 ? info.at(lastNodeLine).block : QString();
    int nodeEntry = 0;                       //index in all
    int outHeader = -1;                      //header of the current block in out
    QSet<int> emptied;                       //headers in out of blocks that lost lines
    for(int i=0; i<lines.size(); i++)
    {
        const QString &line = lines.at(i);
        const RoRSyntax::LineInfo &l = info.at(i);
        if(i > 0 && outLine.at(i - 1) >= out.size()) outLine[i - 1] = -1;   //the line before was not written
        outLine[i] = out.size();
        curGroup = wantGroup = RoRSyntax::DetacherAfter(line, curGroup);
        if(l.kind == RoRSyntax::Block) outHeader = out.size();
        else if(l.kind == RoRSyntax::EndBlock) outHeader = -1;
        while(nodeEntry < all.size() && all.at(nodeEntry).line < i) nodeEntry++;
        if(l.kind == RoRSyntax::Directive && (l.keyword == "forset" || l.keyword == "forvert" || l.keyword == "extcamera"))
        {
            if(l.keyword == "forset")
            {
                QVector<int> nodes;
                bool changed = false;
                for(int n : RoRSyntax::ForsetNodes(line))
                {
                    if(n >= 0 && n < all.size())
                    {
                        if(newIndex.at(n) < 0) { changed = true; continue; }
                        if(newIndex.at(n) != n) changed = true;
                        nodes << newIndex.at(n);
                    }
                    else nodes << n;
                }
                if(!changed) { out << line; continue; }
                const int at = line.indexOf("forset", 0, Qt::CaseInsensitive);
                const int c = line.indexOf(';');
                out << line.left(at) + "forset " + RoRSyntax::ForsetText(nodes) + (c >= 0 ? " " + line.mid(c) : QString());
                continue;
            }
            RoRSyntax::Tokens t = RoRSyntax::Tokenize(line);
            bool gone = false;
            for(int k : RoRSyntax::DirectiveNodeRefs(l.keyword, t.tok))
            {
                bool removed = false;
                const QString old = t.tok.at(k);
                t.tok[k] = remap(old, removed);
                if(removed) { t.tok[k] = nearest(old); replaced << QString("%1: %2 -> %3").arg(i + 1).arg(old, t.tok.at(k)); }
                gone |= removed;
            }
            out << t.Join();
            continue;
        }
        if(l.kind == RoRSyntax::Directive && l.keyword == "set_beam_defaults")
        {
            //the editor's values (deleted: its beams belong to the block before)
            defsSeen++;
            if(defsSeen < defs.size())
            {
                if(defs.at(defsSeen).Deleted) continue;
                curBlock = defsSeen;
                if(defs.at(defsSeen).Args != defs.at(defsSeen).OrigArgs)
                {
                    const int c = line.indexOf(';');
                    const int at = line.indexOf("set_beam_defaults", 0, Qt::CaseInsensitive);
                    out << line.left(qMax(0, at)) + "set_beam_defaults " + defs.at(defsSeen).Args + (c >= 0 ? " " + line.mid(c) : QString());
                    continue;
                }
            }
            out << line;
            continue;
        }
        if(!l.data) { out << line; continue; }
        const QStringList a = RoRSyntax::Args(line);
        if((l.block == "nodes" || l.block == "nodes2") && a.size() >= 4)
        {
            if(nodeEntry >= all.size()) { out << line; continue; }
            const FileNode &fn = all.at(nodeEntry);
            if(fn.deleted) { removedNodes++; continue; }  //removed in the editor
            RoRSyntax::Tokens t = RoRSyntax::Tokenize(line);
            const QVector3D p = fileCoords(Nodes.at(nodeIndex.value(fn.name)));
            bool changed = false;
            for(int k=0; k<3; k++)
            {
                const QString field = t.tok.at(k + 1);
                if(field.toFloat() == p[k] || qAbs(field.toDouble() - p[k]) <= 5e-7) continue;   //not moved (float: 16.80 is 16.7999992)
                //at least the original number of decimals
                const int dot = field.indexOf('.');
                const int decimals = qMax(3, dot >= 0 ? field.length() - dot - 1 : 0);
                t.tok[k + 1] = QString::number(double(p[k]), 'f', qMin(decimals, 6));
                changed = true;
            }
            if(changed) moved++;
            const auto options = RoRExtra.Info.NodeOptions.constFind(fn.name);
            if(options != RoRExtra.Info.NodeOptions.constEnd() && options.value() != a.mid(4).join(", "))
            {
                while(t.tok.size() > 4) { t.tok.removeLast(); t.sep.removeLast(); }
                t.sep[3] = options.value().isEmpty() ? QString() : QString(", ");
                if(!options.value().isEmpty()) { t.tok << options.value(); t.sep << QString(); }
                if(!t.comment.isEmpty()) { t.sep.last() += " "; }
                changedOptions++;
                changed = true;
            }
            if(fn.numbered && newIndex.at(nodeEntry) != fn.name.toInt())
            {
                t.tok[0] = QString::number(newIndex.at(nodeEntry));
                renumbered++;
                changed = true;
            }
            out << (changed ? t.Join() : line);
            if(i == lastNodeLine)
            {
                //the new nodes: named nodes right after the last node
                if(!newNodes.isEmpty())
                {
                    if(lastNodeBlock != "nodes2") out << "nodes2";
                    if(Prefs().EditorComments) out << ";added nodes (NodeBeam Editor)";
                    out << newNodes;
                }
                outLastNodeLine = out.size() - 1;
            }
            continue;
        }
        if(l.block == "beams" && a.size() >= 2 && fileNodes.contains(a.at(0)) && fileNodes.contains(a.at(1)))
        {
            const QString k = beamKey(a.at(0), a.at(1));
            QList<int> &queue = beamQueue[k];
            if(queue.isEmpty()) { removedBeams++; continue; } //removed in the editor
            const int bi = queue.takeFirst();
            const RoRBeamAttr *attr = beamAttr.at(bi);
            //another set_beam_defaults block: the line moves there
            const int want = attr ? RoRBeamBlock(attr->Block) : curBlock;
            if(want != curBlock) { toBlock[want] << NewLine{beamLine(bi), groupOf(bi)}; movedBeams++; continue; }
            if(attr) wantGroup = attr->Detacher;
            //options or extension break limit changed: the line gets the editor's
            QStringList fileFields;
            for(int f=2; f<a.size(); f++) fileFields << a.at(f).trimmed();
            const QStringList fields = attr ? RoRBeamFields(attr->Props) : fileFields;
            if(fileFields != fields)
            {
                RoRSyntax::Tokens t = RoRSyntax::Tokenize(line);
                for(int n=0; n<2 && n<t.tok.size(); n++) { bool removed = false; t.tok[n] = remap(t.tok.at(n), removed); }
                const QString tail = t.sep.isEmpty() ? QString() : t.sep.last().trimmed().isEmpty() ? t.sep.last().left(0) : QString();
                QString style = t.sep.isEmpty() ? QString(", ") : t.sep.first();
                if(style.trimmed().isEmpty() && style.isEmpty()) style = ", ";
                while(t.tok.size() > 2) { t.tok.removeLast(); t.sep.removeLast(); }
                if(t.sep.size() == 2) t.sep[1] = fields.isEmpty() ? QString() : style;
                for(int f=0; f<fields.size(); f++) { t.tok << fields.at(f); t.sep << (f + 1 < fields.size() ? style : tail); }
                if(!t.comment.isEmpty() && !t.sep.isEmpty() && t.sep.last().isEmpty()) t.sep.last() = " ";
                out << t.Join();
                beamWritten();
                changedBeams++;
                continue;
            }
        }
        if(l.block == "axles")
        {
            //w1(n1 n2), w2(n3 n4)
            QString t = line;
            bool gone = false;
            QRegularExpression rx("(w[12]\\(\\s*)([^\\s)]+)(\\s+)([^\\s)]+)(\\s*\\))");
            QRegularExpressionMatchIterator it = rx.globalMatch(line);
            QVector<QRegularExpressionMatch> ms;
            while(it.hasNext()) ms << it.next();
            for(int m=ms.size()-1; m>=0; m--)
            {
                bool r1 = false, r2 = false;
                QString n1 = remap(ms.at(m).captured(2), r1), n2 = remap(ms.at(m).captured(4), r2);
                if(r1) { n1 = nearest(ms.at(m).captured(2)); replaced << QString("%1: %2 -> %3").arg(i + 1).arg(ms.at(m).captured(2), n1); }
                if(r2) { n2 = nearest(ms.at(m).captured(4)); replaced << QString("%1: %2 -> %3").arg(i + 1).arg(ms.at(m).captured(4), n2); }
                gone |= r1 || r2;
                t.replace(ms.at(m).capturedStart(0), ms.at(m).capturedLength(0),
                          ms.at(m).captured(1) + n1 + ms.at(m).captured(3) + n2 + ms.at(m).captured(5));
            }
            out << t;
            continue;
        }
        const QVector<int> refs = RoRSyntax::NodeRefs(l.block, a);
        if(refs.isEmpty())
        {
            out << line;
            if(l.block == "beams") beamWritten();
            continue;
        }
        RoRSyntax::Tokens t = RoRSyntax::Tokenize(line);
        QVector<int> gone;
        bool changed = false;
        for(int k : refs)
        {
            if(k >= t.tok.size()) continue;
            bool removed = false;
            const QString n = remap(t.tok.at(k), removed);
            if(removed) gone << k;
            else if(n != t.tok.at(k)) { t.tok[k] = n; changed = true; }
        }
        if(!gone.isEmpty())
        {
            if(removable.contains(l.block))
            {
                if(l.block == "beams") removedBeams++; else removedLines++;
                if(outHeader >= 0) emptied.insert(outHeader);
                continue;
            }
            if(lists.contains(l.block))
            {
                for(int g=gone.size()-1; g>=0; g--) { t.tok.removeAt(gone.at(g)); t.sep.removeAt(gone.at(g)); }
                if(!t.sep.isEmpty() && t.comment.isEmpty()) t.sep.last().clear();
                changed = true;
            }
            else
            {
                const QVector<int> todo = gone;
                for(int k : todo)
                {
                    const QString old = t.tok.at(k);
                    QStringList used;
                    for(int r : refs) if(r < t.tok.size() && !gone.contains(r)) used << t.tok.at(r);
                    t.tok[k] = nearest(old, used);
                    gone.removeOne(k);
                    replaced << QString("%1: %2 -> %3").arg(i + 1).arg(old, t.tok.at(k));
                }
                changed = true;
            }
        }
        out << (changed ? t.Join() : line);
        if(l.block == "beams") beamWritten();
    }

    //Sections left without values: their header goes too (wheels of deleted nodes, ...)
    {
        if(!lines.isEmpty() && outLine.last() >= out.size()) outLine.last() = -1;
        //flares that went with their node: the numbers of the others follow
        QSet<int> orphans;
        for(int o : RoRFollowNumbers(lines, outLine, out))
        {
            orphans.insert(o);
            const int h = RoRBlockHeader(out, o);
            if(h >= 0) emptied.insert(h);
        }
        QSet<int> dropSet = orphans;
        for(int d : RoRDropEmptyBlocks(out, emptied, orphans, true)) dropSet.insert(d);
        QVector<int> drop = dropSet.values().toVector();
        std::sort(drop.begin(), drop.end());
        auto shift = [&drop](int idx) -> int
        {
            if(idx < 0) return idx;
            int n = 0;
            for(int d : drop) if(d < idx) n++;
            return idx - n;
        };
        outLastNodeLine = shift(outLastNodeLine);
        outLastBeamLine = shift(outLastBeamLine);
        for(auto it = lastBeamOfBlock.begin(); it != lastBeamOfBlock.end(); ++it) it.value() = shift(it.value());
        for(int k=drop.size()-1; k>=0; k--) out.removeAt(drop.at(k));
    }

    //New beams go to their set_beam_defaults block (else the end of the last beams section)
    int newBeamCount = 0;
    for(int i=0; i<beamOrder.size(); i++)
        for(int idx : beamQueue.value(beamOrder.at(i)))
        {
            //both nodes must exist: RoR would take node 0 for the missing one
            if(!nodeIndex.contains(Beams.at(idx).Node1Name) || !nodeIndex.contains(Beams.at(idx).Node2Name)) { skippedBeams++; continue; }
            //without RoR fields (typed in the text): at the end of the last beams, as before
            const int b = beamAttr.at(idx) ? RoRBeamBlock(beamAttr.at(idx)->Block) : -1;
            toBlock[b] << NewLine{QString(";added beam (NodeBeam Editor)"), 0} << NewLine{beamLine(idx), groupOf(idx)};
            newBeamCount++;
        }
    //the lines of a block, one comment for the added beams; each beam in its
    //detacher_group. group: the one open where they are inserted
    auto blockLines = [](const QVector<NewLine> &add, int group) -> QStringList
    {
        QStringList l;
        bool comment = false;
        int now = group;
        for(const NewLine &x : add)
        {
            if(x.text.startsWith(";added beam")) { if(!comment && Prefs().EditorComments) { l.prepend(";added/moved beams (NodeBeam Editor)"); comment = true; } continue; }
            if(x.group != now) { l << RoRSyntax::DetacherLine(x.group); now = x.group; }
            l << x.text;
        }
        if(now != group) l << RoRSyntax::DetacherLine(group);
        return l;
    };
    auto groupBehind = [&out](int line) -> int
    {
        int g = 0;
        for(int k=0; k<=line && k<out.size(); k++) g = RoRSyntax::DetacherAfter(out.at(k), g);
        return g;
    };
    auto endLine = [&out]() -> int
    {
        for(int k=out.size()-1; k>0; k--) if(RoRSyntax::Keyword(out.at(k).trimmed()) == RoRSyntax::EndBlock && out.at(k).trimmed().toLower() == "end") return k;
        return out.size();
    };
    if(!newNodes.isEmpty() && outLastNodeLine < 0)
    {
        //no nodes in the file yet: a nodes2 section in front of "end"
        QStringList block;
        block << "nodes2";
        if(Prefs().EditorComments) block << ";added nodes (NodeBeam Editor)";
        block << newNodes << QString();
        const int at = endLine();
        for(int k=block.size()-1; k>=0; k--) out.insert(at, block.at(k));
        outLastNodeLine = at + block.size() - 2;
        if(outLastBeamLine >= at) outLastBeamLine += block.size();
        for(auto it = lastBeamOfBlock.begin(); it != lastBeamOfBlock.end(); ++it) if(it.value() >= at) it.value() += block.size();
    }
    if(!toBlock.isEmpty())
    {
        auto defsLine = [&defs](int b) -> QString
        {
            return "set_beam_defaults " + ((b > 0 && b < defs.size()) ? defs.at(b).Args : QString("-1, -1, -1, -1, -1"));
        };
        //blocks with beams in the file: after their last beam
        QVector<QPair<int, QStringList>> inserts;
        QStringList atEnd;   //blocks without beams: at the end, with their set_beam_defaults
        const int endGroup = groupBehind(qMax(outLastBeamLine, outLastNodeLine) >= 0 ? (outLastBeamLine >= 0 && outLastBeamLine > outLastNodeLine ? outLastBeamLine : outLastNodeLine) : int(endLine()) - 1);
        for(auto it = toBlock.constBegin(); it != toBlock.constEnd(); ++it)
        {
            if(it.value().isEmpty()) continue;
            if(it.key() < 0) continue;
            if(lastBeamOfBlock.contains(it.key())) inserts.append(qMakePair(lastBeamOfBlock.value(it.key()) + 1, blockLines(it.value(), groupBehind(lastBeamOfBlock.value(it.key())))));
            else atEnd << defsLine(it.key()) << blockLines(it.value(), endGroup);
        }
        //the beams after them keep the values they had
        if(!atEnd.isEmpty()) atEnd << defsLine(outLastBeamLine >= 0 ? blockAtLastBeam : 0);
        if(toBlock.contains(-1)) atEnd << blockLines(toBlock.value(-1), endGroup);
        if(!atEnd.isEmpty())
        {
            if(outLastBeamLine >= 0 && outLastBeamLine > outLastNodeLine) inserts.append(qMakePair(outLastBeamLine + 1, atEnd));
            else if(outLastNodeLine >= 0) inserts.append(qMakePair(outLastNodeLine + 1, QStringList() << "beams" << atEnd));
            else inserts.append(qMakePair(endLine(), QStringList() << "beams" << atEnd << QString()));
        }
        std::sort(inserts.begin(), inserts.end(), [](const QPair<int, QStringList> &x, const QPair<int, QStringList> &y) { return x.first > y.first; });
        for(const auto &ins : inserts)
            for(int k=ins.second.size()-1; k>=0; k--) out.insert(ins.first, ins.second.at(k));
    }

    //For every node of the text its name in the editor
    if(fileNames)
    {
        fileNames->clear();
        for(int i=0; i<Nodes.size(); i++)
        {
            const QString &n = Nodes.at(i).NodeName;
            fileNames->insert(rename.value(n, n), n);
        }
        //nodes of wheels and cinecams: their number in the text -> their number in the editor
        for(int k=0; k<all.size(); k++)
            if(!all.at(k).numbered && !all.at(k).named && newIndex.at(k) != k)
                fileNames->insert(QString::number(newIndex.at(k)), QString::number(k));
    }

    //line endings: as in the file, or as set in Settings > Saving
    const QString lineEnd = Prefs().LineEndings == 1 ? QString("\r\n") : Prefs().LineEndings == 2 ? QString("\n") : eol;
    QString text = out.join(lineEnd);
    if(endsWithNewline) text += lineEnd;
    if(textOnly) { *textOnly = text; return true; } //project save: nothing written, nothing changed

    QSaveFile file(fileName);
    if(!file.open(QIODevice::WriteOnly))
    {
        summary = "Cannot write " + fileName + ": " + file.errorString();
        return false;
    }
    file.write(RoRSyntax::EncodeFile(text, RoRExtra.Info.SourceUtf8));
    if(!file.commit())
    {
        summary = "Cannot write " + fileName + ": " + file.errorString();
        return false;
    }
    //The editor uses the new numbers too
    if(!rename.isEmpty())
    {
        for(int i=0; i<Nodes.size(); i++) Nodes[i].NodeName = rename.value(Nodes.at(i).NodeName, Nodes.at(i).NodeName);
        for(int i=0; i<Beams.size(); i++)
        {
            Beams[i].Node1Name = rename.value(Beams.at(i).Node1Name, Beams.at(i).Node1Name);
            Beams[i].Node2Name = rename.value(Beams.at(i).Node2Name, Beams.at(i).Node2Name);
        }
        QStringList &order = RoRExtra.Info.NodeOrder;
        for(int i=0; i<order.size(); i++) order[i] = rename.value(order.at(i), order.at(i));
        QStringList &load = RoRExtra.Info.LoadNodes;
        for(int i=0; i<load.size(); i++) load[i] = rename.value(load.at(i), load.at(i));
        QHash<QString, float> weights;
        for(auto it = RoRExtra.Info.NodeLoadWeight.constBegin(); it != RoRExtra.Info.NodeLoadWeight.constEnd(); ++it)
            weights.insert(rename.value(it.key(), it.key()), it.value());
        RoRExtra.Info.NodeLoadWeight = weights;
    }
    RoRExtra.Info.NodeOptions.clear();   //now in the file
    for(const QString &n : newNames) RoRExtra.Info.NodeOrder.append(n);
    //The saved file is the new base for the next Save As
    RoRExtra.Info.SourceFile = fileName;
    RoRExtra.Info.SourceText = text;
    RoRExtra.Info.WorkText = text;
    ReparseRoRElements(); //added nodes/beams moved the lines
    {
        //set_beam_defaults blocks as they are in the saved file, each beam in its block
        QStringList saved = text.split('\n');
        for(QString &x : saved) if(x.endsWith('\r')) x.chop(1);
        const QVector<RoRSyntax::LineInfo> si = RoRSyntax::Classify(saved);
        QVector<RoRBeamDefaults> blocks = { RoRBeamDefaults() };
        QHash<QString, QVector<RoRBeamAttr>> attrs;
        int block = 0, group = 0;
        for(int i=0; i<saved.size(); i++)
        {
            group = RoRSyntax::DetacherAfter(saved.at(i), group);
            const RoRSyntax::LineInfo &l = si.at(i);
            const QStringList a = RoRSyntax::Args(saved.at(i));
            if(l.kind == RoRSyntax::Directive && l.keyword == "set_beam_defaults")
            {
                RoRBeamDefaults d;
                d.Args = d.OrigArgs = a.mid(1).join(", ");
                blocks.append(d);
                block = blocks.size() - 1;
            }
            else if(l.data && l.block == "beams" && a.size() >= 2)
            {
                RoRBeamAttr attr;
                attr.Props = a.mid(2).join(", ");
                attr.Block = block;
                attr.Detacher = group;
                attrs[RoRBeamKey(a.at(0), a.at(1))].append(attr);
            }
        }
        const int newBlock = RoRBeamBlock(RoRNewBeamBlock);
        const QString newArgs = (newBlock > 0 && newBlock < defs.size()) ? defs.at(newBlock).Args : QString();
        RoRExtra.Info.BeamDefaults = blocks;
        RoRExtra.Info.BeamAttrs = attrs;
        RoRNewBeamBlock = 0;
        for(int b=blocks.size()-1; b>0 && !newArgs.isEmpty(); b--) if(blocks.at(b).Args == newArgs) { RoRNewBeamBlock = b; break; }
    }

    QStringList parts;
    if(elementsEdited) parts << "RoR elements edited";
    if(moved) parts << QString("%1 nodes moved").arg(moved);
    if(changedOptions) parts << QString("%1 nodes with new options").arg(changedOptions);
    if(newNodes.size()) parts << QString("%1 nodes added (nodes2)").arg(newNodes.size());
    if(removedNodes) parts << QString("%1 nodes removed").arg(removedNodes);
    if(renumbered) parts << QString("%1 nodes renumbered").arg(renumbered);
    if(newBeamCount) parts << QString("%1 beams added").arg(newBeamCount);
    if(skippedBeams) parts << QString("%1 beams without a node left out").arg(skippedBeams);
    if(changedBeams) parts << QString("%1 beams with new options").arg(changedBeams);
    if(movedBeams) parts << QString("%1 beams moved to other beam defaults").arg(movedBeams);
    if(removedBeams) parts << QString("%1 beams removed").arg(removedBeams);
    if(removedLines) parts << QString("%1 lines with removed nodes removed").arg(removedLines);
    if(!replaced.isEmpty()) parts << QString("CHECK: removed nodes replaced by the nearest node in line %1").arg(replaced.join(", "));
    summary = QString("Saved %1 (%2)").arg(QFileInfo(fileName).fileName(), parts.isEmpty() ? "no changes" : parts.join(", "));
    return true;
}

void NodeBeam::ExportRoR(const QString &fileName)
{
    /* Try and open a file for output */
    QString suffixi = fileName.right(6);
    QString FileName1 = fileName;
    if(QString::compare(suffixi,".truck",Qt::CaseInsensitive) != 0) FileName1.append(".truck");

    QFile outputFile(FileName1);
    outputFile.open(QIODevice::WriteOnly);

    /* Check it opened OK */
    if(!outputFile.isOpen()){
        qDebug() << "- Error, unable to open" << fileName << "for output";

    }
    else
    {
        /* Point a QTextStream object at the file */
        QTextStream outStream(&outputFile);

        /* Title section */
        outStream <<VehicleName << "\r\n\r\n";

        /* Globals */
        outStream <<"globals" << "\r\n";
        outStream <<";dry mass, cargo mass, material\r\n";
        outStream <<"0.0,  0.0,     tracks/semi\r\n\r\n";

        /*Nodes export*/
        //RoR counts the nodes in the file: hidden groups are left out, so every node gets its place there
        QVector<int> place(Nodes.size(), -1);
        int count = 0;
        outStream <<"nodes\r\n";
        int i3=0;
        for(int i=0; i<NodeGroups.size();i++)
        {
            if(NodeGroups[i].draw) outStream << ";grp:"<< NodeGroups[i].NodeGroupName << "\r\n";
            for(int i2=0; i2<NodeGroups[i].NodeAmount; i2++, i3++)
            {
                if(!NodeGroups[i].draw) { continue; }
                place[i3] = count;
                outStream << count++ <<", "<< QString::number(Nodes[i3].locY,'f',6) <<", "<<QString::number(Nodes[i3].locZ,'f',6) <<", "<< QString::number(Nodes[i3].locX,'f',6) <<", l 50 \r\n";
            }
        }
        outStream <<"\r\n";

        /*Beams export*/

        outStream <<"beams\r\n";

        i3=0;
        for(int i=0; i<BeamGroups.size();i++)
        {
            if(BeamGroups[i].draw) outStream << ";grp:"<< BeamGroups[i].BeamGroupName << "\r\n";
            for(int i2=0; i2<BeamGroups[i].BeamAmount; i2++, i3++)
            {
                const int n1 = place.value(Beams[i3].Node1GlobalID, -1), n2 = place.value(Beams[i3].Node2GlobalID, -1);
                if(BeamGroups[i].draw && n1 >= 0 && n2 >= 0) outStream << n1 <<", "<< n2 <<", v\r\n";
            }
        }
        if(count >= 3) outStream <<"\r\ncameras\r\n;center, back, left\r\n0,1,2\r\n";
        if(count >= 8) outStream <<"\r\ncinecam\r\n;  x,   y,   z, <---------8 bindings--------->, spring, damping\r\n0.66, 2.0, 1.8, 0, 1, 2, 3, 4, 5, 6, 7, 8000.0,   800.0\r\n";
        outStream <<"\r\n";
        outStream <<"end";

        /* Close the file */
        outputFile.close();
    }
}

/* EDITOR TOOLS */
/* Add node, input values as argument */
int NodeBeam::AddNodeT(float locx, float locy, float locz, int NodeGroupID, QString NodeName)
{
    TempNode.locX = locx;
    TempNode.locY = locy;
    TempNode.locZ = locz;

    if(NodeName != "")
    {
        /* If a name was given as input parameter, check that node with this name does not exsist */
        TempNode.NodeName = NewNodeName(CurrentNamePrefix);
    }
    else
    {
        /* Naming the node, different letter for each group */
        QString NodeName = "";
        NodeName.append(QChar('a' + qMax(0, NodeGroupID)%26));   //letters only: '|' would split the name
        TempNode.NodeName = NewNodeName(NodeName);
    }
    return AddNode(NodeGroupID);
}

/* Add node to last group */
int NodeBeam::AddNode()
{
    int NodeGroupID = NodeGroups.size();
    if(NodeGroups.size()>0) NodeGroupID--;
    return AddNode(NodeGroupID);
}

/* Add node, takes input values from TempNode */
int NodeBeam::AddNode(int NodeGroupID)
{
    TempNode.green = green;
    TempNode.blue = blue;
    TempNode.CalcUID();

    //If node group exists, add in that
    if(NodeGroups.size() > 0)
    {
        /* Calculating the node Global ID
        First go trough all node groups before this group
        and sum nodes from them */

        int activenode = 0;
        for(int i5=0; i5<NodeGroupID ; i5++)
        {
            activenode = activenode + NodeGroups[i5].NodeAmount;
        }
        activenode = activenode + NodeGroups[NodeGroupID].NodeAmount;

        TempNode.GlobalID = activenode;
        TempNode.GroupID = NodeGroupID;
        NodeGroups[NodeGroupID].NodeAmount++;

        /* Inserting the node from TempNode to Nodes vector */
        Nodes.insert(activenode, TempNode);

        /* If the node was not last node of the vector,
        increment every node GlobalID after the new node */

        for(int i5=activenode+1;i5<Nodes.size();i5++)
        {
            Nodes[i5].GlobalID++;
        }
        for(int i5=0; i5<Beams.size();i5++)
        {
            if(Beams.at(i5).Node1GlobalID >= activenode) Beams[i5].Node1GlobalID++;
            if(Beams.at(i5).Node2GlobalID >= activenode) Beams[i5].Node2GlobalID++;

        }
    }
    //else create empty group.
    else
    {
        NodeGroups.resize(NodeGroups.size()+1);
        NodeGroups[NodeGroups.size()-1].NodeGroupName = "Node Group 1.";
        NodeGroups[NodeGroups.size()-1].NodeGroupID = 0;
        NodeGroups[NodeGroups.size()-1].draw=1;
        NodeGroups[NodeGroups.size()-1].NodeAmount = 1;

        int activenode=0;
        TempNode.GlobalID = activenode;
        TempNode.GroupID = 0;
        Nodes.insert(activenode, TempNode);
    }

    if(green<255) green++;
    else
    {
        green=0;
        blue++;
    }

    //Add node to JBEAM node buffer
    //To be written on JBEAM widget next time it is refreshed
    JBEAM_temp.AddNode(TempNode);

    //RoR options of a node that is not in the file
    if(!TempNode.Properties.trimmed().isEmpty() && !RoRExtra.Info.SourceText.isEmpty() && !RoRExtra.Info.NodeOrder.contains(TempNode.NodeName))
        RoRExtra.Info.NodeOptions.insert(TempNode.NodeName, TempNode.Properties.trimmed());
    TempNode.Properties.clear();   //the next node starts without options

    emit nodeCountChanged(Nodes.size());
    return TempNode.GlobalID;
}

/* Delete node */
void NodeBeam::DeleteNode(int NodeGlobalID)
{
    qDebug()<< "Deleting node " << NodeGlobalID;
    JBEAM_temp.DeleteNode(Nodes.at(NodeGlobalID));

    QVector<int> DeleteQueue;
    DeleteQueue.clear();
    //Delete all beams connected to this node
    for(int i=0; i<Beams.size(); i++)
    {
        if(Beams[i].Node1GlobalID == NodeGlobalID)
        {
            qDebug()<<"Deleting beam connceted to node" << Beams[i].Node1GlobalID;
            DeleteQueue.append(i);
        }

        else if(Beams[i].Node2GlobalID == NodeGlobalID)
        {
            qDebug()<<"Deleting beam connceted to node" << Beams[i].Node2GlobalID;
            DeleteQueue.append(i);
        }
    }

    for(int i=0; i< DeleteQueue.size(); i++)
    {

        DeleteBeam(DeleteQueue[i]-i);
    }

    //Fix Beams
    for(int i = 0; i<Beams.size(); i++)
    {
        if(Beams[i].Node1GlobalID >= NodeGlobalID)
        {
            Beams[i].Node1GlobalID--;

        }
        if(Beams[i].Node2GlobalID >= NodeGlobalID)
        {
            Beams[i].Node2GlobalID--;
        }
    }

    //Fix listypes
    for(int i=0;i<ListTypes.size();i++)
    {
        ListTypes[i].NodeRemoved(NodeGlobalID);
    }

    //Delete node
    NodeGroups[Nodes[NodeGlobalID].GroupID].NodeAmount--;
    Nodes.remove(NodeGlobalID);

    for(int i=NodeGlobalID; i<Nodes.size(); i++)
    {
        Nodes[i].GlobalID--;
        //qDebug() << "Node global ID lowered from " << (Nodes[i].GlobalID+1) << " to " <<  Nodes[i].GlobalID  ;
    }

    emit nodeCountChanged(Nodes.size());
}

/* Add beam */
void NodeBeam::AddBeam(int Node1ID, int Node2ID, int BeamGroup, bool jbeamAdd)
{
    TempBeam.Node1GlobalID = Node1ID;
    TempBeam.Node2GlobalID = Node2ID;
    TempBeam.Node1Name = Nodes[Node1ID].NodeName;
    TempBeam.Node2Name = Nodes[Node2ID].NodeName;
    TempBeam.HasBeamDefs=0;
    TempBeam.draw=1;
    TempBeam.Properties.clear();          //a new beam: no options of the last beam read
    TempBeam.RoRBlock = -1;               //in the beam defaults chosen for new beams
    TempBeam.RoRDetacher = 0;
    qDebug() << BeamGroup;

    AddBeamT(jbeamAdd);
}

/* Add beam from TempBeam. Every beam that is not read from the JBEAM text
   gets its RoR options (TempBeam.Properties) and beam defaults here. */
void NodeBeam::AddBeamT(bool jbeamAdd)
{
    if(jbeamAdd && !RoRExtra.Info.SourceText.isEmpty())
    {
        RoRBeamAttr attr;
        attr.Props = TempBeam.Properties;
        attr.Block = TempBeam.RoRBlock >= 0 ? TempBeam.RoRBlock : RoRNewBeamBlock;
        attr.Detacher = TempBeam.RoRDetacher;
        RoRExtra.Info.BeamAttrs[RoRBeamKey(TempBeam.Node1Name, TempBeam.Node2Name)].append(attr);
    }

    //Adding to group
    //If beam group exists, add in that
    if(BeamGroups.size() > 0)
    {
        int BeamGroup = TempBeam.BeamGroupID;
        //Calculate location
        int BeamNumber = 0;
        for(int i=0; i<BeamGroup;i++)
        {
            BeamNumber = BeamNumber + BeamGroups[i].BeamAmount;
        }

        Beams.insert(BeamNumber,TempBeam);
        BeamGroups[BeamGroup].BeamAmount++;
    }
    //else create empty group.
    else
    {
        BeamGroups.resize(BeamGroups.size()+1);
        BeamGroups[BeamGroups.size()-1].BeamGroupName = "Beam Group 1.";
        BeamGroups[BeamGroups.size()-1].BeamGroupID = 0;
        BeamGroups[BeamGroups.size()-1].draw=1;
        BeamGroups[BeamGroups.size()-1].BeamAmount++;
        TempBeam.BeamGroupID = 0;
        Beams.insert(0,TempBeam);
    }

    if(jbeamAdd) JBEAM_temp.AddBeam(TempBeam);
    emit beamCountChanged(Beams.size());
}

/* Add empty beam group at the end of the list  */
int NodeBeam::NewBeamGroup(QString groupname)
{
    if(groupname.length() == 0)
    {
        groupname = "New beam Group 1.";
    }
    int GroupID = BeamGroups.size();
    BeamGroups.resize(GroupID+1);
    BeamGroups[BeamGroups.size()-1].BeamGroupName = groupname;
    BeamGroups[BeamGroups.size()-1].BeamGroupID = GroupID;
    BeamGroups[BeamGroups.size()-1].draw=1;

    return GroupID;
}

/* Delete Beam */
void NodeBeam::DeleteBeam(int BeamIndex)
{
    //Its RoR options go too (a new beam at the same nodes must not get them)
    if(RoRAttrOf(BeamIndex, false))
    {
        const QString key = RoRBeamKey(Beams.at(BeamIndex).Node1Name, Beams.at(BeamIndex).Node2Name);
        int occ = 0;
        for(int i=0; i<BeamIndex; i++) { if(RoRBeamKey(Beams.at(i).Node1Name, Beams.at(i).Node2Name) == key) { occ++; } }
        QVector<RoRBeamAttr> &list = RoRExtra.Info.BeamAttrs[key];
        list.remove(occ);
        if(list.isEmpty()) { RoRExtra.Info.BeamAttrs.remove(key); }
    }

    //Remove from JBEAM
    JBEAM_temp.DeleteBeam(Beams.at(BeamIndex));

    //Remove
    BeamGroups[Beams[BeamIndex].BeamGroupID].BeamAmount--;
    Beams.remove(BeamIndex);
    emit beamCountChanged(Beams.size());
}

/* A beam like beam "original" between two other nodes: its options, beam
   defaults and group (for copies and mirror images) */
Beam NodeBeam::BeamCopy(int original, int node1, int node2)
{
    Beam b;
    b.BeamDefsID = Beams[original].BeamDefsID;
    b.BeamGroupID = Beams[original].BeamGroupID;
    b.HasBeamDefs = Beams[original].HasBeamDefs;
    b.Node1GlobalID = node1;
    b.Node2GlobalID = node2;
    b.Node1Name = Nodes[node1].NodeName;
    b.Node2Name = Nodes[node2].NodeName;
    const RoRBeamAttr *attr = RoRAttrOf(original, false);
    b.Properties = attr ? attr->Props : Beams[original].Properties;
    b.RoRBlock = attr ? attr->Block : -1;
    b.RoRDetacher = attr ? attr->Detacher : 0;
    b.draw = 1;
    return b;
}

void NodeBeam::DuplicateNodes()
{
    QVector <int> Copied;
    int selected;
    for(int i=0; i<SelectedNodes.size(); i++)
    {
        selected = SelectedNodes[i];
        TempNode.GroupID = Nodes[selected].GroupID;
        TempNode.locX = Nodes[selected].locX;
        TempNode.locY = Nodes[selected].locY;
        TempNode.locZ = Nodes[selected].locZ;
        QString nameprefix = Nodes[selected].NodeName.at(0);
        TempNode.NodeName = NewNodeName(nameprefix);
        TempNode.Properties = RoRExtra.Info.SourceText.isEmpty() ? Nodes[selected].Properties : RoRNodeOptions(Nodes[selected].NodeName);
        TempNode.RoRNodeType = Nodes[selected].RoRNodeType;
        Copied.append(AddNode(TempNode.GroupID));
    }

    //List of copied nodes
    SelectedNodes2 = Copied;
    TempBeamsL.clear();
    TempBeams.clear();

    for(int i=0; i<SelectedNodes.size(); i++)
    {
        for(int i2=0; i2<Beams.size(); i2++)
        {
            if(Beams[i2].Node1GlobalID == SelectedNodes[i])
            {
                for(int i3=0; i3<Copied.size(); i3++)
                {
                    if(Beams[i2].Node2GlobalID == SelectedNodes[i3])
                    {
                        TempBeam = BeamCopy(i2, Copied[i], Copied[i3]);
                        TempBeams.append(TempBeam);
                    }
                }
            }

        }
    }

    for(int i=0; i<TempBeams.size(); i++)
    {
        TempBeam = TempBeams[i];
        AddBeamT(1);
    }
    TempBeamsL.append(TempBeams);
}

void NodeBeam::ExtrudeNodes()
{
    if(SelectedNodes.size()>0)
    {
        //Copying selected nodes
        DuplicateNodes();
        TempBeams.clear();

        //Add beams between the extruded part and exsisting part

        ActiveBeamGroup = BeamGroups.size()-1;
        if(ActiveBeamGroup < 0) ActiveBeamGroup = NewBeamGroup("Extruded");
        for(int i=0; i<SelectedNodes.size(); i++)
        {
            AddBeam(SelectedNodes.at(i), SelectedNodes2.at(i), ActiveBeamGroup,1);
            TempBeams.append(TempBeam); //Add beam in tempbeams, to append later in JBEAM text window

        }
        TempBeamsL.append(TempBeams);
        TempBeams.clear();

        for(int i=0; i<SelectedNodes.size(); i++)
        {
            for(int i2=0; i2<Beams.size(); i2++)
            {
                if(Beams[i2].Node1GlobalID == SelectedNodes[i])
                {
                    for(int i3=0; i3<SelectedNodes.size(); i3++)
                    {
                        if(Beams[i2].Node2GlobalID == SelectedNodes[i3])
                        {
                            TempBeam.BeamDefsID = Beams[i2].BeamDefsID;
                            TempBeam.BeamGroupID = Beams[i2].BeamGroupID;
                            TempBeam.HasBeamDefs = Beams[i2].HasBeamDefs;
                            TempBeam.Node1GlobalID = SelectedNodes[i];
                            TempBeam.Node2GlobalID = SelectedNodes2[i3];
                            TempBeam.Node1Name = Nodes[TempBeam.Node1GlobalID].NodeName;
                            TempBeam.Node2Name = Nodes[TempBeam.Node2GlobalID].NodeName;
                            TempBeam.Properties.clear();   //new beams between the copies
                            TempBeam.RoRBlock = -1;
                            TempBeam.RoRDetacher = 0;
                            TempBeam.draw = 1;
                            TempBeams.append(TempBeam);

                            TempBeam.BeamDefsID = Beams[i2].BeamDefsID;
                            TempBeam.BeamGroupID = Beams[i2].BeamGroupID;
                            TempBeam.HasBeamDefs = Beams[i2].HasBeamDefs;
                            TempBeam.Node1GlobalID = SelectedNodes[i3];
                            TempBeam.Node2GlobalID = SelectedNodes2[i];
                            TempBeam.Node1Name = Nodes[TempBeam.Node1GlobalID].NodeName;
                            TempBeam.Node2Name = Nodes[TempBeam.Node2GlobalID].NodeName;
                            TempBeam.Properties.clear();   //new beams between the copies
                            TempBeam.RoRBlock = -1;
                            TempBeam.RoRDetacher = 0;
                            TempBeam.draw = 1;
                            TempBeams.append(TempBeam);
                        }
                    }
                }

            }
        }

        for(int i=0; i<TempBeams.size(); i++)
        {
            TempBeam = TempBeams[i];
            AddBeamT(1);
        }
        TempBeamsL.append(TempBeams);
    }

}

/* Open saved vehicle project */
void NodeBeam::OpenProject(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly | QFile::Text)) {
//        QMessageBox::warning(this, tr("Application"),
//                             tr("Cannot read file %1:\n%2.")
//                             .arg(fileName)
//                             .arg(file.errorString()));
//        return;
    }

    //file.open(QFile::ReadOnly);

    QXmlStreamReader StreamReader(&file);

    while (!StreamReader.atEnd() && !StreamReader.hasError())
    {

        QXmlStreamReader::TokenType token = StreamReader.readNext();

        if(token == QXmlStreamReader::StartDocument) {
            continue;
        }

        /* If token is StartElement, we'll see if we can read it.*/
        if(token == QXmlStreamReader::StartElement) {

            if(StreamReader.name() == QLatin1String("nodes")) {
                //Nodes.append(XML_nodes(StreamReader));
                qDebug()<< "nodes section found";

            }
            else if(StreamReader.name() == QLatin1String("node")) {
                qDebug() << "node found";
                while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                           StreamReader.name() == QLatin1String("node"))) {
                       if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                       {
                           if(StreamReader.name() == QLatin1String("NodeID")) {
                               TempNode.GlobalID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("name")) {
                               TempNode.NodeName = StreamReader.readElementText();
                           }
                           if(StreamReader.name() == QLatin1String("locx")) {
                               TempNode.locX = StreamReader.readElementText().toFloat();
                           }
                           if(StreamReader.name() == QLatin1String("locy")) {
                               TempNode.locY = StreamReader.readElementText().toFloat();
                           }
                           if(StreamReader.name() == QLatin1String("locz")) {
                               TempNode.locZ = StreamReader.readElementText().toFloat();
                           }
                           if(StreamReader.name() == QLatin1String("group")) {
                               TempNode.GroupID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("properties")) {
                               TempNode.Properties = StreamReader.readElementText();
                           }
                           if(StreamReader.name() == QLatin1String("ror")) {
                               TempNode.RoRNodeType = StreamReader.readElementText().toInt();
                           }
                       }
                       /* ...and next... */
                       StreamReader.readNext();
                }
                TempNode.green = green;
                green++;

                TempNode.blue = blue;
                blue++;

                Nodes.append(TempNode);
                qDebug()<< Nodes.size();
            }
            else if(StreamReader.name() == QLatin1String("beams")) {
                qDebug() << "beams found";
            }
            else if(StreamReader.name() == QLatin1String("beam")) {
                qDebug() << "beam found";
                while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                           StreamReader.name() == QLatin1String("beam"))) {
                       if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                       {
                           if(StreamReader.name() == QLatin1String("beamdefsID")) {
                               TempBeam.BeamDefsID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("beamgroup")) {
                               TempBeam.BeamGroupID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("hasbeamdefs")) {
                               TempBeam.HasBeamDefs = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("N1ID")) {
                               TempBeam.Node1GlobalID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("N1N")) {
                               TempBeam.Node1Name = StreamReader.readElementText();
                           }
                           if(StreamReader.name() == QLatin1String("N2ID")) {
                               TempBeam.Node2GlobalID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("N2N")) {
                               TempBeam.Node2Name = StreamReader.readElementText();
                           }
                           if(StreamReader.name() == QLatin1String("properties")) {
                               TempBeam.Properties = StreamReader.readElementText();
                           }
                       }
                       /* ...and next... */
                       StreamReader.readNext();
                }
                Beams.append(TempBeam);
                qDebug()<< Beams.size();
            }
            else if(StreamReader.name() == QLatin1String("node_group")) {
                qDebug() << "node group found";
                while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                           StreamReader.name() == QLatin1String("node_group"))) {
                       if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                       {
                           if(StreamReader.name() == QLatin1String("draw")) {
                               TempNodeGroup.draw = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("NodeAmount")) {
                               TempNodeGroup.NodeAmount = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("GroupID")) {
                               TempNodeGroup.NodeGroupID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("GroupName")) {
                               TempNodeGroup.NodeGroupName = StreamReader.readElementText();
                           }
                       }
                       /* ...and next... */
                       StreamReader.readNext();
                }
                NodeGroups.append(TempNodeGroup);
                qDebug()<< NodeGroups.size();
            }
            else if(StreamReader.name() == QLatin1String("beam_group")) {
                qDebug() << "beam group found";
                while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                           StreamReader.name() == QLatin1String("beam_group"))) {
                       if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                       {
                           if(StreamReader.name() == QLatin1String("BeamAmount")) {
                               TempBeamGroup.BeamAmount = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("BeamGroupID")) {
                               TempBeamGroup.BeamGroupID = StreamReader.readElementText().toInt();
                           }
                           if(StreamReader.name() == QLatin1String("GroupName")) {
                               TempBeamGroup.BeamGroupName = StreamReader.readElementText();
                           }
                           if(StreamReader.name() == QLatin1String("draw")) {
                               TempBeamGroup.draw = StreamReader.readElementText().toInt();
                           }
                       }
                       /* ...and next... */
                       StreamReader.readNext();
                }
                BeamGroups.append(TempBeamGroup);
                qDebug()<< BeamGroups.size();
            }
            else if(StreamReader.name() == QLatin1String("beam_arguments")) {
                qDebug() << "beam arguments found";
                TempBeamDefaults.KeyValuePairs.clear();
                while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                           StreamReader.name() == QLatin1String("beam_arguments"))) {
                       if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                       {
                           if(StreamReader.name() == QLatin1String("ID")) {
                               TempBeamDefaults.ID_BeamDefs = StreamReader.readElementText().toInt();
                               qDebug() << "ID is " <<TempBeamDefaults.ID_BeamDefs;
                           }
                           if(StreamReader.name() == QLatin1String("name")) {
                               TempBeamDefaults.Name = StreamReader.readElementText();
                               qDebug() << "name is " << TempBeamDefaults.Name;
                           }
                           if(StreamReader.name() == QLatin1String("red")) {
                               if(TempBeamDefaults.RGB_Color.size()<3) TempBeamDefaults.RGB_Color.resize(3);
                               TempBeamDefaults.RGB_Color[0] = StreamReader.readElementText().toInt();
                               qDebug() << "red: " << TempBeamDefaults.RGB_Color[0];
                           }
                           if(StreamReader.name() == QLatin1String("green")) {
                               if(TempBeamDefaults.RGB_Color.size()<3) TempBeamDefaults.RGB_Color.resize(3);
                               TempBeamDefaults.RGB_Color[1] = StreamReader.readElementText().toInt();
                               qDebug() << "green " << TempBeamDefaults.RGB_Color[1];
                           }
                           if(StreamReader.name() == QLatin1String("blue")) {
                               if(TempBeamDefaults.RGB_Color.size()<3) TempBeamDefaults.RGB_Color.resize(3);
                               TempBeamDefaults.RGB_Color[2] = StreamReader.readElementText().toInt();
                               qDebug() << "blue " << TempBeamDefaults.RGB_Color[2];
                           }
                           if(StreamReader.name() == QLatin1String("argument")) {
                               int size = TempBeamDefaults.KeyValuePairs.size();
                               TempBeamDefaults.KeyValuePairs.resize(size+1);

                               while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                                          StreamReader.name() == QLatin1String("argument"))) {
                                      if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                                      {
                                          if(StreamReader.name() == QLatin1String("name")) {
                                              TempBeamDefaults.KeyValuePairs[size].name = StreamReader.readElementText();
                                          }
                                          if(StreamReader.name() == QLatin1String("value")) {
                                              TempBeamDefaults.KeyValuePairs[size].value = StreamReader.readElementText();
                                          }
                                      }
                                      /* ...and next... */
                                      StreamReader.readNext();
                               }
                           }
                       }
                       /* ...and next... */
                       StreamReader.readNext();
                }
                BeamDefaults.append(TempBeamDefaults);
            }
            else if(StreamReader.name() == QLatin1String("hubwheels")) {
                            qDebug() << "hubwheels found";
                            while(!(StreamReader.tokenType() == QXmlStreamReader::EndElement &&
                                       StreamReader.name() == QLatin1String("hubwheels"))) {
                                   if(StreamReader.tokenType() == QXmlStreamReader::StartElement)
                                   {
                                       if(StreamReader.name() == QLatin1String("N1ide")) {
                                           TempHubwheel.node1id = StreamReader.readElementText().toInt();
                                       }
                                       else if(StreamReader.name() == QLatin1String("N2ide")) {
                                           TempHubwheel.node2id = StreamReader.readElementText().toInt();
                                       }
                                       else if(StreamReader.name() == QLatin1String("NAide")) {
                                           TempHubwheel.nodeArmid = StreamReader.readElementText().toInt();
                                       }
                                       else if(StreamReader.name() == QLatin1String("NSide")) {
                                           TempHubwheel.nodeSid = StreamReader.readElementText().toInt();
                                       }
                                       else if(StreamReader.name() == QLatin1String("N1Name")) {
                                           TempHubwheel.node1 = StreamReader.readElementText();
                                       }
                                       else if(StreamReader.name() == QLatin1String("N2Name")) {
                                           TempHubwheel.node2 = StreamReader.readElementText();
                                       }
                                       else if(StreamReader.name() == QLatin1String("NAName")) {
                                           TempHubwheel.nodeArm = StreamReader.readElementText();
                                       }
                                       else if(StreamReader.name() == QLatin1String("NSName")) {
                                           TempHubwheel.nodeS = StreamReader.readElementText();
                                       }
                                       else if(StreamReader.name() == QLatin1String("HWName")) {
                                           TempHubwheel.name = StreamReader.readElementText();
                                       }
                                       else if(StreamReader.name() == QLatin1String("HWgroup")) {
                                           TempHubwheel.group = StreamReader.readElementText();
                                       }
                                   }
                                   /* ...and next... */
                                   StreamReader.readNext();
                            }
                            AddHubWheel();
                        }
            else if(StreamReader.name() == QLatin1String("activenode"))
            {
                ActiveNode = StreamReader.readElementText().toInt();
            }
            else if(StreamReader.name() == QLatin1String("activebeam"))
            {
                ActiveBeam = StreamReader.readElementText().toInt();
            }
            else if(StreamReader.name() == QLatin1String("VehicleName"))
            {
                VehicleName = StreamReader.readElementText();
            }
            else if(StreamReader.name() == QLatin1String("VehicleInGameName"))
            {
                VehicleInGameName = StreamReader.readElementText();
            }

        }
        // do processing
    }
    if (StreamReader.hasError())
    {
        qDebug() << "error";
        qDebug() << StreamReader.errorString();
            // do error handling
    }

    file.close();

}

int NodeBeam::MoveToGroup(int NodeGlobalID, int GroupID)
{
    int nodeindex;
    if(GroupID < Nodes[NodeGlobalID].GroupID)
    {
        TempNode.blue = Nodes[NodeGlobalID].blue;
        TempNode.green = Nodes[NodeGlobalID].green;
        TempNode.GlobalID = Nodes[NodeGlobalID].GlobalID;
        TempNode.GroupID = Nodes[NodeGlobalID].GroupID;
        TempNode.locX = Nodes[NodeGlobalID].locX;
        TempNode.locY = Nodes[NodeGlobalID].locY;
        TempNode.locZ = Nodes[NodeGlobalID].locZ;
        TempNode.NodeName = Nodes[NodeGlobalID].NodeName;
        TempNode.Properties = Nodes[NodeGlobalID].Properties;
        TempNode.RoRNodeType = Nodes[NodeGlobalID].RoRNodeType;
        qDebug()<< TempNode.NodeName;

        Nodes.remove(NodeGlobalID);

        NodeGroups[TempNode.GroupID].NodeAmount = NodeGroups[TempNode.GroupID].NodeAmount - 1;
        NodeGroups[GroupID].NodeAmount++;

        nodeindex = 0;
        for(int i=0; i<(GroupID+1); i++)
        {
            nodeindex = nodeindex + NodeGroups[i].NodeAmount;
        }
        TempNode.GlobalID = nodeindex-1;
        TempNode.GroupID = GroupID;
        for(int i=(nodeindex-1);i<NodeGlobalID;i++)
        {
            Nodes[i].GlobalID++;
        }

        for(int i=0;i<Beams.size();i++)
        {
            if(Beams[i].Node1GlobalID<NodeGlobalID)
            {
                if(Beams[i].Node1GlobalID>= nodeindex-1)
                {
                    Beams[i].Node1GlobalID++;
                }
            }
            else if(Beams[i].Node1GlobalID==NodeGlobalID)
            {
                Beams[i].Node1GlobalID=nodeindex-1;
            }
            if(Beams[i].Node2GlobalID<NodeGlobalID)
            {
                if(Beams[i].Node2GlobalID>= nodeindex-1)
                {
                    Beams[i].Node2GlobalID++;
                }
            }
            else if(Beams[i].Node2GlobalID==NodeGlobalID)
            {
                Beams[i].Node2GlobalID=nodeindex-1;
            }
        }
        Nodes.insert((nodeindex-1),TempNode);


    }
    else if(GroupID == Nodes[NodeGlobalID].GroupID);
    else
    {
        TempNode.blue = Nodes[NodeGlobalID].blue;
        TempNode.green = Nodes[NodeGlobalID].green;
        TempNode.GlobalID = Nodes[NodeGlobalID].GlobalID;
        TempNode.GroupID = Nodes[NodeGlobalID].GroupID;
        TempNode.locX = Nodes[NodeGlobalID].locX;
        TempNode.locY = Nodes[NodeGlobalID].locY;
        TempNode.locZ = Nodes[NodeGlobalID].locZ;
        TempNode.NodeName = Nodes[NodeGlobalID].NodeName;
        TempNode.Properties = Nodes[NodeGlobalID].Properties;
        TempNode.RoRNodeType = Nodes[NodeGlobalID].RoRNodeType;

        Nodes.remove(NodeGlobalID);

        NodeGroups[TempNode.GroupID].NodeAmount = NodeGroups[TempNode.GroupID].NodeAmount - 1;
        NodeGroups[GroupID].NodeAmount++;

        nodeindex = 0;
        for(int i=0; i<(GroupID+1); i++)
        {
            nodeindex = nodeindex + NodeGroups[i].NodeAmount;
        }
        qDebug()<< "nodeindex " << nodeindex;

        TempNode.GroupID = GroupID;
        for(int i=NodeGlobalID;i<(nodeindex-1);i++)
        {
            Nodes[i].GlobalID--;
            qDebug() << "Node global id to " << Nodes[i].GlobalID;
        }
        TempNode.GlobalID = nodeindex-1;
        Nodes.insert((nodeindex-1),TempNode);

        for(int i=0;i<Beams.size();i++)
        {
            if(Beams[i].Node1GlobalID>NodeGlobalID)
            {
                if(Beams[i].Node1GlobalID<= nodeindex-1)
                {
                    Beams[i].Node1GlobalID--;
                }
            }
            else if(Beams[i].Node1GlobalID==NodeGlobalID)
            {
                Beams[i].Node1GlobalID=nodeindex-1;
            }
            if(Beams[i].Node2GlobalID>NodeGlobalID)
            {
                if(Beams[i].Node2GlobalID<= nodeindex-1)
                {
                    Beams[i].Node2GlobalID--;
                }
            }
            else if(Beams[i].Node2GlobalID==NodeGlobalID)
            {
                Beams[i].Node2GlobalID=nodeindex-1;
            }
        }

    }

    return nodeindex-1;
}

/* Move beams to group */
void NodeBeam::MoveToGroupBeam()
{

}

/* Save current vehicle project */
void NodeBeam::SaveAs(const QString &fileName)
{
    /* Try and open a file for output */
    QString suffixi = fileName.right(9);
    QString FileName1 = fileName;
    if(QString::compare(suffixi,".beamproj",Qt::CaseInsensitive) != 0) FileName1.append(".beamproj");

    QFile outputFile(FileName1);
    outputFile.open(QFile::WriteOnly);

    QXmlStreamWriter StreamWriter(&outputFile);
    StreamWriter.setAutoFormattingIndent(3);
    StreamWriter.setAutoFormatting(true);

    StreamWriter.writeStartDocument();

    StreamWriter.writeStartElement("BeamNG-Editor");

    if(Nodes.size()>0)
    {
        StreamWriter.writeStartElement("nodes");
        for(int i=0; i<Nodes.size(); i++)
        {
            StreamWriter.writeStartElement("node");
            StreamWriter.writeTextElement("NodeID",QString::number(Nodes[i].GlobalID));
            StreamWriter.writeTextElement("name",Nodes[i].NodeName);
            StreamWriter.writeTextElement("locx",QString::number(Nodes[i].locX));
            StreamWriter.writeTextElement("locy",QString::number(Nodes[i].locY));
            StreamWriter.writeTextElement("locz",QString::number(Nodes[i].locZ));
            StreamWriter.writeTextElement("group",QString::number(Nodes[i].GroupID));
            StreamWriter.writeTextElement("properties",Nodes[i].Properties);
            StreamWriter.writeTextElement("ror",QString::number(Nodes[i].RoRNodeType));
            StreamWriter.writeEndElement();
        }
        StreamWriter.writeEndElement();

        StreamWriter.writeStartElement("node_groups");

        for(int i=0; i<NodeGroups.size(); i++)
        {
            StreamWriter.writeStartElement("node_group");
            StreamWriter.writeTextElement("draw",QString::number(NodeGroups[i].draw));
            StreamWriter.writeTextElement("NodeAmount",QString::number(NodeGroups[i].NodeAmount));
            StreamWriter.writeTextElement("GroupID",QString::number(NodeGroups[i].NodeGroupID));
            StreamWriter.writeTextElement("GroupName",NodeGroups[i].NodeGroupName);
            StreamWriter.writeEndElement();
        }

        StreamWriter.writeEndElement();

    }
    if(Beams.size()>0)
    {
        StreamWriter.writeStartElement("beams");
        for(int i=0; i<Beams.size(); i++)
        {
            StreamWriter.writeStartElement("beam");
            StreamWriter.writeTextElement("beamdefsID",QString::number(Beams[i].BeamDefsID));
            StreamWriter.writeTextElement("beamgroup",QString::number(Beams[i].BeamGroupID));
            StreamWriter.writeTextElement("hasbeamdefs",QString::number(Beams[i].HasBeamDefs));
            StreamWriter.writeTextElement("N1ID",QString::number(Beams[i].Node1GlobalID));
            StreamWriter.writeTextElement("N1N",Beams[i].Node1Name);
            StreamWriter.writeTextElement("N2ID",QString::number(Beams[i].Node2GlobalID));
            StreamWriter.writeTextElement("N2N",Beams[i].Node2Name);
            StreamWriter.writeTextElement("properties",Beams[i].Properties);
            StreamWriter.writeEndElement();
        }
        StreamWriter.writeEndElement();

        StreamWriter.writeStartElement("beam_groups");

        for(int i=0; i<BeamGroups.size(); i++)
        {
            StreamWriter.writeStartElement("beam_group");
            StreamWriter.writeTextElement("BeamAmount", QString::number(BeamGroups[i].BeamAmount));
            StreamWriter.writeTextElement("BeamGroupID", QString::number(BeamGroups[i].BeamGroupID));
            StreamWriter.writeTextElement("GroupName",BeamGroups[i].BeamGroupName);
            StreamWriter.writeTextElement("draw", QString::number(BeamGroups[i].draw));
            StreamWriter.writeEndElement();
        }

        StreamWriter.writeEndElement();

    }

    for(int i=0; i<BeamDefaults.size(); i++)
    {
        StreamWriter.writeStartElement("beam_arguments");
        StreamWriter.writeTextElement("ID",QString::number(BeamDefaults[i].ID_BeamDefs));
        StreamWriter.writeTextElement("name",BeamDefaults[i].Name);
        StreamWriter.writeTextElement("red",QString::number(BeamDefaults[i].RGB_Color[0]));
        StreamWriter.writeTextElement("green",QString::number(BeamDefaults[i].RGB_Color[1]));
        StreamWriter.writeTextElement("blue",QString::number(BeamDefaults[i].RGB_Color[2]));
        for(int i2=0; i2<BeamDefaults[i].KeyValuePairs.size();i2++)
        {
            StreamWriter.writeStartElement("argument");
            StreamWriter.writeTextElement("name",BeamDefaults[i].KeyValuePairs[i2].name);
            StreamWriter.writeTextElement("value",BeamDefaults[i].KeyValuePairs[i2].value);
            StreamWriter.writeEndElement();
        }
        StreamWriter.writeEndElement();

    }

    for(int i=0; i<Hubwheels.size(); i++)
    {
    StreamWriter.writeStartElement("hubwheels");
    StreamWriter.writeTextElement("N1ide",QString::number(Hubwheels[i].node1id));
    StreamWriter.writeTextElement("N2ide",QString::number(Hubwheels[i].node2id));
    StreamWriter.writeTextElement("NAide",QString::number(Hubwheels[i].nodeArmid));
    StreamWriter.writeTextElement("NSide",QString::number(Hubwheels[i].nodeSid));
    StreamWriter.writeTextElement("N1Name",Hubwheels[i].node1);
    StreamWriter.writeTextElement("N2Name",Hubwheels[i].node2);
    StreamWriter.writeTextElement("NAName",Hubwheels[i].nodeArm);
    StreamWriter.writeTextElement("NSName",Hubwheels[i].nodeS);
    StreamWriter.writeTextElement("HWName",Hubwheels[i].name);
    StreamWriter.writeTextElement("HWgroup",Hubwheels[i].group);
    StreamWriter.writeEndElement();
    }

    StreamWriter.writeTextElement("activenode", QString::number(ActiveNode));
    StreamWriter.writeTextElement("activebeam", QString::number(ActiveBeam));
    StreamWriter.writeTextElement("VehicleName", VehicleName);
    StreamWriter.writeTextElement("VehicleInGameName", VehicleInGameName);

    StreamWriter.writeEndElement();
    StreamWriter.writeEndDocument();

    outputFile.close();


}

/* Select nodes by their location */
//Selects all nodes inside the box that is between point 0 and 1
void NodeBeam::SelectNodesLoc(float x0, float y0, float z0, float x1, float y1, float z1)
{
    SelectedNodes.clear();
    for(int i=0; i<Nodes.size(); i++)
    {
        if((Nodes[i].locX>= x0) && (Nodes[i].locX<= x1))
        {
            if((Nodes[i].locY>= y0) && (Nodes[i].locY<= y1))
            {
                if((Nodes[i].locZ>= z0) && (Nodes[i].locZ<= z1))
                {
                    SelectedNodes.append(Nodes[i].GlobalID);
                }
            }
        }
    }
    qDebug()<< SelectedNodes;

}

/* Select nodes with 3D rectangle selection tool
 Check which nodes are inside the volume/pyramid that is limited by 4 planes
*/
void NodeBeam::SelectNodes3D(QVector4D RectSel_1V, QVector4D RectSel_2V,
                             QVector4D RectSel_3V, QVector4D RectSel_4V,
                             QVector4D CameraLocation, bool AddToSelection)
{
    if(!AddToSelection) SelectedNodes.clear();

    /* Calculate normals for each plane */
    QVector3D vec1 = RectSel_1V.toVector3D();
    QVector3D vec2 = RectSel_2V.toVector3D();
    QVector3D vec3 = RectSel_3V.toVector3D();
    QVector3D vec4 = RectSel_4V.toVector3D();

    QVector3D normal_1 = QVector3D::crossProduct(vec1,vec2);
    QVector3D normal_2 = QVector3D::crossProduct(vec3,vec1);
    QVector3D normal_3 = QVector3D::crossProduct(vec4,vec3);
    QVector3D normal_4 = QVector3D::crossProduct(vec2,vec4);
    //qDebug() << normal_1 << normal_2 << normal_3 << normal_4;

    /* Transform each node coordinate to camera coordinate, and calculate
        the dot product. If dot product with all planes is the same,
        node is inside the selection.
    */
    for(int i=0; i<Nodes.size(); i++)
    {
        QVector3D NodeToCheck;
        NodeToCheck.setX(Nodes.at(i).locX-CameraLocation.x());
        NodeToCheck.setY(Nodes.at(i).locY-CameraLocation.y());
        NodeToCheck.setZ(Nodes.at(i).locZ-CameraLocation.z());

        float DotProduct1 = QVector3D::dotProduct(normal_1,NodeToCheck);
        float DotProduct2 = QVector3D::dotProduct(normal_2,NodeToCheck);
        float DotProduct3 = QVector3D::dotProduct(normal_3,NodeToCheck);
        float DotProduct4 = QVector3D::dotProduct(normal_4,NodeToCheck);

        if(DotProduct1 < 0)
        {
            if(DotProduct2 < 0)
            {
                if(DotProduct3 < 0)
                {
                    if(DotProduct4 < 0)
                    {
                        bool selected = 0;
                        for(int i2=0; i2<SelectedNodes.size(); i2++)
                        {
                            if(SelectedNodes.at(i2) == Nodes.at(i).GlobalID)
                            {
                                selected = 1;
                                break;
                            }
                        }
                        if(!selected) SelectedNodes.append(Nodes.at(i).GlobalID);
                    }
                }
            }
        }
        else if(DotProduct1 > 0)
        {
            if(DotProduct2 > 0)
            {
                if(DotProduct3 > 0)
                {
                    if(DotProduct4 > 0)
                    {
                        bool selected = 0;
                        for(int i2=0; i2<SelectedNodes.size(); i2++)
                        {
                            if(SelectedNodes.at(i2) == Nodes.at(i).GlobalID)
                            {
                                selected = 1;
                                break;
                            }
                        }
                        if(!selected) SelectedNodes.append(Nodes.at(i).GlobalID);
                    }
                }
            }
        }
    }
}

/*
void NodeBeam::ReadJBeamTree(QString fileName)
{
    //JBeam jbeamtree("test3.jbeam");
    JBeam jbeamtree(fileName);
    jbeamtree.CurrPosReset();
    jbeamtree.GoToNext();
    bool ok=1;

    //Loop trough every slot in the tree
    while(ok)
    {
        ok = jbeamtree.GoToNextSlot();

        // Finding content from the slot
        qDebug()<< "  ";
        qDebug() << "Slot is"<< jbeamtree.CurrentPos->key;

        jbeamtree.SetStopPointHere();
        while(jbeamtree.GoToNextUntilStop()!=4)
        {
            if(jbeamtree.CurrentPos->key == "nodes")
            {
                qDebug()<<"NODES FOUND!!!";
                jbeamtree.SetStopPointHere_List();
                while(jbeamtree.GoToNextUntilStop_List()!=4)
                {
                    if(jbeamtree.CurrentPos->contenttype==jbeamtree.LIST_CONTAINER)
                    {
                        jbeamtree.SetStopPointHere();
                        int indexi=0;
                        bool notfail = 0;
                        while(jbeamtree.GoToNextUntilStop()!=4)
                        {
                            if(indexi==0) TempNode.NodeName = jbeamtree.CurrentPos->value;
                            else if(indexi==1) TempNode.locX = jbeamtree.CurrentPos->value.toFloat(&notfail);
                            else if(indexi==2) TempNode.locY = jbeamtree.CurrentPos->value.toFloat(&notfail);
                            else if(indexi==3) TempNode.locZ = jbeamtree.CurrentPos->value.toFloat(&notfail);
                            else if(indexi>3) qDebug()<< "argument is " << jbeamtree.CurrentPos->key << " : "<< jbeamtree.CurrentPos->value;
                            indexi++;
                        }
                        if(notfail==1) AddNode();
                    }
                    else
                    {
                        qDebug()<< "argument is " << jbeamtree.CurrentPos->key << " : "<< jbeamtree.CurrentPos->value;
                    }
                }

            }
            else if(jbeamtree.CurrentPos->key == "beams")
            {
                qDebug()<<"BEAMS FOUND!!!";
                NewBeamArguments();
                bool Arguments=1;
                jbeamtree.SetStopPointHere_List();
                while(jbeamtree.GoToNextUntilStop_List()!=4)
                {
                    if(jbeamtree.CurrentPos->contenttype==jbeamtree.LIST_CONTAINER)
                    {
                        jbeamtree.SetStopPointHere();
                        int indexi=0;
                        while(jbeamtree.GoToNextUntilStop()!=4)
                        {
                            if(indexi==0)
                            {
                                TempBeam.Node1Name = jbeamtree.CurrentPos->value;
                                TempBeam.Node1GlobalID = FindBeamNodeByName(jbeamtree.CurrentPos->value);
                            }
                            else if(indexi==1)
                            {
                                TempBeam.Node2Name = jbeamtree.CurrentPos->value;
                                TempBeam.Node2GlobalID = FindBeamNodeByName(jbeamtree.CurrentPos->value);
                            }
                            else if(indexi>3) qDebug()<< "argument is " << jbeamtree.CurrentPos->key << " : "<< jbeamtree.CurrentPos->value;
                            indexi++;
                        }
                        if(!((TempBeam.Node1GlobalID == 99999) && (TempBeam.Node2GlobalID == 99999)))
                        {
                            TempBeam.BeamDefsID = BeamDefaults[BeamDefaults.size()-1].ID_BeamDefs;
                            TempBeam.HasBeamDefs=1;
                            AddBeamT();
                            Arguments=1;
                        }
                    }
                    else
                    {
                        if(Arguments == 1)
                        {
                            NewBeamArgumentsFromPrevious();
                            Arguments=0;
                        }
                        qDebug()<< "argument is " << jbeamtree.CurrentPos->key << " : "<< jbeamtree.CurrentPos->value;
                        ModifyBeamArgument(jbeamtree.CurrentPos->key, jbeamtree.CurrentPos->value, BeamDefaults.size()-1);
                    }
                }
            }

        }
    }

}
*/

/* Write in specified SLOT in JBeamTree */
/*
void NodeBeam::WriteInJBeamTree(QString slotname)
{
    //First loading the editable jbeam
    JBeam jbeamtree("test3.jbeam");
    jbeamtree.CurrPosReset();
    jbeamtree.GoToNext();
    bool ok=1;

    //Find the correct slot
    while(ok)
    {
        ok = jbeamtree.GoToNextSlot();

        // Finding content from the slot
        qDebug()<< "  ";
        qDebug() << "Slot is"<< jbeamtree.CurrentPos->key;

        if(jbeamtree.CurrentPos->key == slotname)
        {
            qDebug() << "this is the slot;";
            jbeamtree.SetStopPointHere();
            while(jbeamtree.GoToNextUntilStop()!=4)
            {
                if(jbeamtree.CurrentPos->key == "nodes")
                {

                }
            }
        }


    }
    jbeamtree.WriteFile("testi.jbeam");
}*/

/* When node name is known, but node global id is not known, this function finds it */
int NodeBeam::FindNodeByName(QString * nodename)
{
    int result = -1;
    for(int i=Nodes.size()-1; i>=0; i--)
    {
        if(Nodes.at(i).NodeName == *nodename) return i;
    }
    return result;
}

int NodeBeam::FindBeamNodeByName(QString nodename)
{
    int nodenumber = FindNodeByName(&nodename);
    if(nodenumber == -1) nodenumber = 99999;
    return nodenumber;
}

void NodeBeam::NewBeamArguments()
{
    QString name = "properties_";
    name.append(QString::number(BeamDefaults.size()));
    BeamDefaults.resize(BeamDefaults.size()+1);
    BeamDefaults[BeamDefaults.size()-1].ID_BeamDefs = BeamDefaults.size()-1;
    BeamDefaults[BeamDefaults.size()-1].Name = name;
    BeamDefaults[BeamDefaults.size()-1].RGB_Color.resize(3);
    BeamDefaults[BeamDefaults.size()-1].RGB_Color[0] = BeamDefaults.size()*5;
    BeamDefaults[BeamDefaults.size()-1].RGB_Color[1] = BeamDefaults.size()*5;
    BeamDefaults[BeamDefaults.size()-1].RGB_Color[2] = BeamDefaults.size()*5;
}

void NodeBeam::NewBeamArgumentsFromPrevious()
{
    KeyValue Argument;
    NewBeamArguments();
    if(BeamDefaults.size()>1)
    {
        int PreviousSet = BeamDefaults.size()-2;
        for(int i=0; i<BeamDefaults[PreviousSet].KeyValuePairs.size();i++)
        {
            qDebug()<<i;
            Argument.name = BeamDefaults[PreviousSet].KeyValuePairs[i].name;
            Argument.value = BeamDefaults[PreviousSet].KeyValuePairs[i].value;
            BeamDefaults[BeamDefaults.size()-1].KeyValuePairs.append(Argument);
            if(i>200) break;
        }
    }
}

void NodeBeam::AddBeamArgument(QString key, QString value)
{
    KeyValue Argument;
    Argument.name = key;
    Argument.value = value;

    if(!(BeamDefaults.size()>0)) NewBeamArguments();

    BeamDefaults[BeamDefaults.size()-1].KeyValuePairs.append(Argument);
}

void NodeBeam::ModifyBeamArgument(QString key, QString value, int BeamdefsSet)
{
    bool modified = 0;
    for(int i=0; i<BeamDefaults[BeamdefsSet].KeyValuePairs.size();i++)
    {
        if(BeamDefaults[BeamdefsSet].KeyValuePairs[i].name == key)
        {
            BeamDefaults[BeamdefsSet].KeyValuePairs[i].value = value;
            modified=1;
        }
    }
    if(modified == 0)
    {
        KeyValue Argument;
        Argument.name = key;
        Argument.value = value;

        if(!(BeamDefaults.size()>0)) NewBeamArguments();

        BeamDefaults[BeamDefaults.size()-1].KeyValuePairs.append(Argument);
    }
}

/* The only place that makes node names. In a RoR file they are named nodes
   (nodes2): a prefix RoR could not read ("1" of the node 12) becomes "n". */
QString NodeBeam::NewNodeName(QString prefix)
{
    if(!RoRExtra.Info.SourceText.isEmpty() && !RoRSyntax::NodeNameProblem(prefix + "0").isEmpty()) { prefix = "n"; }
    int prefixnumber = CheckPrefixExistance(prefix);
    if(prefixnumber < 0)
    {
        NewNodeNamePrefix(prefix);
        prefixnumber = NodeNamePrefixes.size()-1;
    }
    QString name;
    do
    {
        name = NodeNamePrefixes[prefixnumber] + QString::number(NodeNameCalculators[prefixnumber]);
        NodeNameCalculators[prefixnumber]++;
    }
    while(CheckDoubles(name) || RoRExtra.Info.NodeOrder.contains(name));   //not the name of a deleted node either
    return name;
}

/* Options of the nodes in the file, by name ("l, 50") */
QHash<QString, QString> NodeBeam::RoRFileNodeOptions() const
{
    QHash<QString, QString> options;
    const QStringList lines = RoRWorkLines();
    const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
    for(int i=0; i<lines.size(); i++)
    {
        if(!info.at(i).data || (info.at(i).block != "nodes" && info.at(i).block != "nodes2")) { continue; }
        const QStringList a = RoRSyntax::Args(lines.at(i));
        if(a.size() >= 4) { options.insert(a.at(0), a.mid(4).join(", ")); }
    }
    return options;
}

QString NodeBeam::RoRNodeOptions(const QString &name) const
{
    const auto it = RoRExtra.Info.NodeOptions.constFind(name);
    return it != RoRExtra.Info.NodeOptions.constEnd() ? it.value() : RoRFileNodeOptions().value(name);
}

bool NodeBeam::SetRoRNodeOptions(const QString &name, const QString &options, QString &why)
{
    why = RoRSyntax::NodeOptionsProblem(options);
    if(!why.isEmpty()) { return false; }
    const QStringList a = RoRSyntax::Args(options);
    if(a.join(", ") == RoRNodeOptions(name)) { return true; }
    RoRInfo &info = RoRExtra.Info;
    info.NodeOptions.insert(name, a.join(", "));
    //for the checks and the center of gravity
    info.LoadNodes.removeAll(name);
    info.NodeLoadWeight.remove(name);
    if(a.value(0).contains('l') || info.DefaultLoadWeight >= 0.0f) { info.LoadNodes.append(name); }
    if(a.value(0).contains('l') && a.size() > 1) { info.NodeLoadWeight.insert(name, a.at(1).toFloat()); }
    else if(info.DefaultLoadWeight >= 0.0f) { info.NodeLoadWeight.insert(name, info.DefaultLoadWeight); }
    return true;
}

/* New name for a node, everywhere it is used: beams, their options and all
   lines of the RoR file */
bool NodeBeam::RenameNode(int id, const QString &name, QString &why)
{
    why.clear();
    if(id < 0 || id >= Nodes.size()) { return false; }
    const QString old = Nodes.at(id).NodeName;
    if(name == old) { return true; }
    if(CheckDoubles(name)) { why = "there is already a node " + name; return false; }
    const bool ror = !RoRExtra.Info.SourceText.isEmpty();
    if(ror)
    {
        why = RoRSyntax::NodeNameProblem(name);
        if(why.isEmpty() && RoRExtra.Info.NodeOrder.contains(name)) { why = "the file has a (deleted) node " + name; }
        if(!why.isEmpty()) { return false; }
        QStringList lines = RoRWorkLines();
        const QVector<RoRSyntax::LineInfo> info = RoRSyntax::Classify(lines);
        for(int i=0; i<lines.size(); i++)
        {
            const RoRSyntax::LineInfo &l = info.at(i);
            if(l.data && l.block == "nodes" && RoRSyntax::Args(lines.at(i)).value(0) == old)
            {
                why = "a numbered node is its position in the file and has no name";
                return false;
            }
        }
        for(int i=0; i<lines.size(); i++)
        {
            const RoRSyntax::LineInfo &l = info.at(i);
            if(!l.data && l.kind != RoRSyntax::Directive) { continue; }
            RoRSyntax::Tokens t = RoRSyntax::Tokenize(lines.at(i));
            QVector<int> refs;
            if(l.kind == RoRSyntax::Directive) { refs = RoRSyntax::DirectiveNodeRefs(l.keyword, t.tok); }
            else if(l.block == "nodes2") { refs << 0; }
            else if(l.block == "axles")
            {
                //w1(n1 n2), w2(n3 n4)
                const QRegularExpression rx("(w[12]\\([^)]*?)(?<=[(\\s])" + QRegularExpression::escape(old) + "(?=[\\s)])");
                QString line = lines.at(i);
                lines[i] = line.replace(rx, "\\1" + name);
                continue;
            }
            else { refs = RoRSyntax::NodeRefs(l.block, t.tok); }
            bool changed = false;
            for(int k : refs) { if(k < t.tok.size() && t.tok.at(k) == old) { t.tok[k] = name; changed = true; } }
            if(changed) { lines[i] = t.Join(); }
        }
        SetRoRWorkLines(lines);
    }

    Nodes[id].NodeName = name;
    auto now = [&old, &name](const QString &n) -> QString { return n == old ? name : n; };
    for(Beam &b : Beams) { b.Node1Name = now(b.Node1Name); b.Node2Name = now(b.Node2Name); }
    if(!ror) { return true; }
    RoRInfo &e = RoRExtra.Info;
    QHash<QString, QVector<RoRBeamAttr>> attrs;
    for(auto it = e.BeamAttrs.constBegin(); it != e.BeamAttrs.constEnd(); ++it)
        attrs.insert(RoRBeamKey(now(it.key().section('\n', 0, 0)), now(it.key().section('\n', 1))), it.value());
    e.BeamAttrs = attrs;
    if(e.NodeOptions.contains(old)) { e.NodeOptions.insert(name, e.NodeOptions.take(old)); }
    if(e.NodeLoadWeight.contains(old)) { e.NodeLoadWeight.insert(name, e.NodeLoadWeight.take(old)); }
    for(QString &n : e.NodeOrder) { n = now(n); }
    for(QString &n : e.LoadNodes) { n = now(n); }
    ReparseRoRElements();
    return true;
}

/* What RoR would not read (or read differently) in the nodes and beams, as
   they would be saved now */
QVector<RoRIssue> NodeBeam::RoRStructureIssues() const
{
    QVector<RoRIssue> issues;
    auto add = [&issues](const QString &text, const QStringList &nodes)
    {
        RoRIssue i;
        i.Severity = 1;
        i.Category = "Values";
        i.Text = text;
        i.Nodes = nodes;
        issues.append(i);
    };
    const RoRInfo &info = RoRExtra.Info;
    if(info.WorkText.isEmpty()) { return issues; }
    const QHash<QString, QString> file = RoRFileNodeOptions();
    for(const Node &n : Nodes)
    {
        QString why = file.contains(n.NodeName) ? QString() : RoRSyntax::NodeNameProblem(n.NodeName);
        if(why.isEmpty()) { why = RoRSyntax::NodeOptionsProblem(info.NodeOptions.value(n.NodeName, file.value(n.NodeName))); }
        if(!why.isEmpty()) { add(QString("Node %1: %2").arg(n.NodeName, why), {n.NodeName}); }
    }
    const QVector<const RoRBeamAttr*> attrs = RoRAttrList();
    for(int i=0; i<attrs.size(); i++)
    {
        const QString why = attrs.at(i) ? RoRSyntax::BeamOptionsProblem(attrs.at(i)->Props) : QString();
        if(!why.isEmpty()) { add(QString("Beam %1, %2: %3").arg(Beams.at(i).Node1Name, Beams.at(i).Node2Name, why), {Beams.at(i).Node1Name, Beams.at(i).Node2Name}); }
    }
    for(int b=1; b<info.BeamDefaults.size(); b++)
    {
        const QStringList a = RoRSyntax::Args(info.BeamDefaults.at(b).Args);
        for(int k=0; k<a.size() && k<7 && !info.BeamDefaults.at(b).Deleted; k++)
        {
            bool ok = true;
            if(k != 5) { a.at(k).toDouble(&ok); }   //5: material
            if(!ok) { add(QString("set_beam_defaults %1: '%2' is not a number").arg(b).arg(a.at(k)), {}); }
        }
    }
    return issues;
}

void NodeBeam::NewNodeNamePrefix()
{
    QString prefix = "";
    prefix.append(char(DefaultPrefixCalculator+97));
    DefaultPrefixCalculator++;

    NodeNamePrefixes.resize(NodeNamePrefixes.size()+1);
    NodeNameCalculators.resize(NodeNameCalculators.size()+1);
    NodeNamePrefixes[NodeNamePrefixes.size()-1] = prefix;
    NodeNameCalculators[NodeNameCalculators.size()-1] = 0;
}

void NodeBeam::NewNodeNamePrefix(QString prefix)
{

    NodeNamePrefixes.resize(NodeNamePrefixes.size()+1);
    NodeNameCalculators.resize(NodeNameCalculators.size()+1);
    NodeNamePrefixes[NodeNamePrefixes.size()-1] = prefix;
    NodeNameCalculators[NodeNameCalculators.size()-1] = 0;

}

bool NodeBeam::CheckDoubles(QString NameSuggestion)
{
    bool used = 0;
    for(int i=0; i<Nodes.size();i++)
    {
        if(Nodes[i].NodeName == NameSuggestion) used = 1;
    }
    return used;
}

int NodeBeam::CheckPrefixExistance(QString prefix)
{
    int exists=-1;
    for(int i=0; i<NodeNamePrefixes.size();i++)
    {
        if(NodeNamePrefixes[i]==prefix) exists = i;
    }
    return exists;

}

/* HubWheels */
void NodeBeam::AddHubWheel()
{
    Hubwheels.resize(Hubwheels.size()+1);
    Hubwheels[Hubwheels.size()-1].name = NewNodeName("HubW");
    Hubwheels[Hubwheels.size()-1].group = Hubwheels[Hubwheels.size()-1].name;

    Hubwheels[Hubwheels.size()-1].node1id = TempHubwheel.node1id;
    Hubwheels[Hubwheels.size()-1].node1 = Nodes[TempHubwheel.node1id].NodeName;

    Hubwheels[Hubwheels.size()-1].node2id = TempHubwheel.node2id;
    Hubwheels[Hubwheels.size()-1].node2 = Nodes[TempHubwheel.node2id].NodeName;

    Hubwheels[Hubwheels.size()-1].nodeSid = TempHubwheel.nodeSid;
    Hubwheels[Hubwheels.size()-1].nodeS = Nodes[TempHubwheel.nodeSid].NodeName;

    Hubwheels[Hubwheels.size()-1].nodeArmid = TempHubwheel.nodeArmid;
    Hubwheels[Hubwheels.size()-1].nodeArm = Nodes[TempHubwheel.nodeArmid].NodeName;

    Hubwheels[Hubwheels.size()-1].wheelDir = 1;   
    Hubwheels[Hubwheels.size()-1].radius = 0.35f;
    Hubwheels[Hubwheels.size()-1].arguments = 0;
    qDebug() << "Added hubwheel";
    qDebug() << "node1" << Hubwheels[Hubwheels.size()-1].node1;
    qDebug() << "node2" <<  Hubwheels[Hubwheels.size()-1].node2;
    qDebug() << "nodeArm" <<  Hubwheels[Hubwheels.size()-1].nodeArm;
    qDebug() << "nodeS" <<  Hubwheels[Hubwheels.size()-1].nodeS;
    qDebug() << "wheelname" <<  Hubwheels[Hubwheels.size()-1].name;

}

//For openGL view, precalculated rotation of the wheel
void NodeBeam::CalcHubWheelRotation(int wheelid)
{
    //Calculate hubwheel rotation
    double pii = 2*qAsin(1);
    qDebug() << "pii is " << pii;

    int hnode1 = Hubwheels[wheelid].node1id;
    int hnode2 = Hubwheels[wheelid].node2id;

    QVector3D wheelvec; //Vector from wheel node1 to wheel node2
    wheelvec.setX(Nodes[hnode2].locX-Nodes[hnode1].locX);
    wheelvec.setY(Nodes[hnode2].locY-Nodes[hnode1].locY);
    wheelvec.setZ(Nodes[hnode2].locZ-Nodes[hnode1].locZ);

    Hubwheels[wheelid].RotationX = (360/(2*pii))*qAsin(wheelvec.z()/calculate_length(wheelvec.y(), wheelvec.z()));
    qDebug() << "Rotation X is " << Hubwheels[wheelid].RotationX;
    double length_zplane = calculate_length(wheelvec.y(),wheelvec.z());
    double wheelnodes_dist = calculate_length(wheelvec.x(),length_zplane);
    double theta = (360/(2*pii))*qAcos(length_zplane/wheelnodes_dist);
    Hubwheels[wheelid].RotationZ = theta;

    qDebug() << "theta is " << theta;

    if(wheelvec.y()<0) Hubwheels[wheelid].RotationX= 180-Hubwheels[wheelid].RotationX;
    if(wheelvec.x()>0) Hubwheels[wheelid].RotationZ= -Hubwheels[wheelid].RotationZ;

    //Checking if it's NaN
    if(Hubwheels[wheelid].RotationX != Hubwheels[wheelid].RotationX) Hubwheels[wheelid].RotationX = 0;

    //Calculating width
    Hubwheels[wheelid].width = wheelnodes_dist;
}

//Calculate length
double NodeBeam::calculate_length(double x, double y)
{
    double length = sqrt((x*x)+(y*y));
    return length;
}

/* Delete node group */
void NodeBeam::DeleteNodeGroup(int NodeGroupID)
{
    if((NodeGroups.size()>1)&&(NodeGroupID != 0))
    {
        //If there is nodes in the group, move them to previous group
        if(NodeGroups[NodeGroupID].NodeAmount>0)
        {
            int i;
            while(NodeGroups[NodeGroupID].NodeAmount>0)
            {
                for(i=0; i<Nodes.size();i++)
                {
                    if(Nodes[i].GroupID == NodeGroupID) break;
                }
                MoveToGroup(i,NodeGroupID-1);
            }
        }
        //The group should be now empty, so remove the group
        NodeGroups.remove(NodeGroupID);
        for(int i=0; i<Nodes.size();i++)
        {
            if(Nodes[i].GroupID > NodeGroupID) Nodes[i].GroupID--;
        }
        for(int i=0; i<NodeGroups.size();i++)
        {
            if(NodeGroups[i].NodeGroupID > NodeGroupID) NodeGroups[i].NodeGroupID--;
        }
    }
    if((NodeGroups.size()>1)&&(NodeGroupID == 0))
    {
        //If there is nodes in the group, move them to previous group
        if(NodeGroups[NodeGroupID].NodeAmount>0)
        {
            while(NodeGroups[NodeGroupID].NodeAmount>0)
            {
                int i;
                for(i=0; i<Nodes.size();i++)
                {
                    if(Nodes[i].GroupID == NodeGroupID) break;
                }
                MoveToGroup(i,NodeGroupID+1);
            }
        }
        //The group should be now empty, so remove the group
        NodeGroups.remove(NodeGroupID);
        for(int i=0; i<Nodes.size();i++)
        {
            if(Nodes[i].GroupID > NodeGroupID) Nodes[i].GroupID--;
        }
        for(int i=0; i<NodeGroups.size();i++)
        {
            if(NodeGroups[i].NodeGroupID > NodeGroupID) NodeGroups[i].NodeGroupID--;
        }
    }
}

/* Mirror selected nodes, 0 = X, 1 = Y, 2 = Z */
void NodeBeam::MirrorNodes(int axis)
{
    if(axis == 0)
    {
        for(int i=0; i<SelectedNodes.size();i++)
        {
            Nodes[SelectedNodes.at(i)].locX = -Nodes[SelectedNodes.at(i)].locX;
        }
    }
    else if(axis == 1)
    {
        for(int i=0; i<SelectedNodes.size();i++)
        {
            Nodes[SelectedNodes.at(i)].locY = -Nodes[SelectedNodes.at(i)].locY;
        }
    }
    else if(axis == 2)
    {
        for(int i=0; i<SelectedNodes.size();i++)
        {
            Nodes[SelectedNodes.at(i)].locZ = -Nodes[SelectedNodes.at(i)].locZ;
        }
    }
}

/* Merge selected nodes that are closer to each other than given distance */
void NodeBeam::MergeSelectedNodes(float distance)
{
    QElapsedTimer aika;
    aika.start();

    if(SelectedNodes.size()>150)
    {
        //If there is a lot of nodes, divide the volume in smaller spaces
        float checkd = distance/2;
        QList < QList <int> > Selected;
        QList <int> list;
        for(int i=0; i<14; i++) Selected.append(list);
        for(int i=0 ;i< SelectedNodes.size(); i++)
        {
            if(Nodes.at(SelectedNodes.at(i)).locX<0)
            {
                if(Nodes.at(SelectedNodes.at(i)).locY<0)
                {
                    if(Nodes.at(SelectedNodes.at(i)).locZ<0)
                    {
                        Selected[0].append(SelectedNodes.at(i));
                    }
                    else
                    {
                        Selected[1].append(SelectedNodes.at(i));
                    }
                }
                else
                {
                    if(Nodes.at(SelectedNodes.at(i)).locZ<0)
                    {
                        Selected[2].append(SelectedNodes.at(i));
                    }
                    else
                    {
                        Selected[3].append(SelectedNodes.at(i));
                    }
                }
            }
            else
            {
                if(Nodes.at(SelectedNodes.at(i)).locY<0)
                {
                    if(Nodes.at(SelectedNodes.at(i)).locZ<0)
                    {
                        Selected[4].append(SelectedNodes.at(i));
                    }
                    else
                    {
                        Selected[5].append(SelectedNodes.at(i));
                    }
                }
                else
                {
                    if(Nodes.at(SelectedNodes.at(i)).locZ<0)
                    {
                        Selected[6].append(SelectedNodes.at(i));
                    }
                    else
                    {
                        Selected[7].append(SelectedNodes.at(i));
                    }
                }
            }
        }
        for(int i=0 ;i< SelectedNodes.size(); i++)
        {
            if((Nodes.at(SelectedNodes.at(i)).locX<0) &&
                    Nodes.at(SelectedNodes.at(i)).locX> (-checkd))
            {
                Selected[8].append(SelectedNodes.at(i));
            }
            else if((Nodes.at(SelectedNodes.at(i)).locX>0) &&
                    Nodes.at(SelectedNodes.at(i)).locX< checkd)
            {
                Selected[9].append(SelectedNodes.at(i));
            }
            if((Nodes.at(SelectedNodes.at(i)).locY<0) &&
                    Nodes.at(SelectedNodes.at(i)).locY> (-checkd))
            {
                Selected[10].append(SelectedNodes.at(i));
            }
            else if((Nodes.at(SelectedNodes.at(i)).locY>0) &&
                    Nodes.at(SelectedNodes.at(i)).locY< checkd)
            {
                Selected[11].append(SelectedNodes.at(i));
            }
            if((Nodes.at(SelectedNodes.at(i)).locZ<0) &&
                    Nodes.at(SelectedNodes.at(i)).locZ> (-checkd))
            {
                Selected[12].append(SelectedNodes.at(i));
            }
            else if((Nodes.at(SelectedNodes.at(i)).locZ>0) &&
                    Nodes.at(SelectedNodes.at(i)).locZ< checkd)
            {
                Selected[13].append(SelectedNodes.at(i));
            }
        }
        for(int i=0 ;i< Selected.size(); i++)
        {
            for(int i2=0; i2< Selected.at(i).size() ;i2++)
            {
                for(int i3=0; i3< Selected.at(i).size() ;i3++)
                {
                    if(i3 != i2)
                    {
                        CalcDistance(Nodes.at(Selected.at(i).at(i2)),Nodes.at(Selected.at(i).at(i3)));
                    }
                }
            }
        }
    }


    else
    {
        QList < QList <int> > merge;

        //For only a few nodes, compare everything selected
        for(int i=0; i<SelectedNodes.size();i++)
        {
            for(int i2=i; i2< SelectedNodes.size() ;i2++)
            {
                if(i != i2)
                {
                    if(CalcDistance(Nodes.at(SelectedNodes.at(i)),Nodes.at(SelectedNodes.at(i2)))<distance)
                    {
                        //Merge vertices
                        QList <int> nodepair;
                        nodepair.append(SelectedNodes.at(i));
                        nodepair.append(SelectedNodes.at(i2));
                        merge.append(nodepair);
                        for(int i4=0; i4<Beams.size(); i4++)
                        {
                            if(Beams.at(i4).Node1GlobalID == SelectedNodes.at(i))
                            {
                                TempBeam = Beams.at(i4);
                                TempBeam.Node1GlobalID = SelectedNodes.at(i2);
                                AddBeamT(1);
                            }
                            else if(Beams.at(i4).Node2GlobalID == SelectedNodes.at(i))
                            {
                                TempBeam = Beams.at(i4);
                                TempBeam.Node2GlobalID = SelectedNodes.at(i2);
                                AddBeamT(1);
                            }
                            qDebug() << i4;
                        }
                        DeleteNode(SelectedNodes.at(i));

                    }
                }
            }
        }
        qDebug() << merge;
    }
    qDebug() << "distance calculation took " << aika.elapsed() << " ms";
}

float NodeBeam::CalcDistance(Node node1, Node node2)
{
    QVector3D node1v, node2v;
    node1v.setX(node1.locX);
    node1v.setY(node1.locY);
    node1v.setZ(node1.locZ);

    node2v.setX(node2.locX);
    node2v.setY(node2.locY);
    node2v.setZ(node2.locZ);

    return node1v.distanceToPoint(node2v);
}

/* Delete nodebeam contents */
void NodeBeam::clear()
{
    Nodes.clear();
    Beams.clear();

    Hubwheels.clear();
    NodeGroups.clear();
    BeamGroups.clear();
    NodeArguments.clear();
    BeamDefaults.clear();
    HWArguments.clear();

    ActiveNode = 0;
    ActiveBeam = 0;
    ActiveNodeGroup = 0;
    ActiveBeamGroup = 0;

    green = 0;
    blue = 0;

    SelectedNodes.clear();
    SelectedNodes2.clear();
    SelectedBeams.clear();

    ActiveNodeGroup=-1;
    ActiveBeamGroup=-1;
    TempNode.clear();
    TempBeam.clear();

    for(int i=0; i< ListTypes.size();i++) ListTypes[i].contaier.clear();

}

/* Parse contents of the JBEAM text edit box */
QJsonParseError NodeBeam::ParseJBEAM_TextEdit(QString JbeamTextStr)
{
    QByteArray JbeamInputText;
    JbeamInputText.append(JbeamTextStr.toUtf8());

    //Remove C style comments
    JbeamInputText = JBEAM_RemoveComments(JbeamInputText);

    //Fix commas to make valid JSON
    JbeamInputText = JBEAM_FixCommas(JbeamInputText);

    //Parse error
    QJsonParseError JBEAM_ParseError;

    //Parse textbox text to JSON
    QJsonDocument Jbeam = QJsonDocument::fromJson(JbeamInputText, &JBEAM_ParseError);

    //Error messages
    qDebug() << "JSON parsing result: " << ", " << JBEAM_ParseError.errorString();

    //Convert Json document to json object
    QJsonObject JbeamObject = Jbeam.object();

    //qDebug() << "Object is empty:" << Jbeam.object().isEmpty();

    //Parse JSON object, find nodes and beams.
    if(!JbeamObject.isEmpty())
    {
        QList <QJsonObject> Jbeam_slots;

        for(int i=0; i<JbeamObject.keys().length(); i++)
        {
            //qDebug() << "Parsing slot " << JbeamObject.keys()[i];
            QJsonObject JbeamObject_slot;
            QJsonValue slot = JbeamObject.value(JbeamObject.keys()[i]);

            if(slot.isObject())
            {
                JbeamObject_slot = slot.toObject();
                Jbeam_slots.append(JbeamObject_slot); // Add in list to parse beams later
                //qDebug() << "Keys in slot: " << JbeamObject_slot.keys();

                //Get nodes from slot
                QJsonObject::iterator slot_iterator = JbeamObject_slot.find("nodes");
                if (slot_iterator != JbeamObject_slot.end())
                {
                    QJsonArray Jbeam_nodes;
                    Jbeam_nodes = JbeamObject_slot.value("nodes").toArray();
                    qDebug() << "nodes found " << Jbeam_nodes.count();
                    JBEAM_ParseNodesArray(Jbeam_nodes);

                }
            }
        }

        for(int i=0; i<Jbeam_slots.length(); i++)
        {
            //Get beams from slot
            QJsonObject::iterator slot_iterator = Jbeam_slots[i].find("beams");
            if (slot_iterator != Jbeam_slots.at(i).end())
            {
                QJsonArray Jbeam_beams;
                Jbeam_beams = Jbeam_slots.at(i).value("beams").toArray();
                qDebug() << "beams found " << Jbeam_beams.count();
                JBEAM_ParseBeamsArray(&Jbeam_beams);

            }
            //Get other parts from slot
            for(int i2=0;i2<ListTypes.size();i2++)
            {
                QString keyword = ListTypes.at(i2).keyword;
                slot_iterator = Jbeam_slots[i].find(keyword);

                if (slot_iterator != Jbeam_slots.at(i).end())
                {
                    qDebug() << "Found " << keyword;
                    QJsonArray Jbeam_other;
                    Jbeam_other = Jbeam_slots.at(i).value(keyword).toArray();
                    JBEAM_ParseOtherArray(Jbeam_other, i2);
                }
            }
        }

    }
    else qDebug() << "JBEAM object not found.";

    if((JBEAM_ParseError.offset > 0) && (JBEAM_ParseError.offset < JbeamInputText.length()))
    {
        int linecount = 1;
        for(int i=0; i<JBEAM_ParseError.offset;i++)
        {
            if(JbeamInputText.at(i) == '\n') linecount++;
        }
        JbeamErrorLine = linecount;
        return JBEAM_ParseError;
    }

    return JBEAM_ParseError;

}

bool NodeBeam::JBEAM_ParseNodesArray(QJsonArray JbeamNodesArray)
{
    for(int i=0; i<JbeamNodesArray.count();i++)
    {
        //If it's an array, it's a node
        if(JbeamNodesArray.at(i).isArray())
        {
            QJsonArray Jnode;
            Jnode = JbeamNodesArray.at(i).toArray();

            if(Jnode.at(0).isString()) TempNode.NodeName = Jnode.at(0).toString();
            if(Jnode.at(1).isDouble()) TempNode.locX = Jnode.at(1).toDouble();
            if(Jnode.at(2).isDouble()) TempNode.locY = Jnode.at(2).toDouble();
            if(Jnode.at(3).isDouble())
            {
                TempNode.locZ = Jnode.at(3).toDouble();
                AddNode();
            }

        }
    }
    return true;
}

bool NodeBeam::JBEAM_ParseBeamsArray(QJsonArray *JbeamBeamsArray)
{
    int BeamGroupID = NewBeamGroup("");
    for(int i=0; i<(*JbeamBeamsArray).count();i++)
    {
        //If it's an array, it's a beam
        if((*JbeamBeamsArray).at(i).isArray())
        {
            QJsonArray Jbeam;
            Jbeam = (*JbeamBeamsArray).at(i).toArray();

            //the header ["id1:","id2:"] is not a beam
            if(Jbeam.at(0).toString().endsWith(':') && Jbeam.at(1).toString().endsWith(':')) { continue; }
            if(Jbeam.at(0).isString()) TempBeam.Node1Name = Jbeam.at(0).toString();
            if(Jbeam.at(1).isString())
            {
                TempBeam.Node2Name = Jbeam.at(1).toString();
                TempBeam.Node1GlobalID = FindNodeByName(&TempBeam.Node1Name);
                TempBeam.Node2GlobalID = FindNodeByName(&TempBeam.Node2Name);
                TempBeam.BeamGroupID = BeamGroupID;
                if((TempBeam.Node1GlobalID<0)||(TempBeam.Node2GlobalID<0)) TempBeam.draw=0;
                else TempBeam.draw=1;

                AddBeamT(0);
            }

        }
        else if((*JbeamBeamsArray).at(i).isObject())
        {
            if((*JbeamBeamsArray).at(i).toObject().contains("BNE"))
            {
                JBEAM_ParseComment((*JbeamBeamsArray).at(i).toObject().value("BNE").toString());
                BeamGroupID = NewBeamGroup("");
            }
        }
    }
    return true;
}

bool NodeBeam::JBEAM_ParseOtherArray(QJsonArray JbeamArray, int ListType_id)
{
    int TotalNodeAmount = Nodes.size();
    for(int i=0; i<JbeamArray.count();i++)
    {
        //If it's an array, it's a part
        if(JbeamArray.at(i).isArray())
        {
            QVector <int> node_ids;

            QJsonArray Jbeam;
            Jbeam = JbeamArray.at(i).toArray();

            bool ok=1;

            for(int i2=0; i2<ListTypes.at(ListType_id).nodeamount; i2++)
            {
                if(Jbeam.at(ListTypes.at(ListType_id).node_positions.at(i2)).isString())
                {
                    node_ids.append(FindBeamNodeByName(Jbeam.at(ListTypes.at(ListType_id).node_positions.at(i2)).toString()));
                    if(node_ids.at(i2)>=TotalNodeAmount) ok = 0;
                }
            }
            if(ok)
            {
                //qDebug() << "Adding " << node_ids;
                ListTypes[ListType_id].Add(node_ids);
            }

        }
        else if(JbeamArray.at(i).isObject())
        {
            if(JbeamArray.at(i).toObject().contains("BNE"))
            {
                //JBEAM_ParseComment(JbeamBeamsArray.at(i).toObject().value("BNE").toString());

            }
        }
    }
    return true;
}

/* Functions to fix JBEAM to valid JSON */
void NodeBeam::JBEAM_FixCommas_NextChar(QString &sample, QChar &nextchar, int &nextchar_i)
{
    //Find the next character other than comma, space, or line change
    for(int i=nextchar_i; i<sample.length();i++)
    {
        if(sample.at(i) == ' ');
        else if(sample.at(i) == '\n');
        else if(sample.at(i) == '	');
        else
        {
            nextchar = sample.at(i);
            nextchar_i = i;
            break;
        }
    }
}

void NodeBeam::JBEAM_FixCommas_PrevChar(QString &sample, QChar &prevchar, int &prevchar_i)
{
    //Find the previous character other than space, or line change
    for(int i=prevchar_i; i>0;i--)
    {
        //qDebug() << "checking p " << sample[i];
        if(sample.at(i) == ' ');
        else if(sample.at(i) == '\n');
        else if(sample.at(i) == '	');
        else
        {
            prevchar = sample.at(i);
            prevchar_i = i;
            break;
        }
    }
}

QByteArray NodeBeam::JBEAM_FixCommas(QByteArray JbeamText)
{
    QString temp1;
    bool checking = 0;

    QString JbeamTextSTR = JbeamText.constData();

    QList <int> CommaMissingPos;

    bool Checking = 0;
    bool CommaFound = 0;
    bool InsideString = 0;
    QChar char1 = QChar(0x00F6);   //no character yet
    QChar char2 = QChar(0x00F6);
    bool space = 0;

    for(int i=0; i<JbeamTextSTR.length(); i++)
    {
        char2 = JbeamTextSTR.at(i);

        if((char2 == ' ') || ( char2 == '\n') || (char2 == '\r') || (char2 == '\u0009')) space = 1;
        else if(CommaFound && (char2 == ',') && (!InsideString)) JbeamTextSTR.replace(i,1,' ');
        else if((char2 == ',') && !InsideString) CommaFound = 1;
        else
        {
            if((char1 == '}') || (char1 == ']') || (char1 == '"') || char1.isDigit())
            {
                if((char2 == '{') || (char2 == '[') || (char2 == '"') || char2.isDigit())
                {
                    if(char1.isDigit() && char2.isDigit())
                    {
                        if(space && (!CommaFound) && (!InsideString))
                        {
                            CommaMissingPos.append(i-1);
                        }
                    }
                    else if((!CommaFound) && (!InsideString))
                    {
                        CommaMissingPos.append(i);
                    }
                }
            }
            CommaFound=0;
            space=0;

            if(char2 == '"') InsideString = !InsideString;
            char1 = char2;
        }
    }
    for(int i=0; i<CommaMissingPos.size();i++)
    {
        //JbeamTextSTR.replace(CommaMissingPos.at(i), 1, ',');
        JbeamTextSTR.insert(CommaMissingPos.at(i)+i, ',');
    }

    for(int i=0; i<JbeamTextSTR.length(); i++)
    {
        //qDebug() << "tarkistus " << JbeamTextSTR[i];
        if((JbeamTextSTR.at(i) == ']')||(JbeamTextSTR.at(i) == '}'))
        {
            QChar prevchar = QChar(0x00F6);
            int prevchar_i=0;
            if (i>0) prevchar_i = i-1;
            //qDebug() << "aloituspiste " << JbeamTextSTR[i-1]<<JbeamTextSTR[prevchar_i]<<JbeamTextSTR[i+1];
            JBEAM_FixCommas_PrevChar(JbeamTextSTR, prevchar, prevchar_i);
            if(prevchar == ',')
            {
                int comma_i = prevchar_i;
                prevchar_i--;

                JBEAM_FixCommas_PrevChar(JbeamTextSTR, prevchar, prevchar_i);
                JbeamTextSTR.replace(comma_i, 1, " ");
            }
        }
    }

    //missing commas after true / false / numbers before an object
    QRegularExpression regex("true\\s+\\\"");
    QRegularExpressionMatch m = regex.match(JbeamTextSTR);
    while(m.hasMatch())
    {
        JbeamTextSTR.replace(m.capturedStart()+4, 1, ",");
        m = regex.match(JbeamTextSTR, m.capturedEnd());
    }
    regex.setPattern("false\\s+\\\"");
    m = regex.match(JbeamTextSTR);
    while(m.hasMatch())
    {
        JbeamTextSTR.insert(m.capturedStart()+5,",");
        m = regex.match(JbeamTextSTR, m.capturedEnd());
    }
    regex.setPattern("\\d(\\s*)\\{");
    m = regex.match(JbeamTextSTR);
    while(m.hasMatch())
    {
        JbeamTextSTR.insert(m.capturedStart()+1,",");
        m = regex.match(JbeamTextSTR, m.capturedEnd());
    }

    JbeamText.clear();
    JbeamText.append(JbeamTextSTR.toUtf8());
    return JbeamText;
}
/*
QByteArray NodeBeam::JBEAM_FixCommas2(QByteArray JbeamText)
{
    QString temp1;
    bool checking = 0;

    QString JbeamTextSTR = JbeamText.constData();

    for(int i=0; i<JbeamTextSTR.length(); i++)
    {
        if((JbeamTextSTR[i] == ']')||(JbeamTextSTR[i] == '}'))
        {
            QChar nextchar = 'ö';
            int nextchar_i = i+1;
            JBEAM_FixCommas_NextChar(JbeamTextSTR, nextchar, nextchar_i);
            //qDebug() << JbeamTextSTR[nextchar_i];
            //qDebug() << "next char is " << nextchar;
            if((nextchar == '[')||(nextchar == '{'))
            {
                JbeamTextSTR.insert(i+1,',');
                i++;
                //qDebug() << "Inserting letter";
            }
            else if(nextchar == '"')
            {
                JbeamTextSTR.insert(i+1,',');
                i++;
                //qDebug() << "Inserting letter";
            }
        }

    }

    for(int i=0; i<JbeamTextSTR.length(); i++)
    {
        if((JbeamTextSTR[i] == ']')||(JbeamTextSTR[i] == '}'))
        {
            QChar prevchar = QChar(0x00F6);
            int prevchar_i=0;
            if (i>0) prevchar_i = i-1;
            //qDebug() << "aloituspiste " << JbeamTextSTR[i-1]<<JbeamTextSTR[prevchar_i]<<JbeamTextSTR[i+1];
            JBEAM_FixCommas_PrevChar(JbeamTextSTR, prevchar, prevchar_i);
            if(prevchar == ',')
            {
                int comma_i = prevchar_i;
                prevchar_i--;

                JBEAM_FixCommas_PrevChar(JbeamTextSTR, prevchar, prevchar_i);
                //qDebug() << JbeamTextSTR[prevchar_i];
                //qDebug() << "prev char is " << prevchar;
                /*
                if((prevchar == ']') || (prevchar == '}'))
                {
                    JbeamTextSTR.replace(comma_i, 1, " ");
                    qDebug() << "Removing letter";
                }
                *//*
                JbeamTextSTR.replace(comma_i, 1, " ");
            }
        }
    }

    JbeamText.clear();
    JbeamText.append(JbeamTextSTR.toUtf8());
    return JbeamText;
}
*/


QByteArray NodeBeam::JBEAM_RemoveComments(QByteArray JbeamText)
{
    //qDebug() << "Removing comments";
    QString JbeamTextSTR = JbeamText.constData();

    bool commentfound=0;
    int commentcheck = 0;
    bool parsecomments=0;
    QStringList comments;
    QList <int> commentlocations;
    int commentstotallength = 0;

    if(JbeamTextSTR.contains("//BNE")) parsecomments=1; //Parse comments only if needed

    for(int i=0; i<JbeamTextSTR.length(); i++)
    {
        if(JbeamTextSTR[i] == '/') commentcheck++;
        else if((JbeamTextSTR.at(i) == '*') && (commentcheck == 1))
        {
            int i2;
            for(i2=i; i2<JbeamTextSTR.length()-1;i2++)
            {
                if(( JbeamTextSTR.at(i2)=='*' ) && ( JbeamTextSTR.at(i2+1)=='/' )) break;
            }
            JbeamTextSTR.replace(i-1,i2-i+1,' ');
        }
        else commentcheck = 0;
        if(commentcheck==2)
        {
            commentcheck=0;
            commentfound=1;
            int i2;
            for(i2=i; i2<JbeamTextSTR.length();i2++)
            {
                if(JbeamTextSTR[i2]=='\n') break;
            }
            if(parsecomments)
            {
                //Change to comment to JSON for JSON parser
                QString Comment = JbeamTextSTR.mid(i-1,i2-i+1);
                if(Comment.contains("//BNE"))
                {
                    Comment = "{\"BNE\":\"" + Comment + "\"},";
                    commentlocations.append(i-1+commentstotallength);
                    commentstotallength+= Comment.length();
                    comments.append(Comment);
                }
                JbeamTextSTR.replace(i-1,i2-i+1,' ');
            }
            else JbeamTextSTR.replace(i-1,i2-i+1,' ');
        }

    }
    if(commentfound)
    {
        if(parsecomments)
        {
            for(int i=0; i<commentlocations.length();i++)
            {
                JbeamTextSTR.insert(commentlocations[i],comments[i]);
            }
        }
        JbeamText.clear();
        JbeamText.append(JbeamTextSTR.toUtf8());
        return JbeamText;
    }
    else return JbeamText;
}

/* Parse the C comment, to find possible editor groups and colors */
void NodeBeam::JBEAM_ParseComment(QString comment)
{
    if(comment.contains("//BNEcolor:"))
    {
        comment.replace("//BNEcolor:","");

        QStringList values = comment.split(',');
        if(values.length()==3)
        {
            //qDebug() << "colors are RED:" << values[0] << ", GREEN:" << values[1] << ", BLUE:" << values[2];
            NewBeamArguments();
            TempBeam.BeamDefsID = BeamDefaults.size()-1;
            TempBeam.HasBeamDefs=1;
            BeamDefaults[BeamDefaults.size()-1].RGB_Color[0]= values[0].toInt();
            BeamDefaults[BeamDefaults.size()-1].RGB_Color[1]= values[1].toInt();
            BeamDefaults[BeamDefaults.size()-1].RGB_Color[2]= values[2].toInt();
        }
    }
}

/* Save JBEAM textbox contents in BeamNG JBEAM format */
bool NodeBeam::JBEAM_SaveAs(const QString &fileName, QString JBEAM_Text)
{
    bool SaveComplete = 0;

    /* Check that proposed file name has correct suffix */
    QString suffixi = fileName.right(6);
    QString FileName1 = fileName;
    if(QString::compare(suffixi,".jbeam",Qt::CaseInsensitive) != 0) FileName1.append(".jbeam");

    /* Open file */
    QFile outputFile(FileName1);
    outputFile.open(QIODevice::WriteOnly);

    /* Add windows line change character */
    for(int i=JBEAM_Text.length()-1; i>=0; --i)
    {
        if(JBEAM_Text.at(i) == '\n') JBEAM_Text.insert(i,'\r');
    }

    /* Check that file is open */
    if(outputFile.isOpen())
    {
        /* Save JBEAM */
        QTextStream outStream(&outputFile);
        outStream << JBEAM_Text;
        outputFile.close();
        SaveComplete = 1;
    }
    return SaveComplete;
}

/* Two phase parsing for multiple JBEAMS in same context */
//1. Parse nodes of each jbeam
//2. Parse everything else
// Part 1
QJsonParseError NodeBeam::ParseJBEAM_TextEditP1(QString JbeamTextStr)
{
    QByteArray JbeamInputText;
    JbeamInputText.append(JbeamTextStr.toUtf8());

    //Remove C style comments
    JbeamInputText = JBEAM_RemoveComments(JbeamInputText);

    //Fix commas to make valid JSON
    JbeamInputText = JBEAM_FixCommas(JbeamInputText);

    //Parse error
    QJsonParseError JBEAM_ParseError;

    //Parse textbox text to JSON
    QJsonDocument Jbeam = QJsonDocument::fromJson(JbeamInputText, &JBEAM_ParseError);

    //Error messages
    //qDebug() << "JSON parsing result: " << ", " << JBEAM_ParseError.errorString();

    //Convert Json document to json object
    QJsonObject JbeamObject = Jbeam.object();

    //qDebug() << "Object is empty:" << Jbeam.object().isEmpty();

    //Parse JSON object, find nodes and beams.
    if(!JbeamObject.isEmpty())
    {
        QList <QJsonObject> Jbeam_slots;

        for(int i=0; i<JbeamObject.keys().length(); i++)
        {
            //qDebug() << "Parsing slot " << JbeamObject.keys()[i];
            QJsonObject JbeamObject_slot;
            QJsonValue slot = JbeamObject.value(JbeamObject.keys()[i]);

            if(slot.isObject())
            {
                JbeamObject_slot = slot.toObject();
                Jbeam_slots.append(JbeamObject_slot); // Add in list to parse beams later
                //qDebug() << "Keys in slot: " << JbeamObject_slot.keys();

                //Get nodes from slot
                QJsonObject::iterator slot_iterator = JbeamObject_slot.find("nodes");
                if (slot_iterator != JbeamObject_slot.end())
                {
                    QJsonArray Jbeam_nodes;
                    Jbeam_nodes = JbeamObject_slot.value("nodes").toArray();
                    //qDebug() << "nodes found " << Jbeam_nodes.count();
                    JBEAM_ParseNodesArray(Jbeam_nodes);

                }
            }
        }

        JbeamParsingTemp.append(Jbeam_slots);
    }
    else qDebug() << "JBEAM object not found.";

    if((JBEAM_ParseError.offset > 0) && (JBEAM_ParseError.offset < JbeamInputText.length()))
    {
        int linecount = 1;
        for(int i=0; i<JBEAM_ParseError.offset;i++)
        {
            if(JbeamInputText.at(i) == '\n') linecount++;
        }
        JbeamErrorLine = linecount;
        return JBEAM_ParseError;
    }

    return JBEAM_ParseError;

}
//Part2
void NodeBeam::ParseJBEAM_TextEditP2()
{
    for(int i3=0; i3<JbeamParsingTemp.size(); ++i3)
    {
        for(int i=0; i<JbeamParsingTemp.at(i3).size(); ++i)
        {
            //Get beams from slot
            QJsonObject::iterator slot_iterator = JbeamParsingTemp[i3][i].find("beams");
            if (slot_iterator != JbeamParsingTemp.at(i3).at(i).end())
            {
                QJsonArray Jbeam_beams;
                Jbeam_beams = JbeamParsingTemp.at(i3).at(i).value("beams").toArray();
                //qDebug() << "beams found " << Jbeam_beams.count();
                JBEAM_ParseBeamsArray(&Jbeam_beams);

            }
            //Get other parts from slot
            for(int i2=0;i2<ListTypes.size();++i2)
            {
                slot_iterator = JbeamParsingTemp[i3][i].find(ListTypes.at(i2).keyword);
                if (slot_iterator != JbeamParsingTemp.at(i3).at(i).end())
                {
                    QJsonArray Jbeam_other;
                    Jbeam_other = JbeamParsingTemp.at(i3).at(i).value(ListTypes.at(i2).keyword).toArray();
                    JBEAM_ParseOtherArray(Jbeam_other, i2);
                }
            }
        }
    }
}

/* == 3D Editing, cursor == */
/* Calculate selection center point */
bool NodeBeam::Editing3D_CalculateSelectionCenter()
{
    bool calculated = 0;
    float MaxX, MinX, MaxY, MinY, MaxZ, MinZ = 0;
    if(SelectedNodes.size()>0)
    {
         calculated = 1;
         MaxX = Nodes.at(SelectedNodes.at(0)).locX;
         MinX = Nodes.at(SelectedNodes.at(0)).locX;
         MaxY = Nodes.at(SelectedNodes.at(0)).locY;
         MinY = Nodes.at(SelectedNodes.at(0)).locY;
         MaxZ = Nodes.at(SelectedNodes.at(0)).locZ;
         MinZ = Nodes.at(SelectedNodes.at(0)).locZ;
    }

    for(int i=1; i< SelectedNodes.size(); i++)
    {
        if(Nodes.at(SelectedNodes.at(i)).locX > MaxX) MaxX = Nodes.at(SelectedNodes.at(i)).locX;
        if(Nodes.at(SelectedNodes.at(i)).locX < MinX) MinX = Nodes.at(SelectedNodes.at(i)).locX;
        if(Nodes.at(SelectedNodes.at(i)).locY > MaxY) MaxY = Nodes.at(SelectedNodes.at(i)).locY;
        if(Nodes.at(SelectedNodes.at(i)).locY < MinY) MinY = Nodes.at(SelectedNodes.at(i)).locY;
        if(Nodes.at(SelectedNodes.at(i)).locZ > MaxZ) MaxZ = Nodes.at(SelectedNodes.at(i)).locZ;
        if(Nodes.at(SelectedNodes.at(i)).locZ < MinZ) MinZ = Nodes.at(SelectedNodes.at(i)).locZ;
    }
    SelectionCenterPos.setX(MinX+((MaxX-MinX)/2));
    SelectionCenterPos.setY(MinY+((MaxY-MinY)/2));
    SelectionCenterPos.setZ(MinZ+((MaxZ-MinZ)/2));

    //qDebug() << "Selection center is " << SelectionCenterPos.x() << ", " << SelectionCenterPos.y() << ", " << SelectionCenterPos.z();
    return true;
}

/* Put selected nodes to delete queue, but don't delete */
void NodeBeam::cutNodes()
{
    for(int i=0; i<SelectedNodes.size(); ++i)
    {
        JBEAM_temp.DeleteNode(Nodes.at(SelectedNodes.at(i)));
    }
}

/* A set_beam_defaults block that exists: a deleted one gives the block before it */
int NodeBeam::RoRBeamBlock(int block) const
{
    const QVector<RoRBeamDefaults> &d = RoRExtra.Info.BeamDefaults;
    block = qBound(0, block, qMax(0, d.size() - 1));
    while(block > 0 && block < d.size() && d.at(block).Deleted) block--;
    return block < d.size() ? block : 0;
}

/* RoR fields of beam i: the n-th entry of its nodes (n: how many beams with
   the same nodes come before it) */
RoRBeamAttr *NodeBeam::RoRAttrOf(int beam, bool create)
{
    if(beam < 0 || beam >= Beams.size()) return nullptr;
    const QString k = RoRBeamKey(Beams.at(beam).Node1Name, Beams.at(beam).Node2Name);
    int occ = 0;
    for(int i=0; i<beam; i++) if(RoRBeamKey(Beams.at(i).Node1Name, Beams.at(i).Node2Name) == k) occ++;
    auto it = RoRExtra.Info.BeamAttrs.find(k);
    if(it == RoRExtra.Info.BeamAttrs.end() || occ >= it.value().size())
    {
        if(!create) return nullptr;
        QVector<RoRBeamAttr> &list = RoRExtra.Info.BeamAttrs[k];
        while(list.size() <= occ) list.append(RoRBeamAttr());
        return &list[occ];
    }
    return &it.value()[occ];
}

QVector<const RoRBeamAttr*> NodeBeam::RoRAttrList() const
{
    QVector<const RoRBeamAttr*> list(Beams.size(), nullptr);
    if(RoRExtra.Info.BeamAttrs.isEmpty()) return list;
    QHash<QString, int> seen;
    for(int i=0; i<Beams.size(); i++)
    {
        const QString k = RoRBeamKey(Beams.at(i).Node1Name, Beams.at(i).Node2Name);
        const int occ = seen.value(k, 0);
        seen[k] = occ + 1;
        auto it = RoRExtra.Info.BeamAttrs.constFind(k);
        if(it != RoRExtra.Info.BeamAttrs.constEnd() && occ < it.value().size()) list[i] = &it.value().at(occ);
    }
    return list;
}

/* Beam defaults and RoR fields of the beams as text (for undo) */
QString NodeBeam::RoRBeamStateText() const
{
    QJsonObject o;
    QJsonArray defs;
    for(const RoRBeamDefaults &d : RoRExtra.Info.BeamDefaults)
        defs.append(QJsonArray({d.Args, d.OrigArgs, d.Deleted}));
    o["defs"] = defs;
    QJsonObject attrs;
    for(auto it = RoRExtra.Info.BeamAttrs.constBegin(); it != RoRExtra.Info.BeamAttrs.constEnd(); ++it)
    {
        QJsonArray a;
        for(const RoRBeamAttr &x : it.value()) a.append(QJsonArray({x.Props, x.Block, x.Detacher}));
        attrs[it.key()] = a;
    }
    o["attrs"] = attrs;
    QJsonObject nodes;
    for(auto it = RoRExtra.Info.NodeOptions.constBegin(); it != RoRExtra.Info.NodeOptions.constEnd(); ++it) nodes[it.key()] = it.value();
    o["nodes"] = nodes;
    o["order"] = QJsonArray::fromStringList(RoRExtra.Info.NodeOrder);
    o["new"] = RoRNewBeamBlock;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void NodeBeam::SetRoRBeamStateText(const QString &text)
{
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    if(o.isEmpty()) return;
    QVector<RoRBeamDefaults> defs;
    for(const QJsonValue &v : o.value("defs").toArray())
    {
        const QJsonArray a = v.toArray();
        RoRBeamDefaults d;
        d.Args = a.at(0).toString(); d.OrigArgs = a.at(1).toString(); d.Deleted = a.at(2).toBool();
        defs.append(d);
    }
    if(defs.isEmpty()) defs.append(RoRBeamDefaults());
    QHash<QString, QVector<RoRBeamAttr>> attrs;
    const QJsonObject ao = o.value("attrs").toObject();
    for(auto it = ao.constBegin(); it != ao.constEnd(); ++it)
        for(const QJsonValue &v : it.value().toArray())
        {
            RoRBeamAttr x;
            x.Props = v.toArray().at(0).toString();
            x.Block = v.toArray().at(1).toInt();
            //older projects do not have it: as in the file
            x.Detacher = v.toArray().size() > 2 ? v.toArray().at(2).toInt()
                                                : RoRExtra.Info.BeamAttrs.value(it.key()).value(attrs.value(it.key()).size()).Detacher;
            attrs[it.key()].append(x);
        }
    RoRExtra.Info.BeamDefaults = defs;
    RoRExtra.Info.BeamAttrs = attrs;
    RoRExtra.Info.NodeOptions.clear();
    const QJsonObject nodes = o.value("nodes").toObject();
    for(auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) RoRExtra.Info.NodeOptions.insert(it.key(), it.value().toString());
    RoRExtra.Info.NodeOrder.clear();
    for(const QJsonValue &v : o.value("order").toArray()) RoRExtra.Info.NodeOrder << v.toString();
    RoRNewBeamBlock = o.value("new").toInt();
}
