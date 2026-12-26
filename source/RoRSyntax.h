#ifndef RORSYNTAX_H
#define RORSYNTAX_H

/* Rigs of Rods truck file syntax, as RoR's parser reads it
   (RigDef_Parser.cpp, RigDef_Regexes.h):
   - comment lines start with ';' or '/'
   - values are separated by blanks, ',', ':' and '|'
   - keywords are case insensitive; some start a block (nodes, beams, ...),
     others are directives that leave the current block (set_beam_defaults,
     enable_advanced_deformation, rescuer, submesh, forset, ...)
   - numbered nodes are counted in file order together with the nodes that
     wheels and cinecams generate; a node reference by number is an index
   Header only (the Visual Studio project is generated from the .pro). */

#include <QString>
#include <QStringList>
#include <QSet>
#include <QHash>
#include <QVector>
#include <QRegularExpression>

/* Differential modes d(...) of axles and interaxles: RoR reads only the
   letters o l s v, without blanks; anything else drops the whole line */
inline QString RoRDiffModes(const QString &text)
{
    QString t;
    for(const QChar c : text)
    {
        if(!c.isSpace()) { t += c.toLower(); }
    }
    return t;
}
inline bool RoRDiffModesValid(const QString &modes)
{
    static const QRegularExpression rx("^[olsv]*$");
    return rx.match(modes).hasMatch();
}

namespace RoRSyntax
{

inline const QRegularExpression &SeparatorRx()
{
    static const QRegularExpression rx("[\\s,:|]+");
    return rx;
}

inline bool IsSeparator(QChar c) { return c.isSpace() || c == ',' || c == ':' || c == '|'; }

/* Comment line (trimmed): RoR skips lines starting with ';' or '/' */
inline bool IsComment(const QString &trimmed)
{
    return !trimmed.isEmpty() && (trimmed.at(0) == ';' || trimmed.at(0) == '/');
}

/* The data of a line without a trailing ";comment" (RoR itself would read
   the comment as more values; the editor is more lenient) */
inline QString DataPart(const QString &line)
{
    const int c = line.indexOf(';');
    return (c >= 0 ? line.left(c) : line).trimmed();
}

/* Values of a data line like RoR's TokenizeCurrentLine */
inline QStringList Args(const QString &line)
{
    return DataPart(line).split(SeparatorRx(), Qt::SkipEmptyParts);
}

enum KeywordKind { NoKeyword = 0, Block, Directive, EndBlock, Ignored };

/* Kind of a line's keyword (name lower case), NoKeyword for data lines */
inline KeywordKind Keyword(const QString &line, QString *name = nullptr)
{
    static const QSet<QString> blocks = {
        "airbrakes", "animators", "assetpacks", "axles", "beams", "brakes", "cab", "camerarail", "cameras", "cinecam",
        "collisionboxes", "commands", "commands2", "comment", "contacters", "customdashboardinputs", "description",
        "engine", "engoption", "engturbo", "exhausts", "fixes", "flares", "flares2", "flares3", "flaregroups_no_import",
        "flexbodies", "flexbodywheels", "fusedrag", "globals", "guisettings", "help", "hooks", "hydros", "interaxles",
        "lockgroups", "managedmaterials", "materialflarebindings", "meshwheels", "meshwheels2", "minimass", "nodes",
        "nodes2", "particles", "pistonprops", "props", "railgroups", "ropables", "ropes", "rotators", "rotators2",
        "screwprops", "scripts", "set_shadows", "shocks", "shocks2", "shocks3", "slidenodes", "soundsources",
        "soundsources2", "texcoords", "ties", "torquecurve", "transfercase", "triggers", "turbojets", "turboprops",
        "turboprops2", "videocamera", "wheeldetachers", "wheels", "wheels2", "wings" };
    //keywords on their own line that do not change the block
    static const QSet<QString> lineDirectives = {
        "disabledefaultsounds", "enable_advanced_deformation", "forwardcommands", "hideinchooser", "importcommands",
        "lockgroup_default_nolock", "rescuer", "rollon", "slidenode_connect_instantly", "end_section", "backmesh",
        "submesh" };
    static const QSet<QString> ignored = { "envmap", "hookgroup", "nodecollision", "rigidifiers" };
    static const QSet<QString> ends = { "end", "end_comment", "end_description" };
    //keywords followed by values (on the same line)
    static const QSet<QString> inlineDirectives = {
        "add_animation", "antilockbrakes", "author", "cruisecontrol", "default_skin", "detacher_group", "extcamera",
        "fileformatversion", "fileinfo", "flexbody_camera_mode", "forvert", "guid", "prop_camera_mode", "section",
        "set_beam_defaults", "set_beam_defaults_scale", "set_collision_range", "set_default_minimass",
        "set_inertia_defaults", "set_managedmaterials_options", "set_node_defaults", "set_skeleton_settings",
        "speedlimiter", "submesh_groundmodel", "tractioncontrol" };
    static const QSet<QString> inlineBlocks = { "sectionconfig", "slopebrake" };   //RoR starts a block for these

    const QString t = DataPart(line);
    if(t.isEmpty() || !t.at(0).isLetter()) return NoKeyword;
    int end = 0;
    while(end < t.size() && !IsSeparator(t.at(end))) end++;
    const QString word = t.left(end).toLower();
    const bool alone = (end == t.size());
    if(name) *name = word;
    if(alone)
    {
        if(blocks.contains(word)) return Block;
        if(lineDirectives.contains(word)) return Directive;
        if(ignored.contains(word)) return Ignored;
        if(ends.contains(word)) return EndBlock;
    }
    else
    {
        if(inlineDirectives.contains(word)) return Directive;
        if(inlineBlocks.contains(word)) return Block;
    }
    if(word.startsWith("forset")) { if(name) *name = "forset"; return Directive; }   //separator after forset is optional
    if(name) name->clear();
    return NoKeyword;
}

/* What every line of a file is, as RoR reads it */
struct LineInfo
{
    QString block;          //block the line belongs to (lower case), after a block keyword: that block
    QString keyword;        //keyword of the line (lower case) or empty
    KeywordKind kind = NoKeyword;
    bool title = false, comment = false, data = false;
};

inline QVector<LineInfo> Classify(const QStringList &lines)
{
    QVector<LineInfo> out(lines.size());
    QString block;
    bool titleSeen = false;
    for(int i=0; i<lines.size(); i++)
    {
        LineInfo &l = out[i];
        const QString t = lines.at(i).trimmed();
        if(t.isEmpty()) { l.block = block; continue; }
        if(IsComment(t)) { l.comment = true; l.block = block; continue; }
        if(!titleSeen) { titleSeen = true; l.title = true; continue; }
        l.kind = Keyword(t, &l.keyword);
        if(l.kind == Block) block = l.keyword;
        else if(l.kind == EndBlock) block.clear();
        l.block = block;
        if(l.kind == NoKeyword) l.data = !block.isEmpty();
    }
    return out;
}

/* Directives that belong to an element: RoR gives them to the last prop or
   flexbody above them, in whatever block they are. If that one is deleted
   without them, or a new one gets in between, they would move another one. */
inline char OwnerKind(const QString &keyword)
{
    if(keyword == "add_animation" || keyword == "prop_camera_mode") return 'p';
    if(keyword == "forset" || keyword == "forvert" || keyword == "flexbody_camera_mode") return 'f';
    return 0;
}
/* For every line: the line of the prop or flexbody it belongs to, else -1
   (each "section" of the file has elements of its own) */
inline QVector<int> Owners(const QStringList &lines, const QVector<LineInfo> &info)
{
    QVector<int> out(lines.size(), -1);
    QHash<QString, int> last[2];
    QString module;
    for(int i=0; i<lines.size(); i++)
    {
        const LineInfo &l = info.at(i);
        if(l.data && (l.block == "props" || l.block == "flexbodies"))
        {
            if(Args(lines.at(i)).size() >= 10) last[l.block == "props" ? 0 : 1].insert(module, i);   //fewer: RoR skips the line
        }
        else if(l.kind == Directive)
        {
            if(l.keyword == "section") { const QStringList a = Args(lines.at(i)); if(a.size() >= 3) module = " " + a.at(2); }
            else if(l.keyword == "end_section") module.clear();
            else if(const char k = OwnerKind(l.keyword)) out[i] = last[k == 'p' ? 0 : 1].value(module, -1);
        }
    }
    return out;
}
inline QVector<int> Owners(const QStringList &lines) { return Owners(lines, Classify(lines)); }

/* Tokens of a line with the separators, so that single values can be
   replaced and the line keeps its look */
struct Tokens
{
    QString lead;           //white space in front
    QStringList tok, sep;   //values and the separators after them
    QString comment;        //";..." at the end
    QString Join() const
    {
        QString s = lead;
        for(int i=0; i<tok.size(); i++) s += tok.at(i) + sep.at(i);
        return s + comment;
    }
};

inline Tokens Tokenize(const QString &line)
{
    Tokens t;
    const int c = line.indexOf(';');
    const QString data = c >= 0 ? line.left(c) : line;
    t.comment = c >= 0 ? line.mid(c) : QString();
    int i = 0;
    while(i < data.size() && data.at(i).isSpace()) i++;
    t.lead = data.left(i);
    while(i < data.size())
    {
        int j = i;
        while(j < data.size() && !IsSeparator(data.at(j))) j++;
        int k = j;
        while(k < data.size() && IsSeparator(data.at(k))) k++;
        t.tok << data.mid(i, j - i);
        t.sep << data.mid(j, k - j);
        i = k;
    }
    return t;
}

inline bool IsNumber(const QString &s)
{
    if(s.isEmpty()) return false;
    for(QChar c : s) if(!c.isDigit()) return false;
    return true;
}

/* Values of a data line that are node references (indices into Args).
   Null values (-1, 9999 for the rigidity node) are left out. */
inline QVector<int> NodeRefs(const QString &block, const QStringList &a)
{
    QVector<int> r;
    auto add = [&](int i, bool nullable = false, const QString &none = QString("-1"))
    {
        if(i >= a.size()) return;
        if(nullable && (a.at(i) == none || a.at(i).toDouble() == -1.0)) return;
        r << i;
    };
    static const QSet<QString> two = { "beams", "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2",
                                       "ropes", "triggers", "exhausts", "particles", "fusedrag", "animators" };
    static const QSet<QString> three = { "cameras", "props", "flexbodies", "flares", "flares2", "flares3",
                                         "turbojets", "screwprops", "cab" };
    static const QSet<QString> one = { "texcoords", "fixes", "contacters", "camerarail", "hooks", "ties", "ropables",
                                       "soundsources", "soundsources2" };
    if(two.contains(block)) { add(0); add(1); }
    else if(three.contains(block)) { add(0); add(1); add(2); }
    else if(one.contains(block)) add(0);
    else if(block == "cinecam") { for(int i=3; i<=10; i++) add(i); }
    else if(block == "wheels") { add(3); add(4); if(a.value(5) != "9999") add(5); add(8); }
    else if(block == "wheels2" || block == "meshwheels" || block == "meshwheels2" || block == "flexbodywheels")
    { add(4); add(5); if(a.value(6) != "9999") add(6); add(9); }
    else if(block == "wings") { for(int i=0; i<8; i++) add(i); }
    else if(block == "airbrakes") { for(int i=0; i<4; i++) add(i); }
    else if(block == "videocamera") { add(0); add(1); add(2); add(3, true); add(4, true); }
    else if(block == "turboprops") { add(0); add(1); add(2); add(3); add(4, true); add(5, true); }
    else if(block == "turboprops2" || block == "pistonprops") { add(0); add(1); add(2); add(3); add(4, true); add(5, true); add(6, true); }
    else if(block == "rotators" || block == "rotators2") { for(int i=0; i<10; i++) add(i); }
    else if(block == "railgroups" || block == "lockgroups") { for(int i=1; i<a.size(); i++) add(i); }
    else if(block == "collisionboxes") { for(int i=0; i<a.size(); i++) add(i); }
    else if(block == "slidenodes")
    {
        add(0);
        for(int i=1; i<a.size(); i++)
        {
            const QChar c = a.at(i).isEmpty() ? QChar() : a.at(i).at(0).toUpper();
            if(c == 'S' || c == 'B' || c == 'T' || c == 'R' || c == 'G' || c == 'D' || c == 'C') break;
            add(i);
        }
    }
    return r;
}

/* Node references of directive lines (forvert, extcamera) */
inline QVector<int> DirectiveNodeRefs(const QString &keyword, const QStringList &a)
{
    QVector<int> r;
    if(keyword == "forvert") { for(int i=1; i<=3 && i<a.size(); i++) r << i; }
    else if(keyword == "extcamera" && a.size() > 2) r << 2;
    return r;
}

/* Sections whose lines RoR puts into the current detacher_group */
inline bool InDetacherGroup(const QString &section)
{
    static const QSet<QString> s = { "beams", "shocks", "shocks2", "shocks3", "hydros", "commands", "commands2", "animators",
                                     "triggers", "ropes", "ties", "nodes", "nodes2" };
    return s.contains(section);
}

/* The detacher_group behind a line, group: the one in front of it */
inline int DetacherAfter(const QString &line, int group)
{
    QString kw;
    if(Keyword(line, &kw) != Directive || kw != "detacher_group") { return group; }
    const QString value = Args(line).value(1);
    if(value.isEmpty()) { return group; }
    static const QRegularExpression rx("^[+-]?\\d+");      //"end": 0
    return rx.match(value).captured(0).toInt();
}
inline QString DetacherLine(int group) { return group ? QString("detacher_group %1").arg(group) : QString("detacher_group end"); }

/* Lines that name the n-th flare, wheel or axle: section, the values with a
   number, the first number, the counted sections in RoR's order (flares and
   flares2 are one list for RoR) */
struct NumberedRef { QString section; QVector<int> values; int first; QVector<QStringList> targets; };
inline const QVector<NumberedRef> &NumberedRefs()
{
    static const QVector<NumberedRef> r = {
        {"materialflarebindings", {0}, 0, {{"flares", "flares2"}, {"flares3"}}},
        {"wheeldetachers", {0}, 0, {{"wheels"}, {"wheels2"}, {"meshwheels"}, {"meshwheels2"}, {"flexbodywheels"}}},
        {"interaxles", {0, 1}, 1, {{"axles"}}},
        {"transfercase", {0, 1}, 1, {{"axles"}}},
    };
    return r;
}
/* Lines of the counted elements in the order of their numbers */
inline QVector<int> NumberedLines(const QVector<LineInfo> &info, const NumberedRef &ref)
{
    QVector<int> out;
    for(const QStringList &t : ref.targets)
        for(int i=0; i<info.size(); i++) { if(info.at(i).data && t.contains(info.at(i).block)) { out << i; } }
    return out;
}

/* Nodes a line generates (RoR's SequentialImporter): wheels and cinecams */
inline int GeneratedNodes(const QString &block, const QStringList &a)
{
    if(block == "cinecam") return a.size() >= 11 ? 1 : 0;
    if(block == "wheels") return a.size() > 2 ? 2*qMax(0, a.at(2).toInt()) : 0;
    if(block == "wheels2" || block == "flexbodywheels") return a.size() > 3 ? 4*qMax(0, a.at(3).toInt()) : 0;
    if(block == "meshwheels" || block == "meshwheels2") return a.size() > 3 ? 2*qMax(0, a.at(3).toInt()) : 0;
    return 0;
}

/* forset node list "1-5, 7, 9-12" <-> numbers */
inline QVector<int> ForsetNodes(const QString &line)
{
    QVector<int> out;
    QString s = DataPart(line);
    s = s.mid(s.indexOf("forset", 0, Qt::CaseInsensitive) + 6);
    const QStringList items = s.split(',', Qt::SkipEmptyParts);
    for(QString item : items)
    {
        item = item.trimmed();
        while(!item.isEmpty() && (item.at(0) == ':' || item.at(0).isSpace())) item.remove(0, 1);
        if(item.isEmpty()) continue;
        const int dash = item.indexOf('-');
        if(dash > 0)
        {
            const int a = item.left(dash).trimmed().toInt(), b = item.mid(dash + 1).trimmed().toInt();
            for(int k=a; k<=b && k-a < 100000; k++) out << k;
        }
        else out << item.toInt();
    }
    return out;
}

inline QString ForsetText(const QVector<int> &nodes)
{
    QStringList parts;
    for(int i=0; i<nodes.size(); )
    {
        int j = i;
        while(j + 1 < nodes.size() && nodes.at(j + 1) == nodes.at(j) + 1) j++;
        parts << (j > i ? QString("%1-%2").arg(nodes.at(i)).arg(nodes.at(j)) : QString::number(nodes.at(i)));
        i = j + 1;
    }
    return parts.join(", ");
}

/* ===== What may be written into a file (the same rules everywhere) ===== */

/* One value: a separator would split it, ';' starts a comment */
inline bool IsValue(const QString &value)
{
    for(const QChar c : value) { if(IsSeparator(c) || c == ';') { return false; } }
    return true;
}

/* Name for a named node (nodes2); empty: fine. A number would be taken for
   the node at that position, a keyword would start another section. */
inline QString NodeNameProblem(const QString &name)
{
    if(name.isEmpty()) { return QStringLiteral("a node needs a name"); }
    if(!IsValue(name)) { return QStringLiteral("no blanks and no , : | ; in a node name"); }
    if(!name.at(0).isLetter() && name.at(0) != '_') { return QStringLiteral("a node name must start with a letter"); }
    if(Keyword(name) != NoKeyword || Keyword(name + ", 0") != NoKeyword) { return QStringLiteral("this is a keyword of the file format"); }
    return QString();
}

/* Letters of an option field that RoR does not know */
inline QString UnknownOptions(const QString &options, const QString &known)
{
    QString bad;
    for(const QChar c : options) { if(!known.contains(c) && !bad.contains(c)) { bad += c; } }
    return bad;
}

/* Options and load weight of a node ("l 50"); empty: fine */
inline QString NodeOptionsProblem(const QString &text)
{
    if(text.contains(';')) { return QStringLiteral("no ; in the options"); }
    const QStringList a = Args(text);
    const QString known = QStringLiteral("nmfxychebpLl");
    const QString bad = UnknownOptions(a.value(0), known);
    if(!bad.isEmpty()) { return QStringLiteral("unknown node option %1 (RoR knows %2)").arg(bad, known); }
    if(a.size() < 2) { return QString(); }
    if(!a.at(0).contains('l')) { return QStringLiteral("the load weight needs option l"); }
    bool ok = false;
    a.at(1).toFloat(&ok);
    return ok ? QString() : QStringLiteral("the load weight is not a number");
}

/* Options and extension limit of a beam ("s, 4"); empty: fine */
inline QString BeamOptionsProblem(const QString &text)
{
    if(text.contains(';')) { return QStringLiteral("no ; in the options"); }
    const QStringList a = Args(text);
    const QString known = QStringLiteral("virs");
    const QString bad = UnknownOptions(a.value(0), known);
    if(!bad.isEmpty()) { return QStringLiteral("unknown beam option %1 (RoR knows %2)").arg(bad, known); }
    if(a.size() < 2 || !a.at(0).contains('s')) { return QString(); }
    bool ok = false;
    a.at(1).toInt(&ok);
    return ok ? QString() : QStringLiteral("RoR reads the support limit as a whole number");
}

/* Line of the vehicle name: the first one that is not blank or a comment */
inline int TitleLine(const QStringList &lines)
{
    for(int i=0; i<lines.size(); i++)
    {
        const QString t = lines.at(i).trimmed();
        if(!t.isEmpty() && !IsComment(t)) { return i; }
    }
    return -1;
}

/* RoR reads UTF-8 and turns every other byte into '?'. Old files in Latin-1
   stay as they are, byte by byte, as long as their characters fit. */
inline QString DecodeFile(const QByteArray &bytes, bool &utf8)
{
    const QString s = QString::fromUtf8(bytes);
    utf8 = (s.toUtf8() == bytes);
    return utf8 ? s : QString::fromLatin1(bytes);
}
inline QByteArray EncodeFile(const QString &text, bool utf8)
{
    for(const QChar c : text) { if(c.unicode() > 0xFF) { utf8 = true; } }
    return utf8 ? text.toUtf8() : text.toLatin1();
}

} // namespace RoRSyntax

#endif // RORSYNTAX_H
