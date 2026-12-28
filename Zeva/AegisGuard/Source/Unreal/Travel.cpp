#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include "../../Headers/Encryption.h"
#include "../../../Vendor/hmac.h"
ENGINE_MODULE(Travel);
using namespace ProjectZeva::Bootstrapper;

bool is_number(const std::wstring& s)
{
    return !s.empty()
        && std::find_if(s.begin(), s.end(),
               [](wchar_t c)
               {
                   return !std::isdigit(c);
               })
        == s.end();
}

static bool LooksLikeNetTravel(const std::wstring& s)
{
    if (s.empty() || s[0] == L'/')
        return false;
    const auto q = s.find(L'?');
    const auto host = q == std::wstring::npos ? s : s.substr(0, q);
    if (host.find(L':') == std::wstring::npos)
        return false;
    if (host.find(L'.') == std::wstring::npos && host != L"localhost")
        return false;
    return true;
}

static void SoftKill_RememberTravelUrl(const std::wstring& hostPort);

static void SoftKill_DisableNetEncryptionCVar()
{
    fuckIda;
    auto* enc = FindCVar<int32_t>(_(L"net.AllowEncryption"));
    if (!enc)
        enc = FindCVar<int32_t>(L"net.AllowEncryption");
    if (!enc)
    {
        ZevaBootLog("net_enc_miss");
        return;
    }
    if (*enc != 0)
    {
        *enc = 0;
        ZevaBootLog("net_enc_cvar0");
    }
    else
        ZevaBootLog("net_enc_already0");
}

void (*ClientTravelOG)(AActor* PlayerController, FFrame& Stack);
void ClientTravel(AActor* PlayerController, FFrame& Stack)
{
    fuckIda;

    if (!ClientTravelOG)
        return;

    if (!Stack.Locals || IsBadReadPtr(Stack.Locals, sizeof(void*)))
        return ClientTravelOG(PlayerController, Stack);

    SDKFString& Options = *(SDKFString*)Stack.Locals;
    wchar_t* raw = Options.CStr();
    if (!raw || IsBadStringPtrW(raw, 2048))
        return ClientTravelOG(PlayerController, Stack);

    std::wstring s = raw;
    if (!LooksLikeNetTravel(s))
        return ClientTravelOG(PlayerController, Stack);

    auto optStart = s.find(L'?');
    auto host = optStart == std::wstring::npos ? s : s.substr(0, optStart);

    int Port = 7777;
    std::wstring IP = host;
    size_t PortPos = std::wstring::npos;

    if ((PortPos = host.rfind(L':')) != std::wstring::npos)
    {
        IP = host.substr(0, PortPos);
        auto PortStr = host.substr(PortPos + 1);

        if (is_number(PortStr))
            Port = std::stoi(PortStr);
    }

    if (SoftKillWindow())
    {
        SoftKill_RememberTravelUrl(host);
        char tag[160] {};
        sprintf_s(tag, "client_travel_soft port=%d", Port);
        ZevaBootLog(tag);
        SoftKill_MarkInMatch();
        return ClientTravelOG(PlayerController, Stack);
    }

    if (ZevaToken.empty())
        return ClientTravelOG(PlayerController, Stack);

    {
        json TravelPayload;
        TravelPayload[_("type")] = _("travel");
        TravelPayload[_("ip")] = IP;
        TravelPayload[_("port")] = Port;
        Send(TravelPayload);
    }

    if (s.find(L"ZevaToken=") == std::wstring::npos)
    {
        s += (s.find(L'?') == std::wstring::npos) ? _(L"?ZevaToken=") : _(L"&ZevaToken=");
        s += std::wstring(ZevaToken.begin(), ZevaToken.end());
        Options = s.c_str();
    }

    ZevaBootLog("client_travel_net");
    return ClientTravelOG(PlayerController, Stack);
}

static bool InstallTravelHook()
{
    fuckIda;
    if (ClientTravelOG)
        return true;

    auto* pc = DefaultObjImpl(_("PlayerController"));
    if (!pc)
    {
        ZevaBootLog("travel_no_pc");
        return false;
    }

    auto* fn = pc->GetFunction(_("ClientTravelInternal"));
    if (!fn || !fn->ExecFunction)
    {
        ZevaBootLog("travel_no_fn");
        return false;
    }

    if (IsBadCodePtr((FARPROC)fn->ExecFunction))
    {
        ZevaBootLog("travel_bad_fn");
        return false;
    }

    Hook(fn->ExecFunction, ClientTravel, ClientTravelOG);
    ZevaBootLog("travel_hook_ok");
    return true;
}

static volatile LONG gForceTravelArmed = 0;
static volatile LONG gForceTravelAttempts = 0;
static ULONGLONG gForceTravelArmedAtMs = 0;
static wchar_t gForceTravelUrl[256] = L"127.0.0.1:7777";

static void SoftKill_RememberTravelUrl(const std::wstring& hostPort)
{
    if (hostPort.empty() || hostPort.size() >= 255)
        return;
    wcsncpy_s(gForceTravelUrl, hostPort.c_str(), _TRUNCATE);
}

static void SoftKill_ArmForceTravel()
{
    gForceTravelArmedAtMs = GetTickCount64();
    InterlockedExchange(&gForceTravelAttempts, 0);
    InterlockedExchange(&gForceTravelArmed, 1);
    ZevaBootLog("client_travel_force_queued");
}

struct SoftKillGuid
{
    uint32_t A = 0;
    uint32_t B = 0;
    uint32_t C = 0;
    uint32_t D = 0;
};

void SoftKill_TryForceTravelGameThread()
{
    if (!SoftKillWindow())
        return;
    if (InterlockedCompareExchange(&gForceTravelArmed, 1, 1) != 1)
        return;

    static thread_local bool tlsInForceTravel = false;
    if (tlsInForceTravel)
        return;

    const ULONGLONG now = GetTickCount64();
    if (gForceTravelArmedAtMs && now - gForceTravelArmedAtMs > 15'000ULL)
    {
        ZevaBootLog("force_travel_timeout");
        InterlockedExchange(&gForceTravelArmed, 0);
        SoftKill_ForceLobbyMmReset();
        return;
    }

    static ULONGLONG lastTryMs = 0;
    if (now - lastTryMs < 50)
        return;
    lastTryMs = now;

    SoftKill_DisableNetEncryptionCVar();

    if (!ClientTravelOG)
    {
        ZevaBootLog("force_travel_no_og");
        return;
    }

    auto* world = UWorld::GetWorld();
    if (!world || IsBadReadPtr(world, sizeof(void*)))
        return;
    auto* gi = world->OwningGameInstance;
    if (!gi || IsBadReadPtr(gi, sizeof(void*)))
        return;
    if (gi->LocalPlayers.Num() <= 0)
        return;
    auto* lp = gi->LocalPlayers[0];
    if (!lp || IsBadReadPtr(lp, sizeof(void*)))
        return;
    auto* pc = lp->PlayerController;
    if (!pc || IsBadReadPtr(pc, sizeof(void*)))
        return;

    auto* fn = pc->GetFunction(_("ClientTravelInternal"));
    if (!fn)
        fn = pc->GetFunction(_("ClientTravel"));
    if (!fn)
    {
        ZevaBootLog("force_travel_no_fn");
        InterlockedExchange(&gForceTravelArmed, 0);
        return;
    }

    const LONG attempt = InterlockedIncrement(&gForceTravelAttempts);
    if (attempt > 40)
    {
        ZevaBootLog("force_travel_timeout");
        InterlockedExchange(&gForceTravelArmed, 0);
        SoftKill_ForceLobbyMmReset();
        return;
    }

    auto Params = fn->GetParams();
    if (Params.Size == 0 || Params.NameOffsetMap.empty())
    {
        ZevaBootLog("force_travel_no_params");
        InterlockedExchange(&gForceTravelArmed, 0);
        return;
    }

    void* Mem = FMemory::Malloc(Params.Size);
    if (!Mem)
        return;
    memset(Mem, 0, Params.Size);

    SDKFString url(gForceTravelUrl[0] ? gForceTravelUrl : L"127.0.0.1:7777");
    const uint8_t travelType = 0;
    const bool seamless = false;
    SoftKillGuid guid {};

    size_t i = 0;
    auto writeNext = [&](const void* src, size_t sz)
    {
        while (i < Params.NameOffsetMap.size())
        {
            auto& Param = Params.NameOffsetMap[i];
            if (((Param.PropertyFlags & 0x100) != 0 && (Param.PropertyFlags & 0x8000000) == 0)
                || (Param.PropertyFlags & 0x400) != 0)
            {
                i++;
                continue;
            }
            const size_t n = sz < Param.ElementSize ? sz : (size_t)Param.ElementSize;
            memcpy((PBYTE)Mem + Param.Offset, src, n);
            i++;
            return;
        }
    };
    writeNext(&url, sizeof(url));
    writeNext(&travelType, sizeof(travelType));
    writeNext(&seamless, sizeof(seamless));
    writeNext(&guid, sizeof(guid));

    alignas(16) uint8_t frameBuf[0xC0] {};
    auto* stack = (FFrame*)frameBuf;
    stack->Object = pc;
    stack->Node = fn;
    stack->Locals = (uint8*)Mem;
    stack->Code = nullptr;
    *(const UField**)(__int64(stack) + Offsets::FFrame_PropertyChainForCompiledIn) =
        VersionInfo.FortniteVersion >= 12.10 ? fn->GetChildProperties() : fn->GetChildren();
    *(UFunction**)(__int64(stack) + Offsets::FFrame_CurrentNativeFunction) = fn;

    InterlockedExchange(&gForceTravelArmed, 0);
    tlsInForceTravel = true;
    ClientTravel((AActor*)pc, *stack);
    tlsInForceTravel = false;

    char okTag[192] {};
    sprintf_s(okTag, "force_travel_ok");
    ZevaBootLog(okTag);
    SoftKill_MarkInMatch();
    SoftKill_EnsureRequestExitPatched();
    FMemory::Free(Mem);
    SoftKill_RequestTravelPeGateUninstall();
}

void Travel_EnsureHook()
{
    fuckIda;
    if (FortniteCL == 18675304 && SoftKillWindow())
    {
        SoftKill_DisableNetEncryptionCVar();
        if (gLastHttpMmPath[0] && strstr(gLastHttpMmPath, "/matchmaking/session/"))
        {
            ZevaBootLog("travel_ensure_soft_session_hook");
            SoftKill_EnsureRequestExitPatched();
            SoftKill_DisarmExitGuard();
            if (!InstallTravelHook())
                ZevaBootLog("travel_ensure_soft_session_hook_fail");
            SoftKill_InstallTravelPeGate();
            SoftKill_ArmForceTravel();
            ZevaBootLog("travel_ensure_soft_session_ready");
            return;
        }
        if (gLastHttpMmPath[0]
            && (strstr(gLastHttpMmPath, "matchmakingservice/ticket")
                || strstr(gLastHttpMmPath, "MatchmakingService/ticket")))
        {
            SoftKill_ForceLobbyMmReset();
            SoftKill_EnsureRequestExitPatched();
            SoftKill_ArmExitGuard(120);
        }
        ZevaBootLog("travel_ensure_skip_soft");
        return;
    }

    InstallTravelHook();
}

void Travel__EngineInit()
{
    fuckIda;

    if (FortniteCL == 18675304 && SoftKillWindow())
    {
        SoftKill_MarkEngineReady();
        SoftKill_DisableNetEncryptionCVar();
        ZevaBootLog("travel_skip_soft");
        return;
    }

    if (!InstallTravelHook())
        return;
}
