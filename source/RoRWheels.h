#ifndef RORWHEELS_H
#define RORWHEELS_H

#include "RoRSections.h"
#include <QMap>

/* Wheel types of Rigs of Rods and how a wheel of one type becomes one of
   another. The values are named by their labels in RoRSections.h. */
namespace RoRWheels
{

inline const QStringList &Types()
{
    static const QStringList t = {"wheels", "wheels2", "meshwheels", "meshwheels2", "flexbodywheels"};
    return t;
}
inline bool IsType(const QString &section) { return Types().contains(section); }
/* Types that build a ring of nodes for the rim and one for the tire */
inline bool TwoRings(const QString &type) { return type == "wheels2" || type == "flexbodywheels"; }

inline QString About(const QString &type)
{
    if(type == "wheels") { return QObject::tr("simple wheel, one ring of nodes, drawn with two materials"); }
    if(type == "wheels2") { return QObject::tr("rim and tire with their own springs, tire pressure can be changed in the game"); }
    if(type == "meshwheels") { return QObject::tr("like wheels, the rim is a mesh"); }
    if(type == "meshwheels2") { return QObject::tr("like meshwheels, the tread takes its springs from set_beam_defaults"); }
    return QObject::tr("rim and tire with their own springs, both are meshes");
}

/* Mass of the lightest tire node (ActorSpawner: ProcessWheel, ProcessWheel2,
   ProcessFlexBodyWheel). The drive and the brakes act on these nodes: the
   lighter they are, the sooner a wheel starts to swing and breaks. */
inline double LightestNode(const QString &type, double mass, int rays)
{
    if(rays <= 0) { return 0.0; }
    if(type == "wheels2") { return 0.33*mass/(2.0*rays); }
    if(type == "flexbodywheels") { return mass/(4.0*rays); }
    return mass/(2.0*rays);
}

using Values = QMap<QString, QString>;

inline Values Read(const QString &type, const QStringList &args)
{
    Values v;
    const RoRSectionDef d = RoRSyntax::Section(type, args);
    for(int i=0; i<d.fields.size() && i<args.size(); i++) { v.insert(d.fields.at(i).label, args.at(i)); }
    return v;
}

inline QString Number(double v, int decimals)
{
    QString s = QString::number(v, 'f', decimals);
    while(s.contains('.') && s.endsWith('0')) { s.chop(1); }
    if(s.endsWith('.')) { s += '0'; }
    return s;
}

/* The same wheel as another type. What the new type needs and the old one
   has not gets a starting value; meshes stay empty when there is none. */
inline Values Convert(const Values &from, const QString &type, const QString &to)
{
    if(type == to) { return from; }
    Values v;
    for(const char *same : {"Width", "Rays", "Node 1", "Node 2", "Rigidity node", "Braking", "Propulsion", "Arm node"})
    {
        v.insert(same, from.value(same));
    }
    const QString radius = type == "wheels" ? from.value("Radius") : from.value("Tire radius");
    if(to == "wheels") { v.insert("Radius", radius); }
    else
    {
        v.insert("Tire radius", radius);
        v.insert("Rim radius", type == "wheels" ? Number(radius.toDouble()*0.536, 3) : from.value("Rim radius"));
    }

    /* One ring -> two rings: the mass is spread over twice as many nodes, so
       the wheel gets heavier. The spring of the wheel becomes the one of the
       tire, the rim is hard. */
    const double mass = from.value("Mass").toDouble();
    const bool two = TwoRings(to), was = TwoRings(type);
    v.insert("Mass", two == was ? from.value("Mass") : Number(two ? mass*1.6 : mass/1.6, 1));
    const QString spring = from.value(was ? "Tire spring" : "Spring"), damping = from.value(was ? "Tire damping" : "Damping");
    if(two)
    {
        v.insert("Tire spring", spring);
        v.insert("Tire damping", damping);
        v.insert("Rim spring", was ? from.value("Rim spring") : Number(qMax(900000.0, spring.toDouble()), 1));
        v.insert("Rim damping", was ? from.value("Rim damping") : QString("200.0"));
    }
    else
    {
        v.insert("Spring", spring);
        v.insert("Damping", damping);
    }

    const QString rim = from.contains("Mesh") ? from.value("Mesh") : from.value("Rim mesh");
    const QString band = from.contains("Material") ? from.value("Material") : from.value("Band material", "tracks/wheelband1");
    if(to == "wheels" || to == "wheels2")
    {
        v.insert("Face material", from.value("Face material", "tracks/wheelface"));
        v.insert("Band material", band);
    }
    else
    {
        v.insert("Side", from.value("Side"));
        if(to == "flexbodywheels") { v.insert("Rim mesh", rim); v.insert("Tire mesh", QString()); }
        else { v.insert("Mesh", rim); v.insert("Material", band); }
    }
    return v;
}

/* The line of a wheel; missing: labels of the values it still needs */
inline QString Line(const QString &type, const Values &v, QStringList *missing = nullptr)
{
    QStringList out;
    for(const RoRFieldDef &f : RoRSyntax::Section(type, QStringList()).fields)
    {
        const QString value = v.value(f.label).trimmed();
        if(missing && (value.isEmpty() || !RoRSyntax::ValueProblem(f, value).isEmpty())) { *missing << f.label; }
        out << value;
    }
    return out.join(", ");
}

/* Lines of all wheels in the order RoR numbers them (wheeldetachers, axles) */
inline QVector<int> Order(const QVector<RoRSyntax::LineInfo> &info)
{
    for(const RoRSyntax::NumberedRef &ref : RoRSyntax::NumberedRefs())
    {
        if(ref.section == "wheeldetachers") { return RoRSyntax::NumberedLines(info, ref); }
    }
    return QVector<int>();
}

}

#endif // RORWHEELS_H
