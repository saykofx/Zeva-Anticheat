#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <string>

#define __getCounter(_V) _V
#define _getCounter(_V) __getCounter(_V)
#define getCounter() _getCounter(__COUNTER__)
#define randomizeNum(n) (n ^ ((__DATE__[getCounter() % 10] * getCounter()) * (__TIME__[getCounter() % 7] * getCounter()) << (getCounter() % 3)))

// Append a timestamped line to %TEMP%\Zeva\<fileName>
inline void ZevaTempLog(const char* fileName, const char* line)
{
    if (!fileName || !fileName[0])
        return;

    wchar_t temp[MAX_PATH] {};
    if (!GetTempPathW(MAX_PATH, temp))
        return;

    std::wstring dir = temp;
    dir += L"Zeva";
    CreateDirectoryW(dir.c_str(), nullptr);

    wchar_t wFile[MAX_PATH] {};
    MultiByteToWideChar(CP_UTF8, 0, fileName, -1, wFile, MAX_PATH);
    std::wstring path = dir + L"\\" + wFile;

    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a") != 0 || !f)
        return;

    SYSTEMTIME st {};
    GetLocalTime(&st);
    fprintf(f, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
        st.wSecond, st.wMilliseconds, line ? line : "?");
    fflush(f);
    fclose(f);
}

// Breadcrumb log — %TEMP%\Zeva\boot.log
inline void ZevaBootLog(const char* stage)
{
    ZevaTempLog("boot.log", stage);
}

// Fatal diagnostic dump — %TEMP%\Zeva\fatal.log
inline void ZevaFatalLog(const char* line)
{
    ZevaTempLog("fatal.log", line);
}

// Exit forensics — %TEMP%\Zeva\exit.jsonl (one JSON object per line after timestamp)
inline void ZevaExitJsonLog(const char* jsonLine)
{
    ZevaTempLog("exit.jsonl", jsonLine ? jsonLine : "{}");
}

#define fuckIda                                                                                                                                                                    \
    if (__int64(_ReturnAddress()) == randomizeNum(0x39d38f4a) && *(uint64_t*)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x442ba3f9)) > randomizeNum(0x131466bb))           \
    {                                                                                                                                                                              \
        auto _var = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x5a81bc4b));                                                                                      \
        auto _var2 = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x69ca48cb));                                                                                     \
        auto _var3 = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x638a619d));                                                                                     \
        auto _var4 = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x4f72e5ca));                                                                                     \
        constexpr unsigned __int8 method2[] = { 0x69 };                                                                                                                            \
        ((void (*)())uintptr_t(method2))();                                                                                                                                        \
        auto _var5 = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x15da7681));                                                                                     \
        auto _var6 = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x5fc93a05));                                                                                     \
        auto _troll = *(void**)(__int64(_AddressOfReturnAddress()) + randomizeNum(0x3a19cb8a));                                                                                    \
        ((void (*)(void*, void*, void*, void*, void*, void*, void*))_troll)(_troll, _var, _var2, _var3, _var4, _var5, _var6);                                                      \
        ((void (*)())uintptr_t(0x0))();                                                                                                                                            \
    }