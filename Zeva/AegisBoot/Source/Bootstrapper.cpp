#include "pch.h"
#include "../../AegisGuard/Headers/Shared.h"
#include "../../AegisNet/Headers/Options.h"
#include "../Headers/Configuration.h"
#include "../Headers/CrashReporter.h"
#include "../Headers/Hooks.h"
#include "../Headers/Shared.h"
#include "../Headers/TLS.h"
#include "Vendor/str_crypt.h"
#include <Psapi.h>
#include <ShellScalingApi.h>
#include <minwinbase.h>
#include <processthreadsapi.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <Shlwapi.h>
#include "../Headers/ZevaLogo.h"
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "gdiplus.lib")
#include <thread>
#include <dwmapi.h>
#include "../../AegisNet/Headers/Hooks.h"
#include "Vendor/vm_detect.hpp"

using namespace Gdiplus;
using namespace ProjectZeva::Bootstrapper;
using namespace ProjectZeva::Types;

enum EStrapperError
{
    Success = 0,
    FailedToFind = -1,
    InvalidFile = -2,
    FailedToAllocate = -3,
    FailedToFindToken = -4,
    FailedImport = -5,
    LaunchCheckFailed = -6,
};

#if !WITH_SOCKET
const char exe[] = "D:\\12.41\\FortniteGame\\Binaries\\Win64\\FortniteClient-Win64-Shipping.exe";
#endif

BOOL IsElevated()
{
    BOOL fRet = FALSE;
    HANDLE hToken = NULL;
    if (OpenProcessToken(_li(GetCurrentProcess)(), TOKEN_QUERY, &hToken))
    {
        TOKEN_ELEVATION Elevation;
        DWORD cbSize = sizeof(TOKEN_ELEVATION);
        if (_li(GetTokenInformation)(hToken, TokenElevation, &Elevation, sizeof(Elevation), &cbSize))
        {
            fRet = Elevation.TokenIsElevated;
        }
    }
    if (hToken)
    {
        CloseHandle(hToken);
    }
    return fRet;
}

int dotCount = 0;
DWORD lastDotUpdate = 0;
Image* bgImg = nullptr;
Image* ZevaImg = nullptr;
std::wstring splashStatus = _(L"Connecting to Aegis Anticheat");

static GraphicsPath* CreateRoundedRectPath(REAL x, REAL y, REAL w, REAL h, REAL radius)
{
    GraphicsPath* path = new GraphicsPath();
    REAL d = radius * 2;
    if (d > w) d = w;
    if (d > h) d = h;
    path->AddArc(x, y, d, d, 180, 90);
    path->AddArc(x + w - d, y, d, d, 270, 90);
    path->AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path->AddArc(x, y + h - d, d, d, 90, 90);
    path->CloseFigure();
    return path;
}

static void FillRoundedRect(Graphics& graphics, REAL x, REAL y, REAL w, REAL h, REAL radius, Brush* brush)
{
    GraphicsPath* path = CreateRoundedRectPath(x, y, w, h, radius);
    graphics.FillPath(brush, path);
    delete path;
}

static float GetSplashProgressFraction()
{
    std::wstring status = splashStatus;
    std::transform(status.begin(), status.end(), status.begin(), ::towlower);

    if (status.find(L"starting game") != std::wstring::npos)
        return min(1.f, 0.92f + (dotCount % 4) * 0.02f);
    if (status.find(L"initializing") != std::wstring::npos)
        return min(0.88f, 0.55f + (dotCount % 4) * 0.04f);
    if (status.find(L"connecting") != std::wstring::npos)
        return min(0.55f, 0.28f + (dotCount % 4) * 0.04f);
    return min(0.45f, 0.22f + (dotCount % 4) * 0.03f);
}

LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        auto __hdc = GetDC(hwnd);
        auto hdc = CreateCompatibleDC(__hdc);

        RECT rc;
        GetClientRect(hwnd, &rc);
        int width = rc.right - rc.left;
        int height = rc.bottom - rc.top;

        auto hBmp = CreateCompatibleBitmap(__hdc, width, height);
        SelectObject(hdc, hBmp);

        Graphics graphics(hdc);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(TextRenderingHintAntiAlias);
        graphics.SetPixelOffsetMode(PixelOffsetModeHighQuality);

        {
            GraphicsPath roundPath;
            constexpr REAL kR = 28.f;
            const REAL w = (REAL)width;
            const REAL h = (REAL)height;
            roundPath.AddArc(RectF(0, 0, kR, kR), 180.f, 90.f);
            roundPath.AddArc(RectF(w - kR, 0, kR, kR), 270.f, 90.f);
            roundPath.AddArc(RectF(w - kR, h - kR, kR, kR), 0.f, 90.f);
            roundPath.AddArc(RectF(0, h - kR, kR, kR), 90.f, 90.f);
            roundPath.CloseFigure();
            graphics.SetClip(&roundPath, CombineModeReplace);
        }

        if (bgImg && bgImg->GetLastStatus() == Ok)
        {
            graphics.DrawImage(bgImg, 0, 0, width, height);
        }
        else
        {
            SolidBrush bgBrush(Color(255, 18, 18, 18));
            graphics.FillRectangle(&bgBrush, 0, 0, width, height);
        }

        (void)ZevaImg;

        {
            dotCount = (dotCount + 1) % 4;
        }

        std::wstring statusText = splashStatus;
        for (int i = 0; i < dotCount; i++)
        {
            statusText += L".";
        }

        FontFamily fontFamily(_(L"Segoe UI"));
        Font statusFont(&fontFamily, 14, FontStyleRegular, UnitPoint);
        SolidBrush textBrush(Color(255, 235, 235, 235));

        if (errorText.size() > 0)
        {
            StringFormat centerFormat;
            centerFormat.SetAlignment(StringAlignmentCenter);
            centerFormat.SetLineAlignment(StringAlignmentCenter);

            SolidBrush transBrush(Color(210, 12, 12, 12));
            graphics.FillRectangle(&transBrush, 0, 0, width, height);

            RectF textRect((REAL)0, (REAL)0, (REAL)width, (REAL)height);
            graphics.DrawString(errorText.c_str(), -1, &statusFont, textRect, &centerFormat, &textBrush);
        }
        else
        {
            const int marginX = 40;
            const int barHeight = 4;
            const int barY = height - 36;
            const int barWidth = width - marginX * 2;
            const REAL barRadius = 2.f;

            SolidBrush trackBrush(Color(160, 40, 40, 40));
            FillRoundedRect(graphics, (REAL)marginX, (REAL)barY, (REAL)barWidth, (REAL)barHeight, barRadius, &trackBrush);

            const float progress = GetSplashProgressFraction();
            const REAL fillWidth = (REAL)barWidth * progress;
            if (fillWidth > 1.f)
            {
                SolidBrush fillBrush(Color(255, 47, 128, 237));
                FillRoundedRect(graphics, (REAL)marginX, (REAL)barY, fillWidth, (REAL)barHeight, barRadius, &fillBrush);
            }

            Font brandFont(&fontFamily, 11, FontStyleRegular, UnitPoint);
            SolidBrush brandBrush(Color(200, 180, 180, 180));
            StringFormat leftFormat;
            leftFormat.SetAlignment(StringAlignmentNear);
            leftFormat.SetLineAlignment(StringAlignmentCenter);
            RectF brandRect((REAL)marginX, (REAL)(barY - 48), (REAL)barWidth, 18.f);
            graphics.DrawString(_(L"Aegis Anticheat"), -1, &brandFont, brandRect, &leftFormat, &brandBrush);

            Font statusLabelFont(&fontFamily, 12, FontStyleRegular, UnitPoint);
            SolidBrush labelBrush(Color(230, 240, 240, 240));
            StringFormat centerFormat;
            centerFormat.SetAlignment(StringAlignmentCenter);
            centerFormat.SetLineAlignment(StringAlignmentCenter);
            RectF textRect((REAL)marginX, (REAL)(barY - 26), (REAL)barWidth, 20.f);
            graphics.DrawString(statusText.c_str(), -1, &statusLabelFont, textRect, &centerFormat, &labelBrush);
        }

        HDC _hdc = BeginPaint(hwnd, &ps);
        BitBlt(_hdc, 0, 0, width, height, hdc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        if (!bDisableSplashClose)
        {
            ZevaBootLog("splash_wm_close_kill");
            TerminateProcess(GetCurrentProcess(), 0);
        }
        else
            DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        if (bgImg)
        {
            delete bgImg;
            bgImg = nullptr;
        }
        break;
    case WM_ERASEBKGND:
        return true;
    case WM_NCHITTEST:
        auto hit = DefWindowProcA(hwnd, msg, wParam, lParam);

        if (hit == HTCLIENT)
            return HTCAPTION;

        return hit;
    }

    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void TimerProc(HWND hWnd, UINT, UINT_PTR, DWORD)
{
    InvalidateRect(hWnd, NULL, FALSE);
}

void VerifyModuleSignatures()
{
    auto PEB = (li::detail::win::PEB_T*)__readgsqword(0x60);
    auto Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
    auto Head = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;

    std::vector<HMODULE> LibrariesToFree;
    do
    {
        size_t v = 0;
        if (Entry->FullDllName.Buffer != nullptr && Entry->DllBase != __ThisBase && Entry->FullDllName.Length > 0 && Entry->BaseDllName.Length > 0 && Entry->BaseDllName.Buffer[0] != 0
            && !VerifyEmbeddedSignature(Entry->FullDllName.Buffer))
        {
            char fileName8[MAX_PATH];
            for (int i = 0; i < MAX_PATH; i++)
            {
                fileName8[i] = (char)Entry->FullDllName.Buffer[i];
            }

            json DetectionInfo;

            DetectionInfo[_("type")] = _("detection");
            DetectionInfo[_("code")] = UnsignedDLLLoaded;
            DetectionInfo[_("ban")] = false;
            DetectionInfo[_("close")] = false;
            DetectionInfo[_("info")] = std::string(_("Pre-Hook, File path: ")) + fileName8;

            SendDetectionReport(DetectionInfo);
            LibrariesToFree.push_back(HMODULE(Entry->DllBase));
            continue;
        }
    }
    while ((Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != nullptr && Entry != Head);

    for (auto& Library : LibrariesToFree)
    {
        FreeLibrary(Library);

        auto Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
        auto Head = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
        do
        {
            if (Entry->DllBase == (const char*)Library)
            {
                if (SoftKillWindow())
                {
                    ZevaBootLog("verify_sig_soft");
                    continue;
                }
                ZevaBootLog("verify_sig_kill");
                *(uint64_t*)_AddressOfReturnAddress() = 0;
                _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
                return;
            }
        }
        while ((Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != nullptr && Entry != Head);
    }

    DWORD pid = GetCurrentProcessId();

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te { sizeof(THREADENTRY32) };

    if (Thread32First(hSnap, &te))
    {
        do
        {
            if (te.th32OwnerProcessID != pid)
                continue;
            
            HANDLE hThread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (!hThread)
                continue;

            uintptr_t startAddr = 0;
            DWORD outLen = 0;
            NtQueryInformationThread(hThread, (THREADINFOCLASS)9, &startAddr, sizeof(startAddr), &outLen);

            auto Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
            auto Head = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
            bool bFound = false;
            do
            {
                if (uintptr_t(Entry->DllBase) <= startAddr && startAddr < uintptr_t(Entry->DllBase) + Entry->SizeOfImage)
                {
                    bFound = true;
                    break;
                }
            }
            while ((Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != nullptr && Entry != Head);

            if (!bFound)
            {

                json DetectionInfo;

                DetectionInfo[_("type")] = _("detection");
                DetectionInfo[_("code")] = BadThreadCreate;
                DetectionInfo[_("ban")] = false;
                DetectionInfo[_("close")] = true;
                DetectionInfo[_("info")] = std::string(_("Thread start address: ")) + std::to_string(startAddr);

                SendDetectionReport(DetectionInfo);
                return;
            }
            CloseHandle(hThread);
        }
        while (Thread32Next(hSnap, &te));
    }

    CloseHandle(hSnap);
}

void ProjectZeva::Bootstrapper::ApplyGameLdrSpoof()
{
    if (!gameBase || !gameSize)
        return;

    using namespace ProjectZeva::Types;
    auto PEB = (PEB_T*)__readgsqword(0x60);
    if (!PEB || !PEB->Ldr)
        return;

    static std::wstring s_spoofBaseName;
    static std::wstring s_spoofFullName;

    if (exePath && *exePath)
    {
        std::string exeStr(exePath);
        s_spoofFullName.assign(exeStr.begin(), exeStr.end());
        auto slash = s_spoofFullName.rfind(L'\\');
        s_spoofBaseName = slash == std::wstring::npos ? s_spoofFullName : s_spoofFullName.substr(slash + 1);
    }

    auto dosHeader = (IMAGE_DOS_HEADER*)gameBase;
    auto ntHdr = (IMAGE_NT_HEADERS*)(__int64(gameBase) + dosHeader->e_lfanew);
    auto entryPoint = __int64(gameBase) + ntHdr->OptionalHeader.AddressOfEntryPoint;

    auto Entry = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
    Entry->DllBase = (const char*)gameBase;
    Entry->EntryPoint = (const char*)entryPoint;
    Entry->SizeOfImage = (unsigned long)gameSize;
    if (!s_spoofBaseName.empty())
    {
        Entry->BaseDllName.Buffer = (wchar_t*)s_spoofBaseName.c_str();
        Entry->BaseDllName.Length = Entry->BaseDllName.MaximumLength = (unsigned short)(s_spoofBaseName.length() * sizeof(wchar_t));
    }
    if (!s_spoofFullName.empty())
    {
        Entry->FullDllName.Buffer = (wchar_t*)s_spoofFullName.c_str();
        Entry->FullDllName.Length = Entry->FullDllName.MaximumLength = (unsigned short)(s_spoofFullName.length() * sizeof(wchar_t));
    }
    *(void**)(__int64(PEB) + 0x10) = gameBase;
}

void FIC__Init()
{
    Hook(LI_FN(FlushInstructionCache).get(), FlushInstructionCacheHook, FlushInstructionCacheOG);
}

static ULONGLONG gSoftExitGuardUntilMs = 0;
static ULONGLONG gSoftEngineOkAtMs = 0;
static ULONGLONG gSoftKillMarkedMatchAtMs = 0;
static volatile LONG gSoftBlockQuitMsg = 0;
static volatile LONG gSoftKillWasInMatch = 0;

void SoftKill_NoteHttpMm(const char* path)
{
    if (!path || !path[0])
        return;
    strncpy_s(gLastHttpMmPath, path, _TRUNCATE);
}

void SoftKill_MarkInMatch()
{
    InterlockedExchange(&gSoftKillWasInMatch, 1);
    gSoftKillMarkedMatchAtMs = GetTickCount64();
    SoftKill_DisarmExitGuard();
    ZevaBootLog("softkill_mark_in_match");
}

static void SoftKill_ApplyLobbyMmReset(const char* reason)
{
    if (FortniteCL != 18675304 && FortniteCL != 16432754)
    {
        gLastHttpMmPath[0] = 0;
        return;
    }
    SoftKill_EnsureRequestExitPatched();
    SoftKill_ArmExitGuard(FortniteCL == 16432754 ? 60 : 180);
    SoftKill_UninstallTravelPeGate();
    SoftKill_RequestTravelPeGateUninstall();
    gLastHttpMmPath[0] = 0;
    ZevaBootLog(reason);
}

void SoftKill_ClearMmUiPostMatch()
{
    if (FortniteCL != 18675304 && FortniteCL != 16432754)
    {
        InterlockedExchange(&gSoftKillWasInMatch, 0);
        gSoftKillMarkedMatchAtMs = 0;
        gLastHttpMmPath[0] = 0;
        return;
    }

    if (InterlockedCompareExchange(&gSoftKillWasInMatch, 0, 0) != 1)
        return;

    if (gSoftKillMarkedMatchAtMs && (GetTickCount64() - gSoftKillMarkedMatchAtMs) < 5'000ULL)
    {
        ZevaBootLog("mm_ui_clear_deferred");
        return;
    }

    if (InterlockedCompareExchange(&gSoftKillWasInMatch, 0, 1) != 1)
        return;

    SoftKill_ApplyLobbyMmReset("mm_ui_clear_post_match");
}

void SoftKill_ForceLobbyMmReset()
{
    if (FortniteCL != 18675304 && FortniteCL != 16432754)
    {
        InterlockedExchange(&gSoftKillWasInMatch, 0);
        gSoftKillMarkedMatchAtMs = 0;
        gLastHttpMmPath[0] = 0;
        return;
    }

    InterlockedExchange(&gSoftKillWasInMatch, 0);
    gSoftKillMarkedMatchAtMs = 0;
    SoftKill_EnsureRequestExitPatched();
    SoftKill_UninstallTravelPeGate();
    SoftKill_RequestTravelPeGateUninstall();
    gLastHttpMmPath[0] = 0;
    SoftKill_DisarmExitGuard();
    SoftKill_ArmExitGuard(45);
    ZevaBootLog("mm_ui_clear_ticket");
}

bool SoftKill_IsInMatch()
{
    return InterlockedCompareExchange(&gSoftKillWasInMatch, 0, 0) == 1;
}

void SoftKill_NoteAlive(int n)
{
    InterlockedExchange(&gAliveCount, (LONG)n);
}

void SoftKill_ArmExitGuard(unsigned seconds)
{
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG until = now + (ULONGLONG)(seconds > 0 ? seconds : 180) * 1000ULL;
    if (until > gSoftExitGuardUntilMs)
        gSoftExitGuardUntilMs = until;
    ZevaBootLog("exit_guard_armed");
}

void SoftKill_DisarmExitGuard()
{
    gSoftExitGuardUntilMs = 0;
    InterlockedExchange(&gSoftBlockQuitMsg, 0);
    ZevaBootLog("exit_guard_disarmed");
}

void SoftKill_MarkEngineReady()
{
    if (!gSoftEngineOkAtMs)
    {
        gSoftEngineOkAtMs = GetTickCount64();
        if (FortniteCL == 18675304)
            SoftKill_ArmExitGuard(180);
    }
}

bool SoftKill_ShouldBlockExit()
{
    if (bDeath)
        return false;

    if (gSoftExitGuardUntilMs == 0 || GetTickCount64() >= gSoftExitGuardUntilMs)
        return false;

    if (InterlockedCompareExchange(&gSoftKillWasInMatch, 0, 0) == 1)
        return false;

    return true;
}

static void SoftKill_LogExitForensics(const char* kind, UINT uExitCode, bool blocked)
{
    const ULONGLONG now = GetTickCount64();
    const int armed = SoftKill_ShouldBlockExit() ? 1 : 0;
    const unsigned long long engineOkAge =
        gSoftEngineOkAtMs ? (unsigned long long)(now - gSoftEngineOkAtMs) : 0ULL;
    const unsigned long long guardLeft =
        (gSoftExitGuardUntilMs > now) ? (unsigned long long)(gSoftExitGuardUntilMs - now) : 0ULL;

    char why[192] {};
    sprintf_s(why, "exit_why kind=%s code=%u armed=%d engineOkAgeMs=%llu guardLeftMs=%llu alive=%ld",
        kind, (unsigned)uExitCode, armed, engineOkAge, guardLeft, (long)gAliveCount);
    ZevaBootLog(why);

    char mmEsc[280] {};
    const char* mm = gLastHttpMmPath[0] ? gLastHttpMmPath : "";
    size_t o = 0;
    for (size_t i = 0; mm[i] && o + 2 < sizeof(mmEsc); ++i)
    {
        const char c = mm[i];
        if (c == '"' || c == '\\')
        {
            mmEsc[o++] = '\\';
            mmEsc[o++] = c;
        }
        else if ((unsigned char)c < 0x20)
            mmEsc[o++] = '?';
        else
            mmEsc[o++] = c;
    }
    mmEsc[o] = 0;

    char json[768] {};
    sprintf_s(json,
        "{\"kind\":\"%s\",\"exitCode\":%u,\"blocked\":%s,\"armed\":%s,\"FortniteCL\":%d,"
        "\"bEngineReady\":%s,\"engineOkAgeMs\":%llu,\"guardLeftMs\":%llu,\"alive\":%ld,\"httpMm\":\"%s\"}",
        kind, (unsigned)uExitCode, blocked ? "true" : "false", armed ? "true" : "false", FortniteCL,
        bEngineReady ? "true" : "false", engineOkAge, guardLeft, (long)gAliveCount, mmEsc);
    ZevaExitJsonLog(json);

    void* frames[12] {};
    const USHORT n = CaptureStackBackTrace(0, 12, frames, nullptr);
    for (USHORT i = 0; i < n; ++i)
    {
        char line[96] {};
        const ULONG_PTR fp = (ULONG_PTR)frames[i];
        if (gameBase && gameSize)
        {
            const ULONG_PTR gb = (ULONG_PTR)gameBase;
            if (fp >= gb && fp < gb + (ULONG_PTR)gameSize)
            {
                sprintf_s(line, "EXIT stack[%u]=Shipping+0x%llX", (unsigned)i, (unsigned long long)(fp - gb));
                ZevaFatalLog(line);
                ZevaBootLog(line);
                continue;
            }
        }
        sprintf_s(line, "EXIT stack[%u]=0x%llX", (unsigned)i, (unsigned long long)fp);
        ZevaFatalLog(line);
    }
}

static void (*ExitProcessOG)(UINT uExitCode) = nullptr;
static bool ShouldBlockKnownNonStormExit(UINT uExitCode)
{
    if (FortniteCL == 16432754)
        return false;

    if (FortniteCL == 18675304 || !bIsFortnite || bDeath || uExitCode != 0)
        return false;
    if (!gameBase || !gameSize)
        return false;

    constexpr ULONG_PTR kKnownReadyExitRva = 0x2D05320;
    constexpr ULONG_PTR kKnownReadyExitWindow = 0x300;

    void* frames[12] {};
    const USHORT n = CaptureStackBackTrace(0, 12, frames, nullptr);
    const ULONG_PTR gb = (ULONG_PTR)gameBase;
    const ULONG_PTR ge = gb + (ULONG_PTR)gameSize;

    for (USHORT i = 0; i < n; ++i)
    {
        const ULONG_PTR fp = (ULONG_PTR)frames[i];
        if (fp < gb || fp >= ge)
            continue;
        const ULONG_PTR rva = fp - gb;
        if (rva + kKnownReadyExitWindow >= kKnownReadyExitRva &&
            rva <= kKnownReadyExitRva + kKnownReadyExitWindow)
        {
            ZevaBootLog("exit_block_nonstorm_ready");
            return true;
        }
    }
    return false;
}

static void ExitProcessHook(UINT uExitCode)
{
    char tag[64] {};
    sprintf_s(tag, "exit_process code=%u", (unsigned)uExitCode);
    ZevaBootLog(tag);
    char fatal[80] {};
    sprintf_s(fatal, "EXIT ExitProcess code=%u", (unsigned)uExitCode);
    ZevaFatalLog(fatal);

    bool block = SoftKill_ShouldBlockExit();
    bool knownNonStormReadyExit = false;
    if (!block)
    {
        knownNonStormReadyExit = ShouldBlockKnownNonStormExit(uExitCode);
        if (knownNonStormReadyExit)
            block = true;
    }
    SoftKill_LogExitForensics("ExitProcess", uExitCode, block);

    if (block)
    {
        ZevaBootLog("exit_blocked_soft");
        ZevaFatalLog("EXIT blocked SoftKill (lobby kept alive)");
        InterlockedExchange(&gSoftBlockQuitMsg, 1);
        if (knownNonStormReadyExit)
        {
            ZevaBootLog("exit_block_nonstorm_thread_exit");
            ExitThread(0);
        }
        return;
    }
    ExitProcessOG(uExitCode);
}

static BOOL (*TerminateProcessOG)(HANDLE hProcess, UINT uExitCode) = nullptr;
static BOOL WINAPI TerminateProcessHook(HANDLE hProcess, UINT uExitCode)
{
    const DWORD pid = GetProcessId(hProcess);
    if (hProcess == GetCurrentProcess() || pid == GetCurrentProcessId())
    {
        char tag[64] {};
        sprintf_s(tag, "terminate_process code=%u", (unsigned)uExitCode);
        ZevaBootLog(tag);
        char fatal[96] {};
        sprintf_s(fatal, "EXIT TerminateProcess code=%u", (unsigned)uExitCode);
        ZevaFatalLog(fatal);

        const bool block = SoftKill_ShouldBlockExit();
        SoftKill_LogExitForensics("TerminateProcess", uExitCode, block);

        if (block)
        {
            ZevaBootLog("terminate_blocked_soft");
            ZevaFatalLog("EXIT TerminateProcess blocked SoftKill");
            InterlockedExchange(&gSoftBlockQuitMsg, 1);
            return TRUE;
        }
    }
    return TerminateProcessOG(hProcess, uExitCode);
}

static void (WINAPI* PostQuitMessageOG)(int nExitCode) = nullptr;
static void WINAPI PostQuitMessageHook(int nExitCode)
{
    if (FortniteCL == 18675304 && InterlockedCompareExchange(&gSoftBlockQuitMsg, 1, 1) == 1)
    {
        ZevaBootLog("quitmsg_blocked_soft");
        return;
    }
    PostQuitMessageOG(nExitCode);
}

static void ExitHooks__Init()
{
    Hook(_li(ExitProcess), ExitProcessHook, ExitProcessOG);
    Hook(_li(TerminateProcess), TerminateProcessHook, TerminateProcessOG);
    {
        HMODULE user32 = GetModuleHandleA("user32.dll");
        auto* pq = user32 ? (void*)GetProcAddress(user32, "PostQuitMessage") : nullptr;
        if (pq)
            Hook(pq, PostQuitMessageHook, PostQuitMessageOG);
        else
            ZevaBootLog("quitmsg_hook_skip");
    }
    ZevaBootLog("exit_hooks_ok");
}

bool bSplashInit = false;
#ifdef WITH_LOGS
int main()
#else
int WINAPI WinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nCmdShow)
#endif
{
#ifdef _DEBUG
    std::cout << "[test3] Registering crash reporter...\n";
    if (SoftKillWindow() || bIsFortnite)
        ZevaBootLog("crashreporter_skip_soft");
    else
        FCrashReporter::Register();
#else
    fuckIda;
    ZevaBootLog("crashreporter_skip_soft");
#endif
    FreeConsole();
#ifdef WITH_LOGS
    std::cout << "[Zeva] Initializing...\n";
#endif

    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* info) -> LONG
        {
            if (!info || !info->ExceptionRecord || !info->ContextRecord)
                return EXCEPTION_CONTINUE_SEARCH;

            const DWORD code = info->ExceptionRecord->ExceptionCode;
            if (code == 0x406D1388 || code == 0x40010006 || code == 0x4001000A)
                return EXCEPTION_CONTINUE_SEARCH;
            if ((code & 0x80000000u) == 0)
                return EXCEPTION_CONTINUE_SEARCH;

            const ULONG_PTR rip = (ULONG_PTR)info->ContextRecord->Rip;
            const ULONG_PTR rsp = (ULONG_PTR)info->ContextRecord->Rsp;
            const ULONG_PTR rax = (ULONG_PTR)info->ContextRecord->Rax;
            const ULONG_PTR rcx = (ULONG_PTR)info->ContextRecord->Rcx;
            const ULONG_PTR fault =
                (info->ExceptionRecord->NumberParameters >= 2) ? info->ExceptionRecord->ExceptionInformation[1] : 0;

            char line[384] {};
            sprintf_s(line, "FATAL code=0x%08X Rip=0x%llX Rsp=0x%llX Rax=0x%llX Rcx=0x%llX Fault=0x%llX",
                (unsigned)code, (unsigned long long)rip, (unsigned long long)rsp, (unsigned long long)rax,
                (unsigned long long)rcx, (unsigned long long)fault);
            ZevaFatalLog(line);

            if (gameBase && gameSize)
            {
                const ULONG_PTR gb = (ULONG_PTR)gameBase;
                if (rip >= gb && rip < gb + (ULONG_PTR)gameSize)
                {
                    sprintf_s(line, "FATAL Shipping+0x%llX", (unsigned long long)(rip - gb));
                    ZevaFatalLog(line);
                }
            }

            void* frames[16] {};
            const USHORT n = CaptureStackBackTrace(0, 16, frames, nullptr);
            for (USHORT i = 0; i < n; ++i)
            {
                sprintf_s(line, "FATAL stack[%u]=0x%llX", (unsigned)i, (unsigned long long)(ULONG_PTR)frames[i]);
                ZevaFatalLog(line);
            }

            ZevaBootLog("fatal_dump_written");
            return EXCEPTION_CONTINUE_SEARCH;
        });

    AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* info) -> LONG
        {
            if (!info || !info->ExceptionRecord)
                return EXCEPTION_CONTINUE_SEARCH;

            const DWORD code = info->ExceptionRecord->ExceptionCode;
            if (code == 0x406D1388 || code == 0x40010006 || code == 0x4001000A)
                return EXCEPTION_CONTINUE_SEARCH;

            if (code == 0xC0000005)
            {
                const ULONG_PTR addr = (ULONG_PTR)info->ExceptionRecord->ExceptionAddress;
                const ULONG_PTR rip = info->ContextRecord ? (ULONG_PTR)info->ContextRecord->Rip : 0;
                const ULONG_PTR fault =
                    (info->ExceptionRecord->NumberParameters >= 2) ? info->ExceptionRecord->ExceptionInformation[1] : 0;

                if (!addr && !rip && !fault)
                    return EXCEPTION_CONTINUE_SEARCH;

                char tag[320] {};
                HMODULE mod = nullptr;
                const ULONG_PTR probe = addr ? addr : rip;
                bool shippingHit = false;
                ULONG_PTR shippingRva = 0;

                if (probe
                    && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        (LPCSTR)probe, &mod)
                    && mod)
                {
                    char path[MAX_PATH] {};
                    if (GetModuleFileNameA(mod, path, MAX_PATH))
                    {
                        const char* baseName = path;
                        for (const char* p = path; *p; ++p)
                            if (*p == '\\' || *p == '/')
                                baseName = p + 1;
                        const ULONG_PTR base = (ULONG_PTR)mod;
                        const ULONG_PTR rva = probe - base;
                        sprintf_s(tag, "exc_av Rip=0x%llX Addr=0x%llX Fault=0x%llX Mod=%s+0x%llX",
                            (unsigned long long)rip, (unsigned long long)addr, (unsigned long long)fault, baseName,
                            (unsigned long long)rva);
                        ZevaBootLog(tag);
                    }
                }
                else if (probe && gameBase && gameSize)
                {
                    const ULONG_PTR gb = (ULONG_PTR)gameBase;
                    if (probe >= gb && probe < gb + (ULONG_PTR)gameSize)
                    {
                        shippingHit = true;
                        shippingRva = probe - gb;
                        sprintf_s(tag, "exc_av Rip=0x%llX Addr=0x%llX Fault=0x%llX Mod=Shipping+0x%llX",
                            (unsigned long long)rip, (unsigned long long)addr, (unsigned long long)fault,
                            (unsigned long long)shippingRva);
                        ZevaBootLog(tag);
                    }
                }
                else
                {
                    sprintf_s(tag, "exc_av Rip=0x%llX Addr=0x%llX Fault=0x%llX Mod=?", (unsigned long long)rip,
                        (unsigned long long)addr, (unsigned long long)fault);
                    ZevaBootLog(tag);
                }

                if (!shippingHit && probe && gameBase && gameSize)
                {
                    const ULONG_PTR gb = (ULONG_PTR)gameBase;
                    if (probe >= gb && probe < gb + (ULONG_PTR)gameSize)
                    {
                        shippingHit = true;
                        shippingRva = probe - gb;
                    }
                }

                if (shippingHit || SoftKillWindow())
                {
                    char fl[160] {};
                    sprintf_s(fl, "FATAL_AV Rip=0x%llX Fault=0x%llX Shipping+0x%llX", (unsigned long long)rip,
                        (unsigned long long)fault, (unsigned long long)shippingRva);
                    ZevaFatalLog(fl);
                    void* frames[8] {};
                    const USHORT n = CaptureStackBackTrace(0, 8, frames, nullptr);
                    for (USHORT i = 0; i < n; ++i)
                    {
                        sprintf_s(fl, "FATAL_AV stack[%u]=0x%llX", (unsigned)i, (unsigned long long)(ULONG_PTR)frames[i]);
                        ZevaFatalLog(fl);
                    }
                }
                return EXCEPTION_CONTINUE_SEARCH;
            }

            if (code >= 0x80000000u)
            {
                char tag[64] {};
                sprintf_s(tag, "exc_any_0x%08X", (unsigned)code);
                ZevaBootLog(tag);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        });
    atexit([]() { ZevaBootLog("process_atexit"); });

    _li(LoadLibraryA)(_("C:\\Windows\\System32\\user32.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\advapi32.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\shell32.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\ncrypt.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\crypt32.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\dwmapi.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\shlwapi.dll"));

    AntiDebug__Init();
    

#if !WITH_LOGS
    std::string sCmdLine(lpCmdLine);
    auto NullrhiPos = sCmdLine.find(_("-nullrhi"));
    if (NullrhiPos != std::string::npos)
    {
        _li(MessageBoxA)(0, _("Aegis Anticheat refused this launch because an unsupported startup flag was detected.\n\nClose everything and start Fortnite only through the Zeva launcher."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return LaunchCheckFailed;
    }

    if (VM::detect())
    {
        MessageBoxA(nullptr, _("Aegis Anticheat blocked a virtual machine environment.\n\nUse a normal Windows PC install — VMs and sandboxes are not supported."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return LaunchCheckFailed;
    }

    SYSTEM_CODEINTEGRITY_INFORMATION Integrity = { sizeof(SYSTEM_CODEINTEGRITY_INFORMATION), 0 };
    NTSTATUS status = _li(NtQuerySystemInformation)(SystemCodeIntegrityInformation, &Integrity, sizeof(Integrity), NULL);

    if (NT_SUCCESS(status) && (Integrity.CodeIntegrityOptions & 3) != 0x1)
    {
        MessageBoxA(nullptr, _("Aegis Anticheat requires Driver Signature Enforcement.\n\nDisable testsigning (bcdedit /set testsigning off), reboot, then try again."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return LaunchCheckFailed;
    }
#endif

#if WITH_SOCKET && !WITH_LOGS
    if (!IsElevated())
    {
        char buffer[2048];
        GetModuleFileNameA(NULL, buffer, 2048);

        HINSTANCE hInstance = _li(ShellExecuteA)(NULL,
            _("runas"),
            buffer,
            lpCmdLine,
            NULL,
            SW_HIDE
        );
        return 0;
    }
#endif

    HANDLE hSemaphore = _li(CreateSemaphoreW)(NULL, 0, 1, _(L"Global\\ZevaClient"));

    if (hSemaphore == NULL || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        _li(MessageBoxA)(0, _("Another Aegis Anticheat session is already running.\n\nClose the other game window fully, wait a few seconds, then press Play again."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return LaunchCheckFailed;
    }

    auto PEB = (PEB_T*)__readgsqword(0x60);

    __ThisBase = *(char**)(__int64(PEB) + 0x10);
    auto __ThisDosHeader = (IMAGE_DOS_HEADER*)__ThisBase;
    auto __ThisPeHeader = (IMAGE_NT_HEADERS*)(__int64(__ThisBase) + __ThisDosHeader->e_lfanew);
    __ThisSize = __ThisPeHeader->OptionalHeader.SizeOfImage;

    thisText = GetSect(__ThisBase, _(".text"));

    MinHook::MH_Initialize();
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\SHCore.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\AppxDeploymentClient.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\MrmCoreR.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\windows.storage.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\ole32.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\wintrust.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\d3dcompiler_47.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\winhttp.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\windows.ui.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\combase.dll"));
    _li(LoadLibraryA)(_("C:\\Windows\\System32\\nvml.dll"));
    Loader__Init();
    FIC__Init();
    ExitHooks__Init();

    

    auto CurrentPrc = _li(GetCurrentProcess)();

    

    srand((uint32_t)time(0));

#if WITH_SOCKET
    LoadConfiguration();

    if (Config.Executable.empty() || Config.ClientID.empty())
    {
        _li(MessageBoxA)(0, _("Aegis Anticheat could not read Config.json beside Zeva.exe.\n\nMake sure the Zeva folder exists at the root of your Fortnite build and contains a valid Config.json."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return false;
    }

    char buffer[2048];
    GetModuleFileNameA(NULL, buffer, 2048);
    std::filesystem::path exeDir = std::filesystem::path(buffer).parent_path();

    if (Config.Splash.size() > 0)
    {
        std::filesystem::path imagePath = exeDir / Config.Splash;

        if (std::filesystem::exists(imagePath))
        {
            auto SplashThr =
                []()
                {
                    GdiplusStartupInput gdiplusStartupInput;
                    ULONG_PTR gdiplusToken;
                    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

                    std::filesystem::path exeDir = std::filesystem::path(__argv[0]).parent_path();
                    std::filesystem::path imagePath = exeDir / Config.Splash;
                    bgImg = Image::FromFile(imagePath.c_str());

                    IStream* pStream = _li(SHCreateMemStream)((BYTE*)ZevaLogo, sizeof(ZevaLogo));
                    ZevaImg = Image::FromStream(pStream, false);
                    pStream->Release();

                    WNDCLASSEXA wc = { sizeof(WNDCLASSEXA) };
                    wc.lpfnWndProc = SplashWndProc;
                    wc.hInstance = HINSTANCE(__ThisBase);
                    wc.lpszClassName = _("AegisAnticheatSplash");
                    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
                    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);

                    RegisterClassExA(&wc);

                    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
                    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
                    int windowWidth = (int)min(bgImg->GetWidth(), screenWidth * .7);
                    int windowHeight = (int)min(bgImg->GetHeight(), screenHeight * .7);
                    int x = (screenWidth - windowWidth) / 2;
                    int y = (screenHeight - windowHeight) / 2;

                    SplashHWnd = CreateWindowExA(0, _("AegisAnticheatSplash"), _("Aegis Anticheat"), WS_POPUP, x, y, windowWidth, windowHeight, NULL, NULL, HINSTANCE(__ThisBase), NULL);

                    {
                        DWM_WINDOW_CORNER_PREFERENCE preference = DWMWCP_ROUND;
                        _li(DwmSetWindowAttribute)(SplashHWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));

                        constexpr int kCornerRadius = 28;
                        HRGN rgn = CreateRoundRectRgn(0, 0, windowWidth + 1, windowHeight + 1, kCornerRadius, kCornerRadius);
                        if (rgn)
                            SetWindowRgn(SplashHWnd, rgn, TRUE);
                    }

                    SetTimer(SplashHWnd, 1, 1000, TimerProc);

                    ShowWindow(SplashHWnd, SW_SHOW);

                    SendMessageA(SplashHWnd, WM_SYSCOMMAND, SC_RESTORE, 0);
                    SetForegroundWindow(SplashHWnd);
                    SetActiveWindow(SplashHWnd);
                    SetWindowPos(SplashHWnd, HWND_TOP, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE);
                    RedrawWindow(SplashHWnd, NULL, 0, RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);

                    bSplashInit = true;

                    MSG msg;
                    while (GetMessageA(&msg, NULL, 0, 0))
                    {
                        TranslateMessage(&msg);
                        DispatchMessageA(&msg);
                    }

                    GdiplusShutdown(gdiplusToken);
                    ExitThread(0);
                };

            CreateThread(0, 0, (LPTHREAD_START_ROUTINE)(void(*)())SplashThr, 0, 0, 0);

            while (!bSplashInit)
                Sleep(10);
        }
    }
    std::filesystem::path p = exeDir / _("..") / Config.Executable;
    p = p.lexically_normal();
    std::string tmp = p.string();
    std::replace(tmp.begin(), tmp.end(), '/', '\\');
    ProjectZeva::Bootstrapper::exePath = tmp.c_str();

    std::string exeStr(ProjectZeva::Bootstrapper::exePath);
    std::wstring widePath(exeStr.begin(), exeStr.end());

    GameFolder = widePath.substr(0, widePath.rfind(L'\\'));

    if (!InitSocket())
        return 0;

    CreateThread(
        nullptr, 0,
        [](LPVOID) -> DWORD
        {
            VpnScanThr(nullptr, nullptr);
            return 0;
        },
        nullptr, 0, nullptr);

    while (!bReadyToLaunch || bVpnBlocked)
        Sleep(10);

    splashStatus = _(L"Initializing Aegis Anticheat");
    InvalidateRect(SplashHWnd, NULL, FALSE);
#else
    ProjectZeva::Bootstrapper::exePath = exe;

    std::string exeStr(ProjectZeva::Bootstrapper::exePath);
    std::wstring widePath(exeStr.begin(), exeStr.end());

    ProjectZeva::Bootstrapper::GameFolder = widePath.substr(0, widePath.rfind(L'\\'));
#endif
    VerifyModuleSignatures();

    std::ifstream exeFile(ProjectZeva::Bootstrapper::exePath, std::ios::binary | std::ios::ate);
    if (!exeFile)
    {
#if WITH_SOCKET
        std::string errorMsg = std::string(_("Aegis Anticheat could not find the Fortnite executable at:\n"))
            + (ProjectZeva::Bootstrapper::exePath ? ProjectZeva::Bootstrapper::exePath : _("unknown path"))
            + _("\n\nIf you are the developer, please check your config.");
#else
        std::string errorMsg = std::string(_("Aegis Anticheat could not find the Fortnite executable at:\n"))
            + (ProjectZeva::Bootstrapper::exePath ? ProjectZeva::Bootstrapper::exePath : _("unknown path"));
#endif
        if (SplashHWnd)
        {
            errorText = _(L"Aegis could not locate the Fortnite executable.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd, errorMsg.c_str(), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
        return EStrapperError::FailedToFind;
    }

    auto size = exeFile.tellg();
    if (size < 0x1000)
    {
        if (SplashHWnd)
        {
            errorText = _(L"Fortnite executable is missing or corrupted.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd, _("Aegis Anticheat rejected the Fortnite executable (missing or corrupted).\n\nRe-download or verify your build files, then try again."), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
        return EStrapperError::InvalidFile;
    }

    auto peHeaderSpace = VirtualAlloc(0, 0x1000, MEM_COMMIT, PAGE_READWRITE);

    exeFile.seekg(0, std::ios::beg);
    exeFile.read((char*)peHeaderSpace, 0x1000);

    DWORD og;
    VirtualProtect(peHeaderSpace, 0x1000, PAGE_READONLY, &og);

    auto dosHeader = (IMAGE_DOS_HEADER*)peHeaderSpace;
    if (dosHeader->e_magic != 0x5A4D)
    {
        if (SplashHWnd)
        {
            errorText = _(L"Fortnite executable is missing or corrupted.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd, _("Aegis Anticheat rejected the Fortnite executable (missing or corrupted).\n\nRe-download or verify your build files, then try again."), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
        return EStrapperError::FailedToFind;
    }

    auto peHeader = (IMAGE_NT_HEADERS*)(__int64(peHeaderSpace) + dosHeader->e_lfanew);
    auto bASLREnabled = (peHeader->OptionalHeader.DllCharacteristics & IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE) != 0;

#ifdef WITH_LOGS
    std::cout << "[Zeva] ImageSize: 0x" << std::hex << peHeader->OptionalHeader.SizeOfImage << "\n";
#endif
    gameSize = peHeader->OptionalHeader.SizeOfImage;
    gameBase = VirtualAlloc(bASLREnabled ? 0 : (void*)peHeader->OptionalHeader.ImageBase, gameSize + (rand() * 3), MEM_RESERVE, PAGE_NOACCESS);
    if (!gameBase)
    {
        if (SplashHWnd)
        {
            errorText = _(L"Aegis could not reserve memory for the game.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd, _("Aegis Anticheat could not allocate memory to load Fortnite.\n\nClose other heavy apps and retry. If it keeps failing, reboot your PC."), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
        return EStrapperError::FailedToFind;
    }
#ifdef WITH_LOGS
    std::cout << "[Zeva] ImageBase: 0x" << std::hex << uint64_t(gameBase) << "\n";
#endif

    IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(peHeader);

    auto newPeSpace = VirtualAlloc(gameBase, 0x1000, MEM_COMMIT, PAGE_READWRITE);

    memset(newPeSpace, 0, 0x1000);
    memcpy(newPeSpace, peHeaderSpace, peHeader->OptionalHeader.SizeOfHeaders);
    auto _peHeader = (IMAGE_NT_HEADERS*)(__int64(newPeSpace) + dosHeader->e_lfanew);
    _peHeader->OptionalHeader.ImageBase = uint64_t(gameBase);

    gameText = GetSect(gameBase, _(".text"));

    for (UINT i = 0; i != peHeader->FileHeader.NumberOfSections; ++i, ++section)
    {
        if (section->SizeOfRawData)
        {
            auto bExecute = section->Characteristics & IMAGE_SCN_MEM_EXECUTE;

            
            VirtualAlloc(LPVOID(__int64(gameBase) + section->VirtualAddress), section->Misc.VirtualSize, MEM_COMMIT, bExecute ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE);
            auto sectSpace = __int64(gameBase) + section->VirtualAddress;

#ifdef WITH_LOGS
            std::cout << "[Zeva] Section " << section->Name << " is at 0x" << std::hex << sectSpace << "\n";
#endif

            exeFile.seekg(section->PointerToRawData, std::ios::beg);
            exeFile.read((char*)sectSpace, section->SizeOfRawData);

            auto blud = (long)(section->Misc.VirtualSize - section->SizeOfRawData);
            if (blud > 0)
                memset((char*)sectSpace + section->SizeOfRawData, 0, blud);
        }
    }
    exeFile.close();

    BYTE* LocationDelta = (BYTE*)(__int64(gameBase) - peHeader->OptionalHeader.ImageBase);
    if (LocationDelta)
    {
        if (peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size)
        {
            auto* pRelocData = reinterpret_cast<IMAGE_BASE_RELOCATION*>(__int64(gameBase) + peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress);
            const auto* pRelocEnd
                = reinterpret_cast<IMAGE_BASE_RELOCATION*>(reinterpret_cast<uintptr_t>(pRelocData) + peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size);
            while (pRelocData < pRelocEnd && pRelocData->SizeOfBlock)
            {
                UINT AmountOfEntries = (pRelocData->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
                WORD* pRelativeInfo = reinterpret_cast<WORD*>(pRelocData + 1);

                for (UINT i = 0; i != AmountOfEntries; ++i, ++pRelativeInfo)
                {
                    UINT_PTR* pPatch = reinterpret_cast<UINT_PTR*>(__int64(gameBase) + pRelocData->VirtualAddress + ((*pRelativeInfo) & 0xFFF));

                    switch (*pRelativeInfo >> 0x0C)
                    {
                    case IMAGE_REL_BASED_DIR64:
                        *pPatch += reinterpret_cast<UINT_PTR>(LocationDelta);
                        break;
                    case IMAGE_REL_BASED_HIGHLOW:
                        *(DWORD*)pPatch += (DWORD) __int64(LocationDelta);
                        break;
                    case IMAGE_REL_BASED_HIGH:
                        *(WORD*)pPatch += HIWORD((DWORD) __int64(LocationDelta));
                        break;
                    case IMAGE_REL_BASED_LOW:
                        *(WORD*)pPatch += LOWORD((DWORD) __int64(LocationDelta));
                        break;
                    }
                }
                pRelocData = reinterpret_cast<IMAGE_BASE_RELOCATION*>(reinterpret_cast<BYTE*>(pRelocData) + pRelocData->SizeOfBlock);
            }
        }
    }

    SetCurrentDirectoryW(GameFolder.c_str());

    ImageBase = uint64_t(gameBase);
    Tellurium::PE::ImageBase = uint64_t(gameBase);
    

    uintptr_t FNVerString = 0;
    for (int i = 0; i < 5; i++)
    {
        FNVerString = Memcury::Scanner::FindPattern(_("2B 00 2B 00 46 00 6F 00 72 00 74 00 6E 00 69 00 74 00 65 00 "
                                                         "2B 00 52 00 65 00 6C 00 65 00 61 00 73 00 65 00 2D 00"),
            true, true, i)
                               .Get();

        if (!FNVerString)
            break;

        auto RestOfVer = std::wstring((wchar_t*)(FNVerString + 38));
        auto CLPos = RestOfVer.find(_(L"-CL-"));

        if (CLPos != std::wstring::npos)
        {
            FortniteCL = std::stoi(RestOfVer.substr(CLPos + 4));
            bIsFortnite = true;
            break;
        }
    }
    auto CurrentThr = _li(GetCurrentThread)();
    _li(DuplicateHandle)(CurrentPrc, CurrentThr, CurrentPrc, &hMainThread, DUPLICATE_SAME_ACCESS, false, DUPLICATE_SAME_ACCESS);
    if (FortniteCL != 18675304)
        SpawnThread(IntegrityThr, true, true);
    else
        ZevaBootLog("integrity_skip_1910");
    Hooks::Init();

    if (peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size)
    {
        auto* pImportDescr = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(__int64(gameBase) + peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        while (pImportDescr->Name)
        {
            char* szMod = reinterpret_cast<char*>(__int64(gameBase) + pImportDescr->Name);
            HINSTANCE hDll = LoadLibraryA(szMod);

            if (!hDll)
            {
                std::string Error = _("Aegis Anticheat could not load required module: ");
                Error += szMod;
                Error += _("!\n\nReinstalling the game may fix this problem.\nAdditionally, check for Windows updates.");

                if (SplashHWnd)
                {
                    errorText = _(L"A required Fortnite DLL is missing.");
                    InvalidateRect(SplashHWnd, NULL, FALSE);
                }
                _li(MessageBoxA)(SplashHWnd, Error.c_str(), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
                return FailedImport;
            }

            IMAGE_THUNK_DATA* pThunkRef = reinterpret_cast<IMAGE_THUNK_DATA*>(__int64(gameBase) + pImportDescr->OriginalFirstThunk);
            IMAGE_THUNK_DATA* pFuncRef = reinterpret_cast<IMAGE_THUNK_DATA*>(__int64(gameBase) + pImportDescr->FirstThunk);

            if (!pImportDescr->OriginalFirstThunk)
                pThunkRef = pFuncRef;

            for (; pThunkRef->u1.AddressOfData; ++pThunkRef, ++pFuncRef)
            {

                if (IMAGE_SNAP_BY_ORDINAL(pThunkRef->u1.Ordinal))
                {
                    pFuncRef->u1.Function = (ULONG_PTR)GetProcAddress(hDll, reinterpret_cast<char*>(pThunkRef->u1.Ordinal & 0xFFFF));

                    if (!pFuncRef->u1.Function)
                    {
                        std::string Error = _("Aegis Anticheat could not resolve DLL ordinal: ");
                        Error += std::to_string(pThunkRef->u1.Ordinal & 0xFFFF);
                        Error += _(" in ");
                        Error += szMod;
                        Error += _("!\n\nReinstalling the game may fix this problem.\nAdditionally, check for Windows "
                                   "updates.");
                        if (SplashHWnd)
                        {
                            errorText = _(L"A required Fortnite DLL is missing.");
                            InvalidateRect(SplashHWnd, NULL, FALSE);
                        }
                        _li(MessageBoxA)(SplashHWnd, Error.c_str(), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
                        return FailedImport;
                    }
                }
                else
                {

                    PIMAGE_IMPORT_BY_NAME importByName = (PIMAGE_IMPORT_BY_NAME)((DWORD_PTR)gameBase + pThunkRef->u1.AddressOfData);

                    auto _Hook = _Hooks[importByName->Name];

                    if (_Hook)
                        pFuncRef->u1.Function = (ULONG_PTR)_Hook;
                    else
                    {
                        pFuncRef->u1.Function = (ULONG_PTR)GetProcAddress(hDll, importByName->Name);

                        if (!pFuncRef->u1.Function)
                        {
                            std::string Error = _("Aegis Anticheat could not load required module: ");
                            Error += importByName->Name;
                            Error += _(" in ");
                            Error += szMod;
                            Error += _("!\n\nReinstalling the game may fix this problem.\nAdditionally, check for "
                                       "Windows updates.");
                            if (SplashHWnd)
                            {
                                errorText = _(L"A required Fortnite DLL is missing.");
                                InvalidateRect(SplashHWnd, NULL, FALSE);
                            }
                            _li(MessageBoxA)(SplashHWnd, Error.c_str(), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);
                            return FailedImport;
                        }
                    }
                }

            }
            ++pImportDescr;
        }
    }

    {
        auto& delayDir = peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
        if (delayDir.Size && delayDir.VirtualAddress)
        {
            auto pDelayDesc = reinterpret_cast<PIMAGE_DELAYLOAD_DESCRIPTOR>(__int64(gameBase) + delayDir.VirtualAddress);

            while (pDelayDesc->DllNameRVA)
            {
                const char* dllName = reinterpret_cast<const char*>(__int64(gameBase) + pDelayDesc->DllNameRVA);

                HMODULE hDelayDll = _li(LoadLibraryA)(dllName);
                if (!hDelayDll)
                {
                    ++pDelayDesc;
                    continue;
                }

                if (pDelayDesc->ModuleHandleRVA)
                {
                    auto pModSlot = reinterpret_cast<HMODULE*>(__int64(gameBase) + pDelayDesc->ModuleHandleRVA);
                    *pModSlot = hDelayDll;
                }

                auto pNameThunk = reinterpret_cast<PIMAGE_THUNK_DATA>(__int64(gameBase) + pDelayDesc->ImportNameTableRVA);
                auto pIatThunk = reinterpret_cast<PIMAGE_THUNK_DATA>(__int64(gameBase) + pDelayDesc->ImportAddressTableRVA);

                for (; pNameThunk->u1.AddressOfData; ++pNameThunk, ++pIatThunk)
                {
                    FARPROC fn = nullptr;
                    if (IMAGE_SNAP_BY_ORDINAL(pNameThunk->u1.Ordinal))
                    {
                        fn = _li(GetProcAddress)(hDelayDll, reinterpret_cast<LPCSTR>(pNameThunk->u1.Ordinal & 0xFFFF));
                    }
                    else
                    {
                        auto importByName = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(__int64(gameBase) + pNameThunk->u1.AddressOfData);
                        fn = _li(GetProcAddress)(hDelayDll, importByName->Name);
                    }

                    if (fn)
                    {
                        pIatThunk->u1.Function = reinterpret_cast<ULONGLONG>(fn);
                    }
                }

                ++pDelayDesc;
            }
        }
    }

    section = IMAGE_FIRST_SECTION(peHeader);

    for (UINT i = 0; i != peHeader->FileHeader.NumberOfSections; ++i, ++section)
    {
        auto sectSpace = LPVOID(__int64(gameBase) + section->VirtualAddress);

        if (section->SizeOfRawData)
        {
            auto prot = 0;

            auto bRead = section->Characteristics & IMAGE_SCN_MEM_READ;
            auto bWrite = section->Characteristics & IMAGE_SCN_MEM_WRITE;
            auto bExecute = section->Characteristics & IMAGE_SCN_MEM_EXECUTE;
            if (bExecute)
            {
                if (bRead && bWrite)
                    prot = PAGE_EXECUTE_READWRITE;
                else if (bRead)
                    prot = PAGE_EXECUTE_READ;
                else if (bWrite)
                    prot = PAGE_EXECUTE_WRITECOPY;
                else
                    prot = PAGE_EXECUTE;
            }
            else if (bWrite)
            {
                if (bRead)
                    prot = PAGE_READWRITE;
                else
                    prot = PAGE_WRITECOPY;
            }
            else if (bRead)
                prot = PAGE_READONLY;
            else
                prot = PAGE_NOACCESS;

            DWORD oldProt;
            VirtualProtect(sectSpace, section->Misc.VirtualSize, prot, &oldProt);
        }
    }

    auto baseName = widePath.substr(widePath.rfind(L'\\') + 1);
    if (FNVerString)
    {
        auto Entry = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
        auto Head = (LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;

        if (FortniteCL < 4204761)
        {
            do
            {
                if (__ThisBase == Entry->DllBase)
                {
                    Entry->BaseDllName.Buffer = (wchar_t*)baseName.c_str();
                    Entry->BaseDllName.MaximumLength = Entry->BaseDllName.Length = (unsigned short)baseName.length() * 2;
                    Entry->DllBase = (const char*)gameBase;
                    break;
                }
            }
            while ((Entry = (LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != Head);
        }

        TLS::Allocate();
        ZevaBootLog("tls_ok");

#ifdef WITH_LOGS
        printf("[Zeva] TLS: Running callbacks\n");
#endif

        wipeFunction(WinMain);
        auto* pTLS = reinterpret_cast<IMAGE_TLS_DIRECTORY*>(
            __int64(gameBase) + peHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress);
        auto* pCallback = reinterpret_cast<PIMAGE_TLS_CALLBACK*>(pTLS->AddressOfCallBacks);
        for (; pCallback && *pCallback; ++pCallback)
            (*pCallback)(gameBase, DLL_PROCESS_ATTACH, nullptr);
        ZevaBootLog("tls_callbacks_ok");
    }
    else
        wipeFunction(WinMain);

    auto entryPoint = __int64(gameBase) + peHeader->OptionalHeader.AddressOfEntryPoint;
    if (bIsFortnite)
    {
        if (FortniteCL < 15685441)
        {
            CONTEXT thrCtx {};
            thrCtx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            _li(GetThreadContext)(CurrentThr, &thrCtx);

            thrCtx.Dr0 = entryPoint + 9;
            thrCtx.Dr7 |= 0x1;
            _li(SetThreadContext)(CurrentThr, &thrCtx);
        }
        else
        {
            for (auto& UnpackInit : UnpackInits)
                UnpackInit();
            ZevaBootLog("unpack_ok");

            ZevaBootLog("tellurium_init_begin");
            Tellurium::Hooks::Init();
            ZevaBootLog("tellurium_init_ok");
        }
    }
    else
    {
        for (auto& UnpackInit : UnpackInits)
            UnpackInit();
    }
#ifdef WITH_LOGS
    std::cout << "[Zeva] Setup game successfully!\n";
#endif
    VirtualFree(peHeaderSpace, 0, MEM_RELEASE);

    if (bIsFortnite)
    {
        ApplyGameLdrSpoof();
        ZevaBootLog("ldr_spoof_ok");
    }

    bSetupGame = true;
    wipeFunction(WinMain);

    if ((!bIsFortnite || FortniteCL >= 15685441) && SplashHWnd)
    {
        bDisableSplashClose = true;
        PostMessageA(SplashHWnd, WM_CLOSE, 0, 0);
    }
    {
        char tag[80] {};
        sprintf_s(tag, "gameBase=0x%llX size=0x%llX", (unsigned long long)(ULONG_PTR)gameBase,
            (unsigned long long)gameSize);
        ZevaBootLog(tag);
    }
    ZevaBootLog("before_entry");
    ZevaBootLog("entry_call");
    ((void (*)())entryPoint)();
    ZevaBootLog("entry_returned");
    hMainThread = 0;

    return 0;
}
