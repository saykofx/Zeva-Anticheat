#include "pch.h"
#include "../../AegisBoot/Headers/Configuration.h"
#include "../../AegisBoot/Headers/Shared.h"
#include "../../Vendor/mem_scan.h"
#include "../Headers/Hooks.h"
#include "../Headers/Options.h"
#include "../../AegisGuard/Headers/Shared.h"
#include "../../Vendor/helpers.h"

static void PatchShowAppEnvironmentSecurityMessage();

static uint8_t* gRequestExitPatchAddr = nullptr;
static uint8_t gRequestExitOrigByte = 0x48;
static bool gRequestExitPatched = false;

void SoftKill_RestoreRequestExit()
{
    if (!gRequestExitPatched || !gRequestExitPatchAddr)
        return;
    DWORD oldProt;
    VirtualProtect(LPVOID(gRequestExitPatchAddr), 1, PAGE_EXECUTE_READWRITE, &oldProt);
    *gRequestExitPatchAddr = gRequestExitOrigByte;
    VirtualProtect(LPVOID(gRequestExitPatchAddr), 1, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), gRequestExitPatchAddr, 16);
    gRequestExitPatched = false;
    char tag[64] {};
    sprintf_s(tag, "request_exit_restored byte=0x%02X", (unsigned)gRequestExitOrigByte);
    ZevaBootLog(tag);
}

void SoftKill_EnsureRequestExitPatched()
{
    if (!gRequestExitPatchAddr)
        return;
    if (gRequestExitPatched && *gRequestExitPatchAddr == 0xC3)
        return;
    DWORD oldProt;
    VirtualProtect(LPVOID(gRequestExitPatchAddr), 1, PAGE_EXECUTE_READWRITE, &oldProt);
    if (*gRequestExitPatchAddr != 0xC3)
        gRequestExitOrigByte = *gRequestExitPatchAddr;
    *gRequestExitPatchAddr = 0xC3;
    VirtualProtect(LPVOID(gRequestExitPatchAddr), 1, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), gRequestExitPatchAddr, 16);
    gRequestExitPatched = true;
    ZevaBootLog("request_exit_repatched");
}

void (*StartingGameOG)(__int64 a1, __int64 a2, __int64 a3);
void StartingGameHook(__int64 a1, __int64 a2, __int64 a3)
{
    ZevaBootLog("starting_game");
    for (auto& PreSDKInitter : PreSDKInits)
        PreSDKInitter();
    ZevaBootLog("presdk_ok");

    SDK::Init();
    ZevaBootLog("sdk_ok");

    PatchShowAppEnvironmentSecurityMessage();

    for (auto& EngineInitter : EngineInits)
        EngineInitter();
    bEngineReady = true;
    SoftKill_MarkEngineReady();
    if (FortniteCL == 18675304)
        ZevaBootLog("engine_ok_cl_18675304");
    else
        ZevaBootLog("engine_ok");

    if (SoftKillWindow())
    {
        CreateThread(
            nullptr, 0,
            [](LPVOID) -> DWORD
            {
                for (int i = 1; i <= 60; ++i)
                {
                    Sleep(2000);
                    char tag[32] {};
                    sprintf_s(tag, "alive_%d", i);
                    ZevaBootLog(tag);
                    SoftKill_NoteAlive(i);
                }
                return 0;
            },
            nullptr, 0, nullptr);
    }

    return StartingGameOG(a1, a2, a3);
}

bool InitializeForModule(uint64_t Module, void* Hook, void** OG, bool EOS)
{
    Tellurium::PE::ImageBase = Module;

    auto processRequestStr = Tellurium::Patchfinder::FindStringRef(_(L"STAT_FCurlHttpRequest_ProcessRequest"));

    if (!processRequestStr)
        processRequestStr = Tellurium::Patchfinder::FindStringRef(_(L"%p: request (easy handle:%p) has been added to threaded queue for processing"));

    if (!processRequestStr)
        processRequestStr = Tellurium::Patchfinder::FindStringRef(_("STAT_FCurlHttpRequest_ProcessRequest"));

    if (!processRequestStr)
        return false;

    uint64_t ProcessRequest = 0;
    for (int i = 0; i < 2048; i++)
    {
        if (EOS)
        {
            if (Tellurium::Patchfinder::CheckBytes<0x48, 0x89, 0x5C>(processRequestStr, i, true))
            {
                ProcessRequest = processRequestStr - i;
                break;
            }
        }
        else
        {
            if (Tellurium::Patchfinder::CheckBytes<0x4C, 0x8B, 0xDC>(processRequestStr, i, true))
            {
                ProcessRequest = processRequestStr - i;
                break;
            }
            else if (Tellurium::Patchfinder::CheckBytes<0x48, 0x8B, 0xC4>(processRequestStr, i, true))
            {
                ProcessRequest = processRequestStr - i;
                break;
            }
            else if (Tellurium::Patchfinder::CheckBytes<0x48, 0x81, 0xEC>(processRequestStr, i, true)
                || Tellurium::Patchfinder::CheckBytes<0x48, 0x83, 0xEC>(processRequestStr, i, true))
            {
                for (int x = 0; x < 50; x++)
                {
                    if (Tellurium::Patchfinder::CheckBytes<0x40>(processRequestStr, i + x, true))
                    {
                        ProcessRequest = processRequestStr - i - x;
                        goto _found;
                    }
                    else if (Tellurium::Patchfinder::CheckBytes<0x4C, 0x8B, 0xDC>(processRequestStr, i + x, true)
                        || Tellurium::Patchfinder::CheckBytes<0x48, 0x8B, 0xC4>(processRequestStr, i + x, true)
                        || Tellurium::Patchfinder::CheckBytes<0x48, 0x89, 0x5C>(processRequestStr, i + x, true))
                        break;
                }
            }
        }
    }

    if (!ProcessRequest)
        return false;
_found:
    auto rdataSection = Tellurium::PE::GetSection(_(".rdata"));
    const auto rdataStart = (uint8_t*)(Tellurium::PE::ImageBase + rdataSection->VirtualAddress);
    const auto rdataEnd = rdataStart + rdataSection->Misc.VirtualSize;

    uint64_t ProcessRequestVFT = 0;
    __m128i t = _mm_set1_epi32((int)(ProcessRequest & 0xffffffff));
    for (uint32_t i = 0; i < rdataSection->Misc.VirtualSize - (rdataSection->Misc.VirtualSize % 16); i += 16)
    {
        auto bytes = _mm_load_si128((const __m128i*)(rdataStart + i));
        int offset = _mm_movemask_epi8(_mm_cmpeq_epi32(bytes, t));

        if (offset == 0)
            continue;

        for (int q = 0; q < 16; q += 4)
        {
            int c = offset & (1 << q);
            if (c)
            {
                auto VFT = (uint64_t*)(rdataStart + i + q);

                if (*VFT == ProcessRequest)
                {
                    ProcessRequestVFT = uint64_t(VFT);
                    goto _foundVFT;
                }
            }
        }
    }

    if (!ProcessRequest)
        return false;

_foundVFT:
    DWORD oldProt;
    VirtualProtect(LPVOID(ProcessRequestVFT), sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt);

    if (OG)
        *OG = (void*)ProcessRequest;

    *(void**)ProcessRequestVFT = Hook;

    VirtualProtect(LPVOID(ProcessRequestVFT), sizeof(void*), oldProt, &oldProt);

    return true;
}

bool ProcessRequestHook(Tellurium::Unreal::FCurlHttpRequest* _this)
{
    if (!_this || !_this->VTable)
    {
        ZevaBootLog("http_null_this");
        return Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG
            ? Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG(_this)
            : false;
    }
    _this->RedirectRequest(false);
    return Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG(_this);
}

bool ProcessRequest__EOS(Tellurium::Unreal::FCurlHttpRequest* _this)
{
    if (!_this || !_this->VTable)
    {
        ZevaBootLog("http_null_this_eos");
        return Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG__EOS
            ? Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG__EOS(_this)
            : false;
    }
    _this->RedirectRequest(true);
    return Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG__EOS(_this);
}

static bool bSecurityMsgPatched = false;

static void ApplySecurityMsgRet(uint64_t fn)
{
    if (!fn)
        return;

    DWORD oldProt;
    VirtualProtect(LPVOID(fn), 1, PAGE_EXECUTE_READWRITE, &oldProt);
    *(uint8_t*)fn = 0xC3;
    VirtualProtect(LPVOID(fn), 1, oldProt, &oldProt);

    bSecurityMsgPatched = true;
    ZevaBootLog("security_msg_patched");

    constexpr uint64_t kPlayGateCmpRva_19_10 = 0x67579D1;
    auto* gameBase = ProjectZeva::Bootstrapper::gameBase;
    if (gameBase && ProjectZeva::Bootstrapper::gameSize > kPlayGateCmpRva_19_10 + 9)
    {
        auto* cmp = (uint8_t*)gameBase + kPlayGateCmpRva_19_10;
        if (cmp[0] == 0x80 && cmp[1] == 0xBE && cmp[2] == 0x1D && cmp[3] == 0x11 && cmp[7] == 0x75)
        {
            DWORD og;
            VirtualProtect(cmp + 7, 2, PAGE_EXECUTE_READWRITE, &og);
            cmp[7] = 0x90;
            cmp[8] = 0x90;
            VirtualProtect(cmp + 7, 2, og, &og);
            ZevaBootLog("security_playgate_nop");
        }
        else if (cmp[7] == 0x90 && cmp[8] == 0x90)
            ZevaBootLog("security_playgate_already");
        else
            ZevaBootLog("security_playgate_miss");
    }

    if (gameBase && gameText)
    {
        constexpr uint8_t kSetFlag[] = { 0xC6, 0x81, 0x1D, 0x11, 0x00, 0x00, 0x01 };
        auto* base = (uint8_t*)gameBase + gameText->VirtualAddress;
        const size_t size = gameText->Misc.VirtualSize;
        int patched = 0;
        for (size_t i = 0; i + sizeof(kSetFlag) <= size && patched < 8; ++i)
        {
            if (memcmp(base + i, kSetFlag, sizeof(kSetFlag)) != 0)
                continue;
            DWORD og;
            VirtualProtect(base + i + 6, 1, PAGE_EXECUTE_READWRITE, &og);
            base[i + 6] = 0x00;
            VirtualProtect(base + i + 6, 1, og, &og);
            ++patched;
        }
        if (patched)
        {
            char tag[48] {};
            sprintf_s(tag, "security_flag_writer_clear %d", patched);
            ZevaBootLog(tag);
        }
        else
            ZevaBootLog("security_flag_writer_miss");
    }
}

static uint64_t FindSecurityMsgByStringXref()
{
    auto finder = Memcury::Scanner::FindStringRef<const wchar_t*>(_(L"UnsafeEnvironment_Title"));
    if (!finder.IsValid())
        return 0;

    const uintptr_t strRef = finder.Get();
    for (int i = 0; i < 2048; i++)
    {
        auto* ptr = (uint8_t*)(strRef - i);
        if (ptr[0] == 0x4C && ptr[1] == 0x8B && ptr[2] == 0xDC)
            return uint64_t(ptr);
        if (*(uint16_t*)ptr == 0x5540)
            return uint64_t(ptr);
    }
    return 0;
}

static void PatchShowAppEnvironmentSecurityMessage()
{
    if (bSecurityMsgPatched)
        return;

    auto* gameBase = ProjectZeva::Bootstrapper::gameBase;
    if (!gameBase)
    {
        ZevaBootLog("security_msg_miss");
        return;
    }

    Tellurium::PE::ImageBase = uint64_t(gameBase);
    ImageBase = uint64_t(gameBase);

    constexpr static auto ShowAppEnvironmentSecurityMessage_19_10
        = Tellurium::Patchfinder::Pattern<"4C 8B DC 55 49 8D AB 38 FF FF FF 48 81 EC C0 01 00 00 48 8B 05 ? ? ? ? 48 33 C4 48 89 85 80 00 00 00 "
                                          "49 89 5B 20 48 8B D9">();

    constexpr static auto ShowAppEnvironmentSecurityMessage1
        = Tellurium::Patchfinder::Pattern<"4C 8B DC 55 49 8D AB ? ? ? ? 48 81 EC ? ? ? ? 48 8B 05 ? ? ? ? 48 33 C4 48 89 85 ? ? ? ? 49 89 73 "
                                          "F0 49 89 7B E8 48 8B F9 4D 89 63 E0 4D 8B E0 4D 89 6B D8">();
    constexpr static auto ShowAppEnvironmentSecurityMessage2
        = Tellurium::Patchfinder::Pattern<"48 89 5C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48 8B 05 ? ? ? ? 48 "
                                          "33 C4 48 89 45 ? 41 0F B6 D8 48 89 55 ? 88 5C 24 ?">();
    constexpr static auto ShowAppEnvironmentSecurityMessage3
        = Tellurium::Patchfinder::Pattern<"48 89 5C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 48 8B 05 ? ? "
                                          "? ? 48 33 C4 48 89 85 ? ? ? ? 80 B9 ? ? ? ? ? 48 8B DA 48 8B F1">();
    constexpr static auto ShowAppEnvironmentSecurityMessage4
        = Tellurium::Patchfinder::Pattern<"48 89 5C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 48 8B 05 ? ? "
                                          "? ? 48 33 C4 48 89 85 ? ? ? ? ? 0F B6 ? 44 88 44 24 ?">();
    constexpr static auto ShowAppEnvironmentSecurityMessage5
        = Tellurium::Patchfinder::Pattern<"48 89 5C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48 8B 05 ? ? ? ? 48 "
                                          "33 C4 48 89 45 ? 45 0F B6 F8">();
    constexpr static auto ShowAppEnvironmentSecurityMessage6 = Tellurium::Patchfinder::Pattern<"40 55 53 56 57 41 54 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? "
                                                                                               "? ? ? 48 8B 05 ? ? ? ? 48 33 C4 48 89 85 ? ? ? ? ? 0F B6 ?">();
    constexpr static auto ShowAppEnvironmentSecurityMessage7
        = Tellurium::Patchfinder::Pattern<"4C 8B DC 55 49 8D AB ? ? ? ? 48 81 EC ? ? ? ? 48 8B 05 ? ? ? ? 48 33 C4 48 89 85 ? ? ? ?">();

    uint64_t fn = ShowAppEnvironmentSecurityMessage_19_10.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage1.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage2.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage3.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage4.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage5.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage6.Scan();
    if (!fn)
        fn = ShowAppEnvironmentSecurityMessage7.Scan();
    if (!fn)
        fn = FindSecurityMsgByStringXref();

    constexpr uint64_t kSecurityMsgRva_19_10 = 0x448B0F0;
    if (!fn && FortniteCL == 18675304 && ProjectZeva::Bootstrapper::gameSize > kSecurityMsgRva_19_10 + 16)
    {
        auto* candidate = (uint8_t*)gameBase + kSecurityMsgRva_19_10;
        if (candidate[0] == 0x4C && candidate[1] == 0x8B && candidate[2] == 0xDC && candidate[3] == 0x55)
            fn = uint64_t(candidate);
    }

    if (!fn)
    {
        ZevaBootLog("security_msg_miss");
        return;
    }

    ApplySecurityMsgRet(fn);
}

bool bInit = false;
void Tellurium::Hooks::Init()
{
    ZevaBootLog("tellurium_hooks_enter");
    FreeConsole();

#if !WITH_SOCKET
    Tellurium::Unreal::backend = Tellurium::Unreal::FString::ConstructMalloc(_(L"http://127.0.0.1:3551"));
#endif

    constexpr static auto ReallocSig = Tellurium::Patchfinder::Pattern<"48 89 5C 24 08 48 89 74 24 10 57 48 83 EC ? 48 8B F1 41 8B D8 48 8B 0D ? ? ? ?">();
    Tellurium::Unreal::FMemory__Realloc = ReallocSig.Scan();
    if (!Tellurium::Unreal::FMemory__Realloc)
        _li(MessageBoxA)(nullptr, _("Aegis network shield failed to initialize (stage 1).\n\nRelaunch from the Zeva launcher. If it persists, restart your PC."), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);

    if (!InitializeForModule(Tellurium::PE::ImageBase, ProcessRequestHook, (void**)&Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG, false))
        _li(MessageBoxA)(nullptr, _("Aegis network shield failed to initialize (stage 2).\n\nRelaunch from the Zeva launcher. If it persists, restart your PC."), _("Aegis Anticheat"), MB_OK | MB_TOPMOST);

    PatchShowAppEnvironmentSecurityMessage();

    auto EOSBuf = LoadLibraryA(_("EOSSDK-Win64-Shipping"));

    if (EOSBuf)
    {
        InitializeForModule(uint64_t(EOSBuf), ProcessRequest__EOS, (void**)&Tellurium::Unreal::FCurlHttpRequest::ProcessRequestOG__EOS, true);

        const bool patchRequestExit = (FortniteCL == 18675304 || FortniteCL == 16432754);
        if (patchRequestExit)
        {
            Tellurium::PE::ImageBase = uint64_t(ProjectZeva::Bootstrapper::gameBase);
            constexpr static auto RequestExitWithStatus1
                = Tellurium::Patchfinder::Pattern<"48 89 5C 24 ? 57 48 83 EC 40 41 B9 ? ? ? ? 0F B6 F9 44 38 0D ? ? ? ? 0F B6 DA 72 24 89 5C 24 30 "
                                                  "48 8D 05 ? ? ? ? 89 7C 24 28 4C 8D 05 ? ? ? ? 33 D2 48 89 44 24 ? 33 C9 E8 ? ? ? ?">();
            constexpr static auto RequestExitWithStatus3 = Tellurium::Patchfinder::Pattern<"4C 8B DC 49 89 5B 08 49 89 6B 10 49 89 73 18 49 89 7B 20 41 56 "
                                                                                           "48 83 EC 30 80 3D ? ? ? ? ? 49 8B">();

            constexpr uint64_t kRequestExitRva_19_10 = 0x18B3DF0;
            constexpr uint64_t kRequestExitRva_16_50 = 0x2D05320;
            auto isValidRequestExitEntry = [](const uint8_t* p) -> bool
            {
                if (!p)
                    return false;
                return
                    (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0xC4) ||
                    (p[0] == 0x48 && p[1] == 0x89 && p[2] == 0x5C) ||
                    (p[0] == 0x4C && p[1] == 0x8B && p[2] == 0xDC);
            };

            uint64_t RequestExitWithStatus = 0;
            const char* which = "miss";
            if (FortniteCL == 18675304
                && ProjectZeva::Bootstrapper::gameSize > kRequestExitRva_19_10 + 16)
            {
                auto* c = (uint8_t*)ProjectZeva::Bootstrapper::gameBase + kRequestExitRva_19_10;
                if (c[0] == 0x48 && c[1] == 0x8B && c[2] == 0xC4)
                {
                    RequestExitWithStatus = uint64_t(c);
                    which = "rva_1910";
                }
            }
            if (!RequestExitWithStatus
                && FortniteCL == 16432754
                && ProjectZeva::Bootstrapper::gameSize > kRequestExitRva_16_50 + 16)
            {
                auto* c = (uint8_t*)ProjectZeva::Bootstrapper::gameBase + kRequestExitRva_16_50;
                if (isValidRequestExitEntry(c))
                {
                    RequestExitWithStatus = uint64_t(c);
                    which = "rva_1650";
                }
                else
                    ZevaBootLog("request_exit_1650_rva_sig_miss");
            }
            if (!RequestExitWithStatus)
            {
                const uint64_t p1 = RequestExitWithStatus1.Scan();
                if (p1 && isValidRequestExitEntry((uint8_t*)p1))
                {
                    RequestExitWithStatus = p1;
                    which = "p1";
                }
                else if (p1 && FortniteCL == 16432754)
                    ZevaBootLog("request_exit_1650_p1_sig_miss");
            }
            if (!RequestExitWithStatus)
            {
                const uint64_t p3 = RequestExitWithStatus3.Scan();
                if (p3 && isValidRequestExitEntry((uint8_t*)p3))
                {
                    RequestExitWithStatus = p3;
                    which = "p3";
                }
                else if (p3 && FortniteCL == 16432754)
                    ZevaBootLog("request_exit_1650_p3_sig_miss");
            }
            if (RequestExitWithStatus)
            {
                auto* p = (uint8_t*)RequestExitWithStatus;
                gRequestExitPatchAddr = p;
                gRequestExitOrigByte = *p;
                gRequestExitPatched = true;
                DWORD oldProt;
                VirtualProtect(LPVOID(p), 1, PAGE_EXECUTE_READWRITE, &oldProt);
                *p = 0xC3;
                VirtualProtect(LPVOID(p), 1, oldProt, &oldProt);
                FlushInstructionCache(GetCurrentProcess(), p, 16);
                char tag[64] {};
                if (FortniteCL == 16432754)
                    sprintf_s(tag, "request_exit_1650_ok %s orig=0x%02X", which, (unsigned)gRequestExitOrigByte);
                else
                    sprintf_s(tag, "request_exit_patched %s orig=0x%02X", which, (unsigned)gRequestExitOrigByte);
                ZevaBootLog(tag);
            }
            else
            {
                if (FortniteCL == 16432754)
                    ZevaBootLog("request_exit_1650_miss");
                else
                    ZevaBootLog("request_exit_miss");
            }

            PatchShowAppEnvironmentSecurityMessage();
        }
    }

    bUE51 = FortniteCL >= 24554913;

    StartingGame = Memcury::Scanner::FindStringRef<const wchar_t*>(_(L"Starting Game."), true, 0, FortniteCL >= 18335626).ScanFor({ 0x40, 0x53 }, false).Get();

    if (FortniteCL < 15685441)
    {
        DWORD og;
        VirtualProtect(LPVOID(StartingGame), 1, PAGE_EXECUTE_READWRITE | PAGE_GUARD, &og);
    }
    else
        Hook(StartingGame, StartingGameHook, StartingGameOG);

    bInit = true;
    ZevaBootLog("tellurium_hooks_done");
}
