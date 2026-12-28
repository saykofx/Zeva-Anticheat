#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include <iphlpapi.h>
#include <tlhelp32.h>
#pragma comment(lib, "iphlpapi.lib")

static void ToLowerAscii(char* s)
{
    for (; s && *s; ++s)
    {
        if (*s >= 'A' && *s <= 'Z')
            *s = char(*s - 'A' + 'a');
    }
}

static bool ContainsAny(const char* hay, const char* const* needles)
{
    if (!hay || !*hay)
        return false;
    for (int i = 0; needles[i]; ++i)
    {
        if (strstr(hay, needles[i]))
            return true;
    }
    return false;
}

static bool ScanVpnProcesses(char* outInfo, size_t outInfoSz)
{
    static const char* const kVpnProcs[] = {
        "mullvad",
        "cyberghost",
        "expressvpn",
        "nordvpn",
        "protonvpn",
        "proton vpn",
        "surfshark",
        "purevpn",
        "vyprvpn",
        "ipvanish",
        nullptr
    };

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W pe {};
    pe.dwSize = sizeof(pe);
    bool hit = false;
    if (Process32FirstW(snap, &pe))
    {
        do
        {
            char name8[260] {};
            WideCharToMultiByte(CP_UTF8, 0, pe.szExeFile, -1, name8, sizeof(name8) - 1, nullptr, nullptr);
            ToLowerAscii(name8);
            if (ContainsAny(name8, kVpnProcs))
            {
                sprintf_s(outInfo, outInfoSz, "vpn_process=%s", name8);
                hit = true;
                break;
            }
        }
        while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return hit;
}

static bool ScanVpnAdapters(char* outInfo, size_t outInfoSz)
{
    static const char* const kVpnAdapter[] = {
        "mullvad",
        "cyberghost",
        "expressvpn",
        "nordlynx",
        "nordvpn",
        "protonvpn",
        "proton vpn",
        "surfshark",
        "purevpn",
        "vyprvpn",
        "ipvanish",
        nullptr
    };
    static const char* const kSkipAdapter[] = {
        "virtualbox",
        "vmware",
        "hyper-v",
        "hyperv",
        "vboxnet",
        "bluetooth",
        "wan miniport",
        "microsoft wi-fi direct",
        "loopback",
        "radmin",
        "hamachi",
        "zerotier",
        "tailscale",
        "cloudflare",
        "warp",
        "exitlag",
        nullptr
    };

    ULONG bufLen = 0;
    if (GetAdaptersInfo(nullptr, &bufLen) != ERROR_BUFFER_OVERFLOW || bufLen == 0)
        return false;

    std::vector<BYTE> buffer(bufLen);
    auto* info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
    if (GetAdaptersInfo(info, &bufLen) != ERROR_SUCCESS)
        return false;

    for (auto* adapter = info; adapter; adapter = adapter->Next)
    {
        char desc[sizeof(adapter->Description) + 4] {};
        char name[sizeof(adapter->AdapterName) + 4] {};
        memcpy(desc, adapter->Description, sizeof(adapter->Description));
        memcpy(name, adapter->AdapterName, sizeof(adapter->AdapterName));
        ToLowerAscii(desc);
        ToLowerAscii(name);

        if (ContainsAny(desc, kSkipAdapter) || ContainsAny(name, kSkipAdapter))
            continue;

        if (ContainsAny(desc, kVpnAdapter) || ContainsAny(name, kVpnAdapter))
        {
            sprintf_s(outInfo, outInfoSz, "vpn_adapter=%s", desc[0] ? desc : name);
            return true;
        }
    }
    return false;
}

void VpnScanThr(void*, uint8_t*)
{
    fuckIda;
    ZevaBootLog("vpn_scan_connecting");

    bool msgShown = false;

    while (!bDeath)
    {
        if (bEngineReady || FortniteCL != 0)
        {
            if (bVpnBlocked)
            {
                bVpnBlocked = false;
                ZevaBootLog("vpn_gate_release_engine");
            }
            return;
        }

        char info[512] {};
        bool hit = ScanVpnProcesses(info, sizeof(info));
        if (!hit)
            hit = ScanVpnAdapters(info, sizeof(info));

        if (hit)
        {
            bVpnBlocked = true;
            if (SplashHWnd)
            {
                errorText = _(L"Disable VPN / proxy tunnels to continue.");
                InvalidateRect(SplashHWnd, NULL, FALSE);
            }
            if (!msgShown)
            {
                msgShown = true;
                ZevaBootLog("vpn_block");
                ZevaBootLog(info);
                _li(MessageBoxA)(SplashHWnd,
                    _("Aegis Anticheat blocked a VPN or proxy tunnel.\n\n"
                      "Close Mullvad, NordVPN, Proton VPN, ExpressVPN, Surfshark, "
                      "CyberGhost, PureVPN, VyprVPN or IPVanish, then click OK to continue."),
                    _("Aegis Anticheat"), MB_ICONWARNING | MB_OK | MB_TOPMOST);
            }
        }
        else if (bVpnBlocked)
        {
            bVpnBlocked = false;
            msgShown = false;
            if (SplashHWnd)
            {
                errorText = L"";
                InvalidateRect(SplashHWnd, NULL, FALSE);
            }
            ZevaBootLog("vpn_clear");
        }

        if (bReadyToLaunch && !bVpnBlocked)
            return;

        Sleep(1500);
    }
}

void AntiProxy__Init()
{
    fuckIda;
    wipeFunction(AntiProxy__Init);
}
