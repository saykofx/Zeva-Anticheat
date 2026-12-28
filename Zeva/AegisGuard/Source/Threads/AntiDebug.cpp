#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"

void AntiDebugThr()
{
    fuckIda;
    auto CurrentProcessHandle = _li(GetCurrentProcess)();
    auto NtQueryInformationProcess_ = _li(NtQueryInformationProcess);
    
    auto NtQueryInformationProcess__Bytes = *(uint64_t*)NtQueryInformationProcess_;
    while (true)
    {
        auto PEB = (PPEB)__readgsqword(0x60);
        unsigned char KernelDebugInfo = *(unsigned char*)0x7ffe02d4;
        DWORD dwProcessDebugFlags = 0xFFFFFFFF;
        DWORD dwReturned = 0;
        HANDLE hProcessDebugObject = nullptr;

        NTSTATUS statusFlags = 0;
        NTSTATUS statusObject = 0;

        if (NtQueryInformationProcess__Bytes != *(uint64_t*)NtQueryInformationProcess_)
            goto _rep;

        statusFlags = NtQueryInformationProcess_(CurrentProcessHandle, (PROCESSINFOCLASS)0x1f, &dwProcessDebugFlags, sizeof(DWORD), &dwReturned);
        statusObject = NtQueryInformationProcess_(CurrentProcessHandle, (PROCESSINFOCLASS)0x1e, &hProcessDebugObject, sizeof(HANDLE), &dwReturned);

        if (!NT_SUCCESS(statusFlags) || !NT_SUCCESS(statusObject))
        {
            Sleep(100);
            continue;
        }

        if (PEB->BeingDebugged || dwProcessDebugFlags == 0 || hProcessDebugObject != 0 || (KernelDebugInfo & 0x01) || (KernelDebugInfo & 0x02))
        {
        _rep:
            if (SoftKillWindow() || SoftKillConnectingOnly())
            {
                ZevaBootLog("antidebug_soft");
                Sleep(100);
                continue;
            }

            json DetectionInfo;
            DetectionInfo[_("type")] = _("detection");
            DetectionInfo[_("code")] = DebuggerDetected;
            DetectionInfo[_("ban")] = true;
            DetectionInfo[_("info")] = _("Debugger / debug object attached");
            ZevaBootLog("antidebug_ban");
            SendDetectionReport(DetectionInfo);
            return;
        }

        Sleep(100);
    }
}

void AntiDebug__Init()
{
    fuckIda;

    if (SoftKillWindow() || FortniteCL != 18675304)
    {
        ZevaBootLog(SoftKillWindow() ? "antidebug_skip_soft" : "antidebug_skip_nonstorm");
        wipeFunction(AntiDebug__Init);
        return;
    }

    SpawnThread(AntiDebugThr, true);

    wipeFunction(AntiDebug__Init);
}
