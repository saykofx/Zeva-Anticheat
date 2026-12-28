#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include <unordered_set>
#include <tlhelp32.h>
using namespace ProjectZeva::Types;
INIT_MODULE(Integrity);

static bool PathContainsI(const wchar_t* path, size_t chars, const wchar_t* needle)
{
    if (!path || !needle || !chars)
        return false;
    size_t nlen = 0;
    while (needle[nlen])
        ++nlen;
    if (!nlen || chars < nlen)
        return false;
    for (size_t i = 0; i + nlen <= chars; ++i)
    {
        size_t j = 0;
        for (; j < nlen; ++j)
        {
            wchar_t a = path[i + j];
            wchar_t b = needle[j];
            if (a >= L'A' && a <= L'Z')
                a = (wchar_t)(a + 32);
            if (b >= L'A' && b <= L'Z')
                b = (wchar_t)(b + 32);
            if (a != b)
                break;
        }
        if (j == nlen)
            return true;
    }
    return false;
}

static bool IsTrustedLateLoadPath(const wchar_t* path, unsigned short lenBytes)
{
    if (!path || lenBytes < sizeof(wchar_t))
        return false;
    const size_t chars = lenBytes / sizeof(wchar_t);
    if (PathContainsI(path, chars, L"\\windows\\system32\\"))
        return true;
    if (PathContainsI(path, chars, L"\\windows\\syswow64\\"))
        return true;
    if (PathContainsI(path, chars, L"\\windows\\winsxs\\"))
        return true;
    if (PathContainsI(path, chars, L"\\fortnitegame\\"))
        return true;
    if (PathContainsI(path, chars, L"\\microsoft\\"))
        return true;
    if (PathContainsI(path, chars, L"zeva.exe"))
        return true;
    return false;
}

static bool LooksLikeValidPeImage(const char* base)
{
    if (!base)
        return false;
    __try
    {
        auto dos = (IMAGE_DOS_HEADER*)base;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE)
            return false;
        auto nt = (IMAGE_NT_HEADERS*)(__int64(base) + dos->e_lfanew);
        return nt->Signature == IMAGE_NT_SIGNATURE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static void NarrowPath(const wchar_t* path, unsigned short lenBytes, char* out, size_t outCap)
{
    if (!out || !outCap)
        return;
    out[0] = 0;
    if (!path || !lenBytes)
        return;
    const size_t chars = lenBytes / sizeof(wchar_t);
    size_t n = chars < outCap - 1 ? chars : outCap - 1;
    for (size_t i = 0; i < n; ++i)
        out[i] = path[i] ? (char)path[i] : '?';
    out[n] = 0;
}

static void BanInternalInjection(int code, const char* info)
{
    json DetectionInfo;
    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("ban")] = true;
    DetectionInfo[_("close")] = true;
    DetectionInfo[_("code")] = code;
    DetectionInfo[_("reason")] = _("internal_injection");
    DetectionInfo[_("info")] = info ? info : "internal_injection";
    ZevaBootLog("injection_detect");
    SendDetectionReport(DetectionInfo);
}

void InjectionScanThr(void*, uint8_t*)
{
    fuckIda;

    ZevaBootLog("injection_scan_start");

    std::unordered_set<uintptr_t> known;
    auto snapshotKnown = [&]()
    {
        auto PEB = (PEB_T*)__readgsqword(0x60);
        if (!PEB || !PEB->Ldr)
            return;
        auto Entry = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
        auto Head = Entry;
        if (!Entry)
            return;
        do
        {
            known.insert((uintptr_t)Entry->DllBase);
        }
        while ((Entry = (LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != Head);
    };
    snapshotKnown();

    while (!bDeath)
    {
        Sleep(150);

        auto PEB = (PEB_T*)__readgsqword(0x60);
        if (!PEB || !PEB->Ldr)
            continue;

        auto Entry = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
        auto Head = Entry;
        if (!Entry)
            continue;

        do
        {
            const uintptr_t base = (uintptr_t)Entry->DllBase;
            if (!base || known.count(base))
                continue;

            const bool noPath = !Entry->FullDllName.Buffer || Entry->FullDllName.Length == 0;
            const bool noName = !Entry->BaseDllName.Buffer || Entry->BaseDllName.Length == 0;
            const bool trusted =
                !noPath && IsTrustedLateLoadPath(Entry->FullDllName.Buffer, Entry->FullDllName.Length);
            const bool validPe = LooksLikeValidPeImage(Entry->DllBase);

            if (trusted && validPe && !noName)
            {
                known.insert(base);
                continue;
            }

            if (!noPath && !noName && validPe && VerifyEmbeddedSignature(Entry->FullDllName.Buffer))
            {
                known.insert(base);
                continue;
            }

            char info[512] {};
            char path8[400] {};
            if (!noPath)
                NarrowPath(Entry->FullDllName.Buffer, Entry->FullDllName.Length, path8, sizeof(path8));
            const int code = (noPath || noName || !validPe) ? (int)ManualMappedDLL : (int)UnsignedDLLLoaded;
            sprintf_s(
                info,
                "%s path=%s base=%p",
                code == (int)ManualMappedDLL ? "ManualMappedDLL" : "UnsignedDLLLoaded",
                path8[0] ? path8 : "?",
                (void*)base);

            known.insert(base);
            BanInternalInjection(code, info);
            return;
        }
        while ((Entry = (LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != Head);
    }
}

void InjectorThreadScanThr(void*, uint8_t*)
{
    fuckIda;
    ZevaBootLog("injector_thread_scan_start");

    auto NtQueryInformationThread_ = _li(NtQueryInformationThread);
    const DWORD pid = _li(GetCurrentProcessId)();

    while (!bDeath)
    {
        Sleep(200);

        HANDLE hSnap = _li(CreateToolhelp32Snapshot)(TH32CS_SNAPTHREAD, 0);
        if (hSnap == INVALID_HANDLE_VALUE)
            continue;

        THREADENTRY32 te {};
        te.dwSize = sizeof(te);
        if (_li(Thread32First)(hSnap, &te))
        {
            do
            {
                if (te.th32OwnerProcessID != pid)
                    continue;

                HANDLE hThread = _li(OpenThread)(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                if (!hThread)
                    continue;

                uintptr_t startAddr = 0;
                ULONG outLen = 0;
                const NTSTATUS st = NtQueryInformationThread_(
                    hThread, (THREADINFOCLASS)9, &startAddr, sizeof(startAddr), &outLen);
                _li(CloseHandle)(hThread);

                if (!NT_SUCCESS(st) || !startAddr)
                    continue;

                if (IsAddrInLoadedModule((void*)startAddr))
                    continue;

                char info[160] {};
                sprintf_s(info, "BadThreadCreate start=0x%llx (injector)", (unsigned long long)startAddr);
                _li(CloseHandle)(hSnap);
                BanInternalInjection(BadThreadCreate, info);
                return;
            }
            while (_li(Thread32Next)(hSnap, &te));
        }
        _li(CloseHandle)(hSnap);
    }
}

void ExtremeInjectorProcessScanThr(void*, uint8_t*)
{
    fuckIda;
    ZevaBootLog("extreme_injector_watch");

    while (!bDeath)
    {
        Sleep(500);

        HANDLE hSnap = _li(CreateToolhelp32Snapshot)(TH32CS_SNAPPROCESS, 0);
        if (hSnap == INVALID_HANDLE_VALUE)
            continue;

        PROCESSENTRY32W pe {};
        pe.dwSize = sizeof(pe);
        bool hit = false;
        char hitName[260] {};

        if (_li(Process32FirstW)(hSnap, &pe))
        {
            do
            {
                wchar_t lower[MAX_PATH] {};
                size_t n = 0;
                for (; pe.szExeFile[n] && n + 1 < MAX_PATH; ++n)
                {
                    wchar_t c = pe.szExeFile[n];
                    if (c >= L'A' && c <= L'Z')
                        c = (wchar_t)(c + 32);
                    lower[n] = c;
                }
                lower[n] = 0;

                const bool isInjectorTool =
                    (wcsstr(lower, L"extreme") && wcsstr(lower, L"inject"))
                    || wcsstr(lower, L"extremeinjector") || wcsstr(lower, L"xenos64")
                    || wcsstr(lower, L"xenos.exe") || wcsstr(lower, L"ghinjector")
                    || wcsstr(lower, L"gh injector");

                if (isInjectorTool)
                {
                    hit = true;
                    for (size_t i = 0; i < n && i + 1 < sizeof(hitName); ++i)
                        hitName[i] = pe.szExeFile[i] < 128 ? (char)pe.szExeFile[i] : '?';
                    hitName[n < sizeof(hitName) ? n : sizeof(hitName) - 1] = 0;
                    break;
                }
            }
            while (_li(Process32NextW)(hSnap, &pe));
        }
        _li(CloseHandle)(hSnap);

        if (hit)
        {
            char info[320] {};
            sprintf_s(info, "injector_process=%s", hitName[0] ? hitName : "unknown");
            BanInternalInjection(ManualMappedDLL, info);
            return;
        }

        if (_li(FindWindowW)(nullptr, L"Extreme Injector")
            || _li(FindWindowW)(nullptr, L"Extreme Injector v3")
            || _li(FindWindowW)(nullptr, L"Extreme Injector v3.7.3"))
        {
            BanInternalInjection(ManualMappedDLL, "injector_window=Extreme Injector");
            return;
        }
    }
}

void IntegrityThr(void*, uint8_t* ThrLdr)
{
    fuckIda;

    auto text = GetSect(__ThisBase, _(".text"));
    auto rdata = GetSect(gameBase, _(".rdata"));

    if (!text || !rdata)
        while (true)
            Sleep(1000);

    auto ThisTextBuf = (void*)(__int64(__ThisBase) + text->VirtualAddress);
    auto ThisTextSize = text->Misc.VirtualSize;
    auto RDataBuf = (void*)(__int64(gameBase) + rdata->VirtualAddress);
    auto RDataSize = rdata->Misc.VirtualSize;
    json DetectionInfo;

    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("ban")] = true;

    auto InitialHash = crc32(ThisTextBuf, (uint32)ThisTextSize, 0);
    auto InitialRDataHash = crc32(RDataBuf, (uint32)RDataSize, 0);

    auto dosHeader = (IMAGE_DOS_HEADER*)gameBase;
    auto ntHeader = (IMAGE_NT_HEADERS*)(__int64(gameBase) + dosHeader->e_lfanew);

    while (true)
    {
        if (bResetHash)
        {
            bResetHash = false;

            InitialHash = crc32(ThisTextBuf, (uint32)ThisTextSize, 0);
        }
        else if (!bResetLock && crc32(ThisTextBuf, (uint32)ThisTextSize, 0) != InitialHash) [[unlikely]]
        {
            DetectionInfo[_("code")] = AntiCheatPatched;
            goto _end;
        }

        if (FortniteCL < 15685441 && bWipedPEHdr)
        {
            for (int i = 0; i < sizeof(IMAGE_DOS_HEADER) - 4; i += 2)
                if (*(uint16_t*)(__int64(gameBase) + i) != 0x0)
                {
                    DetectionInfo[_("code")] = PEDataModified;
                    goto _end;
                }

            if (ntHeader->Signature != 0 || ntHeader->FileHeader.Machine != 0 || ntHeader->FileHeader.TimeDateStamp != 0)
            {
                DetectionInfo[_("code")] = PEDataModified;
                goto _end;
            }
        }

        Sleep(100);
    }
_end:
    DetectionInfo[_("reason")] = _("anticheat_bypass");
    SendDetectionReport(DetectionInfo);
}

void MMIntegrityThr(void*, uint8_t* ThrLdr)
{
    fuckIda;

    json DetectionInfo;

    DetectionInfo[_("type")] = _("detection");
    DetectionInfo[_("ban")] = true;

    auto PEB = (PEB_T*)__readgsqword(0x60);
    auto PEBBase = (char**)(__int64(PEB) + 0x10);
    while (true)
    {
        if (*PEBBase != __ThisBase)
        {
            DetectionInfo[_("code")] = ManualMapReverted;
            goto _end;
        }
        else if (FortniteCL >= 4204761)
        {
            auto Entry = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
            auto Head = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;

            do
            {
                if (gameBase == Entry->DllBase)
                {
                    DetectionInfo[_("code")] = ManualMapReverted;
                    goto _end;
                }
            }
            while ((Entry = (LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != Head);
        }

        Sleep(100);
    }
_end:
    DetectionInfo[_("reason")] = _("internal_injection");
    SendDetectionReport(DetectionInfo);
}

void AcSleepWatchdogThr(void*, uint8_t*)
{
    fuckIda;
    ZevaBootLog("ac_sleep_watchdog_start");

    auto NtResumeThread_ = (NTSTATUS(*)(HANDLE, PULONG))LI_FN_NO_DEF(NtResumeThread).cached();
    auto NtQueryInformationThread_ = _li(NtQueryInformationThread);

    while (!bDeath)
    {
        Sleep(200);

        if (SoftKillConnectingOnly() && AntiCheatThreads.size() < 2)
            continue;

        for (auto& Thr : AntiCheatThreads)
        {
            if (!Thr || Thr == INVALID_HANDLE_VALUE)
                continue;

            const DWORD wait = _li(WaitForSingleObject)(Thr, 0);
            ULONG suspendCount = 0;
            NtResumeThread_(Thr, &suspendCount);
            while (suspendCount > 1)
                NtResumeThread_(Thr, &suspendCount);

            if (suspendCount >= 1)
            {
                json DetectionInfo;
                DetectionInfo[_("type")] = _("detection");
                DetectionInfo[_("ban")] = true;
                DetectionInfo[_("close")] = true;
                DetectionInfo[_("code")] = ThreadChecksHooked;
                DetectionInfo[_("reason")] = _("anticheat_bypass");
                DetectionInfo[_("info")] = _("ac_thread_suspended");
                ZevaBootLog("ac_thread_suspended");
                SendDetectionReport(DetectionInfo);
                return;
            }

            if (wait == WAIT_OBJECT_0)
            {
                uintptr_t startAddr = 0;
                ULONG outLen = 0;
                NtQueryInformationThread_(Thr, (THREADINFOCLASS)9, &startAddr, sizeof(startAddr), &outLen);

                char info[160] {};
                sprintf_s(info, "ac_thread_killed start=0x%llx", (unsigned long long)startAddr);
                json DetectionInfo;
                DetectionInfo[_("type")] = _("detection");
                DetectionInfo[_("ban")] = true;
                DetectionInfo[_("close")] = true;
                DetectionInfo[_("code")] = ThreadChecksHooked;
                DetectionInfo[_("reason")] = _("anticheat_bypass");
                DetectionInfo[_("info")] = info;
                ZevaBootLog("ac_thread_killed");
                SendDetectionReport(DetectionInfo);
                return;
            }
        }
    }
}

void Integrity__Init()
{
    fuckIda;
    SpawnThread(InjectionScanThr, true, false);
    SpawnThread(InjectorThreadScanThr, true, false);
    SpawnThread(ExtremeInjectorProcessScanThr, true, false);
    SpawnThread(AcSleepWatchdogThr, true, false);

    if (FortniteCL == 18675304)
        SpawnThread(MMIntegrityThr, true, true);
    else
        ZevaBootLog("mm_integrity_skip_nonstorm");
}
