// ============================================================================
//  RIV_core.h  -  Real Inside View (native port)
//  Pure C++ logic: config parsing, key names, steering state machine.
//  No game / SDK / Windows dependency, so it can be unit-tested anywhere.
//
//  Port of "Real Inside View [1.2]" by Slyde (Cachinho), 2012.
//  The behaviour below was reconstructed from the IL of RIV.net.dll.
// ============================================================================
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>
#include <vector>
#include <unordered_map>
#include <sstream>
#include <fstream>
#include <locale>

namespace riv {

// ---------------------------------------------------------------- strings ---
inline std::string Trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (unsigned char)s[b] <= ' ') ++b;
    while (e > b && (unsigned char)s[e - 1] <= ' ') --e;
    return s.substr(b, e - b);
}
inline std::string Lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// Locale independent float / int parsing (the game process may run with any locale).
inline bool ParseFloat(const std::string& in, float& out) {
    std::string s = Trim(in);
    if (s.empty()) return false;
    if (s.find('.') == std::string::npos) {
        for (auto& c : s) if (c == ',') c = '.';   // tolerate "0,0095"
    }
    std::istringstream is(s);
    is.imbue(std::locale::classic());
    float v; is >> v;
    if (is.fail()) return false;
    out = v; return true;
}
inline bool ParseInt(const std::string& in, long long& out) {
    std::string s = Trim(in);
    if (s.empty()) return false;
    char* end = nullptr;
    long long v = std::strtoll(s.c_str(), &end, 0);
    if (end == s.c_str() || *end != '\0') return false;
    out = v; return true;
}
inline bool ParseBool(const std::string& in, bool def) {
    std::string s = Lower(Trim(in));
    if (s == "true" || s == "1" || s == "yes" || s == "on") return true;
    if (s == "false" || s == "0" || s == "no" || s == "off") return false;
    return def;
}

// ------------------------------------------------------------- key names ---
// Accepts the .NET "Keys" enum names that RIVkeysets.ini uses (N, Up, Down, F5,
// NumPad1, D5, LShiftKey ...), case-insensitive, or a number like 0x4E.
inline int KeyFromName(const std::string& name) {
    std::string n = Lower(Trim(name));
    if (n.empty()) return 0;
    if (n.size() == 1) {
        char c = n[0];
        if (c >= 'a' && c <= 'z') return c - 'a' + 'A';
        if (c >= '0' && c <= '9') return c;
    }
    if (n.size() == 2 && n[0] == 'd' && std::isdigit((unsigned char)n[1])) return n[1];
    if (n[0] == 'f' && n.size() <= 3) {
        long long k;
        if (ParseInt(n.substr(1), k) && k >= 1 && k <= 24) return (int)(0x70 + k - 1);
    }
    if (n.rfind("numpad", 0) == 0 && n.size() == 7 && std::isdigit((unsigned char)n[6])) return 0x60 + (n[6] - '0');
    static const std::unordered_map<std::string, int> t = {
        {"left",0x25},{"up",0x26},{"right",0x27},{"down",0x28},
        {"space",0x20},{"enter",0x0D},{"return",0x0D},{"tab",0x09},{"escape",0x1B},{"back",0x08},
        {"insert",0x2D},{"delete",0x2E},{"home",0x24},{"end",0x23},
        {"pageup",0x21},{"prior",0x21},{"pagedown",0x22},{"next",0x22},
        {"capslock",0x14},{"capital",0x14},{"numlock",0x90},{"scroll",0x91},{"pause",0x13},
        {"multiply",0x6A},{"add",0x6B},{"subtract",0x6D},{"decimal",0x6E},{"divide",0x6F},
        {"shiftkey",0x10},{"controlkey",0x11},{"menu",0x12},
        {"lshiftkey",0xA0},{"rshiftkey",0xA1},{"lcontrolkey",0xA2},{"rcontrolkey",0xA3},
        {"lmenu",0xA4},{"rmenu",0xA5},
        {"oemtilde",0xC0},{"oem3",0xC0},{"oemminus",0xBD},{"oemplus",0xBB},{"oemcomma",0xBC},
        {"oemperiod",0xBE},{"oemquestion",0xBF},{"oem2",0xBF},{"oemsemicolon",0xBA},{"oem1",0xBA},
        {"oemopenbrackets",0xDB},{"oem4",0xDB},{"oempipe",0xDC},{"oem5",0xDC},
        {"oemclosebrackets",0xDD},{"oem6",0xDD},{"oemquotes",0xDE},{"oem7",0xDE},{"oembackslash",0xE2},
    };
    auto it = t.find(n);
    if (it != t.end()) return it->second;
    long long k;
    if (ParseInt(n, k) && k > 0 && k < 256) return (int)k;
    return 0;
}

// -------------------------------------------------------------- settings ---
struct Settings {
    // [Hash Code Settings]
    bool        hashEnable    = true;
    std::string displayKey    = "N";
    // [Debug Multiplier Settings]
    bool        debugEnable   = true;
    std::string increaseKey   = "Up";
    std::string decreaseKey   = "Down";
    float       step          = 0.0001f;
    // [Steering Wheel Settings]
    float       rotationSpeed = 0.01f;
    float       returnSpeed   = 0.02f;
    float       rightReturnStep = 0.25f;
    float       leftReturnStep  = 0.35f;
    // [Misc Settings]
    bool        miscEnable    = true;
    std::string isMisc        = "temp";
    // ---- new in the native port (all optional) ----
    // The .NET version asked the game for "vehicle steer left/right" (GameKey).
    // A plain ASI reads the keyboard / pad directly instead.
    std::string steerLeftKey  = "A";
    std::string steerRightKey = "D";
    std::string steerLeftKey2 = "Left";
    std::string steerRightKey2= "Right";
    bool        gamepad       = true;
    int         padDeadzone   = 30;     // stick range is -127..127
    int         doorMode      = 1;      // 3rd argument of CONTROL_CAR_DOOR
    bool        log           = true;
};

// File format: "[Key]=value" per line, '#' starts a comment (same as the .NET version).
inline bool LoadSettings(const std::string& path, Settings& s) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string line;
    bool first = true;
    while (std::getline(f, line)) {
        if (first) {                                   // strip UTF-8 BOM
            first = false;
            if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
                line.erase(0, 3);
        }
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find("]=");
        if (line[0] != '[' || eq == std::string::npos) continue;
        std::string key = Lower(line.substr(1, eq - 1));
        std::string val = Trim(line.substr(eq + 2));
        float fv; long long iv;
        if      (key == "hash enable")        s.hashEnable  = ParseBool(val, s.hashEnable);
        else if (key == "display key")        s.displayKey  = val;
        else if (key == "debug enable")       s.debugEnable = ParseBool(val, s.debugEnable);
        else if (key == "increase key")       s.increaseKey = val;
        else if (key == "decrease key")       s.decreaseKey = val;
        else if (key == "step")               { if (ParseFloat(val, fv)) s.step = fv; }
        else if (key == "rotation speed")     { if (ParseFloat(val, fv)) s.rotationSpeed = fv; }
        else if (key == "return speed")       { if (ParseFloat(val, fv)) s.returnSpeed = fv; }
        else if (key == "right return step")  { if (ParseFloat(val, fv)) s.rightReturnStep = fv; }
        else if (key == "left return step")   { if (ParseFloat(val, fv)) s.leftReturnStep = fv; }
        else if (key == "misc enable")        s.miscEnable  = ParseBool(val, s.miscEnable);
        else if (key == "is misc")            s.isMisc      = Lower(val);
        else if (key == "steer left key")     s.steerLeftKey   = val;
        else if (key == "steer right key")    s.steerRightKey  = val;
        else if (key == "steer left key 2")   s.steerLeftKey2  = val;
        else if (key == "steer right key 2")  s.steerRightKey2 = val;
        else if (key == "gamepad")            s.gamepad = ParseBool(val, s.gamepad);
        else if (key == "gamepad deadzone")   { if (ParseInt(val, iv)) s.padDeadzone = (int)iv; }
        else if (key == "door mode")          { if (ParseInt(val, iv)) s.doorMode = (int)iv; }
        else if (key == "log")                s.log = ParseBool(val, s.log);
    }
    return true;
}

// ----------------------------------------------------------- vehicle table ---
// Name,HashCode,RevNeedle,SpeedNeedle,SteeringWheel,Multiplier,Misc
// Door index 0..5 (0 LF, 1 RF, 2 LR, 3 RR, 4 hood, 5 trunk); 9 (or anything else) = unused.
struct VehicleCfg {
    std::string name;
    int   rev = 9, speed = 9, steer = 9, misc = 9;
    float multiplier = 0.0f;
};
inline bool DoorUsed(int idx) { return idx >= 0 && idx <= 5; }   // original: != 9 && 0..5

class VehicleTable {
public:
    bool Load(const std::string& path, int* rowsOut = nullptr) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        map_.clear();
        std::string line; bool first = true; int rows = 0;
        while (std::getline(f, line)) {
            if (first) {
                first = false;
                if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
                    line.erase(0, 3);
            }
            line = Trim(line);
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> c;
            std::stringstream ss(line); std::string cell;
            while (std::getline(ss, cell, ',')) c.push_back(Trim(cell));
            if (c.size() < 7) continue;
            long long h = 0;
            if (!ParseInt(c[1], h)) continue;
            VehicleCfg v; v.name = c[0];
            long long iv; float fv;
            v.rev   = ParseInt(c[2], iv) ? (int)iv : 9;
            v.speed = ParseInt(c[3], iv) ? (int)iv : 9;
            v.steer = ParseInt(c[4], iv) ? (int)iv : 9;
            v.multiplier = ParseFloat(c[5], fv) ? fv : 0.0f;
            v.misc  = ParseInt(c[6], iv) ? (int)iv : 9;
            map_[(uint32_t)(int32_t)h] = v;        // csv stores signed 32-bit hashes
            ++rows;
        }
        if (rowsOut) *rowsOut = rows;
        return true;
    }
    const VehicleCfg* Find(uint32_t hash) const {
        auto it = map_.find(hash);
        return it == map_.end() ? nullptr : &it->second;
    }
    size_t Size() const { return map_.size(); }
private:
    std::unordered_map<uint32_t, VehicleCfg> map_;
};

// ------------------------------------------------------------- steering ---
inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// One tick of the keyboard steering wheel. `angle` is the current door angle ratio
// (0..1, 0.5 = centred). Returns the new angle; `changed` tells whether to write it.
// This is a 1:1 port of RIV.keyBoardsteer, including its quirks:
//  - right side returns by `returnSpeed` per tick and snaps to 0.5 only when it falls
//    to <= rightReturnStep;  left side adds `returnSpeed` and snaps once it reaches
//    >= leftReturnStep.  (Same comparisons as the original IL.)
inline float SteerStep(float angle, bool left, bool right, const Settings& s, bool& changed) {
    changed = true;
    if (left)  return Clamp01(angle - s.rotationSpeed);
    if (right) return Clamp01(angle + s.rotationSpeed);
    if (angle == 0.5f) { changed = false; return angle; }
    if (angle >= 0.51f) {
        angle -= s.returnSpeed;
        if (!(angle > s.rightReturnStep)) angle = 0.5f;
        return Clamp01(angle);
    }
    if (!(angle > 0.49f)) {
        angle += s.returnSpeed;
        if (!(angle < s.leftReturnStep)) angle = 0.5f;
        return Clamp01(angle);
    }
    changed = false;                       // 0.49 < angle < 0.51 : close enough to centre
    return angle;
}

// Speed needle: angle = speed * multiplier. The .NET version used the CSV multiplier
// only when "[Debug Enable]=false"; otherwise it used the live (key adjustable) value.
inline float SpeedNeedle(float speed, bool debugEnable, float liveMultiplier, float csvMultiplier) {
    return Clamp01(speed * (debugEnable ? liveMultiplier : csvMultiplier));
}
// Misc needle ("temp"): engine health / 1000.
inline float MiscTemp(float engineHealth) { return Clamp01(engineHealth / 1000.0f); }

inline std::string FloatToText(float v) {
    char buf[32]; std::snprintf(buf, sizeof buf, "%.6g", (double)v);
    return buf;
}

} // namespace riv
