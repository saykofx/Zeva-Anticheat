#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
INIT_MODULE(Threads);
using namespace ProjectZeva::Bootstrapper;

static bool PathLooksTrustedInjectParamA(const char* path)
{
    if (!path || !path[0])
        return false;
    char lower[MAX_PATH] {};
    size_t n = 0;
    for (; path[n] && n + 1 < sizeof(lower); ++n)
    {
        char c = path[n];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
        else if (c == '/')
            c = '\\';
        lower[n] = c;
    }
    lower[n] = 0;
    return strstr(lower, "\\windows\\system32\\") || strstr(lower, "\\windows\\syswow64\\")
        || strstr(lower, "\\windows\\winsxs\\") || strstr(lower, "\\fortnitegame\\")
        || strstr(lower, "zeva.exe");
}

static bool PathLooksTrustedInjectParamW(const wchar_t* path)
{
    if (!path || !path[0])
        return false;
    char narrow[MAX_PATH] {};
    size_t n = 0;
    for (; path[n] && n + 1 < sizeof(narrow); ++n)
        narrow[n] = path[n] < 128 ? (char)path[n] : '?';
    narrow[n] = 0;
    return PathLooksTrustedInjectParamA(narrow);
}

static void BanBadThread(const char* info)
{
    json DetectionInfo;
    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("code")] = BadThreadCreate;
    DetectionInfo[_("ban")] = true;
    DetectionInfo[_("close")] = true;
    DetectionInfo[_("reason")] = _("internal_injection");
    DetectionInfo[_("info")] = info ? info : "BadThreadCreate";
    SendDetectionReport(DetectionInfo);
}

int (*BaseThreadInitThunkOG)(int _StartThread__Cond, void* _StartAddress, void* _Param);
int BaseThreadInitThunkHook(int _StartThread__Cond, void* _StartAddress, void* _Param)
{
    fuckIda;

    if (!IsAddrInLoadedModule(_StartAddress)) [[unlikely]]
    {
        BanBadThread("BadThreadCreate start outside modules");
        ExitThread(0);
        return 0;
    }

    if (_StartAddress == _li(LoadLibraryA))
    {
        const char* dllPath = (const char*)_Param;
        if (dllPath && !PathLooksTrustedInjectParamA(dllPath))
        {
            char info[360] {};
            sprintf_s(info, "LoadLibraryA inject path=%s", dllPath);
            BanBadThread(info);
            ExitThread(0);
            return 0;
        }
    }
    else if (_StartAddress == _li(LoadLibraryW))
    {
        const wchar_t* dllPath = (const wchar_t*)_Param;
        if (dllPath && !PathLooksTrustedInjectParamW(dllPath))
        {
            char info[360] {};
            char narrow[300] {};
            for (size_t i = 0; dllPath[i] && i + 1 < sizeof(narrow); ++i)
                narrow[i] = dllPath[i] < 128 ? (char)dllPath[i] : '?';
            sprintf_s(info, "LoadLibraryW inject path=%s", narrow);
            BanBadThread(info);
            ExitThread(0);
            return 0;
        }
    }

    return BaseThreadInitThunkOG(_StartThread__Cond, _StartAddress, _Param);
}

static bool IsAntiCheatThreadHandle(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE)
        return false;
    const DWORD tid = _li(GetThreadId)(h);
    if (!tid)
        return false;
    for (auto& Thr : AntiCheatThreads)
    {
        if (Thr && _li(GetThreadId)(Thr) == tid)
            return true;
    }
    for (auto& Thr : VerifyCtxThreads)
    {
        if (Thr && _li(GetThreadId)(Thr) == tid)
            return true;
    }
    return false;
}

static bool CallerIsOurModule()
{
    const uint64_t ret = (uint64_t)_ReturnAddress();
    return ret >= (uint64_t)__ThisBase && ret < (uint64_t)__ThisBase + (uint64_t)__ThisSize;
}

static void BanAcSleepAttempt(const char* info)
{
    json DetectionInfo;
    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("code")] = ThreadChecksHooked;
    DetectionInfo[_("ban")] = true;
    DetectionInfo[_("close")] = true;
    DetectionInfo[_("reason")] = _("anticheat_bypass");
    DetectionInfo[_("info")] = info ? info : "ac_thread_suspended";
    ZevaBootLog("ac_suspend_hook_ban");
    SendDetectionReport(DetectionInfo);
}

DWORD(WINAPI* SuspendThreadOG)(HANDLE hThread);
DWORD WINAPI SuspendThreadHook(HANDLE hThread)
{
    fuckIda;
    if (IsAntiCheatThreadHandle(hThread) && !CallerIsOurModule()) [[unlikely]]
    {
        BanAcSleepAttempt("SuspendThread on AC thread");
        return (DWORD)-1;
    }
    return SuspendThreadOG(hThread);
}

#ifndef STATUS_ACCESS_DENIED
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#endif

NTSTATUS(NTAPI* NtSuspendThreadOG)(HANDLE ThreadHandle, PULONG PreviousSuspendCount);
NTSTATUS NTAPI NtSuspendThreadHook(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
{
    fuckIda;
    if (IsAntiCheatThreadHandle(ThreadHandle) && !CallerIsOurModule()) [[unlikely]]
    {
        BanAcSleepAttempt("NtSuspendThread on AC thread");
        return STATUS_ACCESS_DENIED;
    }
    return NtSuspendThreadOG(ThreadHandle, PreviousSuspendCount);
}

void CheckForThreadHooks(void*, uint8_t* ThrLdr)
{
    fuckIda;
    json DetectionInfo;

    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("ban")] = true;

    auto BaseThreadInitThunk_ = LI_FN_NO_DEF(BaseThreadInitThunk).get();
    auto BaseThreadInitThunk__Bytes = *(uint64_t*)BaseThreadInitThunk_;
    auto SuspendThread_ = _li(SuspendThread);
    auto SuspendThread__Bytes = *(uint64_t*)SuspendThread_;
    while (true)
    {
        if (*(uint64_t*)BaseThreadInitThunk_ != BaseThreadInitThunk__Bytes) [[unlikely]]
        {
            DetectionInfo[_("code")] = ThreadChecksHooked;
            DetectionInfo[_("reason")] = _("anticheat_bypass");
            goto _end;
        }
        if (*(uint64_t*)SuspendThread_ != SuspendThread__Bytes) [[unlikely]]
        {
            DetectionInfo[_("code")] = ThreadChecksHooked;
            DetectionInfo[_("reason")] = _("anticheat_bypass");
            DetectionInfo[_("info")] = _("SuspendThread hooked");
            goto _end;
        }

        Sleep(100);
    }
_end:
    SendDetectionReport(DetectionInfo);
}

void Threads__Init()
{
    fuckIda;
    Hook(LI_FN_NO_DEF(BaseThreadInitThunk).cached(), BaseThreadInitThunkHook, BaseThreadInitThunkOG);
    Hook(_li(SuspendThread), SuspendThreadHook, SuspendThreadOG);
    Hook(LI_FN_NO_DEF(NtSuspendThread).cached(), NtSuspendThreadHook, NtSuspendThreadOG);
    SpawnThread(CheckForThreadHooks, true, true);
    ZevaBootLog("threadhooks_btt_suspend_enabled");
}
