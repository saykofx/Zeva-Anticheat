#include "pch.h"
#include "../../../Vendor/hmac.h"
#include "../../Headers/Encryption.h"
#include "../../Headers/Shared.h"
#include <iomanip>
#include <winioctl.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
using namespace ProjectZeva::Encryption;
#include "../../../AegisBoot/Headers/Configuration.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../../AegisNet/Headers/Options.h"
#include <thread>
#include <sddl.h>
#include <ncrypt.h>
#include <wincrypt.h>

extern std::vector<std::string> GetHWIDs();

inline char gLastBanReason[256] {};

static std::string HumanizeBanReason(std::string reason)
{
    if (reason.empty())
        return "policy violation";
    if (reason == "ip_banned")
        return "IP ban";
    if (reason == "hwid_banned")
        return "hardware ban";
    if (reason == "account_banned")
        return "account ban";
    if (reason == "vpn_detected")
        return "VPN usage";
    for (char& c : reason)
    {
        if (c == '_')
            c = ' ';
    }
    return reason;
}

static std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty())
        return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0)
        return L"";
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n);
    return out;
}

static void SetLastBanReason(const std::string& reason)
{
    std::string r = reason.empty() ? "policy violation" : reason;
    if (r.size() >= sizeof(gLastBanReason))
        r.resize(sizeof(gLastBanReason) - 1);
    memcpy(gLastBanReason, r.c_str(), r.size() + 1);
}

static __forceinline bool IsStrictStormBuild()
{
    return FortniteCL == 18675304;
}

static void ShowClientBanned(const std::string& reasonRaw)
{
    SetLastBanReason(reasonRaw);
    const std::string human = HumanizeBanReason(gLastBanReason);
    const std::string message = std::string(_("Aegis Anticheat banned this account for: ")) + human + _(".\n\nIf you believe this is a mistake, open a Zeva support ticket with your account ID.");

    ZevaBootLog("client_banned");
    bReadyToLaunch = false;
    bDeath = true;

    if (SplashHWnd)
    {
        errorText = Utf8ToWide(message);
        InvalidateRect(SplashHWnd, NULL, FALSE);
    }

    Sleep(50);
    _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
}

__declspec(noinline) std::string BuildHttpAccessToken()
{
    if (ZevaToken.empty())
        return "";
    if (ZevaToken.rfind("eg1~", 0) == 0)
        return ZevaToken;
    return std::string("eg1~") + ZevaToken;
}

__declspec(noinline) std::string BuildRandomAgentId()
{
    static const char alphabet[] = "0123456789abcdef";
    std::string agentId;
    agentId.reserve(24);
    for (int i = 0; i < 24; i++)
        agentId.push_back(alphabet[rand() % 16]);
    return agentId;
}

__declspec(noinline) int RegisterHwidsViaHttpApi()
{
    const std::string accessToken = BuildHttpAccessToken();
    if (accessToken.empty())
        return -1;

    json body = json::object();
    body[_("agentId")] = BuildRandomAgentId();
    body[_("clientVersion")] = std::to_string(Config.Version);
    body[_("accessToken")] = accessToken;
    body[_("hwids")] = GetHWIDs();

    const std::string payload = body.dump();
    const std::wstring host = _(L"127.0.0.1");
    const std::wstring path = _(L"/v1/api/anticheat/bootstrap");

    HINTERNET session = WinHttpOpen(_(L"Zeva/1.0"), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        return -1;

    HINTERNET connect = WinHttpConnect(session, host.c_str(), 3551, 0);
    if (!connect)
    {
        WinHttpCloseHandle(session);
        return -1;
    }

    HINTERNET request = WinHttpOpenRequest(connect, _(L"POST"), path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!request)
    {
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return -1;
    }

    const std::wstring headers = _(L"Content-Type: application/json\r\n");
    const BOOL sent = WinHttpSendRequest(request, headers.c_str(), (DWORD)-1L, (LPVOID)payload.data(), (DWORD)payload.size(), (DWORD)payload.size(), 0);
    if (!sent || !WinHttpReceiveResponse(request, nullptr))
    {
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return -1;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

    std::string responseBody;
    for (;;)
    {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0)
            break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), avail, &read) || read == 0)
            break;
        chunk.resize(read);
        responseBody.append(chunk);
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);

    if (statusCode == 403)
    {
        std::string reason = "policy violation";
        try
        {
            auto j = json::parse(responseBody);
            if (j.contains(_("reason")) && j[_("reason")].is_string())
                reason = j[_("reason")].get<std::string>();
            else if (j.contains(_("error")) && j[_("error")].is_string())
                reason = j[_("error")].get<std::string>();
        }
        catch (...)
        {
        }
        SetLastBanReason(reason);
        return 0;
    }
    if (statusCode >= 200 && statusCode < 300)
        return 1;
    return -1;
}

__declspec(noinline) void InitHMAC()
{
    auto hmac = (uint8*)malloc(16);
    for (int i = 0; i < 16; i++)
        hmac[i] = rand() & 0xff;

    std::vector<unsigned char> c;
    c.reserve(16);

    for (int i = 0; i < 16; i++)
        c.push_back(hmac[i]);

    for (int i = 1; i < 16; i++)
    {
        c[i] ^= (0x67 & hmac[i - 1]) ^ 0x41;
    }

    _socket->sendBinary(c);

    signingKey = hmac;
}

__forceinline std::vector<unsigned char> HexToBytes(const std::string& hex)
{
    std::vector<unsigned char> bytes;

    for (unsigned int i = 0; i < hex.length(); i += 2)
    {
        std::string byteString = hex.substr(i, 2);
        unsigned char byte = (unsigned char)strtol(byteString.c_str(), NULL, 16);
        bytes.push_back(byte);
    }

    return bytes;
}

__declspec(noinline) std::string handleChallenge(std::string challenge)
{
    fuckIda;
    auto vec = HexToBytes(challenge);

    vec[0] ^= 0xaf;
    vec[0] &= 0xfa;
    vec[0] |= 0x9;
    vec[vec.size() - 1] &= 0xf5;
    vec[vec.size() - 1] ^= ~vec[0];
    for (int i = 1; i < vec.size() - 1; i++)
    {
        vec[i] ^= vec[i - 1];
        vec[i] ^= vec[i + 1];
    }

    std::stringstream ss;
    ss << std::hex;

    for (int i = 0; i < vec.size(); i++)
        ss << std::setw(2) << std::setfill('0') << (int)vec[i];

    return ss.str();
}

__declspec(noinline) void Send(json& jsonMsg)
{
    GUARD;
    fuckIda;
    if (!_socket)
        return;

    jsonMsg[_("time")] = time(0);

    const std::string message = jsonMsg.dump();

    uint8_t sig[32] = { 0 };
    if (signingKey) [[likely]]
    {
        hmac_sha256(signingKey, 16, message.data(), message.size(), sig, 32);
    }

    _socket->sendBinary(EncryptMessage(message.data(), sig));
    _socket->poll();
}

void handleConfiguration(const json& config)
{
    fuckIda;

    if (!config.is_object())
        return;

    const auto tellIt = config.find(_("tellurium"));
    if (tellIt == config.end() || !tellIt->is_object())
        return;

    const auto backendIt = tellIt->find(_("backend"));
    if (backendIt == tellIt->end() || !backendIt->is_string())
        return;

    const std::string utf8 = backendIt->get<std::string>();
    const std::wstring wide = std::wstring(utf8.begin(), utf8.end());

    if (!wide.empty())
        Tellurium::Unreal::backend = Tellurium::Unreal::FString::ConstructMalloc(wide.c_str());

    if (const auto mapIt = tellIt->find(_("mapping")); mapIt != tellIt->end() && mapIt->is_boolean() && mapIt->get<bool>())
    {
        if (const auto hostsIt = tellIt->find(_("hosts")); hostsIt != tellIt->end() && hostsIt->is_object())
        {
            for (auto& [k, v] : hostsIt->items())
            {
                if (!v.is_string())
                    continue;

                std::string vs = v.get<std::string>();

                std::wstring wk(k.begin(), k.end());
                std::wstring wv(vs.begin(), vs.end());

                Tellurium::Unreal::hostMap.emplace_back(std::move(wk), std::move(wv));
            }
        }

        if (const auto pathsIt = tellIt->find(_("paths")); pathsIt != tellIt->end() && pathsIt->is_object())
        {
            for (auto& [k, v] : pathsIt->items())
            {
                if (!v.is_string())
                    continue;

                std::string vs = v.get<std::string>();

                std::wstring wk(k.begin(), k.end());
                std::wstring wv(vs.begin(), vs.end());

                Tellurium::Unreal::pathMap.emplace_back(std::move(wk), std::move(wv));
            }
        }
    }

    const auto paksIt = config.find(_("whitelisted_paks"));
    if (paksIt == config.end() || !paksIt->is_array())
        return;

    for (const auto& pak : *paksIt)
    {
        if (!pak.is_object())
            continue;

        const auto nameIt = pak.find(_("name"));
        const auto sizeIt = pak.find(_("size"));

        if (nameIt == pak.end() || !nameIt->is_string())
            continue;
        if (sizeIt == pak.end() || !sizeIt->is_number_unsigned())
            continue;

        WhitelistedPaks.push_back({ nameIt->get<std::string>(), sizeIt->get<uint64_t>() });
    }
}

void handleCommand(const json& command)
{
    GUARD;
    fuckIda;
    if (!command.is_object())
        return;

    const auto cmdIt = command.find(_("command"));
    if (cmdIt == command.end() || !cmdIt->is_string())
        return;

    const std::string cmd = cmdIt->get<std::string>();

    if (cmd == _("messagebox"))
    {
        const auto titleIt = command.find(_("title"));
        const auto messageIt = command.find(_("message"));
        const auto typeIt = command.find(_("type"));

        std::string title = _("Aegis Anticheat");
        std::string message = _("");
        UINT type = MB_OK;

        if (titleIt != command.end() && titleIt->is_string())
            title = titleIt->get<std::string>();

        if (messageIt != command.end() && messageIt->is_string())
            message = messageIt->get<std::string>();

        if (typeIt != command.end() && typeIt->is_string())
        {
            std::string typeStr = typeIt->get<std::string>();
            if (typeStr == _("error"))
                type = MB_ICONERROR | MB_OK;
            else if (typeStr == _("warning"))
                type = MB_ICONWARNING | MB_OK;
            else if (typeStr == _("info"))
                type = MB_ICONINFORMATION | MB_OK;
        }

        _li(MessageBoxA)(nullptr, message.c_str(), title.c_str(), type | MB_TOPMOST);
    }
	else if (cmd == _("crash"))
	{
		if (SoftKillWindow())
		{
			ZevaBootLog("ws_crash_cmd_soft");
			return;
		}
		*(uint64_t*)_AddressOfReturnAddress() = 0;
		_li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
		return;
	}
}

static void SoftKill_UnstickConnecting()
{
    if (bReadyToLaunch)
        return;
    ZevaBootLog("ws_sig_mismatch_bootstrap");
    if (RegisterHwidsViaHttpApi() == 0)
    {
        ShowClientBanned(gLastBanReason[0] ? gLastBanReason : "policy violation");
        return;
    }
    if (ServerConfiguration.is_null() || !ServerConfiguration.is_object())
        ServerConfiguration = json::object();
    if (!ServerConfiguration.contains(_("fortnite")))
        ServerConfiguration[_("fortnite")] = json::object();
    if (!ServerConfiguration.contains(_("modules")))
        ServerConfiguration[_("modules")] = json::object();
    bReadyToLaunch = true;
}

void MessageHandler(std::vector<uint8_t> encryptedData)
{
    GUARD;
    fuckIda;
    auto msg = DecryptMessage(encryptedData);

    if (!signingKey || !msg)
    {
        ZevaBootLog(!signingKey ? "ws_sig_null_key" : "ws_sig_null_msg");
        if (SoftKillWindow())
        {
            SoftKill_UnstickConnecting();
            return;
        }
        return;
    }

    uint8_t sig[32] = { 0 };

    hmac_sha256(signingKey, 16, msg, strlen(msg), sig, 32);

    if (encryptedData.size() < 32)
    {
        ZevaBootLog("ws_sig_short_packet");
        if (SoftKillWindow())
            SoftKill_UnstickConnecting();
        return;
    }

    auto sig_ = encryptedData.data() + (encryptedData.size() - 32);
    if (memcmp(sig, sig_, 32))
    {
        if (SoftKillWindow() || !IsStrictStormBuild())
        {
            ZevaBootLog(SoftKillWindow() ? "ws_sig_mismatch_soft" : "ws_sig_mismatch_nonstorm");
            if (!bReadyToLaunch)
            {
                SoftKill_UnstickConnecting();
            }
            else if (_socket && _socket->getReadyState() == easywsclient::WebSocket::OPEN)
            {
                _socket->close();
                ZevaBootLog("ws_sig_mismatch_reconnect");
            }
            return;
        }
        ZevaBootLog("ws_sig_mismatch_kill");
        *(uint64_t*)_AddressOfReturnAddress() = 0x0;
        _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
        return;
    }

    json data;

    try
    {
        data = json::parse(msg);
    }
    catch (const std::exception&)
    {
        return;
    }
    catch (...)
    {
        return;
    }

    delete[] msg;

    if (data.is_object())
    {
        if (data.contains(_("challenge")) && data[_("challenge")].is_string()) [[unlikely]]
        {
            const std::string challengeStr = data[_("challenge")].get<std::string>();
            const std::string challengeRes = handleChallenge(challengeStr);

            json j = json::object();
            j[_("type")] = _("challenge");
            j[_("res")] = challengeRes;
            j[_("version")] = Config.Version;

            Send(j);
            return;
        }
        else if (data.contains(_("type")))
        {
            const auto& typeVal = data[_("type")];

            if (typeVal.is_string())
            {
                const std::string type = typeVal.get<std::string>();

                if (type == _("challengeSuccess"))
                {
                    json j = json::object();
                    j[_("type")] = _("client_info");

                    json info = json::object();

                    j[_("info")] = info;

                    Send(j);
                }
                else if (type == _("challengeFailed"))
                {
                    if (SoftKillWindow() || !IsStrictStormBuild())
                    {
                        ZevaBootLog("ws_challenge_failed_nonfatal");
                        return;
                    }
                    ZevaBootLog("ws_challenge_failed_kill");
                    *(uint64_t*)_AddressOfReturnAddress() = 0x0;
                    _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
                    return;
                }
                else if (type == _("client_info"))
                {
                    if (data.contains(_("info")) && data[_("info")].is_object())
                    {
                        const auto& info = data[_("info")];

                        double ver = 0.0;
                        if (info.contains(_("version")) && info[_("version")].is_number())
                            ver = info[_("version")].get<double>();

                        if (ver < Config.Version - 0.1f || ver > Config.Version)
                        {
                            if (bReadyToLaunch)
                                Freeze();

                            _li(MessageBoxA)(
                                nullptr, _("This Aegis Anticheat build is outdated and cannot join the server.\n\nUpdate Zeva / Aegis from your launcher, then try again."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);

                            if (bReadyToLaunch)
                                Unfreeze();

                            if (SoftKillWindow())
                            {
                                ZevaBootLog("ws_version_mismatch_soft");
                                return;
                            }
                            *(uint64_t*)_AddressOfReturnAddress() = 0x0;
                            return;
                        }

                        json j = json::object();
                        j[_("type")] = _("configuration");

                        Send(j);
                    }
                    else
                    {
                        if (SoftKillWindow() || !IsStrictStormBuild())
                        {
                            ZevaBootLog("ws_config_info_fail_nonfatal");
                            return;
                        }
                        *(uint64_t*)_AddressOfReturnAddress() = 0x0;
                        return;
                    }
                }
                else if (type == _("configuration"))
                {
                    if (data.contains(_("payload")) && data[_("payload")].is_object())
                    {
                        ZevaBootLog("ws_configuration");
                        handleConfiguration(data[_("payload")]);
                        ServerConfiguration = data[_("payload")];

                        json j = json::object();
                        j[_("type")] = _("hwid");
                        ZevaBootLog("ws_hwid_begin");
                        auto hwids = GetHWIDs();
                        if (hwids.empty())
                        {
                            hwids.push_back(std::string("Zeva_fallback:") + BuildRandomAgentId());
                            ZevaBootLog("ws_hwid_fallback");
                        }
                        else
                            ZevaBootLog("ws_hwid_ok");
                        j[_("hwids")] = std::move(hwids);
                        Send(j);
                        ZevaBootLog("ws_hwid_sent");
                    }
                }
                else if (type == _("ban"))
                {
                    std::string reason = "policy violation";
                    if (data.contains(_("reason")) && data[_("reason")].is_string())
                        reason = data[_("reason")].get<std::string>();
                    else if (data.contains(_("error")) && data[_("error")].is_string())
                        reason = data[_("error")].get<std::string>();
                    ShowClientBanned(reason);
                }
                else if (type == _("unban"))
                {
                }
                else if (type == _("ready"))
                    bReadyToLaunch = true;
                else if (type == _("command"))
                {
                    if (data.contains(_("payload")) && data[_("payload")].is_object())
                    {
						std::thread([data]()
                        {
                           handleCommand(data[_("payload")]);
					    }).detach();
                    }
                }
            }

            return;
        }
        else if (data.contains(_("ping"))) [[likely]]
        {
            json j = json::object();
            j[_("type")] = _("pong");
            Send(j);
            return;
        }
    }
}

void SocketThread(void*, uint8_t* ThrLdr)
{
    fuckIda;

    auto ntdll = GetModuleHandleA(_("C:\\Windows\\System32\\ntdll.dll"));
    auto kernel32 = GetModuleHandleA(_("C:\\Windows\\System32\\kernel32.dll"));
    auto kernelbase = GetModuleHandleA(_("C:\\Windows\\System32\\kernelbase.dll"));
    auto user32 = GetModuleHandleA(_("C:\\Windows\\System32\\user32.dll"));
    auto win32u = GetModuleHandleA(_("C:\\Windows\\System32\\win32u.dll"));

    auto dosHeader = (IMAGE_DOS_HEADER*)ntdll;
    auto peHeader = (IMAGE_NT_HEADERS*)(__int64(ntdll) + dosHeader->e_lfanew);
    auto ntdllSize = peHeader->OptionalHeader.SizeOfImage;

    dosHeader = (IMAGE_DOS_HEADER*)kernel32;
    peHeader = (IMAGE_NT_HEADERS*)(__int64(kernel32) + dosHeader->e_lfanew);
    auto kernel32Size = peHeader->OptionalHeader.SizeOfImage;

    dosHeader = (IMAGE_DOS_HEADER*)kernelbase;
    peHeader = (IMAGE_NT_HEADERS*)(__int64(kernelbase) + dosHeader->e_lfanew);
    auto kernelbaseSize = peHeader->OptionalHeader.SizeOfImage;

    dosHeader = (IMAGE_DOS_HEADER*)user32;
    peHeader = (IMAGE_NT_HEADERS*)(__int64(user32) + dosHeader->e_lfanew);
    auto user32Size = peHeader->OptionalHeader.SizeOfImage;

    dosHeader = (IMAGE_DOS_HEADER*)win32u;
    peHeader = (IMAGE_NT_HEADERS*)(__int64(win32u) + dosHeader->e_lfanew);
    auto win32uSize = peHeader->OptionalHeader.SizeOfImage;

    auto _NtResumeThread = (NTSTATUS (*)(HANDLE, PULONG))LI_FN_NO_DEF(NtResumeThread).cached();

    while (_socket->getReadyState() != easywsclient::WebSocket::CLOSED)
    {
        if (!bDeath && !SoftKillConnectingOnly())
        {
            for (auto& Thr : AntiCheatThreads)
            {
                auto Obj = _li(WaitForSingleObject)(Thr, 0);
                ULONG SuspendCount = 0;

                _NtResumeThread(Thr, &SuspendCount);
                while (SuspendCount > 1)
                    _NtResumeThread(Thr, &SuspendCount);

                if (SuspendCount >= 1 || Obj == WAIT_OBJECT_0)
                {
                    uintptr_t startAddr = 0;
                    ULONG outLen;
                    _li(NtQueryInformationThread)(Thr, (THREADINFOCLASS)9, &startAddr, sizeof(uintptr_t), &outLen);

                    char s[1024];
                    sprintf_s(
                        s,
                        SuspendCount >= 1 ? _("ac_thread_suspended Zeva.exe+%llx") : _("ac_thread_killed Zeva.exe+%llx"),
                        startAddr - __int64(__ThisBase));
                    json DetectionInfo;

                    DetectionInfo[_("type")] = _("detection");
                    DetectionInfo[_("code")] = ThreadChecksHooked;
                    DetectionInfo[_("ban")] = true;
                    DetectionInfo[_("reason")] = _("anticheat_bypass");
                    DetectionInfo[_("info")] = s;
                    SendDetectionReport(DetectionInfo, false);

                    ZevaBootLog(SuspendCount >= 1 ? "ws_thread_suspended_ban" : "ws_thread_despawned_ban");
                    return;
                }
            }

            if (IsStrictStormBuild())
            {
                for (auto& Thr : VerifyCtxThreads)
                {
                    CONTEXT Ctx;
                    Ctx.ContextFlags = CONTEXT_CONTROL;
                    GetThreadContext(Thr, &Ctx);

                    if ((Ctx.Rip < uint64_t(__ThisBase) || Ctx.Rip >= uint64_t(__ThisBase) + __ThisSize) &&
                        (Ctx.Rip < uint64_t(ntdll) || Ctx.Rip >= uint64_t(ntdll) + ntdllSize) &&
                        (Ctx.Rip < uint64_t(kernel32) || Ctx.Rip >= uint64_t(kernel32) + kernel32Size) &&
                        (Ctx.Rip < uint64_t(kernelbase) || Ctx.Rip >= uint64_t(kernelbase) + kernelbaseSize) &&
                        (Ctx.Rip < uint64_t(user32) || Ctx.Rip >= uint64_t(user32) + user32Size) &&
                        (Ctx.Rip < uint64_t(win32u) || Ctx.Rip >= uint64_t(win32u) + win32uSize) &&
                        (Ctx.Rip < uint64_t(gameBase) || Ctx.Rip >= uint64_t(gameBase) + gameSize))
                    {
                        auto PEB = (li::detail::win::PEB_T*)__readgsqword(0x60);
                        auto Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;
                        auto Head = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)PEB->Ldr->InLoadOrderModuleList.Flink;

                        wchar_t* Name = nullptr;
                        uint64_t Base = 0;
                        do
                        {
                            if ((const char*)Ctx.Rip >= Entry->DllBase && (const char*)Ctx.Rip <= Entry->DllBase + Entry->SizeOfImage) [[unlikely]]
                            {
                                Name = Entry->FullDllName.Buffer;
                                Base = uint64_t(Entry->DllBase);
                                break;
                            }
                        }
                        while ((Entry = (li::detail::win::LDR_DATA_TABLE_ENTRY_T*)Entry->InLoadOrderLinks.Flink) && Entry != Head);

                        uintptr_t startAddr = 0;
                        ULONG outLen;
                        _li(NtQueryInformationThread)(Thr, (THREADINFOCLASS)9, &startAddr, sizeof(uintptr_t), &outLen);

                        char s[1024];
                        sprintf_s(s, _("Thread start address: Zeva.exe+%llx\nThread RIP: %ls+%llx"), startAddr - __int64(__ThisBase), (Name ? Name : _(L"<unknown>")), uint64_t(Ctx.Rip) - Base);
                        json DetectionInfo;

                        DetectionInfo[_("type")] = _("detection");
                        DetectionInfo[_("code")] = ThreadTamperedWith;
                        DetectionInfo[_("ban")] = true;
                        DetectionInfo[_("reason")] = _("anticheat_bypass");
                        DetectionInfo[_("info")] = s;
                        SendDetectionReport(DetectionInfo, false);

                        ZevaBootLog("ws_thread_tampered_ban");
                        return;
                    }
                }
            }
        }

        _socket->poll();
        _socket->dispatchBinary(MessageHandler);
        Sleep(100);
    }

    {
        char tag[128] {};
        sprintf_s(tag, "ws_closed ready=%d cl=%d engine=%d soft=%d",
            bReadyToLaunch ? 1 : 0,
            FortniteCL,
            bEngineReady ? 1 : 0,
            SoftKillWindow() ? 1 : 0);
        ZevaBootLog(tag);
    }

    if (!bReadyToLaunch)
    {
        if (SplashHWnd)
        {
            errorText = _(L"Could not reach the Aegis security server.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd, _("Aegis Anticheat could not connect to the security server.\n\nCheck that the Zeva backend is running and your network allows local connections, then try again."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        if (SoftKillWindow())
        {
            ZevaBootLog("ws_conn_failed_soft");
            bReadyToLaunch = true;
            return;
        }
        ZevaBootLog("ws_conn_failed_kill");
        _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
        *(uint64_t*)_AddressOfReturnAddress() = 0;
    }

    if (!IsStrictStormBuild())
    {
        ZevaBootLog("ws_reconnect_skip_nonstorm");
        bReadyToLaunch = true;
        return;
    }

    InitSocket(true);
}

int numRetries = 0;

static volatile LONG gSoftExitReconnectPending = 0;

static DWORD WINAPI SoftKill_ReconnectWorker(LPVOID)
{
    fuckIda;
    Sleep(750);

    if (_socket)
    {
        const auto st = _socket->getReadyState();
        if (st == easywsclient::WebSocket::OPEN)
        {
            ZevaBootLog("ws_still_open_soft");
            ZevaBootLog("ws_reconnect_done");
            InterlockedExchange(&gSoftExitReconnectPending, 0);
            return 0;
        }
        if (st != easywsclient::WebSocket::CLOSED)
        {
            _socket->close();
            ZevaBootLog("ws_close_for_reconnect_soft");
        }
        ZevaBootLog("ws_reconnect_handed_to_socket_thread");
        InterlockedExchange(&gSoftExitReconnectPending, 0);
        return 0;
    }

    numRetries = 0;
    ZevaBootLog("ws_reconnect_soft");
    const bool ok = InitSocket(true);
    ZevaBootLog(ok ? "ws_reconnect_done" : "ws_reconnect_fail");
    InterlockedExchange(&gSoftExitReconnectPending, 0);
    return 0;
}

void SoftKill_OnExitBlocked()
{
    SoftKill_ArmExitGuard(300);
    if (InterlockedCompareExchange(&gSoftExitReconnectPending, 1, 0) != 0)
    {
        ZevaBootLog("ws_reconnect_already_pending");
        return;
    }

    ZevaBootLog("exit_blocked_ac_kick");
    SpawnThread((void*)SoftKill_ReconnectWorker);
}

bool InitSocket(bool bReconnection)
{
    GUARD_RET(false);
    fuckIda;

    std::string cmd = GetCommandLineA();
    auto pos = cmd.find("-t=");
    if (pos != std::string::npos)
        ZevaToken = cmd.substr(pos + 3);
    else
    {
        if (SplashHWnd)
        {
            errorText = _(L"Missing launcher login token.");
            InvalidateRect(SplashHWnd, NULL, FALSE);
        }
        _li(MessageBoxA)(SplashHWnd,
            _("Aegis Anticheat did not receive a login token from the launcher.\n\n"
              "Log out of Zeva, log back in, then press Play again. Do not start Zeva.exe manually."),
            _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
        return false;
    }
    if (ZevaToken[0] == '"')
        ZevaToken = ZevaToken.substr(1, ZevaToken.find('"', 1) - 1);
    else
        ZevaToken = ZevaToken.substr(0, ZevaToken.find(' '));

    std::string SocketURL = _("ws://127.0.0.1:3551/v1/api/anticheat/?t=");
    SocketURL += ZevaToken;
    _socket = easywsclient::WebSocket::from_url(SocketURL);

    if (!_socket && !bReconnection)
    {
        const int bootstrapResult = RegisterHwidsViaHttpApi();
        if (bootstrapResult == 0)
        {
            ShowClientBanned(gLastBanReason[0] ? gLastBanReason : "policy violation");
            return false;
        }

        ServerConfiguration = json::object();
        ServerConfiguration[_("fortnite")] = json::object();
        ServerConfiguration[_("modules")] = json::object();
        bReadyToLaunch = true;
        return true;
    }
    else if (!_socket && bReconnection)
    {
        if (++numRetries <= 3)
        {
            Sleep(5000);
            InitSocket(true);
        }
        else
        {
            if (SoftKillWindow() || !IsStrictStormBuild())
            {
                ZevaBootLog(SoftKillWindow() ? "ws_reconnect_soft" : "ws_reconnect_nonstorm");
                bReadyToLaunch = true;
                return true;
            }
            Freeze();
            _li(MessageBoxA)(0, _("Aegis Anticheat lost its connection to the security server mid-session.\n\nCheck your network / backend, then relaunch from the Zeva launcher."), _("Aegis Anticheat"), MB_ICONERROR | MB_OK | MB_TOPMOST);
            Unfreeze();
            ZevaBootLog("ws_reconnect_kill");
            _li(TerminateProcess)(_li(GetCurrentProcess)(), 0);
            *(uint64_t*)_AddressOfReturnAddress() = 0;
            return false;
        }
    }
    numRetries = 0;

    InitHMAC();

    SpawnThread(LPTHREAD_START_ROUTINE(SocketThread));

    return true;
}
