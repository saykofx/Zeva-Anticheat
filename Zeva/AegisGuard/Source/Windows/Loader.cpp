#include "pch.h"
#include "../../Headers/Shared.h"

int w_ends_with(const wchar_t* str, const wchar_t* suffix)
{
    size_t str_len = wcslen(str);
    size_t suffix_len = wcslen(suffix);

    return str_len >= suffix_len && !wcsncmp(str + str_len - suffix_len, suffix, suffix_len);
}

auto _LdrTlsIdx = _li(TlsAlloc)();
NTSTATUS(__stdcall* LdrLoadDllOG)(PWCHAR SearchPath_, PULONG LoadFlags, PUNICODE_STRING Name, PVOID* BaseAddress);
NTSTATUS __stdcall LdrLoadDllHook(PWCHAR SearchPath_, PULONG LoadFlags, PUNICODE_STRING Name, PVOID* BaseAddress)
{
    fuckIda;
    if (!Name || !Name->Buffer)
        return LdrLoadDllOG(SearchPath_, LoadFlags, Name, BaseAddress);

    if (_li(TlsGetValue)(_LdrTlsIdx))
        return LdrLoadDllOG(SearchPath_, LoadFlags, Name, BaseAddress);

    if (auto Handle = _li(GetModuleHandleW)(Name->Buffer))
        return LdrLoadDllOG(SearchPath_, LoadFlags, Name, BaseAddress);

    wchar_t fileName[2048] = { 0 };
    ULONG LongFlags = LoadFlags ? *LoadFlags : 0;
    ULONG NewFlags = LongFlags | 2;
    HMODULE lib = nullptr;

    auto _ret = LdrLoadDllOG(SearchPath_, &NewFlags, Name, (PVOID*)&lib);
        
    if (!lib) [[unlikely]]
    {
        *BaseAddress = nullptr;
        return _ret;
    }
    
    _li(GetModuleFileNameW)(lib, fileName, 2048);
    _li(FreeLibrary)(lib);

    if (fileName[0] == 0)
    {
        std::wstring s = _(L"Aegis Anticheat hit an internal loader fault.\n\nCopy this info and open a Zeva support ticket:\n\nInfo: ");
        s += Name->Buffer;
        _li(MessageBoxW)(nullptr, s.c_str(), _(L"Aegis Anticheat"), MB_OK | MB_ICONERROR | MB_TOPMOST);
    }

    wchar_t lowered[2048];
    wcscpy_s(lowered, 2048, fileName);
    _wcslwr_s(lowered, 2048);

#ifndef _DEBUG
#endif
    

    bool verified = true;
    if (wcscmp(fileName, _(L"C:\\Windows\\system32\\win64help.dll")) == 0) [[unlikely]]
        verified = false;

    if (verified)
    {
        _li(TlsSetValue)(_LdrTlsIdx, LPVOID(true));
        verified = VerifyEmbeddedSignature(fileName);
        _li(TlsSetValue)(_LdrTlsIdx, LPVOID(false));

        if (!verified) [[unlikely]]
        {
            if (!bIsFortnite || (!w_ends_with(Name->Buffer, _(L"GFSDK_Aftermath_Lib.x64.dll")) && !w_ends_with(Name->Buffer, _(L"libogg_64.dll"))))
            {
                char fileName8[2048];
                for (int i = 0; (i == 0 || fileName[i - 1]) && i < 2048; i++)
                    fileName8[i] = (char)fileName[i];

                json DetectionInfo;

                DetectionInfo[_("type")] = _("detection");
                DetectionInfo[_("code")] = UnsignedDLLLoaded;
                DetectionInfo[_("ban")] = false;
                DetectionInfo[_("info")] = std::string(_("File path: ")) + fileName8;

                SendDetectionReport(DetectionInfo);
            }

            *BaseAddress = nullptr;
        }
    }
    else
        *BaseAddress = nullptr;

    return verified ? LdrLoadDllOG(SearchPath_, LoadFlags, Name, BaseAddress) : STATUS_DLL_NOT_FOUND;
}

inline NTSTATUS(NTAPI* LdrLoadDll)(PWCHAR, ULONG, PUNICODE_STRING, PHANDLE);

void CheckForLoaderHooks(void*, uint8_t* ThrLdr)
{
    fuckIda;
}

void Loader__Init()
{
    fuckIda;
    wipeFunction(Loader__Init);
}
