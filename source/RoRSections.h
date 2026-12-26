#ifndef RORSECTIONS_H
#define RORSECTIONS_H

/* What the lines of each section of a Rigs of Rods vehicle hold: order, type
   and known values of the fields, how many RoR needs, how it splits them
   (RigDef_Parser.cpp). The ONE place for this: the edit window, the tables of
   the tabs, the "+ add" templates and the Checks all use it.
   nodes and beams have their own rules in RoRSyntax.h. */

#include "RoRSyntax.h"
#include "RoRAnimation.h"

/* type: n number, i whole number, b true/false, K command key, N node,
         M node or -1, e one of the options, o letters (each one of the
         options), s text
   options: "value - meaning"
   none: what RoR takes when the value is missing; written when a later value
   is set (RoR has no empty values: "a, , b" is a, b) */
struct RoRFieldDef { QString label; char type; QString group; QStringList options; QString none; };

struct RoRSectionDef
{
    QVector<RoRFieldDef> fields;
    int needed = 0;               //values RoR needs, with fewer it skips the line
    char split = ' ';             //' ' RoR's tokenizer, ',' only commas separate, 'l' slidenodes: blanks and commas
    //what may follow the fields: 0 nothing, N nodes, n numbers, w words ("name" or "name: value")
    char rest = 0;
    QString restLabel;
    QStringList words;            //rest w: "name", "name: n" (number), "name: i" (whole number), "name# " (1-9 behind it)
    int first = 0;                //directives: 1, value 0 is the keyword itself
    bool complete = false;        //RoR's own values for missing ones are no use: always write all fields
    bool known() const { return !fields.isEmpty() || rest != 0; }
};

struct RoRLineProblem
{
    int field = -1;               //index of the value, -1: the whole line
    bool skipped = false;         //RoR skips the line (else: takes a default)
    QString label, value, text;
    QString Message() const
    {
        return label.isEmpty() ? text : QString("%1 '%2': %3").arg(label, value, text);
    }
};

/* First words of a choice list ("1 - braked" -> "1") */
inline QStringList RoROptionKeys(const QStringList &options)
{
    QStringList keys;
    for(const QString &o : options) { keys << o.section(' ', 0, 0); }
    return keys;
}

namespace RoRSyntax
{

namespace Choice
{
    inline QStringList Bool() { return {"true", "false"}; }
    inline QStringList ZeroOne() { return {"0 - no", "1 - yes"}; }
    inline QStringList TurboVersion() { return {"1 - extra torque", "2 - boost pressure"}; }
    inline QStringList EngineType() { return {"t - truck", "c - car", "e - electric"}; }
    inline QStringList Side() { return {"l - left", "r - right"}; }
    inline QStringList Braking() { return {"0 - none", "1 - braked", "2 - braked, left steering brake", "3 - braked, right steering brake", "4 - braked, not by the parking brake"}; }
    inline QStringList Propulsion() { return {"0 - none", "1 - forward", "2 - backward"}; }
    inline QStringList Wing()
    {
        return {"n - fixed", "a - aileron right", "b - aileron left", "f - flap", "e - elevator", "r - rudder",
                "S - stabilator right", "T - stabilator left", "c - elevon right", "d - elevon left",
                "g - flaperon right", "h - flaperon left", "U - taileron right", "V - taileron left",
                "i - ruddervator right", "j - ruddervator left"};
    }
    inline QStringList Flare()
    {
        return {"f - headlight", "h - high beam", "g - fog light", "t - tail light", "b - brake light", "R - reverse light",
                "s - side light", "l - blinker left", "r - blinker right", "u - user", "d - dashboard"};
    }
}

/* Fields of a section or directive (lower case). a: the values of the line,
   for the few sections where one value decides about the next ones */
inline RoRSectionDef Section(const QString &s, const QStringList &a = QStringList())
{
    RoRSectionDef d;
    auto F = [&d](const QString &label, char type, const QString &group, const QString &none = QString(), const QStringList &options = QStringList())
    { d.fields.append({label, type, group, options, none}); };
    const QString N = "Nodes", G = "Geometry", D = "Drive and physics", L = "Look", P = "Position", O = "Options";
    auto nodes = [&](int count, const QString &label, const QString &group)
    { for(int i=1; i<=count; i++) { F(QString("%1 %2").arg(label).arg(i), 'N', group); } };
    auto axes = [&]() { F("Ref node", 'N', N); F("X node", 'N', N); F("Y node", 'N', N); };
    auto inertia = [&]()
    {
        F("Start delay", 'n', "Inertia", "0"); F("Stop delay", 'n', "Inertia", "0");
        F("Start function", 's', "Inertia", "-"); F("Stop function", 's', "Inertia", "-");
    };
    const QString shockCommon = "n - (nothing)";
    const QStringList metric = {"m - bounds in metres", "M - bounds in metres, length of the beam ignored"};

    /* ---- Wheels ---- */
    if(s == "wheels" || s == "wheels2" || s == "meshwheels" || s == "meshwheels2" || s == "flexbodywheels")
    {
        const bool mesh = s.startsWith("meshwheels"), flex = s == "flexbodywheels";
        if(s == "wheels") { F("Radius", 'n', G); }
        else if(s == "wheels2") { F("Rim radius", 'n', G); F("Tire radius", 'n', G); }
        else { F("Tire radius", 'n', G); F("Rim radius", 'n', G); }
        F("Width", 'n', G); F("Rays", 'i', G);
        F("Node 1", 'N', N); F("Node 2", 'N', N); F("Rigidity node", 'N', N);
        F("Braking", 'e', D, QString(), Choice::Braking()); F("Propulsion", 'e', D, QString(), Choice::Propulsion());
        F("Arm node", 'N', N); F("Mass", 'n', D);
        if(s == "wheels2") { F("Rim spring", 'n', D); F("Rim damping", 'n', D); F("Tire spring", 'n', D); F("Tire damping", 'n', D); }
        else if(flex) { F("Tire spring", 'n', D); F("Tire damping", 'n', D); F("Rim spring", 'n', D); F("Rim damping", 'n', D); }
        else { F("Spring", 'n', D); F("Damping", 'n', D); }
        if(mesh || flex) { F("Side", 'e', L, QString(), Choice::Side()); }
        if(mesh) { F("Mesh", 's', L); F("Material", 's', L); }
        else if(flex) { F("Rim mesh", 's', L); F("Tire mesh", 's', L); }
        else { F("Face material", 's', L); F("Band material", 's', L); }
        d.needed = flex ? 16 : d.fields.size();
    }
    else if(s == "wheeldetachers") { F("Wheel number (from 0)", 'i', D); F("Detacher group", 'i', D); d.needed = 2; }
    /* ---- Suspension and hydraulics ---- */
    else if(s == "shocks")
    {
        nodes(2, "Node", N);
        F("Spring", 'n', "Physics"); F("Damping", 'n', "Physics"); F("Short bound", 'n', "Physics");
        F("Long bound", 'n', "Physics"); F("Precompression", 'n', "Physics");
        F("Options", 'o', "Physics", "n", {"i - invisible", "L - active, left", "R - active, right", "m - bounds in metres", shockCommon, "v - (nothing)"});
        d.needed = 7;
    }
    else if(s == "shocks2")
    {
        nodes(2, "Node", N);
        F("Spring in", 'n', "Compression"); F("Damping in", 'n', "Compression");
        F("Progressive spring in", 'n', "Compression"); F("Progressive damping in", 'n', "Compression");
        F("Spring out", 'n', "Rebound"); F("Damping out", 'n', "Rebound");
        F("Progressive spring out", 'n', "Rebound"); F("Progressive damping out", 'n', "Rebound");
        F("Short bound", 'n', "Limits"); F("Long bound", 'n', "Limits"); F("Precompression", 'n', "Limits");
        F("Options", 'o', "Limits", "n", QStringList{"i - invisible", "s - soft bump bounds"} + metric + QStringList{shockCommon, "v - (nothing)"});
        d.needed = 13;
    }
    else if(s == "shocks3")
    {
        nodes(2, "Node", N);
        F("Spring in", 'n', "Compression"); F("Damping in", 'n', "Compression"); F("Damping in slow", 'n', "Compression");
        F("Split velocity in", 'n', "Compression"); F("Damping in fast", 'n', "Compression");
        F("Spring out", 'n', "Rebound"); F("Damping out", 'n', "Rebound"); F("Damping out slow", 'n', "Rebound");
        F("Split velocity out", 'n', "Rebound"); F("Damping out fast", 'n', "Rebound");
        F("Short bound", 'n', "Limits"); F("Long bound", 'n', "Limits"); F("Precompression", 'n', "Limits");
        F("Options", 'o', "Limits", "n", QStringList{"i - invisible"} + metric + QStringList{shockCommon, "v - (nothing)"});
        d.needed = 15;
    }
    else if(s == "hydros")
    {
        nodes(2, "Node", N); F("Lengthening factor", 'n', "Hydro");
        F("Options", 'o', "Hydro", "n", {"n - steering (normal)", "j - invisible", "i - invisible, steering", "s - off at high speed", "a - aileron", "r - rudder",
                                    "e - elevator", "u - aileron and elevator", "v - aileron (inverted) and elevator", "x - aileron and rudder",
                                    "y - aileron (inverted) and rudder", "g - elevator and rudder", "h - elevator (inverted) and rudder"});
        inertia();
        d.needed = 3;
    }
    else if(s == "commands" || s == "commands2")
    {
        nodes(2, "Node", N);
        if(s == "commands") { F("Rate", 'n', "Command"); }
        else { F("Shorten rate", 'n', "Command"); F("Lengthen rate", 'n', "Command"); }
        F("Short bound", 'n', "Command"); F("Long bound", 'n', "Command");
        F("Key short", 'K', "Keys"); F("Key long", 'K', "Keys");
        F("Options", 'o', "Keys", "n", {"n - (nothing)", "i - invisible", "r - rope", "c - centers itself", "f - not faster with more rpm",
                                   "p - one press", "o - one press, centers itself"});
        F("Description", 's', "Keys", "-");
        inertia();
        F("Affect engine", 'n', "Engine", "1"); F("Needs engine", 'b', "Engine", "true", Choice::Bool()); F("Plays sound", 'b', "Engine", "true", Choice::Bool());
        d.needed = s == "commands" ? 7 : 8;
    }
    else if(s == "animators")
    {
        nodes(2, "Node", N); F("Factor", 'n', "Animator");
        d.split = ','; d.needed = 4; d.rest = 'w'; d.restLabel = "Options, separated by |";
        d.words = QStringList{"vis", "inv", "airspeed", "vvi", "altimeter100k", "altimeter10k", "altimeter1k", "aoa", "flap", "airbrake", "roll", "pitch",
                   "brakes", "accel", "clutch", "speedo", "tacho", "turbo", "parking", "shifterman1", "shifterman2", "sequential", "shifterlin",
                   "torque", "difflock", "rudderboat", "throttleboat", "throttle#", "rpm#", "aerotorq#", "aeropit#", "aerostatus#",
                   "shortlimit: n", "longlimit: n"};
    }
    else if(s == "triggers")
    {
        nodes(2, "Node", N); F("Contraction limit", 'n', "Trigger"); F("Expansion limit", 'n', "Trigger");
        F("Key short", 'K', "Trigger"); F("Key long", 'K', "Trigger");
        F("Options", 'o', "Trigger", QString(), {"i - invisible", "c - command style bounds", "x - off at the start", "b - blocks command keys", "B - blocks triggers",
                                      "A - blocks triggers, inverted", "s - swaps command numbers", "h - unlocks a hook group", "H - locks a hook group",
                                      "t - continuous (0 to 1)", "E - engine trigger"});
        F("Boundary timer", 'n', "Trigger", "1");
        d.needed = 6;
    }
    else if(s == "rotators" || s == "rotators2")
    {
        nodes(2, "Axis node", N); nodes(4, "Base node", "Base plate"); nodes(4, "Rotating node", "Rotating plate");
        F("Rate", 'n', "Rotator"); F("Key left", 'K', "Rotator"); F("Key right", 'K', "Rotator");
        d.needed = 13;
        if(s == "rotators2") { F("Rotating force", 'n', "Rotator"); F("Tolerance", 'n', "Rotator"); F("Description", 's', "Rotator"); d.needed = 16; }
        inertia();
        F("Affect engine", 'n', "Engine", "1"); F("Needs engine", 'b', "Engine", "true", Choice::Bool());
    }
    /* ---- Engine and driving aids ---- */
    else if(s == "engine")
    {
        F("Shift down rpm", 'n', "Engine"); F("Shift up rpm", 'n', "Engine"); F("Torque", 'n', "Engine");
        F("Differential ratio", 'n', "Gears"); F("Reverse gear", 'n', "Gears"); F("Neutral", 'n', "Gears"); F("Gear 1", 'n', "Gears");
        d.needed = 7; d.rest = 'n'; d.restLabel = "More gears, -1 at the end";
    }
    else if(s == "engoption")
    {
        F("Inertia", 'n', "Engine"); F("Engine type", 'e', "Engine", "t", Choice::EngineType());
        F("Clutch force", 'n', "Clutch", "-1"); F("Shift time", 'n', "Clutch", "-1"); F("Clutch time", 'n', "Clutch", "-1"); F("Post shift time", 'n', "Clutch", "-1");
        F("Stall rpm", 'n', "Idle", "-1"); F("Idle rpm", 'n', "Idle", "-1"); F("Max idle mixture", 'n', "Idle", "-1"); F("Min idle mixture", 'n', "Idle", "-1");
        F("Braking torque", 'n', "Engine", "-1");
        d.needed = 1;
    }
    else if(s == "engturbo")
    {
        F("Version", 'e', "Turbo", QString(), Choice::TurboVersion());
        F("Inertia factor", 'n', "Turbo"); F("Turbos", 'i', "Turbo");
        d.needed = 4;
        //RoR: 1 adds torque, every other number is version 2
        if(a.value(0, "1") == "1") { F("Extra torque", 'n', "Turbo"); F("From rpm", 'n', "Turbo", "0"); }
        else
        {
            F("Max. boost", 'n', "Turbo"); F("From rpm", 'n', "Turbo", "0");
            F("Blow-off valve", 'e', "Blow-off valve", "0", Choice::ZeroOne()); F("Opens from", 'n', "Blow-off valve", "11");
            F("Wastegate", 'e', "Wastegate", "0", Choice::ZeroOne()); F("Limits at", 'n', "Wastegate", "20"); F("Threshold", 'n', "Wastegate", "0.02");
            F("Anti-lag", 'e', "Anti-lag", "0", Choice::ZeroOne()); F("Chance (0-1)", 'n', "Anti-lag", "0.9975");
            F("Min. rpm", 'n', "Anti-lag", "3000"); F("Power factor", 'n', "Anti-lag", "170");
            d.complete = true;
        }
    }
    else if(s == "torquecurve")
    {
        d.split = ',';
        d.needed = 1;
        if(a.size() < 2) { F("Predefined curve", 's', "Torque curve"); }
        else { F("Rpm", 'n', "Torque curve"); F("Torque (0-1)", 'n', "Torque curve"); d.needed = 2; }
    }
    else if(s == "brakes") { F("Braking force", 'n', "Brakes"); F("Parking brake force", 'n', "Brakes", "-1"); d.needed = 1; }
    else if(s == "transfercase")
    {
        F("Default axle", 'i', "Axles"); F("Alternate axle", 'i', "Axles");
        F("2wd", 'e', O, "1", Choice::ZeroOne()); F("2wd low", 'e', O, "0", Choice::ZeroOne());
        d.needed = 2; d.rest = 'n'; d.restLabel = "Gear ratios";
    }
    else if(s == "antilockbrakes" || s == "tractioncontrol")
    {
        d.first = 1; d.split = ',';
        F("Keyword", 's', "");
        F("Regulation force", 'n', D);
        if(s == "antilockbrakes") { F("Min. speed", 'i', D); }
        else { F("Wheel slip", 'n', D); F("Fade speed", 'n', D, "0"); }
        F("Pulse/s", 'n', D, "2000");
        d.needed = 3; d.rest = 'w'; d.restLabel = "Mode";
        d.words = QStringList{"mode"};     //own rules, see ModeProblem
    }
    else if(s == "cruisecontrol") { d.first = 1; F("Keyword", 's', ""); F("Min. speed (m/s)", 'n', D); F("Auto brake", 'e', D, QString(), Choice::ZeroOne()); d.needed = 3; }
    else if(s == "speedlimiter") { d.first = 1; F("Keyword", 's', ""); F("Max. speed (m/s)", 'n', D); d.needed = 2; }
    /* ---- Lights, props, sounds ---- */
    else if(s == "flares" || s == "flares2" || s == "flares3")
    {
        axes();
        F("Offset X", 'n', P); F("Offset Y", 'n', P);
        if(s != "flares") { F("Offset Z", 'n', P); }
        d.needed = d.fields.size();
        const QString type = a.value(d.fields.size());
        F("Type", 'e', "Light", "f", Choice::Flare());
        if(type == "d") { F("Dashboard link", 's', "Light", "-1"); } else { F("Control number", type == "u" ? 'i' : 's', "Light", "-1"); }
        F("Blink delay (ms, -1: normal, 0: none)", 'i', "Light", "-2"); F("Size", 'n', "Light", "-1"); F("Material", 's', "Light");
    }
    else if(s == "props" || s == "flexbodies")
    {
        axes();
        F("Offset X", 'n', P); F("Offset Y", 'n', P); F("Offset Z", 'n', P);
        F("Rotation X", 'n', P); F("Rotation Y", 'n', P); F("Rotation Z", 'n', P);
        F("Mesh", 's', "Mesh");
        d.needed = 10;
        const QString mesh = a.value(9).toLower();
        if(s == "props" && mesh.startsWith("beacon"))
        {
            F("Flare material", 's', "Beacon light", "tracks/beaconflare");
            F("Red (0-1)", 'n', "Beacon light", "1.0"); F("Green (0-1)", 'n', "Beacon light", "0.5"); F("Blue (0-1)", 'n', "Beacon light", "0.0");
        }
        else if(s == "props" && mesh.contains("dashboard"))
        {
            F("Steering wheel mesh", 's', "Steering wheel", "dirwheel.mesh");
            F("Wheel offset X", 'n', "Steering wheel"); F("Wheel offset Y", 'n', "Steering wheel"); F("Wheel offset Z", 'n', "Steering wheel");
            F("Wheel angle", 'n', "Steering wheel");
        }
    }
    else if(s == "materialflarebindings") { F("Flare number (from 0)", 'i', "Light"); F("Material", 's', "Light"); d.needed = 2; }
    else if(s == "flaregroups_no_import")
    {
        F("Type", 'e', "Light", QString(), Choice::Flare()); F("Control number (user lights)", 'i', "Light");
        d.needed = 1;
    }
    else if(s == "exhausts") { F("Ref node", 'N', N); F("Direction node", 'N', N); F("(not used)", 's', "Effect", "1"); F("Particle", 's', "Effect"); d.needed = 2; }
    else if(s == "particles") { F("Emitter node", 'N', N); F("Ref node", 'N', N); F("Particle system", 's', "Effect"); d.needed = 3; }
    else if(s == "soundsources") { F("Node", 'N', N); F("Sound script", 's', "Sound"); d.needed = 2; }
    else if(s == "soundsources2") { F("Node", 'N', N); F("Mode (-2 always, -1 outside, cinecam number)", 'i', "Sound"); F("Sound script", 's', "Sound"); d.needed = 3; }
    /* ---- Hooks, ropes, rails ---- */
    else if(s == "hooks")
    {
        F("Node", 'N', N);
        d.needed = 1; d.rest = 'w'; d.restLabel = "Options, separated by commas";
        d.words = QStringList{"hookrange: n", "speedcoef: n", "maxforce: n", "timer: n", "hookgroup: i", "hgroup: i", "lockgroup: i", "lgroup: i",
                   "shortlimit: n", "short_limit: n", "selflock", "self-lock", "self_lock", "autolock", "auto-lock", "auto_lock",
                   "nodisable", "no-disable", "no_disable", "norope", "no-rope", "no_rope", "visible", "vis"};
    }
    else if(s == "ties")
    {
        F("Node", 'N', N); F("Max reach length", 'n', "Tie"); F("Rate", 'n', "Tie"); F("Min length", 'n', "Tie"); F("Max length", 'n', "Tie");
        F("Options", 'o', O, "n", {"n - (nothing)", "v - (nothing)", "i - invisible", "s - no self lock"});
        F("Max stress", 'n', O, "100000"); F("Group", 'i', O, "-1");
        d.needed = 5;
    }
    else if(s == "ropes") { F("Root node", 'N', N); F("End node", 'N', N); F("Options", 'o', O, QString(), {"i - invisible"}); d.needed = 2; }
    else if(s == "ropables") { F("Node", 'N', N); F("Group", 'i', O, "-1"); F("Multi lock", 'e', O, "0", Choice::ZeroOne()); d.needed = 1; }
    else if(s == "slidenodes")
    {
        F("Slide node", 'N', N);
        d.split = 'l'; d.needed = 2; d.rest = 'N'; d.restLabel = "Rail nodes, then s b t r g d with a number, ca cf cs cn";
    }
    else if(s == "railgroups") { F("ID", 'i', "Rail group"); d.split = ','; d.needed = 3; d.rest = 'N'; d.restLabel = "Nodes"; }
    else if(s == "lockgroups") { F("ID", 'i', "Lock group"); d.needed = 2; d.rest = 'N'; d.restLabel = "Nodes"; }
    else if(s == "collisionboxes") { d.split = ','; d.needed = 1; d.rest = 'N'; d.restLabel = "Nodes"; }
    else if(s == "fixes" || s == "contacters" || s == "camerarail") { F("Node", 'N', N); d.needed = 1; }
    /* ---- Cameras ---- */
    else if(s == "cameras") { F("Center node", 'N', N); F("Back node", 'N', N); F("Left node", 'N', N); d.needed = 3; }
    else if(s == "cinecam")
    {
        F("X", 'n', P); F("Y", 'n', P); F("Z", 'n', P);
        nodes(8, "Binding", "Binding nodes");
        F("Spring", 'n', "Physics", "8000"); F("Damping", 'n', "Physics", "800"); F("Node mass", 'n', "Physics", "20");
        d.needed = 11;
    }
    else if(s == "extcamera")
    {
        d.first = 1; F("Keyword", 's', "");
        F("Mode", 'e', "Camera", QString(), {"classic", "cinecam", "node"}); F("Node", 'N', "Camera");
        d.needed = a.value(1) == "node" ? 3 : 2;
    }
    else if(s == "videocamera")
    {
        F("Ref node", 'N', N); F("Left node", 'N', N); F("Bottom node", 'N', N); F("Position node (-1: ref)", 'M', N); F("Look-at node (-1: none)", 'M', N);
        F("Offset X", 'n', P); F("Offset Y", 'n', P); F("Offset Z", 'n', P); F("Rotation X", 'n', P); F("Rotation Y", 'n', P); F("Rotation Z", 'n', P);
        F("Field of view", 'n', "Picture"); F("Texture width", 'i', "Picture"); F("Texture height", 'i', "Picture");
        F("Near", 'n', "Picture"); F("Far", 'n', "Picture");
        F("Role", 'e', "Picture", QString(), {"-1 - camera", "0 - camera, follows the look-at node", "1 - mirror", "2 - mirror, not flipped"});
        F("Mode (-2 always, -1 outside, cinecam number)", 'i', "Picture"); F("Material", 's', "Picture"); F("Name", 's', "Picture");
        d.needed = 19;
    }
    /* ---- Skin and materials ---- */
    else if(s == "cab")
    {
        nodes(3, "Node", N);
        F("Options", 'o', O, "n", {"n - (nothing)", "c - contact", "b - buoyant", "p - 10x tougher", "u - invulnerable", "s - buoyant, no drag",
                              "r - buoyant, only drag", "D - contact and buoyant", "F - 10x tougher and buoyant", "S - invulnerable and buoyant"});
        d.needed = 3;
    }
    else if(s == "texcoords") { F("Node", 'N', N); F("U", 'n', "Texture"); F("V", 'n', "Texture"); d.needed = 3; }
    else if(s == "managedmaterials")
    {
        F("Name", 's', "Material");
        F("Type", 'e', "Material", QString(), {"mesh_standard", "mesh_transparent", "flexmesh_standard", "flexmesh_transparent"});
        F("Texture", 's', "Textures");
        if(a.value(1).startsWith("flexmesh")) { F("Damaged texture (-: none)", 's', "Textures", "-"); }
        F("Specular texture (-: none)", 's', "Textures");
        d.needed = 3;
    }
    /* ---- Aircraft and boat ---- */
    else if(s == "wings")
    {
        nodes(8, "Node", N);
        for(int i=1; i<=8; i++) { F(QString("Texcoord %1").arg(i), 'n', "Texture"); }
        F("Type", 'e', "Control surface", "n", Choice::Wing());
        F("Chord point", 'n', "Control surface", "-1"); F("Min deflection", 'n', "Control surface", "-1"); F("Max deflection", 'n', "Control surface", "-1");
        F("Airfoil", 's', "Airfoil", "NACA0009.afl"); F("Efficacy", 'n', "Airfoil");
        d.needed = 16;
    }
    else if(s == "airbrakes")
    {
        axes(); F("Additional node", 'N', N);
        F("Offset X", 'n', P); F("Offset Y", 'n', P); F("Offset Z", 'n', P);
        F("Width", 'n', "Size"); F("Height", 'n', "Size"); F("Max angle", 'n', "Size");
        for(int i=1; i<=4; i++) { F(QString("Texcoord %1").arg(i), 'n', "Texture"); }
        d.needed = 14;
    }
    else if(s == "turboprops" || s == "turboprops2" || s == "pistonprops")
    {
        F("Ref node", 'N', N); F("Back node", 'N', N);
        F("Blade 1", 'N', N); F("Blade 2", 'N', N); F("Blade 3 (-1: none)", 'M', N); F("Blade 4 (-1: none)", 'M', N);
        if(s != "turboprops") { F("Couple node (-1: none)", 'M', N); }
        F("Power (kW)", 'n', "Engine");
        if(s == "pistonprops") { F("Pitch", 'n', "Engine"); }
        F("Airfoil", 's', "Engine");
        d.needed = d.fields.size();
    }
    else if(s == "turbojets")
    {
        F("Front node", 'N', N); F("Back node", 'N', N); F("Side node", 'N', N);
        F("Reversable", 'e', "Engine", QString(), Choice::ZeroOne()); F("Dry thrust (kN)", 'n', "Engine"); F("Wet thrust (kN)", 'n', "Engine");
        F("Front diameter", 'n', "Size"); F("Back diameter", 'n', "Size"); F("Nozzle length", 'n', "Size");
        d.needed = 9;
    }
    else if(s == "fusedrag")
    {
        F("Front node", 'N', N); F("Back node", 'N', N);
        if(a.value(2) == "autocalc") { F("Width (or autocalc)", 's', "Drag"); F("Area coefficient", 'n', "Drag", "1"); }
        else { F("Width (or autocalc)", 'n', "Drag"); }
        F("Airfoil", 's', "Drag");
        d.needed = 3;
    }
    else if(s == "screwprops") { F("Ref node", 'N', N); F("Back node", 'N', N); F("Top node", 'N', N); F("Power (kW)", 'n', "Engine"); d.needed = 4; }
    /* ---- Whole vehicle ---- */
    else if(s == "globals") { F("Dry mass", 'n', "Mass"); F("Cargo mass", 'n', "Mass"); F("Material", 's', "Look"); d.needed = 2; }
    else if(s == "minimass") { F("Minimum node mass", 'n', "Mass"); F("Option", 'e', "Mass", "n", {"n - (nothing)", "l - not for nodes with a load"}); d.needed = 1; }
    else if(s == "set_beam_defaults")
    {
        d.first = 1; F("Keyword", 's', "");
        F("Spring", 'n', O); F("Damping", 'n', O, "-1"); F("Deform", 'n', O, "-1"); F("Break", 'n', O, "-1"); F("Diameter", 'n', O, "-1"); F("Material", 's', O, "tracks/beam"); F("Plastic deform", 'n', O);
        d.needed = 2;
    }
    else if(s == "set_beam_defaults_scale")
    {
        d.first = 1; F("Keyword", 's', "");
        F("Spring", 'n', O); F("Damping", 'n', O); F("Deform", 'n', O); F("Break", 'n', O);
        d.needed = 5;
    }
    else if(s == "set_node_defaults")
    {
        d.first = 1; F("Keyword", 's', "");
        F("Load weight", 'n', O); F("Friction", 'n', O, "-1"); F("Volume", 'n', O, "-1"); F("Surface", 'n', O, "-1");
        F("Options", 'o', O, "n", {"n", "m", "f", "x", "y", "c", "h", "e", "b", "p", "L", "l"});
        d.needed = 2;
    }
    else if(s == "set_inertia_defaults") { d.first = 1; F("Keyword", 's', ""); inertia(); d.needed = 2; }
    else if(s == "set_managedmaterials_options")
    { d.first = 1; F("Keyword", 's', ""); F("Double sided", 'e', O, QString(), Choice::ZeroOne()); d.needed = 2; }
    else if(s == "set_skeleton_settings")
    { d.first = 1; F("Keyword", 's', ""); F("Visible up to (m)", 'n', O); F("Beam thickness (m)", 'n', O, "-1"); d.needed = 2; }
    else if(s == "submesh_groundmodel") { d.first = 1; F("Keyword", 's', ""); F("Ground model", 's', O); d.needed = 2; }
    else if(s == "detacher_group") { d.first = 1; F("Keyword", 's', ""); F("Group", 's', O); d.needed = 2; }
    else if(s == "set_default_minimass" || s == "set_collision_range")
    { d.first = 1; F("Keyword", 's', ""); F(s == "set_collision_range" ? "Range" : "Mass", 'n', O); d.needed = 2; }
    return d;
}

/* What RoR cannot read in one value of a field; empty: fine */
inline QString ValueProblem(const RoRFieldDef &f, const QString &value)
{
    if(value.isEmpty()) { return QString(); }
    if(!IsValue(value)) { return QStringLiteral("blanks or , : | ; split it into several values"); }
    bool ok = true;
    if(f.type == 'n')
    {
        value.toDouble(&ok);
        return ok ? QString() : QStringLiteral("not a number, RoR reads 0");
    }
    if(f.type == 'i' || f.type == 'K')
    {
        //RoR takes the digits in front and drops the rest
        static const QRegularExpression rx("^([+-]?\\d+)(\\.0*)?$"), front("^[+-]?\\d+");
        const QRegularExpressionMatch m = front.match(value);
        if(!rx.match(value).hasMatch()) { return QString("not a whole number, RoR reads %1").arg(m.hasMatch() ? m.captured(0) : QString("0")); }
        const int number = m.captured(0).toInt();
        if(f.type == 'K' && (number < 0 || number > 84)) { return QStringLiteral("RoR has the command keys 1 to 84"); }
        return QString();
    }
    if(f.type == 'b')
    {
        const QString v = value.toLower();
        for(const QString &word : {QString("true"), QString("yes"), QString("1"), QString("false"), QString("no"), QString("0")})
        {
            if(v.startsWith(word)) { return QString(); }
        }
        return QStringLiteral("neither true nor false, RoR takes false");
    }
    if(f.type == 'e' && !RoROptionKeys(f.options).contains(value))   //RoR: case matters
    {
        return QString("RoR knows only %1 here").arg(RoROptionKeys(f.options).join(" "));
    }
    if(f.type == 'o')
    {
        const QString known = RoROptionKeys(f.options).join(QString());
        const QString bad = UnknownOptions(value, known);
        if(!bad.isEmpty()) { return QString("unknown option %1 (RoR knows %2)").arg(bad, known); }
    }
    return QString();
}

/* Values behind the fields: animator and hook options, slide node settings */
inline QString RestProblem(const RoRSectionDef &d, const QString &section, const QStringList &rest)
{
    bool ok = true;
    if(d.rest == 'n')
    {
        for(const QString &v : rest) { v.toDouble(&ok); if(!ok) { return QString("'%1' is not a number").arg(v); } }
    }
    else if(section == "antilockbrakes" || section == "tractioncontrol")
    {
        if(rest.isEmpty()) { return QString(); }
        if(rest.first().toLower() != "mode" || rest.size() < 2) { return QStringLiteral("RoR expects mode: ON or mode: OFF"); }
        for(const QString &v : rest.mid(1).join("&").split('&', Qt::SkipEmptyParts))
        {
            const QString w = v.toLower();
            if(!w.startsWith("on") && !w.startsWith("off") && !w.startsWith("nodash") && !w.startsWith("notoggle"))
            { return QString("mode '%1' - RoR knows only ON OFF NODASH NOTOGGLE").arg(v); }
        }
    }
    else if(d.rest == 'w')
    {
        for(int i=0; i<rest.size(); i++)
        {
            const QString &v = rest.at(i);
            if(d.words.contains(v)) { continue; }
            if(v.size() > 1 && v.at(v.size() - 1).isDigit() && d.words.contains(v.left(v.size() - 1) + "#")) { continue; }
            const bool n = d.words.contains(v + ": n"), whole = d.words.contains(v + ": i");
            if(!n && !whole) { return QString("RoR does not know '%1'").arg(v); }
            if(i + 1 >= rest.size()) { return QString("'%1' needs a number").arg(v); }
            const QString why = ValueProblem({QString(), n ? 'n' : 'i', QString(), {}, QString()}, rest.at(++i));
            if(!why.isEmpty()) { return QString("%1 '%2': %3").arg(v, rest.at(i), why); }
        }
    }
    else if(section == "slidenodes")
    {
        for(const QString &v : rest)
        {
            const QChar c = v.at(0).toUpper();
            if(c == 'C')
            {
                if(v.size() < 2 || !QString("afsn").contains(v.at(1))) { return QString("'%1' - RoR knows only ca cf cs cn").arg(v); }
            }
            else if(QString("SBTRGD").contains(c))
            {
                v.mid(1).toDouble(&ok);
                if(!ok) { return QString("'%1' is a setting without a number").arg(v); }
            }
        }
    }
    return QString();
}

/* Everything RoR cannot read in a line of a section or a directive line */
inline QVector<RoRLineProblem> LineProblems(const QString &section, const QString &line)
{
    QVector<RoRLineProblem> out;
    const QStringList a = Args(line);
    if(section == "add_animation")
    {
        bool skipped = false;
        for(const QString &text : AnimationProblems(line, &skipped)) { RoRLineProblem p; p.text = text; p.skipped = skipped; out.append(p); }
        return out;
    }
    const RoRSectionDef d = Section(section, a);
    if(!d.known() || a.isEmpty()) { return out; }
    auto add = [&out](int field, const QString &label, const QString &value, const QString &text, bool skipped = false)
    {
        RoRLineProblem p;
        p.field = field; p.label = label; p.value = value; p.text = text; p.skipped = skipped;
        out.append(p);
    };
    //sections that RoR splits at the commas only
    if(d.split == ',')
    {
        const QStringList parts = DataPart(line).split(',', Qt::SkipEmptyParts);
        const int single = (section == "animators") ? 3 : (section == "antilockbrakes" || section == "tractioncontrol") ? d.fields.size() - 1 : parts.size();
        bool blanks = section == "animators" && parts.size() < 4 && a.size() >= 4;
        for(int i=0; i<parts.size() && i<single; i++)
        {
            //the keyword of a directive belongs to the first part
            if(Args(parts.at(i)).size() > ((d.first && i == 0) ? 2 : 1) && Args(parts.at(i)).value(0).toLower() != "mode") { blanks = true; }
        }
        if(blanks) { add(-1, QString(), QString(), QStringLiteral("RoR needs commas between the values here, blanks are not enough"), true); return out; }
        if(section == "animators" && parts.size() > 4) { add(-1, QString(), QString(), QStringLiteral("RoR reads only the options up to the next comma, separate them with |")); }
        if(section == "torquecurve" && parts.size() > 2) { add(-1, QString(), QString(), QStringLiteral("too many values, RoR reads one name or two numbers"), true); return out; }
    }
    if(a.size() < d.needed)
    {
        add(-1, QString(), QString(), QString("%1 of %2 values, RoR skips the line").arg(a.size() - d.first).arg(d.needed - d.first), true);
        return out;
    }
    for(int k=d.first; k<a.size() && k<d.fields.size(); k++)
    {
        if((section == "antilockbrakes" || section == "tractioncontrol") && a.at(k).toLower() == "mode")
        {
            add(-1, QString(), QString(), QString("RoR reads the mode only behind %1").arg(d.fields.last().label));
            return out;
        }
        const QString why = ValueProblem(d.fields.at(k), a.at(k));
        //an unknown material type: RoR drops the whole line
        if(!why.isEmpty()) { add(k, d.fields.at(k).label, a.at(k), why, section == "managedmaterials" && k == 1); }
    }
    if(section == "props" && a.value(9).toLower().startsWith("beacon") && a.size() > 10 && a.size() < 14)
    { add(-1, QString(), QString(), QStringLiteral("RoR reads the beacon light only with flare material, red, green and blue together")); }
    if(section == "triggers")
    {
        bool plain = true;
        for(const QChar c : QString("bBAhHE")) { if(a.value(6).contains(c)) { plain = false; } }
        if(plain && a.value(4).toInt() == 0) { add(4, "Key short", a.value(4), QStringLiteral("RoR switches the trigger off, it needs a key from 1 to 84"), true); }
    }
    if(section == "engine" && a.value(6).toDouble() < 0) { add(6, "Gear 1", a.value(6), QStringLiteral("RoR needs at least one forward gear"), true); }
    if(section.startsWith("commands"))
    {
        const QString o = a.value(section == "commands" ? 7 : 8);
        if(o.contains('c') + o.contains('p') + o.contains('o') > 1)
        { add(section == "commands" ? 7 : 8, "Options", o, QStringLiteral("c, p and o exclude each other, RoR takes the first one")); }
    }
    if(section == "engturbo")
    {
        if(a.value(2).toInt() > 4) { add(2, "Turbos", a.value(2), QStringLiteral("RoR takes 4 at most")); }
        if(a.value(2).toInt() < 1) { add(2, "Turbos", a.value(2), QStringLiteral("without a turbo there is no extra power")); }
        if(a.value(0) != "1")
        {
            //RoR has no usable values of its own for these
            if(a.value(5).toDouble() == 1.0 && a.size() < 7) { add(5, "Blow-off valve", a.value(5), QStringLiteral("it never opens without its pressure (next value)")); }
            if(a.value(7).toDouble() == 1.0 && a.size() < 10) { add(7, "Wastegate", a.value(7), QStringLiteral("the turbo gives no boost without its pressure and threshold (next two values)")); }
        }
    }
    if((section == "flares" || section == "flares2" || section == "flares3") && a.value(section == "flares" ? 5 : 6) == "u")
    {
        //12: the old parking brake light
        const int k = section == "flares" ? 6 : 7, n = a.value(k).toInt();
        if(n != 12 && (n < 1 || n > 10)) { add(k, "Control number", a.value(k), QStringLiteral("user lights have the numbers 1 to 10")); }
    }
    if(section == "soundsources2" && a.value(1).toInt() < -2) { add(1, "Mode", a.value(1), QStringLiteral("RoR knows -2, -1 and cinecam numbers")); }
    if(d.rest)
    {
        const QString why = RestProblem(d, section, a.mid(d.fields.size()));
        if(!why.isEmpty()) { add(d.fields.size(), QString(), QString(), why); }
    }
    return out;
}

/* RoR has no empty values, "a, , b" is a, b: gaps in front of a later value
   get what RoR takes without it. Returns the field that has no such value
   and must be filled in first (empty: fine). */
inline QString FillGaps(const QString &section, QStringList &tok)
{
    int last = tok.size() - 1;
    while(last >= 0 && tok.at(last).isEmpty()) { last--; }
    const RoRSectionDef d = Section(section, tok);
    for(int k=0; k<last; k++)
    {
        if(!tok.at(k).isEmpty()) { continue; }
        if(k >= d.fields.size() || d.fields.at(k).none.isEmpty())
        { return k < d.fields.size() ? d.fields.at(k).label : QString("Value %1").arg(k + 1); }
        tok[k] = d.fields.at(k).none;
    }
    return QString();
}

/* Problems a change adds to a line (what was wrong before stays possible) */
inline QStringList NewProblems(const QString &section, const QString &before, const QString &after)
{
    QStringList old, out;
    bool wholeLine = false;       //e.g. "6 of 7 values" while the line is being completed
    for(const RoRLineProblem &p : LineProblems(section, before)) { old << p.Message(); if(p.field < 0) { wholeLine = true; } }
    for(const RoRLineProblem &p : LineProblems(section, after))
    {
        if(old.contains(p.Message()) || (p.field < 0 && wholeLine)) { continue; }
        out << p.Message();
    }
    return out;
}

} // namespace RoRSyntax

#endif // RORSECTIONS_H
