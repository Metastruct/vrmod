// VRMod module, an altered version of the original by Catse. Based on the semiofficial module by Pescorr, changed by Metastruct.
// Licence: see LICENSE

#include <gmod/Interface.h>
#include <openvr/openvr.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>
#include <stdlib.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <condition_variable>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d3d9.h>
#include <d3d11.h>
#define PATH_MAX MAX_PATH
#else
#include <GL/gl.h>
#include <sys/mman.h>
#include <dlfcn.h>
#include <link.h>
#include <locale.h>
#include <unistd.h>
#endif
#ifdef VRMOD_USE_SRANIPAL
#include <sranipal/SRanipal.h>
#include <sranipal/SRanipal_Eye.h>
#include <sranipal/SRanipal_Lip.h>
#pragma comment (lib, "SRanipal.lib")
#endif

#define MAX_STR_LEN     256
#define MAX_ACTIONS     128
#define MAX_ACTIONSETS  16
#define PI_F            3.141592654f

enum EActionType{
    ActionType_Pose         = 439,
    ActionType_Vector1      = 708,
    ActionType_Vector2      = 709,
    ActionType_Boolean      = 736,
    ActionType_Skeleton     = 869,
    ActionType_Vibration    = 974,
};

enum ELuaRefIndex{
    LuaRefIndex_EmptyTable,
    LuaRefIndex_PoseTable,
    LuaRefIndex_HmdPose,
    LuaRefIndex_ActionTable,
    LuaRefIndex_LipDataTable,
    LuaRefIndex_LeftEyeDataTable,
    LuaRefIndex_RightEyeDataTable,
    LuaRefIndex_Max,
};

typedef struct {
    vr::VRActionHandle_t handle;
    char fullname[MAX_STR_LEN];
    int luaRefs[2];
    char* name;
    int type;
}action;

typedef struct {
    vr::VRActionSetHandle_t handle;
    char name[MAX_STR_LEN];
}actionSet;

vr::IVRSystem*          g_pSystem = NULL;
vr::IVRInput*           g_pInput = NULL;
vr::TrackedDevicePose_t g_poses[vr::k_unMaxTrackedDeviceCount];
actionSet               g_actionSets[MAX_ACTIONSETS];
int                     g_actionSetCount = 0;
vr::VRActiveActionSet_t g_activeActionSets[MAX_ACTIONSETS];
int                     g_activeActionSetCount = 0;
action                  g_actions[MAX_ACTIONS];
int                     g_actionCount = 0;
char                    g_errorString[MAX_STR_LEN];
vr::VRTextureBounds_t   g_textureBoundsLeft;
vr::VRTextureBounds_t   g_textureBoundsRight;
vr::Texture_t           g_vrTexture;
int                     g_luaRefs[LuaRefIndex_Max];
int                     g_luaRefCount = 0;

char                    g_createTextureOrigBytes[14];
int                     g_captureTarget = 0; // 0=main VR texture, 1=overlay texture

// Overlay system
#define MAX_OVERLAYS    8
vr::VROverlayHandle_t   g_overlays[MAX_OVERLAYS];
int                     g_overlayCount = 0;

#ifdef _WIN32
typedef HRESULT         (APIENTRY* CreateTexture)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
CreateTexture           g_createTexture = NULL;
ID3D11Device*           g_d3d11Device = NULL;
ID3D11Texture2D*        g_d3d11Texture = NULL;
HANDLE                  g_sharedTexture = NULL;
ID3D11Texture2D*        g_overlayD3D11Texture = NULL;
HANDLE                  g_overlaySharedTexture = NULL;
IDirect3DDevice9*       g_pD3D9Device = NULL;
HWND                    g_gameHWND = NULL;
vr::Texture_t           g_overlayVrTexture;
typedef void*           (*CreateInterfaceFn)(const char* pName, int* pReturnCode);
HRESULT APIENTRY CreateTextureHook(IDirect3DDevice9* pDevice, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9** tex, HANDLE* shared_handle) {
    WriteProcessMemory(GetCurrentProcess(), g_createTexture, g_createTextureOrigBytes, 14, NULL);
    HANDLE* target = (g_captureTarget == 0) ? &g_sharedTexture : &g_overlaySharedTexture;
    if (*target == NULL) {
        shared_handle = target;
        pool = D3DPOOL_DEFAULT;
    }
    return g_createTexture(pDevice, w, h, levels, usage, format, pool, tex, shared_handle);
};
#else
typedef struct{
    void ClearEntryPoints();
    uint64_t m_nTotalGLCycles, m_nTotalGLCalls;
    int unknown1;
    int unknown2;
    int m_nOpenGLVersionMajor;
    int m_nOpenGLVersionMinor;
    int m_nOpenGLVersionPatch;
    bool m_bHave_OpenGL;
    char *m_pGLDriverStrings[4];
    int m_nDriverProvider;
    void *firstFunc;
}COpenGLEntryPoints;
typedef void *(*GL_GetProcAddressCallbackFunc_t)(const char *, bool &, const bool, void *);
typedef COpenGLEntryPoints*(*GetOpenGLEntryPoints_t)(GL_GetProcAddressCallbackFunc_t callback);
typedef void            (*glGenTextures_t)(GLsizei n, GLuint *textures);
void*                   g_createTexture = NULL;
GLuint                  g_sharedTexture = GL_INVALID_VALUE;
GLuint                  g_overlaySharedTexture_GL = GL_INVALID_VALUE;
COpenGLEntryPoints*     g_GL = NULL;
vr::Texture_t           g_overlayVrTexture;
void CreateTextureHook(GLsizei n, GLuint *textures) {
    memcpy((void*)g_createTexture, (void*)g_createTextureOrigBytes, 14);
    ((glGenTextures_t)g_createTexture)(n, textures);
    if (g_captureTarget == 0)
        g_sharedTexture = textures[0];
    else
        g_overlaySharedTexture_GL = textures[0];
    return;
}
#endif

#ifdef VRMOD_USE_SRANIPAL
char facial_blend_names[][32] = {
    "Jaw_Right",
    "Jaw_Left",
    "Jaw_Forward",
    "Jaw_Open",
    "Mouth_Ape_Shape",
    "Mouth_Upper_Right",
    "Mouth_Upper_Left",
    "Mouth_Lower_Right",
    "Mouth_Lower_Left",
    "Mouth_Upper_Overturn",
    "Mouth_Lower_Overturn",
    "Mouth_Pout",
    "Mouth_Smile_Right",
    "Mouth_Smile_Left",
    "Mouth_Sad_Right",
    "Mouth_Sad_Left",
    "Cheek_Puff_Right",
    "Cheek_Puff_Left",
    "Cheek_Suck",
    "Mouth_Upper_UpRight",
    "Mouth_Upper_UpLeft",
    "Mouth_Lower_DownRight",
    "Mouth_Lower_DownLeft",
    "Mouth_Upper_Inside",
    "Mouth_Lower_Inside",
    "Mouth_Lower_Overlay",
    "Tongue_LongStep1",
    "Tongue_Left",
    "Tongue_Right",
    "Tongue_Up",
    "Tongue_Down",
    "Tongue_Roll",
    "Tongue_LongStep2",
    "Tongue_UpRight_Morph",
    "Tongue_UpLeft_Morph",
    "Tongue_DownRight_Morph",
    "Tongue_DownLeft_Morph",
};

ViveSR::anipal::Eye::EyeData_v2 eye_data_v2;
ViveSR::anipal::Lip::LipData_v2 lip_data_v2;
HANDLE SRanipalThreadHandle = NULL;
bool SRanipalLipInitialized = false;
bool SRanipalEyeInitialized = false;

void SRanipalDataThread(){
    char lip_image[800 * 400];
    lip_data_v2.image = lip_image;
    int error = ViveSR::Error::WORK;
    while(SRanipalEyeInitialized || SRanipalLipInitialized){
        if(SRanipalEyeInitialized)
            error = ViveSR::anipal::Eye::GetEyeData_v2(&eye_data_v2);
        if(SRanipalLipInitialized)
            error = ViveSR::anipal::Lip::GetLipData_v2(&lip_data_v2);
    }
    return;
}

LUA_FUNCTION(SRanipalInit) {
    if(SRanipalThreadHandle != NULL)
        return 0;
    int error = ViveSR::anipal::Initial(ViveSR::anipal::Eye::ANIPAL_TYPE_EYE_V2, NULL);
    SRanipalEyeInitialized = (error == ViveSR::Error::WORK);
    LUA->PushNumber(error);
    error = ViveSR::anipal::Initial(ViveSR::anipal::Lip::ANIPAL_TYPE_LIP_V2, NULL);
    SRanipalLipInitialized = (error == ViveSR::Error::WORK);
    LUA->PushNumber(error);
    if ((SRanipalThreadHandle = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)SRanipalDataThread, NULL, 0, NULL)) == NULL)
        LUA->ThrowError("Failed to create SRanipal thread");
    return 2;
}

LUA_FUNCTION(SRanipalGetLipData) {
    LUA->ReferencePush(g_luaRefs[LuaRefIndex_LipDataTable]);
    LUA->PushNumber(lip_data_v2.timestamp);
    LUA->SetField(-2, "timestamp");
    for (int i = 0; i < 37; i++) {
        LUA->PushNumber(lip_data_v2.prediction_data.blend_shape_weight[i]);
        LUA->SetField(-2, facial_blend_names[i]);
    }
    return 1;
}

LUA_FUNCTION(SRanipalGetEyeData) {
    LUA->ReferencePush(g_luaRefs[LuaRefIndex_LeftEyeDataTable]);
    LUA->PushNumber(eye_data_v2.timestamp);
    LUA->SetField(-2, "timestamp");
    LUA->PushVector(*(Vector*)&eye_data_v2.verbose_data.left.gaze_direction_normalized);
    LUA->SetField(-2, "gaze_direction");
    LUA->PushVector(*(Vector*)&eye_data_v2.verbose_data.left.gaze_origin_mm);
    LUA->SetField(-2, "gaze_origin_mm");
    LUA->PushNumber(eye_data_v2.verbose_data.left.pupil_diameter_mm);
    LUA->SetField(-2, "pupil_diameter_mm");
    LUA->PushNumber(eye_data_v2.verbose_data.left.eye_openness);
    LUA->SetField(-2, "eye_openness");
    LUA->PushNumber(eye_data_v2.expression_data.left.eye_wide);
    LUA->SetField(-2, "eye_wide");
    LUA->PushNumber(eye_data_v2.expression_data.left.eye_squeeze);
    LUA->SetField(-2, "eye_squeeze");
    LUA->PushNumber(eye_data_v2.expression_data.left.eye_frown);
    LUA->SetField(-2, "eye_frown");
    LUA->ReferencePush(g_luaRefs[LuaRefIndex_RightEyeDataTable]);
    LUA->PushVector(*(Vector*)&eye_data_v2.verbose_data.right.gaze_direction_normalized);
    LUA->SetField(-2, "gaze_direction");
    LUA->PushVector(*(Vector*)&eye_data_v2.verbose_data.right.gaze_origin_mm);
    LUA->SetField(-2, "gaze_origin_mm");
    LUA->PushNumber(eye_data_v2.verbose_data.right.pupil_diameter_mm);
    LUA->SetField(-2, "pupil_diameter_mm");
    LUA->PushNumber(eye_data_v2.verbose_data.right.eye_openness);
    LUA->SetField(-2, "eye_openness");
    LUA->PushNumber(eye_data_v2.expression_data.right.eye_wide);
    LUA->SetField(-2, "eye_wide");
    LUA->PushNumber(eye_data_v2.expression_data.right.eye_squeeze);
    LUA->SetField(-2, "eye_squeeze");
    LUA->PushNumber(eye_data_v2.expression_data.right.eye_frown);
    LUA->SetField(-2, "eye_frown");
    return 2;
}
#endif

void LuaPrint(GarrysMod::Lua::ILuaBase* LUA, const char* msg) {
    LUA->PushSpecial(GarrysMod::Lua::SPECIAL_GLOB);
    LUA->GetField(-1, "print");
    LUA->PushString(msg);
    LUA->Call(1, 0);
    LUA->Pop(1);
}

#ifndef _WIN32
int FindLoadedLibrary(struct dl_phdr_info* info, size_t, void* result) {
    const char* names[] = { "/libvstdlib_client.so", "/libvstdlib.so" };
    size_t len = strlen(info->dlpi_name);
    for (int i = 0; i < 2; i++) {
        size_t n = strlen(names[i]);
        if (len >= n && strcmp(info->dlpi_name + len - n, names[i]) == 0) {
            snprintf((char*)result, PATH_MAX, "%s", info->dlpi_name);
            return 1;
        }
    }
    return 0;
}
#endif

// Sets one of the engine's settings that addons may not change. Only for the functions below, each of them is limited
// to a single setting on purpose: the block list protects players from servers.
// old receives the previous value. False if it could not be changed.
bool SetEngineConVar(const char* convar, int value, double* old) {
#if defined(_WIN32) && !defined(_WIN64)
    return false;
#else
    // Parts of the engine's ConVar and ICvar that are used here (64-bit)
    const int VTABLE_FINDVAR = 16, OFFSET_NAME = 24, OFFSET_ICONVAR = 48, OFFSET_STRING = 72;
    typedef void* (*CreateInterfaceFn)(const char*, int*);
#ifdef _WIN32
    HMODULE lib = GetModuleHandleA("vstdlib.dll");
    CreateInterfaceFn createInterface = lib ? (CreateInterfaceFn)GetProcAddress(lib, "CreateInterface") : NULL;
    char* cvar = createInterface ? (char*)createInterface("VEngineCvar007", NULL) : NULL;
    // This compiler puts the SetValue functions (text, float, int, color) into the table the other way around
    const int VTABLE_SETVALUE = 3;
#else
    char path[PATH_MAX] = "";
    if (!dl_iterate_phdr(FindLoadedLibrary, path))
        return false;
    void* lib = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (lib == NULL)
        return false;
    CreateInterfaceFn createInterface = (CreateInterfaceFn)dlsym(lib, "CreateInterface");
    char* cvar = createInterface ? (char*)createInterface("VEngineCvar007", NULL) : NULL;
    dlclose(lib);
    const int VTABLE_SETVALUE = 0;
#endif
    if (cvar == NULL)
        return false;
    typedef char* (*FindVarFn)(void*, const char*);
    char* var = ((FindVarFn)(*(void***)cvar)[VTABLE_FINDVAR])(cvar, convar);
    if (var == NULL)
        return false;
    const char* name = *(const char**)(var + OFFSET_NAME);
    const char* current = *(const char**)(var + OFFSET_STRING);
    if (name == NULL || strcmp(name, convar) != 0 || current == NULL)
        return false;
    *old = atof(current);
    char text[16];
    snprintf(text, sizeof(text), "%d", value);
    char* iconvar = var + OFFSET_ICONVAR;
    typedef void (*SetValueFn)(void*, const char*);
    ((SetValueFn)(*(void***)iconvar)[VTABLE_SETVALUE])(iconvar, text);
    current = *(const char**)(var + OFFSET_STRING);
    return current != NULL && strcmp(current, text) == 0;
#endif
}

// SetUnfocusedFpsLimit(number fps) returns the old limit, or nil if it could not be changed.
// The desktop window is usually not focused in VR and the game then slows down to 20 fps (fps_max_nofocus).
LUA_FUNCTION(SetUnfocusedFpsLimit) {
    int limit = (int)LUA->CheckNumber(1);
    double old;
    if (!SetEngineConVar("fps_max_nofocus", limit < 0 ? 0 : limit, &old))
        return 0;
    LUA->PushNumber(old);
    return 1;
}

// SetFpsLimit(number fps) is the same for the limit of the focused window (fps_max).
LUA_FUNCTION(SetFpsLimit) {
    int limit = (int)LUA->CheckNumber(1);
    double old;
    if (!SetEngineConVar("fps_max", limit < 0 ? 0 : limit, &old))
        return 0;
    LUA->PushNumber(old);
    return 1;
}

// SetVoiceLoopback(bool on) returns whether it was on, or nil if it could not be changed.
// The game only knows how loud the own voice is while the server sends it back (voice_loopback).
LUA_FUNCTION(SetVoiceLoopback) {
    LUA->CheckType(1, GarrysMod::Lua::Type::BOOL);
    double old;
    if (!SetEngineConVar("voice_loopback", LUA->GetBool(1) ? 1 : 0, &old))
        return 0;
    LUA->PushBool(old != 0);
    return 1;
}

LUA_FUNCTION(GetVersion) {
    LUA->PushNumber(20);
    return 1;
}

LUA_FUNCTION(GetSemiVersion) {
    LUA->PushNumber(103);
    return 1;
}

#ifndef _WIN32
// SteamVR's Linux client can only be started once per process: after VR_Shutdown
// and a second VR_Init every OpenGL texture is rejected (InvalidTexture) and the
// headset stays black. So leaving VR only pauses the connection and the next Init
// reuses it. The module stays loaded across map changes for the same reason.
std::mutex              g_pauseMutex;
std::atomic<bool>       g_paused(false);
std::atomic<unsigned>   g_pauseId(0);

// Nothing else handles events while paused. If SteamVR quits, let go of it.
void PausedThread(unsigned id) {
    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        std::lock_guard<std::mutex> lock(g_pauseMutex);
        if (!g_paused || g_pauseId != id || g_pSystem == NULL)
            return;
        vr::VREvent_t event;
        while (g_pSystem->PollNextEvent(&event, sizeof(event))) {
            if (event.eventType == vr::VREvent_Quit) {
                g_pSystem->AcknowledgeQuit_Exiting();
                vr::VR_Shutdown();
                g_pSystem = NULL;
                g_paused = false;
                return;
            }
        }
    }
}

void PauseVR() {
    std::lock_guard<std::mutex> lock(g_pauseMutex);
    if (g_pSystem == NULL || g_paused)
        return;
    if (vr::VRCompositor())
        vr::VRCompositor()->ClearLastSubmittedFrame();
    g_paused = true;
    std::thread(PausedThread, ++g_pauseId).detach();
}

// True if a paused connection was picked up again
bool ResumeVR() {
    std::lock_guard<std::mutex> lock(g_pauseMutex);
    if (g_pSystem == NULL || !g_paused)
        return false;
    g_paused = false;
    return true;
}
#endif

// SteamVR hands trackers to the pose actions by the role set for them. Other runtimes
// (xrizer on Monado) only list them as devices, so look the roles up in SteamVR's settings.
typedef struct {
    const char* role;
    const char* poseName;
    char        serial[64];
} trackerRole;

trackerRole g_trackerRoles[] = {
    { "TrackerRole_Waist", "pose_waist", "" },
    { "TrackerRole_LeftFoot", "pose_leftfoot", "" },
    { "TrackerRole_RightFoot", "pose_rightfoot", "" },
};

#ifndef _WIN32
// xrizer replaces SteamVR's vrclient.so with its own library
bool IsXrizer() {
    char path[PATH_MAX] = "", real[PATH_MAX];
    uint32_t size = 0;
    if (!vr::VR_GetRuntimePath(path, sizeof(path), &size))
        return false;
    strncat(path, "/bin/linux64/vrclient.so", sizeof(path) - strlen(path) - 1);
    return realpath(path, real) != NULL && strstr(real, "xrizer") != NULL;
}
#endif

void LoadTrackerRoles() {
#ifndef _WIN32
    const char* home = getenv("HOME");
    if (home == NULL)
        return;
    const char* dirs[] = { ".steam/steam", ".local/share/Steam", ".steam/debian-installation" };
    FILE* file = NULL;
    for (int i = 0; i < 3 && file == NULL; i++) {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s/config/steamvr.vrsettings", home, dirs[i]);
        file = fopen(path, "r");
    }
    if (file == NULL)
        return;
    char line[512], serial[64], role[64];
    while (fgets(line, sizeof(line), file)) {
        const char* entry = strstr(line, "/vive_tracker");
        if (entry == NULL || sscanf(entry, "/vive_tracker%63[^\"]\" : \"%63[^\"]\"", serial, role) != 2)
            continue;
        for (trackerRole& r : g_trackerRoles)
            if (strcmp(r.role, role) == 0)
                snprintf(r.serial, sizeof(r.serial), "%s", serial);
    }
    fclose(file);
#endif
}

// Pose of the tracker that has the role for this pose action, false if there is none
bool GetTrackerPoseByRole(const char* poseName, vr::TrackedDevicePose_t* pose) {
    for (trackerRole& r : g_trackerRoles) {
        if (r.serial[0] == 0 || strcmp(r.poseName, poseName) != 0)
            continue;
        for (vr::TrackedDeviceIndex_t i = 1; i < vr::k_unMaxTrackedDeviceCount; i++) {
            if (!g_poses[i].bPoseIsValid || g_pSystem->GetTrackedDeviceClass(i) != vr::TrackedDeviceClass_GenericTracker)
                continue;
            char serial[64] = "";
            g_pSystem->GetStringTrackedDeviceProperty(i, vr::Prop_SerialNumber_String, serial, sizeof(serial));
            if (strcmp(serial, r.serial) == 0) {
                *pose = g_poses[i];
                return true;
            }
        }
    }
    return false;
}

LUA_FUNCTION(IsHMDPresent) {
#ifdef _WIN32
    LUA->PushBool(vr::VR_IsHmdPresent());
#else
    // VR_IsHmdPresent runs lsusb, which Steam's Linux container does not have, so
    // it reports no headset there. Init gives the real error if one is missing.
    LUA->PushBool(vr::VR_IsHmdPresent() || vr::VR_IsRuntimeInstalled());
#endif
    return 1;
}

LUA_FUNCTION(Init) {
#ifndef _WIN32
    if (!ResumeVR()) {
#endif
    if (g_pSystem != NULL)
        LUA->ThrowError("Already initialized");
    vr::HmdError error = vr::VRInitError_None;
    g_pSystem = vr::VR_Init(&error, vr::VRApplication_Scene);
    if (error != vr::VRInitError_None)
        LUA->ThrowError(vr::VR_GetVRInitErrorAsEnglishDescription(error));
#ifndef _WIN32
    }
#endif
    if (!vr::VRCompositor())
        LUA->ThrowError("VRCompositor failed");
#ifndef _WIN32
    // SteamVR 2.19 can get stuck on its first GPU timing buffers. It then leaks a fence and a
    // file handle every frame and gets slower and slower. Explicit timing stopped that in a small
    // test program, but NOT in the game (tested 2026-12-26), so this is not a working fix yet.
    // Only for SteamVR: xrizer waits for SubmitExplicitTimingData in this mode.
    if (!IsXrizer())
        vr::VRCompositor()->SetExplicitTimingMode(vr::VRCompositorTimingMode_Explicit_RuntimePerformsPostPresentHandoff);
#endif
    LoadTrackerRoles();
    for(int i = 0; i < LuaRefIndex_Max; i++){
        LUA->CreateTable();
        g_luaRefs[i] = LUA->ReferenceCreate();
        g_luaRefCount++;
    }
#ifdef _WIN32
    HMODULE hMod = GetModuleHandleA("shaderapidx9.dll");
    if (hMod == NULL) LUA->ThrowError("GetModuleHandleA failed");
    CreateInterfaceFn CreateInterface = (CreateInterfaceFn)GetProcAddress(hMod, "CreateInterface");
    if (CreateInterface == NULL) LUA->ThrowError("GetProcAddress failed");
# ifdef _WIN64
    DWORD_PTR fnAddr = ((DWORD_PTR**)CreateInterface("ShaderDevice001", NULL))[0][5];
    g_pD3D9Device = *(IDirect3DDevice9**)(fnAddr + 8 + (*(DWORD_PTR*)(fnAddr + 3) & 0xFFFFFFFF));
# else
    g_pD3D9Device = **(IDirect3DDevice9***)(((DWORD_PTR**)CreateInterface("ShaderDevice001", NULL))[0][5] + 2);
# endif
    g_createTexture = ((CreateTexture**)g_pD3D9Device)[0][23];
#else
# ifdef __x86_64__
    void *lib = dlopen("libtogl_client.so", RTLD_NOW | RTLD_NOLOAD);
# else
    void *lib = dlopen("libtogl.so", RTLD_NOW | RTLD_NOLOAD);
# endif
    if(lib==NULL) {
        const char *dlErr = dlerror();
        char errBuf[512];
        snprintf(errBuf, sizeof(errBuf), "[VRMod] dlopen libtogl failed: %s", dlErr ? dlErr : "unknown");
        LUA->ThrowError(errBuf);
    }
    GetOpenGLEntryPoints_t GetOpenGLEntryPoints = (GetOpenGLEntryPoints_t)dlsym(lib, "GetOpenGLEntryPoints");
    if(GetOpenGLEntryPoints==NULL) {
        const char *dlErr = dlerror();
        char errBuf[512];
        snprintf(errBuf, sizeof(errBuf), "[VRMod] dlsym GetOpenGLEntryPoints failed: %s", dlErr ? dlErr : "unknown");
        dlclose(lib);
        LUA->ThrowError(errBuf);
    }
    g_GL = GetOpenGLEntryPoints(NULL);
    dlclose(lib);
    if(g_GL == NULL)
        LUA->ThrowError("[VRMod] GetOpenGLEntryPoints returned NULL");
# ifdef __x86_64__
    g_createTexture = *((void**)&g_GL->firstFunc+50);
# else
    g_createTexture = *((void**)&g_GL->firstFunc+48);
# endif
    if(g_createTexture == NULL)
        LUA->ThrowError("[VRMod] Failed to get glGenTextures entry point (NULL at expected offset)");
#endif
    return 0;
}

// Full path of a file in garrysmod/data, throws if it can't be made
void GetDataPath(GarrysMod::Lua::ILuaBase* LUA, const char* fileName, char* path) {
    char currentDir[PATH_MAX];
#ifdef _WIN32
    GetCurrentDirectory(PATH_MAX, currentDir);
#else
    if(getcwd(currentDir, PATH_MAX) == NULL)
        LUA->ThrowError("getcwd failed");
#endif
    if (snprintf(path, PATH_MAX, "%s/garrysmod/data/%s", currentDir, fileName) >= PATH_MAX)
        LUA->ThrowError("Path in the data folder is too long");
#ifndef _WIN32
    // The working directory is not always the game root on Linux. Fall back to
    // the module's own location (garrysmod/lua/bin -> garrysmod/data).
    if (access(path, R_OK) != 0) {
        Dl_info info;
        if (dladdr((void*)CreateTextureHook, &info) && info.dli_fname) {
            const char* slash = strrchr(info.dli_fname, '/');
            char alt[PATH_MAX];
            if (slash && snprintf(alt, PATH_MAX, "%.*s/../../data/%s", (int)(slash - info.dli_fname), info.dli_fname, fileName) < PATH_MAX) {
                char resolved[PATH_MAX];
                if (realpath(alt, resolved) != NULL)
                    memcpy(path, resolved, strlen(resolved) + 1);
            }
        }
    }
#endif
}

// SetApplicationKey(string manifest, string key) makes SteamVR treat the game as the application "key" from the
// manifest (a file in garrysmod/data) instead of steam.app.4000. It then has its own name, picture and bindings,
// and the bindings somebody made for steam.app.4000 are left alone. Call it after Init and before SetActionManifest.
// The manifest is temporary, SteamVR forgets it when it closes. Returns true, or false and the error.
LUA_FUNCTION(SetApplicationKey) {
    const char* fileName = LUA->CheckString(1);
    const char* key = LUA->CheckString(2);
    char path[PATH_MAX];
    GetDataPath(LUA, fileName, path);
    if (g_pSystem == NULL || !vr::VRApplications()) {
        LUA->PushBool(false);
        LUA->PushString("not initialized");
        return 2;
    }
#ifdef _WIN32
    uint32_t pid = (uint32_t)GetCurrentProcessId();
#else
    uint32_t pid = (uint32_t)getpid();
#endif
    vr::EVRApplicationError error = vr::VRApplications()->AddApplicationManifest(path, true);
    if (error == vr::VRApplicationError_None)
        error = vr::VRApplications()->IdentifyApplication(pid, key);
    LUA->PushBool(error == vr::VRApplicationError_None);
    if (error == vr::VRApplicationError_None)
        return 1;
    LUA->PushString(vr::VRApplications()->GetApplicationsErrorNameFromEnum(error));
    return 2;
}

LUA_FUNCTION(SetActionManifest) {
    const char* fileName = LUA->CheckString(1);
    char path[PATH_MAX];
    GetDataPath(LUA, fileName, path);

    // Debug: print resolved path so users can diagnose path issues
    char debugMsg[PATH_MAX + 64];
    snprintf(debugMsg, sizeof(debugMsg), "[VRMod] Action manifest path: %s", path);
    LuaPrint(LUA, debugMsg);

    g_pInput = vr::VRInput();
    vr::EVRInputError inputError = g_pInput->SetActionManifestPath(path);
    if (inputError != vr::VRInputError_None) {
        snprintf(g_errorString, MAX_STR_LEN, "SetActionManifestPath failed (error %d) for: %s", (int)inputError, path);
        LUA->ThrowError(g_errorString);
    }
    FILE* file = fopen(path, "r");
    if (file == NULL) {
        snprintf(g_errorString, MAX_STR_LEN, "Failed to open action manifest at: %s", path);
        LUA->ThrowError(g_errorString);
    }
    memset(g_actions, 0, sizeof(g_actions));
    char word[MAX_STR_LEN];
    char fmt1[MAX_STR_LEN], fmt2[MAX_STR_LEN];
    snprintf(fmt1, MAX_STR_LEN, "%%*[^\"]\"%%%i[^\"]\"", MAX_STR_LEN-1);
    snprintf(fmt2, MAX_STR_LEN, "%%%i[^\"]\"", MAX_STR_LEN-1);
    while (fscanf(file, fmt1, word) == 1 && strcmp(word, "actions") != 0);
    while (fscanf(file, fmt2, word) == 1) {
        if (strchr(word, ']') != nullptr)
            break;
        if (strcmp(word, "name") == 0) {
            if (fscanf(file, fmt1, g_actions[g_actionCount].fullname) != 1)
                break;
            g_actions[g_actionCount].name = g_actions[g_actionCount].fullname;
            for (unsigned int i = 0; i < strlen(g_actions[g_actionCount].fullname); i++) {
                if (g_actions[g_actionCount].fullname[i] == '/')
                    g_actions[g_actionCount].name = g_actions[g_actionCount].fullname + i + 1;
            }
            g_pInput->GetActionHandle(g_actions[g_actionCount].fullname, &(g_actions[g_actionCount].handle));
        }
        if (strcmp(word, "type") == 0) {
            char typeStr[MAX_STR_LEN] = {0};
            if (fscanf(file, fmt1, typeStr) != 1)
                break;
            if (strcmp(typeStr, "boolean") == 0)        g_actions[g_actionCount].type = ActionType_Boolean;
            else if (strcmp(typeStr, "vector1") == 0)  g_actions[g_actionCount].type = ActionType_Vector1;
            else if (strcmp(typeStr, "vector2") == 0)  g_actions[g_actionCount].type = ActionType_Vector2;
            else if (strcmp(typeStr, "pose") == 0)     g_actions[g_actionCount].type = ActionType_Pose;
            else if (strcmp(typeStr, "skeleton") == 0)  g_actions[g_actionCount].type = ActionType_Skeleton;
            else if (strcmp(typeStr, "vibration") == 0) g_actions[g_actionCount].type = ActionType_Vibration;
        }
        if (g_actions[g_actionCount].fullname[0] && g_actions[g_actionCount].type) {
            for(int i = 0; i < 2; i++){
                LUA->CreateTable();
                g_actions[g_actionCount].luaRefs[i] = LUA->ReferenceCreate();
            }
            g_actionCount++;
            if (g_actionCount == MAX_ACTIONS)
                break;
        }
    }
    fclose(file);
    return 0;
}

LUA_FUNCTION(SetActiveActionSets) {
    g_activeActionSetCount = 0;
    for (int i = 0; i < MAX_ACTIONSETS; i++) {
        if (LUA->GetType(i + 1) == GarrysMod::Lua::Type::STRING) {
            const char* actionSetName = LUA->CheckString(i + 1);
            int actionSetIndex = -1;
            for (int j = 0; j < g_actionSetCount; j++) {
                if (strcmp(actionSetName, g_actionSets[j].name) == 0) {
                    actionSetIndex = j;
                    break;
                }
            }
            if (actionSetIndex == -1) {
                g_pInput->GetActionSetHandle(actionSetName, &g_actionSets[g_actionSetCount].handle);
                memcpy(g_actionSets[g_actionSetCount].name, actionSetName, strlen(actionSetName));
                actionSetIndex = g_actionSetCount;
                g_actionSetCount++;
            }
            g_activeActionSets[g_activeActionSetCount].ulActionSet = g_actionSets[actionSetIndex].handle;
            g_activeActionSetCount++;
        }
        else {
            break;
        }
    }
    return 0;
}

void PushMatrixAsTable(GarrysMod::Lua::ILuaBase* LUA, float* mtx, unsigned int rows, unsigned int cols) {
    LUA->CreateTable();
    for (unsigned int row = 0; row < rows; row++) {
        LUA->PushNumber(row + 1);
        LUA->CreateTable();
        for (unsigned int col = 0; col < cols; col++) {
            LUA->PushNumber(col+1);
            LUA->PushNumber(mtx[row * cols + col]);
            LUA->SetTable(-3);
        }
        LUA->SetTable(-3);
    }
}

LUA_FUNCTION(GetDisplayInfo) {
    float fNearZ = (float)LUA->CheckNumber(1);
    float fFarZ = (float)LUA->CheckNumber(2);
    uint32_t recommendedWidth = 0;
    uint32_t recommendedHeight = 0;
    g_pSystem->GetRecommendedRenderTargetSize(&recommendedWidth, &recommendedHeight);
    vr::HmdMatrix44_t projLeft = g_pSystem->GetProjectionMatrix(vr::Hmd_Eye::Eye_Left, fNearZ, fFarZ);
    vr::HmdMatrix44_t projRight = g_pSystem->GetProjectionMatrix(vr::Hmd_Eye::Eye_Right, fNearZ, fFarZ);
    vr::HmdMatrix34_t transformLeft = g_pSystem->GetEyeToHeadTransform(vr::Eye_Left);
    vr::HmdMatrix34_t transformRight = g_pSystem->GetEyeToHeadTransform(vr::Eye_Right);
    LUA->CreateTable();
    PushMatrixAsTable(LUA, (float*)&projLeft, 4, 4);
    LUA->SetField(-2, "ProjectionLeft");
    PushMatrixAsTable(LUA, (float*)&projRight, 4, 4);
    LUA->SetField(-2, "ProjectionRight");
    PushMatrixAsTable(LUA, (float*)&transformLeft, 3, 4);
    LUA->SetField(-2, "TransformLeft");
    PushMatrixAsTable(LUA, (float*)&transformRight, 3, 4);
    LUA->SetField(-2, "TransformRight");
    LUA->PushNumber(recommendedWidth);
    LUA->SetField(-2, "RecommendedWidth");
    LUA->PushNumber(recommendedHeight);
    LUA->SetField(-2, "RecommendedHeight");
    return 1;
}

void WaitForPoses();
#ifndef _WIN32
void WaitForFrames(int timeoutMs, bool forget);
extern std::atomic<bool> g_threaded;
#endif

LUA_FUNCTION(UpdatePosesAndActions) {
#ifndef _WIN32
    if (g_threaded)
        WaitForFrames(100, false);
    else
#endif
        WaitForPoses();
    g_pInput->UpdateActionState(g_activeActionSets, sizeof(vr::VRActiveActionSet_t), g_activeActionSetCount);
    return 0;
}

LUA_FUNCTION(GetPoses) {
    vr::InputPoseActionData_t poseActionData;
    vr::TrackedDevicePose_t pose = g_poses[0];
    char* poseName = (char*)"hmd";
    int poseRef = g_luaRefs[LuaRefIndex_HmdPose];
    LUA->ReferencePush(g_luaRefs[LuaRefIndex_PoseTable]);
    for (int i = -1; i < g_actionCount; i++) {
        if (i != -1){
            if (g_actions[i].type == ActionType_Pose) {
                memset(&poseActionData, 0, sizeof(poseActionData)); // stays untouched on an error
                // Renamed from GetPoseActionData in IVRInput_006+ (identical parameters)
                g_pInput->GetPoseActionDataRelativeToNow(g_actions[i].handle, vr::TrackingUniverseStanding, 0, &poseActionData, sizeof(poseActionData), vr::k_ulInvalidInputValueHandle);
                pose = poseActionData.pose;
                if (!pose.bPoseIsValid)
                    GetTrackerPoseByRole(g_actions[i].name, &pose);
                poseName = g_actions[i].name;
                poseRef = g_actions[i].luaRefs[0];
            } else continue;
        }
        if (pose.bPoseIsValid) {
            vr::HmdMatrix34_t mat = pose.mDeviceToAbsoluteTracking;
            Vector pos;
            Vector vel;
            QAngle ang;
            QAngle angvel;
            pos.x = -mat.m[2][3];
            pos.y = -mat.m[0][3];
            pos.z = mat.m[1][3];
            ang.x = asinf(mat.m[1][2]) * (180.0f / PI_F);
            ang.y = atan2f(mat.m[0][2], mat.m[2][2]) * (180.0f / PI_F);
            ang.z = atan2f(-mat.m[1][0], mat.m[1][1]) * (180.0f / PI_F);
            vel.x = -pose.vVelocity.v[2];
            vel.y = -pose.vVelocity.v[0];
            vel.z = pose.vVelocity.v[1];
            angvel.x = -pose.vAngularVelocity.v[2] * (180.0f / PI_F);
            angvel.y = -pose.vAngularVelocity.v[0] * (180.0f / PI_F);
            angvel.z = pose.vAngularVelocity.v[1] * (180.0f / PI_F);
            LUA->ReferencePush(poseRef);
            LUA->PushVector(pos);
            LUA->SetField(-2, "pos");
            LUA->PushVector(vel);
            LUA->SetField(-2, "vel");
            LUA->PushAngle(ang);
            LUA->SetField(-2, "ang");
            LUA->PushAngle(angvel);
            LUA->SetField(-2, "angvel");
            LUA->SetField(-2, poseName);
        }
    }
    return 1;
}

LUA_FUNCTION(GetActions) {
    vr::InputDigitalActionData_t digitalActionData;
    vr::InputAnalogActionData_t analogActionData;
    vr::VRSkeletalSummaryData_t skeletalSummaryData;
    char* changedActionNames[MAX_ACTIONS];
    bool changedActionStates[MAX_ACTIONS];
    int changedActionCount = 0;
    LUA->ReferencePush(g_luaRefs[LuaRefIndex_ActionTable]);
    for (int i = 0; i < g_actionCount; i++) {
        if (g_actions[i].type == ActionType_Boolean) {
            LUA->PushBool((g_pInput->GetDigitalActionData(g_actions[i].handle, &digitalActionData, sizeof(digitalActionData), vr::k_ulInvalidInputValueHandle) == vr::VRInputError_None && digitalActionData.bState));
            LUA->SetField(-2, g_actions[i].name);
            if(digitalActionData.bChanged){
                changedActionNames[changedActionCount] = g_actions[i].name;
                changedActionStates[changedActionCount] = digitalActionData.bState;
                changedActionCount++;
            }
        }
        else if (g_actions[i].type == ActionType_Vector1) {
            g_pInput->GetAnalogActionData(g_actions[i].handle, &analogActionData, sizeof(analogActionData), vr::k_ulInvalidInputValueHandle);
            LUA->PushNumber(analogActionData.x);
            LUA->SetField(-2, g_actions[i].name);
        }
        else if (g_actions[i].type == ActionType_Vector2) {
            LUA->ReferencePush(g_actions[i].luaRefs[0]);
            g_pInput->GetAnalogActionData(g_actions[i].handle, &analogActionData, sizeof(analogActionData), vr::k_ulInvalidInputValueHandle);
            LUA->PushNumber(analogActionData.x);
            LUA->SetField(-2, "x");
            LUA->PushNumber(analogActionData.y);
            LUA->SetField(-2, "y");
            LUA->SetField(-2, g_actions[i].name);
        }
        else if (g_actions[i].type == ActionType_Skeleton) {
            // IVRInput_007+ added the eSummaryType parameter. The pre-parameter behaviour was
            // animation derived, so FromAnimation preserves it. Switch to VRSummaryType_FromDevice
            // (lower latency, raw values) if finger curls feel unresponsive.
            memset(&skeletalSummaryData, 0, sizeof(skeletalSummaryData)); // stays untouched on an error
            g_pInput->GetSkeletalSummaryData(g_actions[i].handle, vr::VRSummaryType_FromAnimation, &skeletalSummaryData);
            LUA->ReferencePush(g_actions[i].luaRefs[0]);
            LUA->ReferencePush(g_actions[i].luaRefs[1]);
            for (int j = 0; j < 5; j++) {
                LUA->PushNumber(j + 1);
                LUA->PushNumber(skeletalSummaryData.flFingerCurl[j]);
                LUA->SetTable(-3);
            }
            LUA->SetField(-2, "fingerCurls");
            LUA->SetField(-2, g_actions[i].name);
        }
    }
    if (changedActionCount == 0){
        LUA->ReferencePush(g_luaRefs[LuaRefIndex_EmptyTable]);
    }else{
        LUA->CreateTable();
        for(int i = 0; i < changedActionCount; i++){
            LUA->PushBool(changedActionStates[i]);
            LUA->SetField(-2,changedActionNames[i]);
        }
    }
    return 2;
}

LUA_FUNCTION(ShareTextureBegin) {
    char patch[] = "\x68\x0\x0\x0\x0\xC3\x44\x24\x04\x0\x0\x0\x0\xC3";
    *(uint32_t*)(patch + 1) = (uint32_t)((uintptr_t)CreateTextureHook);
#if defined _WIN64 || defined __x86_64__
    patch[5] = '\xC7';
    *(uint32_t*)(patch + 9) = (uint32_t)((uintptr_t)CreateTextureHook >> 32);
#endif
#ifdef _WIN32
    if (ReadProcessMemory(GetCurrentProcess(), g_createTexture, g_createTextureOrigBytes, 14, NULL) == 0)
        LUA->ThrowError("ReadProcessMemory failed");
    if (WriteProcessMemory(GetCurrentProcess(), g_createTexture, patch, 14, NULL) == 0)
        LUA->ThrowError("WriteProcessMemory failed");
#else
    uintptr_t pageSize = (uintptr_t)getpagesize();
    uintptr_t startAddr = (uintptr_t)g_createTexture;
    uintptr_t alignedAddr = startAddr & ~(pageSize - 1);
    size_t protectLen = ((startAddr + 14) - alignedAddr + pageSize - 1) & ~(pageSize - 1);
    if(mprotect((void*)alignedAddr, protectLen, PROT_READ | PROT_WRITE | PROT_EXEC) == -1) {
        int savedErrno = errno;
        char errBuf[256];
        snprintf(errBuf, sizeof(errBuf), "[VRMod] mprotect failed: errno=%d addr=%p len=%lu", savedErrno, (void*)alignedAddr, (unsigned long)protectLen);
        LUA->ThrowError(errBuf);
    }
    memcpy((void*)g_createTextureOrigBytes, (void*)g_createTexture, 14);
    memcpy((void*)g_createTexture, (void*)patch, 14);
#endif
    return 0;
}

LUA_FUNCTION(ShareTextureFinish) {
#ifdef _WIN32
    if (g_sharedTexture == NULL)
        LUA->ThrowError("g_sharedTexture is null");
    if (D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, NULL, D3D11_SDK_VERSION, &g_d3d11Device, NULL, NULL) != S_OK)
        LUA->ThrowError("D3D11CreateDevice failed");
    ID3D11Resource* res;
    if (FAILED(g_d3d11Device->OpenSharedResource(g_sharedTexture, __uuidof(ID3D11Resource), (void**)&res)))
        LUA->ThrowError("OpenSharedResource failed");
    if (FAILED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&g_d3d11Texture)))
        LUA->ThrowError("QueryInterface failed");
    g_vrTexture.handle = g_d3d11Texture;
    g_vrTexture.eType = vr::TextureType_DirectX;
#else
    if (g_sharedTexture == GL_INVALID_VALUE)
        LUA->ThrowError("g_sharedTexture is invalid");
    g_vrTexture.handle = (void*)(uintptr_t)g_sharedTexture;
    g_vrTexture.eType = vr::TextureType_OpenGL;
#endif
    g_vrTexture.eColorSpace = vr::ColorSpace_Auto;
    return 0;
}

LUA_FUNCTION(SetSubmitTextureBounds) {
    g_textureBoundsLeft.uMin = (float)LUA->CheckNumber(1);
    g_textureBoundsLeft.vMin = (float)LUA->CheckNumber(2);
    g_textureBoundsLeft.uMax = (float)LUA->CheckNumber(3);
    g_textureBoundsLeft.vMax = (float)LUA->CheckNumber(4);
    g_textureBoundsRight.uMin = (float)LUA->CheckNumber(5);
    g_textureBoundsRight.vMin = (float)LUA->CheckNumber(6);
    g_textureBoundsRight.uMax = (float)LUA->CheckNumber(7);
    g_textureBoundsRight.vMax = (float)LUA->CheckNumber(8);
    return 0;
}

void SubmitEyes(int* errors) {
    errors[0] = vr::VRCompositor()->Submit(vr::EVREye::Eye_Left, &g_vrTexture, &g_textureBoundsLeft);
    errors[1] = vr::VRCompositor()->Submit(vr::EVREye::Eye_Right, &g_vrTexture, &g_textureBoundsRight);
}

void WaitForPoses() {
    // The headset pose uses the compositor's tracking space, all others are standing
    if (vr::VRCompositor()->GetTrackingSpace() != vr::TrackingUniverseStanding)
        vr::VRCompositor()->SetTrackingSpace(vr::TrackingUniverseStanding);
    vr::VRCompositor()->WaitGetPoses(g_poses, vr::k_unMaxTrackedDeviceCount, NULL, 0);
}

// Reports a rejected frame once per distinct error instead of failing silently
void ReportSubmitErrors(GarrysMod::Lua::ILuaBase* LUA, const int* errors) {
    static int lastError[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        if (errors[i] != vr::VRCompositorError_None && errors[i] != lastError[i]) {
            char msg[128];
            snprintf(msg, sizeof(msg), "[VRMod] Compositor rejected the %s eye image (error %d)", i ? "right" : "left", errors[i]);
            LuaPrint(LUA, msg);
        }
#ifndef _WIN32
        // One rejected frame is normal when VR starts again, a second of them is not
        static int invalidFrames = 0;
        if (i == 0) {
            invalidFrames = errors[i] == vr::VRCompositorError_InvalidTexture ? invalidFrames + 1 : 0;
            if (invalidFrames == 90)
                LuaPrint(LUA, "[VRMod] SteamVR keeps rejecting the image. Restart Garry's Mod (needed after SteamVR was restarted)");
        }
#endif
        if (errors[i] == vr::VRCompositorError_None && lastError[i] != 0 && i == 0)
            LuaPrint(LUA, "[VRMod] Compositor accepts the image again");
        lastError[i] = errors[i];
    }
}

#ifndef _WIN32
// Multicore rendering (gmod_mcore_test 1): Lua only queues the drawing, another thread of the
// game does it later. Submitting from Lua would send an unfinished image, from a thread that
// does not have the OpenGL context. The game shows the finished frame with SDL_GL_SwapWindow
// on the thread that drew it, so that is where the image is submitted and where the wait for
// the headset happens. Meanwhile the main thread already works on the next frame.
//
//   main thread      ... QueueFrame, draw both eyes | game logic of the next frame | UpdatePosesAndActions waits for the poses
//   render thread                                   | draw, submit, swap, WaitGetPoses |
//
// Works the same without multicore rendering, there it is all one thread.
//
// Frames are shown in the order they were queued, so a count is enough to know which one a swap
// belongs to: the main thread waits until none are left, and is then in step again after a stall.
std::mutex              g_frameMutex;
std::condition_variable g_frameChanged;
int                     g_framesQueued = 0;             // protected by g_frameMutex
bool                    g_frameBusy = false;            // protected by g_frameMutex, the render thread is using OpenVR
unsigned int            g_swapCount = 0;                // protected by g_frameMutex
std::atomic<bool>       g_threaded(false);
std::atomic<bool>       g_threadSubmitted(false);
int                     g_threadErrors[2] = { 0, 0 };   // written while g_frameBusy, read while not
typedef void            (*SwapWindow_t)(void*);
SwapWindow_t            g_swapWindow = NULL;

void OnSwapWindow(void* window) {
    bool frame = false;
    {
        std::lock_guard<std::mutex> lock(g_frameMutex);
        g_swapCount++;
        if (g_framesQueued > 0)
            frame = g_frameBusy = true;
    }
    if (frame) {
        SubmitEyes(g_threadErrors);
        g_threadSubmitted = true;
    }
    g_swapWindow(window);
    if (frame) {
        WaitForPoses();
        {
            std::lock_guard<std::mutex> lock(g_frameMutex);
            g_frameBusy = false;
            if (g_framesQueued > 0)
                g_framesQueued--;
        }
        g_frameChanged.notify_all();
    }
}

// Waits until the render thread is done with all queued frames. After the timeout the game continues with
// the old poses. The frame still counts, it is shown later (long loading hitch), unless nothing at all was
// shown since the last timeout: then it never will be (minimized window) and is forgotten.
void WaitForFrames(int timeoutMs, bool forget) {
    static unsigned int swapsAtTimeout = 0;
    std::unique_lock<std::mutex> lock(g_frameMutex);
    if (!g_frameChanged.wait_for(lock, std::chrono::milliseconds(timeoutMs), [] { return g_framesQueued == 0; })) {
        if (g_swapCount == swapsAtTimeout)
            forget = true;
        swapsAtTimeout = g_swapCount;
    }
    // Never continue while the render thread is using OpenVR and g_poses
    g_frameChanged.wait(lock, [] { return !g_frameBusy; });
    if (forget)
        g_framesQueued = 0;
}

// Points the game's own import of SDL_GL_SwapWindow to OnSwapWindow. Stays for as long as the game runs.
bool HookSwapWindow() {
    if (g_swapWindow != NULL)
        return true;
# ifdef __x86_64__
    void* lib = dlopen("launcher_client.so", RTLD_NOW | RTLD_NOLOAD);
    if (lib == NULL)
        return false;
    struct link_map* map = NULL;
    SwapWindow_t original = (SwapWindow_t)dlsym(lib, "SDL_GL_SwapWindow");
    bool found = dlinfo(lib, RTLD_DI_LINKMAP, &map) == 0 && map != NULL && original != NULL;
    dlclose(lib); // the game keeps it loaded
    if (!found)
        return false;
    const ElfW(Sym)* symbols = NULL;
    const char* strings = NULL;
    const ElfW(Rela)* tables[2] = { NULL, NULL };
    size_t sizes[2] = { 0, 0 };
    for (ElfW(Dyn)* d = map->l_ld; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_SYMTAB)          symbols = (const ElfW(Sym)*)d->d_un.d_ptr;
        else if (d->d_tag == DT_STRTAB)     strings = (const char*)d->d_un.d_ptr;
        else if (d->d_tag == DT_JMPREL)     tables[0] = (const ElfW(Rela)*)d->d_un.d_ptr;
        else if (d->d_tag == DT_PLTRELSZ)   sizes[0] = d->d_un.d_val;
        else if (d->d_tag == DT_RELA)       tables[1] = (const ElfW(Rela)*)d->d_un.d_ptr;
        else if (d->d_tag == DT_RELASZ)     sizes[1] = d->d_un.d_val;
    }
    if (symbols == NULL || strings == NULL)
        return false;
    for (int i = 0; i < 2; i++) {
        for (size_t j = 0; tables[i] != NULL && j < sizes[i] / sizeof(ElfW(Rela)); j++) {
            const ElfW(Rela)& rel = tables[i][j];
            if (strcmp(strings + symbols[ELF64_R_SYM(rel.r_info)].st_name, "SDL_GL_SwapWindow") != 0)
                continue;
            if (ELF64_R_TYPE(rel.r_info) != R_X86_64_JUMP_SLOT && ELF64_R_TYPE(rel.r_info) != R_X86_64_GLOB_DAT)
                continue;
            void** slot = (void**)(map->l_addr + rel.r_offset);
            uintptr_t page = (uintptr_t)slot & ~((uintptr_t)getpagesize() - 1);
            if (mprotect((void*)page, getpagesize(), PROT_READ | PROT_WRITE) != 0)
                return false;
            g_swapWindow = original;
            __atomic_store_n(slot, (void*)OnSwapWindow, __ATOMIC_SEQ_CST);
            return true;
        }
    }
# endif
    return false;
}
#endif

// SetThreadedFrames(bool enable) returns true if frames are now submitted by the thread that draws them.
// QueueFrame has to be called once for every frame then, and multicore rendering can be used. Call this again
// if frames without QueueFrame were in between, so that they don't get mistaken for the queued ones.
LUA_FUNCTION(SetThreadedFrames) {
#ifdef _WIN32
    LUA->PushBool(false);
#else
    WaitForFrames(100, true);
    g_threaded = LUA->GetBool(1) && HookSwapWindow();
    g_threadSubmitted = false;
    if (g_threaded)
        usleep(50000); // the render thread shows what it was still working on
    LUA->PushBool(g_threaded);
#endif
    return 1;
}

// QueueFrame() - the frame that is being drawn now has to be submitted when the game shows it
LUA_FUNCTION(QueueFrame) {
#ifndef _WIN32
    if (g_threaded && g_pSystem != NULL && vr::VRCompositor()) {
        std::lock_guard<std::mutex> lock(g_frameMutex);
        g_framesQueued++;
    }
#endif
    return 0;
}

LUA_FUNCTION(SubmitSharedTexture) {
#ifdef _WIN32
    if (g_d3d11Texture == NULL)
        return 0;
    IDirect3DQuery9* pEventQuery = nullptr;
    g_pD3D9Device->CreateQuery(D3DQUERYTYPE_EVENT, &pEventQuery);
    if (pEventQuery != nullptr)
    {
        pEventQuery->Issue(D3DISSUE_END);
        {
            DWORD result;
            DWORD timeout = 100; // 100ms timeout
            while (timeout-- > 0) {
                result = pEventQuery->GetData(nullptr, 0, D3DGETDATA_FLUSH);
                if (result == S_OK) break;
                Sleep(1);
            }
        }
        pEventQuery->Release();
    }
#endif
#ifndef _WIN32
    if (g_threaded) {
        // The render thread submits, see OnSwapWindow. Only report its result here.
        if (g_threadSubmitted.exchange(false))
            ReportSubmitErrors(LUA, g_threadErrors);
        return 0;
    }
#endif
    if (g_pSystem != NULL && vr::VRCompositor()) {
        int errors[2];
        SubmitEyes(errors);
        ReportSubmitErrors(LUA, errors);
    }
    return 0;
}

LUA_FUNCTION(Shutdown) {
#ifndef _WIN32
    WaitForFrames(100, true); // the render thread must not use OpenVR after this
    g_threaded = false;
#endif
    // Destroy all overlays before VR shutdown
    if (g_overlayCount > 0 && vr::VROverlay()) {
        for (int i = 0; i < g_overlayCount; i++)
            vr::VROverlay()->DestroyOverlay(g_overlays[i]);
    }
    g_overlayCount = 0;

#ifdef _WIN32
    if (g_pSystem != NULL) {
        vr::VR_Shutdown();
        g_pSystem = NULL;
    }
#else
    PauseVR();
#endif
    for(int i = 0; i < g_luaRefCount; i++)
        LUA->ReferenceFree(g_luaRefs[i]);
    g_luaRefCount = 0;
    for(int i = 0; i < g_actionCount; i++)
        for(int j = 0; j < 2; j++)
            LUA->ReferenceFree(g_actions[i].luaRefs[j]);
    g_actionCount = 0;
    g_actionSetCount = 0;
    g_activeActionSetCount = 0;
    g_captureTarget = 0;
#ifdef _WIN32
    if (g_overlayD3D11Texture != NULL) {
        g_overlayD3D11Texture->Release();
        g_overlayD3D11Texture = NULL;
    }
    g_overlaySharedTexture = NULL;
    if (g_d3d11Device != NULL) {
        g_d3d11Device->Release();
        g_d3d11Device = NULL;
    }
    g_d3d11Texture = NULL;
    g_pD3D9Device = NULL;
    g_sharedTexture = NULL;
    g_gameHWND = NULL;
#else
    g_sharedTexture = GL_INVALID_VALUE;
    g_overlaySharedTexture_GL = GL_INVALID_VALUE;
#endif
    memset(&g_overlayVrTexture, 0, sizeof(g_overlayVrTexture));
#ifdef VRMOD_USE_SRANIPAL
    SRanipalLipInitialized = false;
    SRanipalEyeInitialized = false;
    ViveSR::anipal::Release(ViveSR::anipal::Lip::ANIPAL_TYPE_LIP_V2);
    ViveSR::anipal::Release(ViveSR::anipal::Eye::ANIPAL_TYPE_EYE_V2);
    if(SRanipalThreadHandle != NULL){
        CloseHandle(SRanipalThreadHandle);
        SRanipalThreadHandle = NULL;
    }
#endif
    return 0;
}

LUA_FUNCTION(TriggerHaptic) {
    const char* actionName = LUA->CheckString(1);
    for (int i = 0; i < g_actionCount; i++) {
        if (strcmp(g_actions[i].name, actionName) == 0) {
            g_pInput->TriggerHapticVibrationAction(g_actions[i].handle, (float)LUA->CheckNumber(2), (float)LUA->CheckNumber(3), (float)LUA->CheckNumber(4), (float)LUA->CheckNumber(5), vr::k_ulInvalidInputValueHandle);
            break;
        }
    }
    return 0;
}

LUA_FUNCTION(GetTrackedDeviceNames) {
    LUA->CreateTable();
    if (g_pSystem == NULL) return 1;
    int tableIndex = 1;
    char name[MAX_STR_LEN];
    for (int i = 0; i < vr::k_unMaxTrackedDeviceCount; i++) {
        if (g_pSystem->GetStringTrackedDeviceProperty(i, vr::Prop_ControllerType_String, name, MAX_STR_LEN) > 1) {
            LUA->PushNumber(tableIndex);
            LUA->PushString(name);
            LUA->SetTable(-3);
            tableIndex++;
        }
    }
    return 1;
}

#ifdef _WIN32
static HWND GetGameHWNDInternal() {
    if (g_gameHWND != NULL) return g_gameHWND;
    if (g_pD3D9Device != NULL) {
        D3DDEVICE_CREATION_PARAMETERS params;
        if (SUCCEEDED(g_pD3D9Device->GetCreationParameters(&params)) && params.hFocusWindow != NULL) {
            g_gameHWND = params.hFocusWindow;
            return g_gameHWND;
        }
    }
    g_gameHWND = FindWindowA("Valve001", NULL);
    return g_gameHWND;
}

LUA_FUNCTION(GetGameHWND) {
    HWND hwnd = GetGameHWNDInternal();
    if (hwnd == NULL) {
        LUA->PushBool(false);
        return 1;
    }
    LUA->PushNumber((double)(uintptr_t)hwnd);
    return 1;
}

LUA_FUNCTION(SendKeyEvent) {
    HWND hwnd = GetGameHWNDInternal();
    if (hwnd == NULL) {
        LUA->PushBool(false);
        LUA->PushString("HWND not available");
        return 2;
    }
    int vk = (int)LUA->CheckNumber(1);
    bool pressed = LUA->GetBool(2);
    if (vk < 0 || vk > 254) {
        LUA->PushBool(false);
        LUA->PushString("Invalid VK code");
        return 2;
    }
    // The game goes by the scan code. The third argument sets it, with 0xE000 for the extended keys: the same virtual key
    // can be on two keys (enter), and for others it depends on the keyboard layout of Windows.
    UINT scanCode = LUA->IsType(3, GarrysMod::Lua::Type::NUMBER) ? (UINT)LUA->GetNumber(3) : 0;
    bool givenScanCode = scanCode != 0;
    if (!givenScanCode)
        scanCode = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    LPARAM lParam;
    bool extended = (vk == VK_RCONTROL || vk == VK_RMENU ||
        vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END ||
        vk == VK_PRIOR || vk == VK_NEXT ||
        vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN);
    if (givenScanCode)
        extended = (scanCode & 0xFF00) == 0xE000;
    scanCode &= 0xFF;
    if (pressed) {
        lParam = 1 | (scanCode << 16);
        if (extended) lParam |= (1 << 24);
    } else {
        lParam = 1 | (scanCode << 16) | (1 << 30) | ((LPARAM)1 << 31);
        if (extended) lParam |= (1 << 24);
    }
    PostMessageA(hwnd, pressed ? WM_KEYDOWN : WM_KEYUP, (WPARAM)vk, lParam);
    LUA->PushBool(true);
    return 1;
}

LUA_FUNCTION(DebugGetAsyncKeyState) {
    int vk = (int)LUA->CheckNumber(1);
    SHORT state = GetAsyncKeyState(vk);
    LUA->PushBool((state & 0x8000) != 0);
    return 1;
}
#endif

// =========================================================================
// B4+B5: Event Polling + Device Properties (v103)
// =========================================================================

LUA_FUNCTION(PollNextEvent) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    vr::VREvent_t event;
    if (!g_pSystem->PollNextEvent(&event, sizeof(event))) {
        LUA->PushBool(false);
        return 1;
    }
    LUA->CreateTable();
    LUA->PushNumber(event.eventType);
    LUA->SetField(-2, "type");
    LUA->PushNumber(event.trackedDeviceIndex);
    LUA->SetField(-2, "deviceIndex");
    LUA->PushNumber(event.eventAgeSeconds);
    LUA->SetField(-2, "age");
    return 1;
}

LUA_FUNCTION(IsTrackedDeviceConnected) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    LUA->PushBool(g_pSystem->IsTrackedDeviceConnected(
        (vr::TrackedDeviceIndex_t)(int)LUA->CheckNumber(1)));
    return 1;
}

LUA_FUNCTION(GetTrackedDeviceClass) {
    if (g_pSystem == NULL) { LUA->PushNumber(0); return 1; }
    LUA->PushNumber((int)g_pSystem->GetTrackedDeviceClass(
        (vr::TrackedDeviceIndex_t)(int)LUA->CheckNumber(1)));
    return 1;
}

LUA_FUNCTION(GetFloatTrackedDeviceProperty) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    vr::ETrackedPropertyError err;
    float val = g_pSystem->GetFloatTrackedDeviceProperty(
        (vr::TrackedDeviceIndex_t)(int)LUA->CheckNumber(1),
        (vr::ETrackedDeviceProperty)(int)LUA->CheckNumber(2), &err);
    if (err != vr::TrackedProp_Success) { LUA->PushBool(false); return 1; }
    LUA->PushNumber(val);
    return 1;
}

LUA_FUNCTION(GetInt32TrackedDeviceProperty) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    vr::ETrackedPropertyError err;
    int32_t val = g_pSystem->GetInt32TrackedDeviceProperty(
        (vr::TrackedDeviceIndex_t)(int)LUA->CheckNumber(1),
        (vr::ETrackedDeviceProperty)(int)LUA->CheckNumber(2), &err);
    if (err != vr::TrackedProp_Success) { LUA->PushBool(false); return 1; }
    LUA->PushNumber(val);
    return 1;
}

LUA_FUNCTION(GetStringTrackedDeviceProperty) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    char buf[MAX_STR_LEN];
    vr::ETrackedPropertyError err;
    g_pSystem->GetStringTrackedDeviceProperty(
        (vr::TrackedDeviceIndex_t)(int)LUA->CheckNumber(1),
        (vr::ETrackedDeviceProperty)(int)LUA->CheckNumber(2),
        buf, MAX_STR_LEN, &err);
    if (err != vr::TrackedProp_Success) { LUA->PushBool(false); return 1; }
    LUA->PushString(buf);
    return 1;
}

// Whether the SteamVR menu is open. The game gets no input from the controllers meanwhile.
LUA_FUNCTION(IsDashboardVisible) {
    LUA->PushBool(g_pSystem != NULL && vr::VROverlay() != NULL && vr::VROverlay()->IsDashboardVisible());
    return 1;
}

LUA_FUNCTION(ShouldApplicationPause) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    LUA->PushBool(g_pSystem->ShouldApplicationPause());
    return 1;
}

LUA_FUNCTION(ShouldApplicationReduceRenderingWork) {
    if (g_pSystem == NULL) { LUA->PushBool(false); return 1; }
    LUA->PushBool(g_pSystem->ShouldApplicationReduceRenderingWork());
    return 1;
}

// =========================================================================
// B3: Frame Timing + Performance (v103)
// =========================================================================

LUA_FUNCTION(GetFrameTiming) {
    if (!vr::VRCompositor()) { LUA->PushBool(false); return 1; }
    vr::Compositor_FrameTiming timing;
    timing.m_nSize = sizeof(vr::Compositor_FrameTiming);
    uint32_t framesAgo = 0;
    if (LUA->IsType(1, GarrysMod::Lua::Type::NUMBER))
        framesAgo = (uint32_t)LUA->CheckNumber(1);
    if (!vr::VRCompositor()->GetFrameTiming(&timing, framesAgo)) {
        LUA->PushBool(false);
        return 1;
    }
    LUA->CreateTable();
    LUA->PushNumber(timing.m_nFrameIndex);              LUA->SetField(-2, "frameIndex");
    LUA->PushNumber(timing.m_nNumFramePresents);        LUA->SetField(-2, "framePresents");
    LUA->PushNumber(timing.m_nNumMisPresented);         LUA->SetField(-2, "misPresented");
    LUA->PushNumber(timing.m_nNumDroppedFrames);        LUA->SetField(-2, "droppedFrames");
    LUA->PushNumber(timing.m_nReprojectionFlags);       LUA->SetField(-2, "reprojectionFlags");
    LUA->PushNumber(timing.m_flPreSubmitGpuMs);         LUA->SetField(-2, "preSubmitGpuMs");
    LUA->PushNumber(timing.m_flPostSubmitGpuMs);        LUA->SetField(-2, "postSubmitGpuMs");
    LUA->PushNumber(timing.m_flTotalRenderGpuMs);       LUA->SetField(-2, "totalRenderGpuMs");
    LUA->PushNumber(timing.m_flCompositorRenderGpuMs);  LUA->SetField(-2, "compositorGpuMs");
    LUA->PushNumber(timing.m_flCompositorRenderCpuMs);  LUA->SetField(-2, "compositorCpuMs");
    LUA->PushNumber(timing.m_flCompositorIdleCpuMs);    LUA->SetField(-2, "compositorIdleCpuMs");
    LUA->PushNumber(timing.m_flClientFrameIntervalMs);  LUA->SetField(-2, "clientFrameIntervalMs");
    LUA->PushNumber(timing.m_flPresentCallCpuMs);       LUA->SetField(-2, "presentCallCpuMs");
    LUA->PushNumber(timing.m_flWaitForPresentCpuMs);    LUA->SetField(-2, "waitForPresentCpuMs");
    LUA->PushNumber(timing.m_flSubmitFrameMs);          LUA->SetField(-2, "submitFrameMs");
    return 1;
}

LUA_FUNCTION(GetFrameTimeRemaining) {
    if (!vr::VRCompositor()) { LUA->PushNumber(0); return 1; }
    LUA->PushNumber(vr::VRCompositor()->GetFrameTimeRemaining());
    return 1;
}

LUA_FUNCTION(IsMotionSmoothingEnabled) {
    if (!vr::VRCompositor()) { LUA->PushBool(false); return 1; }
    LUA->PushBool(vr::VRCompositor()->IsMotionSmoothingEnabled());
    return 1;
}

LUA_FUNCTION(FadeToColor) {
    if (!vr::VRCompositor()) return 0;
    vr::VRCompositor()->FadeToColor(
        (float)LUA->CheckNumber(1),
        (float)LUA->CheckNumber(2),
        (float)LUA->CheckNumber(3),
        (float)LUA->CheckNumber(4),
        (float)LUA->CheckNumber(5),
        LUA->GetBool(6));
    return 0;
}

LUA_FUNCTION(VRSuspendRendering) {
    if (!vr::VRCompositor()) return 0;
    vr::VRCompositor()->SuspendRendering(LUA->GetBool(1));
    return 0;
}

// =========================================================================
// B1: Full Skeletal Bone Data (v103)
// =========================================================================

LUA_FUNCTION(GetSkeletalBoneData) {
    if (g_pInput == NULL) { LUA->PushBool(false); return 1; }
    const char* actionName = LUA->CheckString(1);
    int motionRange = 0;
    if (LUA->IsType(2, GarrysMod::Lua::Type::NUMBER))
        motionRange = (int)LUA->CheckNumber(2);

    // Find skeleton action handle
    vr::VRActionHandle_t handle = vr::k_ulInvalidActionHandle;
    for (int i = 0; i < g_actionCount; i++) {
        if (g_actions[i].type == ActionType_Skeleton && strcmp(g_actions[i].name, actionName) == 0) {
            handle = g_actions[i].handle;
            break;
        }
    }
    if (handle == vr::k_ulInvalidActionHandle) { LUA->PushBool(false); return 1; }

    vr::VRBoneTransform_t bones[31];
    vr::EVRInputError err = g_pInput->GetSkeletalBoneData(handle,
        vr::VRSkeletalTransformSpace_Model,
        (vr::EVRSkeletalMotionRange)motionRange, bones, 31);
    if (err != vr::VRInputError_None) { LUA->PushBool(false); return 1; }

    LUA->CreateTable();
    for (int i = 0; i < 31; i++) {
        LUA->PushNumber(i);
        LUA->CreateTable();
        // position (HmdVector4_t: x,y,z,w)
        LUA->PushNumber(bones[i].position.v[0]); LUA->SetField(-2, "px");
        LUA->PushNumber(bones[i].position.v[1]); LUA->SetField(-2, "py");
        LUA->PushNumber(bones[i].position.v[2]); LUA->SetField(-2, "pz");
        // orientation (HmdQuaternionf_t: w,x,y,z)
        LUA->PushNumber(bones[i].orientation.w);  LUA->SetField(-2, "rw");
        LUA->PushNumber(bones[i].orientation.x);  LUA->SetField(-2, "rx");
        LUA->PushNumber(bones[i].orientation.y);  LUA->SetField(-2, "ry");
        LUA->PushNumber(bones[i].orientation.z);  LUA->SetField(-2, "rz");
        LUA->SetTable(-3);
    }
    return 1;
}

// =========================================================================
// A1: IVROverlay - Overlay System (v103)
// =========================================================================

LUA_FUNCTION(ShareOverlayTextureBegin) {
    g_captureTarget = 1;
    char patch[] = "\x68\x0\x0\x0\x0\xC3\x44\x24\x04\x0\x0\x0\x0\xC3";
    *(uint32_t*)(patch + 1) = (uint32_t)((uintptr_t)CreateTextureHook);
#if defined _WIN64 || defined __x86_64__
    patch[5] = '\xC7';
    *(uint32_t*)(patch + 9) = (uint32_t)((uintptr_t)CreateTextureHook >> 32);
#endif
#ifdef _WIN32
    if (ReadProcessMemory(GetCurrentProcess(), g_createTexture, g_createTextureOrigBytes, 14, NULL) == 0)
        LUA->ThrowError("ShareOverlayTextureBegin: ReadProcessMemory failed");
    if (WriteProcessMemory(GetCurrentProcess(), g_createTexture, patch, 14, NULL) == 0)
        LUA->ThrowError("ShareOverlayTextureBegin: WriteProcessMemory failed");
#else
    uintptr_t pageSize = (uintptr_t)getpagesize();
    uintptr_t startAddr = (uintptr_t)g_createTexture;
    uintptr_t alignedAddr = startAddr & ~(pageSize - 1);
    size_t protectLen = ((startAddr + 14) - alignedAddr + pageSize - 1) & ~(pageSize - 1);
    if(mprotect((void*)alignedAddr, protectLen, PROT_READ | PROT_WRITE | PROT_EXEC) == -1) {
        g_captureTarget = 0;
        LUA->ThrowError("ShareOverlayTextureBegin: mprotect failed");
    }
    memcpy((void*)g_createTextureOrigBytes, (void*)g_createTexture, 14);
    memcpy((void*)g_createTexture, (void*)patch, 14);
#endif
    return 0;
}

LUA_FUNCTION(ShareOverlayTextureFinish) {
    g_captureTarget = 0; // Reset capture target
#ifdef _WIN32
    if (g_overlaySharedTexture == NULL)
        LUA->ThrowError("ShareOverlayTextureFinish: g_overlaySharedTexture is null");
    // Reuse existing D3D11 device if already created, otherwise create one
    if (g_d3d11Device == NULL) {
        if (D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, NULL, D3D11_SDK_VERSION, &g_d3d11Device, NULL, NULL) != S_OK)
            LUA->ThrowError("ShareOverlayTextureFinish: D3D11CreateDevice failed");
    }
    ID3D11Resource* res;
    if (FAILED(g_d3d11Device->OpenSharedResource(g_overlaySharedTexture, __uuidof(ID3D11Resource), (void**)&res)))
        LUA->ThrowError("ShareOverlayTextureFinish: OpenSharedResource failed");
    if (FAILED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&g_overlayD3D11Texture)))
        LUA->ThrowError("ShareOverlayTextureFinish: QueryInterface failed");
    res->Release();
    g_overlayVrTexture.handle = g_overlayD3D11Texture;
    g_overlayVrTexture.eType = vr::TextureType_DirectX;
#else
    if (g_overlaySharedTexture_GL == GL_INVALID_VALUE)
        LUA->ThrowError("ShareOverlayTextureFinish: g_overlaySharedTexture_GL is invalid");
    g_overlayVrTexture.handle = (void*)(uintptr_t)g_overlaySharedTexture_GL;
    g_overlayVrTexture.eType = vr::TextureType_OpenGL;
#endif
    g_overlayVrTexture.eColorSpace = vr::ColorSpace_Auto;
    return 0;
}

LUA_FUNCTION(CreateVROverlay) {
    if (!vr::VROverlay()) { LUA->PushBool(false); return 1; }
    if (g_overlayCount >= MAX_OVERLAYS) {
        LUA->PushBool(false);
        LUA->PushString("Max overlays reached");
        return 2;
    }
    const char* key = LUA->CheckString(1);
    const char* name = LUA->CheckString(2);
    vr::VROverlayHandle_t handle;
    vr::EVROverlayError err = vr::VROverlay()->CreateOverlay(key, name, &handle);
    if (err != vr::VROverlayError_None) {
        LUA->PushBool(false);
        snprintf(g_errorString, MAX_STR_LEN, "CreateOverlay failed (error %d)", (int)err);
        LUA->PushString(g_errorString);
        return 2;
    }
    g_overlays[g_overlayCount++] = handle;
    // Return handle as two 32-bit numbers to avoid Lua double precision loss
    LUA->PushNumber((double)handle);
    return 1;
}

LUA_FUNCTION(DestroyVROverlay) {
    if (!vr::VROverlay()) { LUA->PushBool(false); return 1; }
    vr::VROverlayHandle_t handle = (vr::VROverlayHandle_t)(uint64_t)LUA->CheckNumber(1);
    vr::VROverlay()->DestroyOverlay(handle);
    for (int i = 0; i < g_overlayCount; i++) {
        if (g_overlays[i] == handle) {
            g_overlays[i] = g_overlays[--g_overlayCount];
            break;
        }
    }
    LUA->PushBool(true);
    return 1;
}

LUA_FUNCTION(SetOverlayTexture) {
    if (!vr::VROverlay()) { LUA->PushBool(false); return 1; }
    vr::VROverlayHandle_t handle = (vr::VROverlayHandle_t)(uint64_t)LUA->CheckNumber(1);
    // Use overlay-dedicated texture
    if (g_overlayVrTexture.handle == NULL) { LUA->PushBool(false); return 1; }
    vr::EVROverlayError err = vr::VROverlay()->SetOverlayTexture(handle, &g_overlayVrTexture);
    LUA->PushBool(err == vr::VROverlayError_None);
    return 1;
}

LUA_FUNCTION(OverlayControl) {
    if (!vr::VROverlay()) { LUA->PushBool(false); return 1; }
    vr::VROverlayHandle_t handle = (vr::VROverlayHandle_t)(uint64_t)LUA->CheckNumber(1);
    vr::IVROverlay* overlay = vr::VROverlay();

    LUA->CheckType(2, GarrysMod::Lua::Type::TABLE);
    LUA->GetField(2, "cmd");
    if (!LUA->IsType(-1, GarrysMod::Lua::Type::STRING)) {
        LUA->Pop(1);
        LUA->PushBool(false);
        return 1;
    }
    const char* cmd = LUA->GetString(-1);
    LUA->Pop(1);

    if (strcmp(cmd, "show") == 0) {
        overlay->ShowOverlay(handle);
    } else if (strcmp(cmd, "hide") == 0) {
        overlay->HideOverlay(handle);
    } else if (strcmp(cmd, "setWidth") == 0) {
        LUA->GetField(2, "value");
        overlay->SetOverlayWidthInMeters(handle, (float)LUA->GetNumber(-1));
        LUA->Pop(1);
    } else if (strcmp(cmd, "setAlpha") == 0) {
        LUA->GetField(2, "value");
        overlay->SetOverlayAlpha(handle, (float)LUA->GetNumber(-1));
        LUA->Pop(1);
    } else if (strcmp(cmd, "setColor") == 0) {
        LUA->GetField(2, "r"); float r = (float)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "g"); float g = (float)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "b"); float b = (float)LUA->GetNumber(-1); LUA->Pop(1);
        overlay->SetOverlayColor(handle, r, g, b);
    } else if (strcmp(cmd, "setSortOrder") == 0) {
        LUA->GetField(2, "value");
        overlay->SetOverlaySortOrder(handle, (uint32_t)LUA->GetNumber(-1));
        LUA->Pop(1);
    } else if (strcmp(cmd, "setTextureBounds") == 0) {
        vr::VRTextureBounds_t bounds;
        LUA->GetField(2, "uMin"); bounds.uMin = (float)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "vMin"); bounds.vMin = (float)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "uMax"); bounds.uMax = (float)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "vMax"); bounds.vMax = (float)LUA->GetNumber(-1); LUA->Pop(1);
        overlay->SetOverlayTextureBounds(handle, &bounds);
    } else if (strcmp(cmd, "setTransformAbsolute") == 0) {
        LUA->GetField(2, "origin");
        int origin = (int)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "matrix");
        vr::HmdMatrix34_t mat;
        memset(&mat, 0, sizeof(mat));
        for (int r = 0; r < 3; r++) {
            LUA->PushNumber(r + 1); LUA->GetTable(-2);
            for (int c = 0; c < 4; c++) {
                LUA->PushNumber(c + 1); LUA->GetTable(-2);
                mat.m[r][c] = (float)LUA->GetNumber(-1); LUA->Pop(1);
            }
            LUA->Pop(1);
        }
        LUA->Pop(1);
        overlay->SetOverlayTransformAbsolute(handle, (vr::ETrackingUniverseOrigin)origin, &mat);
    } else if (strcmp(cmd, "setTransformTrackedDevice") == 0) {
        LUA->GetField(2, "deviceIndex");
        int devIdx = (int)LUA->GetNumber(-1); LUA->Pop(1);
        LUA->GetField(2, "matrix");
        vr::HmdMatrix34_t mat;
        memset(&mat, 0, sizeof(mat));
        for (int r = 0; r < 3; r++) {
            LUA->PushNumber(r + 1); LUA->GetTable(-2);
            for (int c = 0; c < 4; c++) {
                LUA->PushNumber(c + 1); LUA->GetTable(-2);
                mat.m[r][c] = (float)LUA->GetNumber(-1); LUA->Pop(1);
            }
            LUA->Pop(1);
        }
        LUA->Pop(1);
        overlay->SetOverlayTransformTrackedDeviceRelative(handle,
            (vr::TrackedDeviceIndex_t)devIdx, &mat);
    } else if (strcmp(cmd, "isVisible") == 0) {
        LUA->PushBool(overlay->IsOverlayVisible(handle));
        return 1;
    } else {
        LUA->PushBool(false);
        return 1;
    }
    LUA->PushBool(true);
    return 1;
}

// =========================================================================

LUA_FUNCTION(GetModuleInfo) {
    LUA->CreateTable();
    LUA->PushString("semiofficial");
    LUA->SetField(-2, "name");
    LUA->PushNumber(103);
    LUA->SetField(-2, "version");
#ifdef VRMOD_USE_SRANIPAL
    LUA->PushBool(true);
#else
    LUA->PushBool(false);
#endif
    LUA->SetField(-2, "sranipal_support");
    LUA->PushNumber(MAX_ACTIONS);
    LUA->SetField(-2, "max_actions");
    LUA->PushNumber(MAX_ACTIONSETS);
    LUA->SetField(-2, "max_actionsets");
    LUA->PushNumber(MAX_STR_LEN);
    LUA->SetField(-2, "max_str_len");
    // v103 capabilities
    LUA->PushBool(true);  LUA->SetField(-2, "event_polling");
    LUA->PushBool(true);  LUA->SetField(-2, "frame_timing");
    LUA->PushBool(true);  LUA->SetField(-2, "skeleton_bones");
    LUA->PushBool(true);  LUA->SetField(-2, "overlay");
    LUA->PushNumber(MAX_OVERLAYS);
    LUA->SetField(-2, "max_overlays");
    return 1;
}

GMOD_MODULE_OPEN(){
#ifndef _WIN32
    Dl_info self;
    if (dladdr((void*)CreateTextureHook, &self) && self.dli_fname)
        dlopen(self.dli_fname, RTLD_NOW | RTLD_NODELETE); // see PauseVR
    // Without a UTF-8 locale the game cuts every text at the first letter that is not ASCII, e.g. on the chat keyboard.
    // Its launcher sets one, but it is back to "C" by now. Only the character type, so that numbers keep their point.
    const char* ctype = setlocale(LC_CTYPE, nullptr);
    if (!ctype || !strcmp(ctype, "C") || !strcmp(ctype, "POSIX")) {
        if (!setlocale(LC_CTYPE, "en_US.UTF-8"))
            setlocale(LC_CTYPE, "C.UTF-8");
    }
#endif
    LUA->PushSpecial(GarrysMod::Lua::SPECIAL_GLOB);
    LUA->GetField(-1, "vrmod");
    if (!LUA->IsType(-1, GarrysMod::Lua::Type::TABLE)) {
        LUA->Pop(1);
        LUA->CreateTable();
    }
    LUA->PushCFunction(GetVersion);
    LUA->SetField(-2, "GetVersion");
    LUA->PushCFunction(SetUnfocusedFpsLimit);
    LUA->SetField(-2, "SetUnfocusedFpsLimit");
    LUA->PushCFunction(SetFpsLimit);
    LUA->SetField(-2, "SetFpsLimit");
    LUA->PushCFunction(SetVoiceLoopback);
    LUA->SetField(-2, "SetVoiceLoopback");
    LUA->PushCFunction(GetSemiVersion);
    LUA->SetField(-2, "GetSemiVersion");
    LUA->PushCFunction(IsHMDPresent);
    LUA->SetField(-2, "IsHMDPresent");
    LUA->PushCFunction(Init);
    LUA->SetField(-2, "Init");
    LUA->PushCFunction(SetApplicationKey);
    LUA->SetField(-2, "SetApplicationKey");
    LUA->PushCFunction(SetActionManifest);
    LUA->SetField(-2, "SetActionManifest");
    LUA->PushCFunction(SetActiveActionSets);
    LUA->SetField(-2, "SetActiveActionSets");
    LUA->PushCFunction(GetDisplayInfo);
    LUA->SetField(-2, "GetDisplayInfo");
    LUA->PushCFunction(UpdatePosesAndActions);
    LUA->SetField(-2, "UpdatePosesAndActions");
    LUA->PushCFunction(GetPoses);
    LUA->SetField(-2, "GetPoses");
    LUA->PushCFunction(GetActions);
    LUA->SetField(-2, "GetActions");
    LUA->PushCFunction(ShareTextureBegin);
    LUA->SetField(-2, "ShareTextureBegin");
    LUA->PushCFunction(ShareTextureFinish);
    LUA->SetField(-2, "ShareTextureFinish");
    LUA->PushCFunction(SetSubmitTextureBounds);
    LUA->SetField(-2, "SetSubmitTextureBounds");
    LUA->PushCFunction(SetThreadedFrames);
    LUA->SetField(-2, "SetThreadedFrames");
    LUA->PushCFunction(QueueFrame);
    LUA->SetField(-2, "QueueFrame");
    LUA->PushCFunction(SubmitSharedTexture);
    LUA->SetField(-2, "SubmitSharedTexture");
    LUA->PushCFunction(Shutdown);
    LUA->SetField(-2, "Shutdown");
    LUA->PushCFunction(TriggerHaptic);
    LUA->SetField(-2, "TriggerHaptic");
    LUA->PushCFunction(GetTrackedDeviceNames);
    LUA->SetField(-2, "GetTrackedDeviceNames");
    LUA->PushCFunction(GetModuleInfo);
    LUA->SetField(-2, "GetModuleInfo");
#ifdef _WIN32
    LUA->PushCFunction(GetGameHWND);
    LUA->SetField(-2, "GetGameHWND");
    LUA->PushCFunction(SendKeyEvent);
    LUA->SetField(-2, "SendKeyEvent");
    LUA->PushCFunction(DebugGetAsyncKeyState);
    LUA->SetField(-2, "DebugGetAsyncKeyState");
#endif
#ifdef VRMOD_USE_SRANIPAL
    LUA->PushCFunction(SRanipalInit);
    LUA->SetField(-2, "SRanipalInit");
    LUA->PushCFunction(SRanipalGetLipData);
    LUA->SetField(-2, "SRanipalGetLipData");
    LUA->PushCFunction(SRanipalGetEyeData);
    LUA->SetField(-2, "SRanipalGetEyeData");
#endif
    // v103: B4+B5 Event Polling + Device Properties
    LUA->PushCFunction(PollNextEvent);
    LUA->SetField(-2, "PollNextEvent");
    LUA->PushCFunction(IsTrackedDeviceConnected);
    LUA->SetField(-2, "IsTrackedDeviceConnected");
    LUA->PushCFunction(GetTrackedDeviceClass);
    LUA->SetField(-2, "GetTrackedDeviceClass");
    LUA->PushCFunction(GetFloatTrackedDeviceProperty);
    LUA->SetField(-2, "GetFloatTrackedDeviceProperty");
    LUA->PushCFunction(GetInt32TrackedDeviceProperty);
    LUA->SetField(-2, "GetInt32TrackedDeviceProperty");
    LUA->PushCFunction(GetStringTrackedDeviceProperty);
    LUA->SetField(-2, "GetStringTrackedDeviceProperty");
    LUA->PushCFunction(IsDashboardVisible);
    LUA->SetField(-2, "IsDashboardVisible");
    LUA->PushCFunction(ShouldApplicationPause);
    LUA->SetField(-2, "ShouldApplicationPause");
    LUA->PushCFunction(ShouldApplicationReduceRenderingWork);
    LUA->SetField(-2, "ShouldApplicationReduceRenderingWork");
    // v103: B3 Frame Timing + Performance
    LUA->PushCFunction(GetFrameTiming);
    LUA->SetField(-2, "GetFrameTiming");
    LUA->PushCFunction(GetFrameTimeRemaining);
    LUA->SetField(-2, "GetFrameTimeRemaining");
    LUA->PushCFunction(IsMotionSmoothingEnabled);
    LUA->SetField(-2, "IsMotionSmoothingEnabled");
    LUA->PushCFunction(FadeToColor);
    LUA->SetField(-2, "FadeToColor");
    LUA->PushCFunction(VRSuspendRendering);
    LUA->SetField(-2, "SuspendRendering");
    // v103: B1 Skeletal Bone Data
    LUA->PushCFunction(GetSkeletalBoneData);
    LUA->SetField(-2, "GetSkeletalBoneData");
    // v103: A1 Overlay System
    LUA->PushCFunction(ShareOverlayTextureBegin);
    LUA->SetField(-2, "ShareOverlayTextureBegin");
    LUA->PushCFunction(ShareOverlayTextureFinish);
    LUA->SetField(-2, "ShareOverlayTextureFinish");
    LUA->PushCFunction(CreateVROverlay);
    LUA->SetField(-2, "CreateOverlay");
    LUA->PushCFunction(DestroyVROverlay);
    LUA->SetField(-2, "DestroyOverlay");
    LUA->PushCFunction(SetOverlayTexture);
    LUA->SetField(-2, "SetOverlayTexture");
    LUA->PushCFunction(OverlayControl);
    LUA->SetField(-2, "OverlayControl");
    LUA->SetField(-2, "vrmod");
    return 0;
}

GMOD_MODULE_CLOSE(){
#ifndef _WIN32
    WaitForFrames(100, true);
    g_threaded = false;
    // The references belong to the Lua state that is closing
    g_luaRefCount = 0;
    g_actionCount = 0;
    PauseVR();
#endif
    return 0;
}
