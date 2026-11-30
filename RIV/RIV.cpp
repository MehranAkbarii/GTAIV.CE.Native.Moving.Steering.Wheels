// ============================================================================
//  RIV.cpp  -  Real Inside View, native ASI port (Aru's C++ ScriptHook, x86)
//
//  Original script: "Real Inside View [1.2]" by Slyde (Cachinho), 2012
//  (ScriptHookDotNet).  This file replaces RIV.net.dll with a plain .asi that
//  only needs ScriptHook.dll - no .NET, no ScriptHookDotNet, no IV-SDK .NET.
//
//  How the mod works: the dashboard needles / steering wheel of a vehicle model
//  are bound to "doors" (index 0..5) in the model.  Every frame the door angle
//  ratio (0..1) is driven from RPM / speed / steering input / engine health.
//
//  Build: see README_FA.md  (put this project next to SampleCustomFiber of
//  Aru's SDK and link ScriptHook.lib).
// ============================================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdarg>

// ---- Aru's ScriptHook SDK headers (same includes as SampleCustomFiber) -----
#include "Scripting.h"
#include "../ScriptHook/ScriptHookManager.h"
class ScriptBaseThread;               // forward decl (the SDK header only "friend"-declares it)
#include "../ScriptHook/ScriptThread.h"
#include "../ScriptHook/ScriptingEnums.h"
#include "../ScriptHook/ScriptingTypes.h"
#include <cstdio>
#include <string>

#include "RIV_core.h"

using namespace Scripting;

// ------------------------------------------------------------------ paths ---
static HMODULE g_module = nullptr;

static std::string ModuleDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(g_module, buf, MAX_PATH);
    std::string p(buf);
    size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? std::string(".\\") : p.substr(0, k + 1);
}
static bool FileExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
// Looks next to the .asi, then in .\scripts\ (so an existing RIV install keeps working).
static std::string FindFile(const char* name) {
    std::string dir = ModuleDir();
    const std::string cand[] = { dir + name, dir + "scripts\\" + name, std::string(".\\scripts\\") + name, std::string(".\\") + name };
    for (auto& c : cand) if (FileExists(c)) return c;
    return std::string();
}
static unsigned long long FileStamp(const std::string& p) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (p.empty() || !GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    return ((unsigned long long)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
}

// -------------------------------------------------------------------- log ---
static std::string g_logPath;
static bool g_logOn = true;
static void Log(const char* fmt, ...) {
    if (!g_logOn) return;
    FILE* f = nullptr;
    if (fopen_s(&f, g_logPath.c_str(), "a") != 0 || !f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

// ---------------------------------------------------------------- input ----
static bool GameHasFocus() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}
static bool KeyDown(int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; }

// press edge + auto-repeat (the .NET KeyDown event repeated while the key was held)
struct KeyEdge {
    bool down = false; DWORD nextRepeat = 0;
    bool Poll(int vk, bool repeat) {
        bool d = KeyDown(vk) && GameHasFocus();
        DWORD now = GetTickCount();
        bool fire = false;
        if (d && !down)                       { fire = true; nextRepeat = now + 400; }
        else if (d && repeat && now >= nextRepeat) { fire = true; nextRepeat = now + 50; }
        down = d;
        return fire;
    }
};

// ---------------------------------------------------------------- natives ---
static void ShowText(const std::string& s, u32 ms) {
    PrintStringWithLiteralStringNow("STRING", s.c_str(), ms, 1);
}
static float GetDoorAngle(Vehicle veh, int door) {
    f32 r = 0.0f;
    GetDoorAngleRatio(veh, (eVehicleDoor)door, &r);
    return r;
}
static void SetDoorAngle(Vehicle veh, int door, float angle, int mode) {
    ControlCarDoor(veh, (eVehicleDoor)door, (u32)mode, angle);
}
static float GetEngineHealthF(Vehicle veh) {
    return GetEngineHealth(veh);
}
static bool GetStickX(int& lx) {
    u32 ulx = 0, uly = 0, urx = 0, ury = 0;
    GetPositionOfAnalogueSticks(0, &ulx, &uly, &urx, &ury);
    lx = (int)ulx;                       // stick range -127..127 (two's complement through u32)
    return true;
}
// Engine RPM has no script native in GTA IV; the .NET hook read it from game memory.
// Not implemented: every row of the shipped RIVsets.csv has RevNeedle = 9 (off).
static bool TryGetRPM(Vehicle, float&) { return false; }

// ----------------------------------------------------------------- script ---
class RIVThread : public ScriptThread {
public:
    RIVThread() { static char name[] = "RealInsideView"; SetName(name); }
    virtual void RunScript();

private:
    riv::Settings     cfg_;
    riv::VehicleTable table_;
    std::string       iniPath_, csvPath_;
    unsigned long long iniStamp_ = 0, csvStamp_ = 0;
    DWORD             nextFileCheck_ = 0;
    float             liveMultiplier_ = 0.0001f;     // the .NET field "multiplier"
    bool              warnedRev_ = false;
    KeyEdge           kDisplay_, kInc_, kDec_;
    int               vkDisplay_ = 0, vkInc_ = 0, vkDec_ = 0, vkL_ = 0, vkR_ = 0, vkL2_ = 0, vkR2_ = 0;

    Ped GetPlayerPed() {
        Player p = ConvertIntToPlayerIndex(GetPlayerId());
        Ped ped; GetPlayerChar(p, &ped);
        return ped;
    }
    void LoadAll(bool first);
    void MaybeReload();
    void Tick();
    void DoSteering(Vehicle veh, const riv::VehicleCfg& v);
};

void RIVThread::LoadAll(bool first) {
    iniPath_ = FindFile("RIVkeysets.ini");
    csvPath_ = FindFile("RIVsets.csv");
    cfg_ = riv::Settings();
    if (!iniPath_.empty()) riv::LoadSettings(iniPath_, cfg_);
    g_logOn = cfg_.log;
    int rows = 0;
    bool csvOk = !csvPath_.empty() && table_.Load(csvPath_, &rows);
    iniStamp_ = FileStamp(iniPath_); csvStamp_ = FileStamp(csvPath_);

    vkDisplay_ = riv::KeyFromName(cfg_.displayKey);
    vkInc_ = riv::KeyFromName(cfg_.increaseKey);  vkDec_ = riv::KeyFromName(cfg_.decreaseKey);
    vkL_  = riv::KeyFromName(cfg_.steerLeftKey);  vkR_  = riv::KeyFromName(cfg_.steerRightKey);
    vkL2_ = riv::KeyFromName(cfg_.steerLeftKey2); vkR2_ = riv::KeyFromName(cfg_.steerRightKey2);

    Log("%s: ini='%s' csv='%s' (%d vehicles)%s", first ? "loaded" : "reloaded",
        iniPath_.empty() ? "<defaults>" : iniPath_.c_str(), csvPath_.empty() ? "<missing>" : csvPath_.c_str(),
        rows, csvOk ? "" : "  !! RIVsets.csv not found - mod inactive");
}

void RIVThread::MaybeReload() {
    DWORD now = GetTickCount();
    if (now < nextFileCheck_) return;
    nextFileCheck_ = now + 1500;
    if (FileStamp(iniPath_) != iniStamp_ || FileStamp(csvPath_) != csvStamp_) LoadAll(false);
}

void RIVThread::DoSteering(Vehicle veh, const riv::VehicleCfg& v) {
    if (!riv::DoorUsed(v.steer)) return;

    bool left  = KeyDown(vkL_) || KeyDown(vkL2_);
    bool right = KeyDown(vkR_) || KeyDown(vkR2_);
    if (!GameHasFocus()) left = right = false;
    if (cfg_.gamepad) {
        int lx; GetStickX(lx);
        if (lx < -cfg_.padDeadzone) left = true;
        else if (lx > cfg_.padDeadzone) right = true;
    }
    if (left && right) left = right = false;

    bool changed;
    float cur = GetDoorAngle(veh, v.steer);
    float nxt = riv::SteerStep(cur, left, right, cfg_, changed);
    if (changed) SetDoorAngle(veh, v.steer, nxt, cfg_.doorMode);
}

void RIVThread::Tick() {
    MaybeReload();

    Ped ped = GetPlayerPed();
    if (!IsCharInAnyCar(ped)) return;
    Vehicle veh; GetCarCharIsUsing(ped, &veh);
    if (!DoesVehicleExist(veh)) return;
    eModel model; GetCarModel(veh, &model);
    u32 hash = (u32)model;

    // --- [Hash Enable] / [Display Key]: show the model hash (to add a new row to the csv)
    if (kDisplay_.Poll(vkDisplay_, false) && cfg_.hashEnable)
        ShowText(std::to_string((int)hash), 7000);

    const riv::VehicleCfg* v = table_.Find(hash);

    // --- [Debug Enable]: live speed-needle multiplier with Increase / Decrease keys
    bool inc = kInc_.Poll(vkInc_, true), dec = kDec_.Poll(vkDec_, true);
    if (v && cfg_.debugEnable && (inc || dec)) {
        liveMultiplier_ += inc ? cfg_.step : -cfg_.step;
        ShowText(riv::FloatToText(liveMultiplier_), 7000);
    }
    if (!v) return;

    // --- misc needle (engine health / 1000)
    if (cfg_.miscEnable && riv::DoorUsed(v->misc) && cfg_.isMisc == "temp")
        SetDoorAngle(veh, v->misc, riv::MiscTemp(GetEngineHealthF(veh)), cfg_.doorMode);

    // --- rev needle
    if (riv::DoorUsed(v->rev)) {
        float rpm;
        if (TryGetRPM(veh, rpm)) SetDoorAngle(veh, v->rev, riv::Clamp01(rpm), cfg_.doorMode);
        else if (!warnedRev_) { warnedRev_ = true; Log("RevNeedle is set for '%s' but RPM is not supported in the native port", v->name.c_str()); }
    }

    // --- speed needle
    if (riv::DoorUsed(v->speed)) {
        f32 spd = 0.0f; GetCarSpeed(veh, &spd);
        SetDoorAngle(veh, v->speed, riv::SpeedNeedle(spd, cfg_.debugEnable, liveMultiplier_, v->multiplier), cfg_.doorMode);
    }

    // --- steering wheel
    DoSteering(veh, *v);
}

void RIVThread::RunScript() {
    g_logPath = ModuleDir() + "RIV.log";
    { FILE* f = nullptr; if (fopen_s(&f, g_logPath.c_str(), "w") == 0 && f) fclose(f); }   // fresh log each start
    Log("Real Inside View native port started");
    LoadAll(true);
    while (IsThreadAlive()) {
        Tick();
        Wait(0);                // once per frame, like the .NET Tick event
    }
}

// -------------------------------------------------------------- entry point ---
static RIVThread g_thread;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        g_module = hModule;
        DisableThreadLibraryCalls(hModule);
        ScriptHookManager::RegisterThread(&g_thread);
        break;
    case DLL_PROCESS_DETACH:
        ScriptHookManager::UnregisterThread(&g_thread);
        break;
    }
    return TRUE;
}
