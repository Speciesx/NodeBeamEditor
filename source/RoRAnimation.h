#ifndef RORANIMATION_H
#define RORANIMATION_H

/* add_animation: the movement of a prop, as RoR reads it (RigDef_Parser.cpp
   ParseDirectiveAddAnimation) and moves it (GfxActor.cpp CalcPropAnimation,
   UpdatePropAnimations):
       add_animation ratio, lower limit, upper limit, source: a|b, mode: c, ...
   Split at the commas. It belongs to the last prop above it. RoR has no
   comments behind values here and wants small letters.
   The ONE place for this: the Meshes tab, the preview in 3D and the Checks. */

#include "RoRSyntax.h"
#include "RoREvents.h"

namespace RoRSyntax
{

/* What moves a prop. lo, hi: RoR's value at the start and the end of the way
   (it is multiplied with the ratio); numbered: "gear" -> gear1, gear2, ... */
struct AnimSource { QString id, label, group; double lo, hi; QString loText, hiText; bool numbered; };

inline const QVector<AnimSource> &AnimSources()
{
    static const QVector<AnimSource> s = {
        {"steeringwheel", "Steering wheel", "Driving", -1, 1, "left", "right", false},
        {"brakes", "Brake pedal", "Driving", 0, -1, "released", "pressed", false},
        {"accel", "Accelerator", "Driving", 0, -1, "released", "pressed", false},
        {"clutch", "Clutch pedal", "Driving", 0, -1, "released", "pressed", false},
        {"parking", "Parking brake", "Driving", 0, -1, "off", "on", false},
        {"signalstalk", "Turn signal", "Driving", 1, -1, "left", "right", false},
        {"difflock", "Differential lock", "Driving", 0, 1, "open", "locked (split: half)", false},
        //RoR: 3 x speed in m/s / highest speed of the speedometer in km/h
        {"speedo", "Speed", "Gauges", 0, -3.0/3.6, "0", "highest speed", false},
        {"tacho", "Rev counter", "Gauges", 0, -1, "0", "max. rpm", false},
        {"turbo", "Boost", "Gauges", 0, -1, "0", "20 psi", false},
        {"torque", "Torque", "Gauges", 0, -1, "0", "full", false},
        {"ignition", "Ignition", "Gauges", 0, 1, "off", "on", false},
        {"heading", "Compass", "Gauges", -0.5, 0.5, "-180\xC2\xB0", "180\xC2\xB0", false},
        {"roll", "Roll", "Gauges", -1, 1, "-180\xC2\xB0", "180\xC2\xB0", false},
        {"pitch", "Pitch", "Gauges", -1, 1, "-90\xC2\xB0", "90\xC2\xB0", false},
        {"shifterman1", "Left - right", "Gear lever", 1, -3, "R", "gear 7 / 8", false},
        {"shifterman2", "Forward - back", "Gear lever", 0, 1, "gear 2, 4, ...", "R, gear 1, 3, ...", false},
        {"sequential", "Sequential", "Gear lever", -1, 1, "down", "up", false},
        //-(gear + 2)/(gears + 2), here with 5 gears
        {"shifterlin", "Linear", "Gear lever", -1.0/7.0, -1, "R", "highest gear", false},
        {"autoshifterlin", "Automatic", "Gear lever", -1.0/3.0, -1, "R", "D", false},
        {"gear", "One gear", "Gear lever", 0, 1, "other gear", "this gear", true},
        {"gearreverse", "Reverse gear", "Gear lever", 0, 1, "other gear", "R", false},
        {"gearneutral", "Neutral", "Gear lever", 0, 1, "other gear", "N", false},
        {"airspeed", "Airspeed", "Aircraft", 0, -1, "0", "100 kt", false},
        {"vvi", "Climb rate", "Aircraft", 1, -1, "-6000 ft/min", "6000 ft/min", false},
        {"altimeter100k", "Altimeter 100,000 ft", "Aircraft", 0, -1, "0", "100,000 ft", false},
        {"altimeter10k", "Altimeter 10,000 ft", "Aircraft", 0, -1, "0", "10,000 ft", false},
        {"altimeter1k", "Altimeter 1,000 ft", "Aircraft", 0, -1, "0", "1,000 ft", false},
        {"aoa", "Angle of attack", "Aircraft", 1, -1, "-25\xC2\xB0", "25\xC2\xB0", false},
        {"aileron", "Stick left - right", "Aircraft", -1, 1, "left", "right", false},
        {"elevator", "Stick forward - back", "Aircraft", -1, 1, "one end", "other end", false},
        {"rudderair", "Rudder pedals", "Aircraft", -1, 1, "left", "right", false},
        {"flap", "Flaps", "Aircraft", 0, -1, "up", "full", false},
        {"airbrake", "Airbrake", "Aircraft", 0, -1, "in", "out", false},
        {"throttle", "Throttle of engine", "Aircraft engine", 0, -1, "0", "full", true},
        {"rpm", "Rpm of engine", "Aircraft engine", 0, -1, "0", "110 %", true},
        {"aerotorq", "Torque of engine", "Aircraft engine", 0, 1, "0", "120 %", true},
        {"aeropit", "Propeller pitch", "Aircraft engine", 0, 1, "0\xC2\xB0", "120\xC2\xB0", true},
        {"aerostatus", "Status of engine", "Aircraft engine", 0, 1, "off", "failed (running: half)", true},
        {"rudderboat", "Rudder", "Boat", -1, 1, "one end", "other end", false},
        {"throttleboat", "Throttle", "Boat", -1, 1, "reverse", "ahead", false},
        {"event", "Key", "Other", 0, 1, "off", "on", false},
        {"dashboard", "Dashboard value", "Other", 0, 1, "0 / off", "1 / on", false},
        {"permanent", "Always", "Other", 1, 1, "", "", false}
    };
    return s;
}

/* "gear3" -> "gear", 3; the plain names go first (gearreverse) */
inline const AnimSource *FindAnimSource(const QString &text, int *number = nullptr)
{
    if(number) { *number = 0; }
    for(const AnimSource &s : AnimSources()) { if(!s.numbered && s.id == text) { return &s; } }
    for(const AnimSource &s : AnimSources())
    {
        if(!s.numbered || !text.startsWith(s.id)) { continue; }
        bool ok = false;
        const int n = text.mid(s.id.size()).toInt(&ok);
        if(!ok || n < 1) { continue; }
        if(number) { *number = n; }
        return &s;
    }
    return nullptr;
}

inline const QStringList &AnimModes()
{
    static const QStringList m = {"x-rotation", "y-rotation", "z-rotation", "x-offset", "y-offset", "z-offset"};
    return m;
}
inline const QStringList &AnimWords()
{
    static const QStringList w = {"autoanimate", "noflip", "bounce", "eventlock"};
    return w;
}

/* Values of the dashboard (DashBoardManager.cpp) that are numbers or on / off */
inline const QStringList &DashboardLinks()
{
    static const QStringList links = []()
    {
        QStringList l = {"engine_ignition", "engine_running", "engine_off", "engine_battery", "engine_clutch_warning", "parkingbrake", "locked",
            "low_pressure", "cruisecontrol_active", "roll_corr_active", "headlights", "highbeams", "foglights", "sidelights", "brake_lights",
            "reverse_light", "beacons", "lights", "signal_turnleft", "signal_turnright", "signal_warning"};
        for(int i=1; i<=10; i++) { l << QString("custom_light%1").arg(i); }
        for(int i=0; i<6; i++) { l << QString("aeroengine_failed_%1").arg(i); }
        l << "rpm" << "speedo_kph" << "speedo_mph" << "engine_turbo" << "engine_gear" << "engine_num_gear" << "engine_auto_gear" << "engine_clutch"
          << "brake" << "accelerator" << "roll" << "roll_corr" << "pitch" << "tractioncontrol_mode" << "antilockbrake_mode" << "ties_mode"
          << "water_depth" << "water_speed" << "airspeed" << "altitude" << "odometer_total" << "odometer_user"
          << "guisetting_tacho_rpm" << "guisetting_speedo_kph";
        for(const char *n : {"screw_throttle_", "screw_steer_", "aeroengine_throttle_", "aeroengine_rpm_", "wing_aoa_"})
        {
            for(int i=0; i<6; i++) { l << QString::fromLatin1(n) + QString::number(i); }
        }
        return l;
    }();
    return links;
}

inline const InputEvent *FindEvent(const QString &name)
{
    for(const InputEvent &e : InputEvents) { if(name == QLatin1String(e.name)) { return &e; } }
    return nullptr;
}

/* One add_animation line. A change touches only its own part, the rest of
   the line keeps its look (columns, order, words the editor does not know). */
struct Animation
{
    QString head;                 //"add_animation " as it is in the file
    QStringList parts;            //between the commas; 0-2 ratio, lower, upper limit
    QString comment;              //";..." at the end (RoR would read it as part of the last value)

    static Animation Parse(const QString &line)
    {
        Animation a;
        int at = 0;
        while(at < line.size() && line.at(at).isSpace()) { at++; }
        at = qMin(int(line.size()), at + 14);      //RoR: 14 characters, "add_animation "
        a.head = line.left(at);
        QString data = line.mid(at);
        const int c = data.indexOf(';');
        if(c >= 0) { a.comment = data.mid(c); data.truncate(c); }
        a.parts = data.split(',', Qt::SkipEmptyParts);         //like Ogre's split
        if(!a.parts.isEmpty() && a.parts.last().trimmed().isEmpty()) { a.parts.removeLast(); }   //blanks at the end
        if(c >= 0 && !a.parts.isEmpty()) { while(a.parts.last().at(a.parts.last().size() - 1).isSpace()) { a.parts.last().chop(1); } }
        return a;
    }
    QString Join() const { return head + parts.join(QLatin1String(",")); }   //without the comment: it gets its own line

    QString Number(int i) const { return parts.value(i).trimmed(); }
    double Value(int i) const { return Number(i).toDouble(); }
    void SetNumber(int i, const QString &value)
    {
        while(parts.size() <= i) { parts << QString(parts.isEmpty() ? "0" : " 0"); }
        QString lead;
        for(const QChar ch : parts.at(i)) { if(!ch.isSpace()) { break; } lead += ch; }
        parts[i] = lead + value;
    }
    /* "source: a|b" -> a, b (all parts with this name together) */
    QStringList Option(const QString &name) const
    {
        QStringList out;
        for(int i=3; i<parts.size(); i++)
        {
            const QStringList e = parts.at(i).split(':', Qt::SkipEmptyParts);
            if(e.size() != 2 || e.at(0).trimmed() != name) { continue; }
            for(const QString &v : e.at(1).split('|', Qt::SkipEmptyParts)) { out << v.trimmed(); }
        }
        return out;
    }
    QString Text(const QString &name) const { return Option(name).join(QLatin1String("|")); }
    void SetOption(const QString &name, const QString &value)
    {
        bool done = value.isEmpty();
        for(int i=3; i<parts.size(); i++)
        {
            if(parts.at(i).section(':', 0, 0).trimmed() != name || !parts.at(i).contains(':')) { continue; }
            if(done) { parts.removeAt(i--); continue; }
            int k = parts.at(i).indexOf(':') + 1;
            while(k < parts.at(i).size() && parts.at(i).at(k).isSpace()) { k++; }
            parts[i] = parts.at(i).left(k) + value;
            done = true;
        }
        if(!done) { Fill(); parts << QString(" " + name + ": " + value); }
    }
    bool Has(const QString &word) const
    {
        for(int i=3; i<parts.size(); i++) { if(parts.at(i).trimmed() == word) { return true; } }
        return false;
    }
    void Set(const QString &word, bool on)
    {
        if(on == Has(word)) { return; }
        if(on) { Fill(); parts << QString(" " + word); return; }
        for(int i=parts.size()-1; i>=3; i--) { if(parts.at(i).trimmed() == word) { parts.removeAt(i); } }
    }
    void Fill() { while(parts.size() < 3) { parts << QString(parts.isEmpty() ? "0" : " 0"); } }

    bool Turns() const { return Text("mode").contains("-rotation"); }
    bool Shifts() const { return Text("mode").contains("-offset"); }
};

/* What RoR takes an animation line for that would not work */
inline QStringList AnimationProblems(const QString &line, bool *skipped = nullptr)
{
    QStringList out;
    const Animation a = Animation::Parse(line);
    if(skipped) { *skipped = false; }
    if(a.parts.size() < 4)
    {
        if(skipped) { *skipped = true; }
        out << QString("%1 of 4 values, RoR skips the line").arg(a.parts.size());
        return out;
    }
    static const char *names[] = {"Ratio", "Lower limit", "Upper limit"};
    for(int i=0; i<3; i++)
    {
        bool ok = false;
        a.Number(i).toDouble(&ok);
        if(!ok) { out << QString("%1 '%2': not a number").arg(QString::fromLatin1(names[i]), a.Number(i)); }
    }
    if(a.Value(0) == 0.0) { out << QStringLiteral("Ratio 0: the prop does not move"); }
    if(!a.comment.isEmpty() && !line.left(line.indexOf(';')).trimmed().endsWith(',')) { out << QStringLiteral("RoR has no comments here, it loses the last value in front of the ;"); }
    for(int i=3; i<a.parts.size(); i++)
    {
        const QString p = a.parts.at(i).trimmed();
        const QStringList e = p.split(':', Qt::SkipEmptyParts);
        const QString key = e.value(0).trimmed();
        const bool option = e.size() == 2 && (key == "source" || key == "mode" || key == "event" || key == "link");
        if(!option && !(e.size() == 1 && AnimWords().contains(key))) { out << QString("RoR does not know '%1'").arg(p); continue; }
        if(e.size() == 1) { continue; }
        const QStringList v = e.at(1).split('|', Qt::SkipEmptyParts);
        for(int k=0; k<v.size(); k++)
        {
            const QString t = v.at(k).trimmed();
            if(key == "mode" && !AnimModes().contains(t)) { out << QString("RoR does not know the movement '%1'").arg(t); }
            if(key != "source") { continue; }
            const AnimSource *s = FindAnimSource(t);
            if(!s) { out << QString("RoR does not know the source '%1'").arg(t); }
            //RoR compares these with the whole text behind "source:"
            else if(s->numbered && k > 0) { out << QString("RoR reads '%1' only as the first source").arg(t); }
        }
    }
    const QStringList sources = a.Option("source");
    if(sources.isEmpty()) { out << QStringLiteral("no source, the prop does not move"); }
    if(a.Option("mode").isEmpty()) { out << QStringLiteral("no mode, the prop does not move"); }
    if(sources.contains("event"))
    {
        const QString ev = a.Text("event").toUpper();
        if(ev.isEmpty()) { out << QStringLiteral("source event without event: NAME, the prop does not move"); }
        else if(!FindEvent(ev)) { out << QString("RoR does not know the event '%1'").arg(ev); }
    }
    if(sources.contains("dashboard") && a.Text("link").isEmpty()) { out << QStringLiteral("source dashboard without link: name, the prop does not move"); }
    const double lower = a.Value(1), upper = a.Value(2);
    if(!a.Has("autoanimate"))
    {
        //RoR compares the limits with 0 then and turns the prop to them
        if(a.Turns() && !sources.contains("sequential") && (lower > 0.0 || upper < 0.0)) { out << QStringLiteral("limits work only with autoanimate, here they turn the prop away: use 0, 0"); }
    }
    else if(a.Has("bounce") && !a.Has("noflip")) { out << QStringLiteral("bounce works only together with noflip"); }
    int offsets = 0;
    for(const QString &m : a.Option("mode")) { if(m.endsWith("-offset")) { offsets++; } }
    if(offsets > 1) { out << QStringLiteral("several offsets in one line all start at the place of the last one: use a line for each"); }
    return out;
}

/* The movement in the game, for the preview (GfxActor::UpdatePropAnimations).
   turn, shift: what autoanimate has added up; bounce: its direction */
struct AnimState { double turn[3] = {0, 0, 0}, shift[3] = {0, 0, 0}, bounce = 1.0; };

inline void Animate(const Animation &a, double value, double seconds, const double *rot0, const double *off0, AnimState &st, double *rot, double *off)
{
    const QStringList modes = a.Option("mode");
    const bool autoanimate = a.Has("autoanimate"), noflip = a.Has("noflip"), bounce = a.Has("bounce");
    double move = value*a.Value(0);
    if(bounce) { move *= st.bounce; }
    const double step = move*seconds*2000.0;
    double lower = a.Value(1), upper = a.Value(2);
    bool turns = false, shifts = false, on[6];
    for(int k=0; k<6; k++)
    {
        on[k] = modes.contains(AnimModes().at(k));
        if(!on[k]) { continue; }
        (k < 3 ? turns : shifts) = true;
        if(!autoanimate) { continue; }
        const double start = k < 3 ? rot0[k] : off0[k - 3], wide = k < 3 ? 180.0 : 10.0;
        lower = a.Value(1) == 0.0 ? -wide : a.Value(1) + start;
        upper = a.Value(2) == 0.0 ? wide : a.Value(2) + start;
    }
    auto limit = [&](double &v) -> bool
    {
        bool hit = false;
        for(int side=0; side<2; side++)
        {
            if(side == 0 ? v <= upper : v >= lower) { continue; }
            if(noflip) { v = side == 0 ? upper : lower; st.bounce = -st.bounce; }
            else { v = side == 0 ? lower : upper; }
            hit = true;
        }
        return hit;
    };
    double add[3] = {0, 0, 0};
    for(int k=0; k<3; k++) { rot[k] = rot0[k] + st.turn[k]; off[k] = off0[k] + st.shift[k]; }
    if(turns)
    {
        double v = 0.0;
        for(int k=0; k<3; k++)
        {
            if(!on[k]) { continue; }
            if(autoanimate) { rot[k] += step; v = rot[k]; }
            else { add[k] = move; }
        }
        if(limit(v)) { for(int k=0; k<3; k++) { if(on[k]) { rot[k] = v; } } }
    }
    if(shifts)
    {
        double start = 0.0;
        for(int k=0; k<3; k++) { if(on[k + 3]) { start = off[k]; } }
        double v = start + step;
        if(autoanimate) { limit(v); }
        for(int k=0; k<3; k++)
        {
            if(!on[k + 3]) { continue; }
            if(autoanimate) { st.shift[k] = v - off0[k]; }
            off[k] = start + move;
        }
    }
    for(int k=0; k<3; k++)
    {
        if(autoanimate && turns) { st.turn[k] = rot[k] - rot0[k]; }
        rot[k] += add[k];
    }
}

} // namespace RoRSyntax

#endif // RORANIMATION_H
