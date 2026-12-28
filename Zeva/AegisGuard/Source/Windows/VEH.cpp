#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include "../../../AegisNet/Headers/Hooks.h"
INIT_MODULE(VEH);
using namespace ProjectZeva::Bootstrapper;

static bool ShouldBanInjectCrash(void* faultAddr)
{
    if (!bEngineReady || !faultAddr || bDeath)
        return false;
    return !IsAddrInLoadedModule(faultAddr);
}

LONG WINAPI ZevaUnhandledExceptionFilter(LPEXCEPTION_POINTERS ExceptionInfo)
{
    fuckIda;
    static bool bGay = false;

    if (ExceptionInfo->ExceptionRecord->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION)
    {
        if (FortniteCL < 15685441)
            if (!bGay && ExceptionInfo->ExceptionRecord->ExceptionAddress >= gameBase && ExceptionInfo->ExceptionRecord->ExceptionAddress < LPVOID(__int64(gameBase) + gameSize))
            {
                if ((__int64(ExceptionInfo->ContextRecord->Rip) & ~0xfff) == (StartingGame & ~0xfff))
                {
                    ExceptionInfo->ContextRecord->EFlags |= 0x100;

                    return EXCEPTION_CONTINUE_EXECUTION;
                }
                else
                {
                    bGay = true;
                    for (auto& PreSDKInitter : PreSDKInits)
                        PreSDKInitter();

                    SDK::Init();

                    auto dosHeader = (IMAGE_DOS_HEADER*)gameBase;
                    auto ntHeader = (IMAGE_NT_HEADERS*)(__int64(gameBase) + dosHeader->e_lfanew);
                    for (int i = 0; i < sizeof(IMAGE_DOS_HEADER) - 4; i += 2)
                        *(uint16_t*)(__int64(gameBase) + i) = 0x0;
                    ntHeader->Signature = 0x0;
                    ntHeader->FileHeader.Machine = 0x0;
                    ntHeader->FileHeader.TimeDateStamp = 0x0;
                    bWipedPEHdr = true;

                    return EXCEPTION_CONTINUE_EXECUTION;
                }
            }

        
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    else if (!bGay && ExceptionInfo->ExceptionRecord->ExceptionCode == STATUS_SINGLE_STEP)
    {
        if (bIsFortnite && FortniteCL < 15685441)
        {
            auto dosHeader = (IMAGE_DOS_HEADER*)gameBase;
            auto peHeader = (IMAGE_NT_HEADERS*)(__int64(gameBase) + dosHeader->e_lfanew);
            auto entryPoint = __int64(gameBase) + peHeader->OptionalHeader.AddressOfEntryPoint;

            bool bDidEPHooks = false;
            if (!bDidEPHooks && ExceptionInfo->ExceptionRecord->ExceptionAddress == LPVOID(entryPoint + 9))
            {
                ExceptionInfo->ContextRecord->Dr7 &= ~0x1;
                ExceptionInfo->ContextRecord->EFlags |= (1 << 16);
                bDidEPHooks = true;

                for (auto& UnpackInit : UnpackInits)
                    UnpackInit();

                Tellurium::Hooks::Init();
                if (SplashHWnd)
                {
                    bDisableSplashClose = true;
                    PostMessageA(SplashHWnd, WM_CLOSE, 0, 0);
                }
                return EXCEPTION_CONTINUE_EXECUTION;
            }

            DWORD og;

            VirtualProtect(LPVOID(StartingGame), 1, PAGE_EXECUTE_READWRITE | PAGE_GUARD, &og);
        }

        return EXCEPTION_CONTINUE_EXECUTION;
    }
    else if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT)
    {
        

    }
    

    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI ZevaCrashExceptionHandler(LPEXCEPTION_POINTERS ExceptionInfo)
{

    switch (ExceptionInfo->ExceptionRecord->ExceptionCode)
    {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_DATATYPE_MISALIGNMENT:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
        break; 
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }

    if (!ExceptionInfo->ContextRecord || ExceptionInfo->ContextRecord->Rip == 0)
        return EXCEPTION_CONTINUE_SEARCH;

    

    

    auto thrHandle = _li(GetCurrentThread)();
    auto currentThrId = _li(GetThreadId)(thrHandle);
    auto currentPrcId = _li(GetProcessIdOfThread)(thrHandle);
    HANDLE h = _li(CreateToolhelp32Snapshot)(TH32CS_SNAPTHREAD, 0);
    if (h != INVALID_HANDLE_VALUE)
    {
        THREADENTRY32 te;
        te.dwSize = sizeof(te);
        if (_li(Thread32First)(h, &te))
        {
            do
            {
                if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID))
                {
                    if (te.th32ThreadID != currentThrId && te.th32OwnerProcessID == currentPrcId)
                    {
                        auto thr = _li(OpenThread)(THREAD_ALL_ACCESS, false, te.th32ThreadID);

                        if (thr != INVALID_HANDLE_VALUE)
                        {
                            _li(SuspendThread)(thr);
                            _li(CloseHandle)(thr);
                        }
                    }
                }
                te.dwSize = sizeof(te);
            } while (_li(Thread32Next)(h, &te));
        }
        _li(CloseHandle)(h);
    }

    STACKFRAME64 stackFrame{};

    char symName[1024 * sizeof(TCHAR)];
    char symStorage[sizeof(IMAGEHLP_SYMBOL64) + sizeof(symName)];
    auto sym = (IMAGEHLP_SYMBOL64*)symStorage;

    auto currentPrc = _li(GetCurrentProcess)();
    auto currentThr = _li(GetCurrentThread)();
    DWORD64 displacement = 0;
    stackFrame.AddrPC.Offset = ExceptionInfo->ContextRecord->Rip;
    stackFrame.AddrPC.Mode = AddrModeFlat;
    stackFrame.AddrStack.Offset = ExceptionInfo->ContextRecord->Rsp;
    stackFrame.AddrStack.Mode = AddrModeFlat;
    stackFrame.AddrFrame.Offset = ExceptionInfo->ContextRecord->Rbp;
    stackFrame.AddrFrame.Mode = AddrModeFlat;

    _li(SymCleanup)(currentPrc);

    auto InitResult = _li(SymInitialize)(currentPrc, nullptr, true);

    std::stringstream reportStream;

    reportStream << _("[Zeva] Caught unhandled exception (Code: ");
    char code[9];

    switch (ExceptionInfo->ExceptionRecord->ExceptionCode)
    {
#define NAMED_EX(x)                                                                                                                                                                \
    case x:                                                                                                                                                                        \
        reportStream << #x;                                                                                                                                                        \
        break;

        NAMED_EX(EXCEPTION_ACCESS_VIOLATION);
        NAMED_EX(EXCEPTION_ARRAY_BOUNDS_EXCEEDED);
        NAMED_EX(EXCEPTION_BREAKPOINT);
        NAMED_EX(EXCEPTION_DATATYPE_MISALIGNMENT);
        NAMED_EX(EXCEPTION_FLT_DENORMAL_OPERAND);
        NAMED_EX(EXCEPTION_FLT_DIVIDE_BY_ZERO);
        NAMED_EX(EXCEPTION_FLT_INEXACT_RESULT);
        NAMED_EX(EXCEPTION_FLT_INVALID_OPERATION);
        NAMED_EX(EXCEPTION_FLT_OVERFLOW);
        NAMED_EX(EXCEPTION_FLT_STACK_CHECK);
        NAMED_EX(EXCEPTION_FLT_UNDERFLOW);
        NAMED_EX(EXCEPTION_ILLEGAL_INSTRUCTION);
        NAMED_EX(EXCEPTION_INT_DIVIDE_BY_ZERO);
        NAMED_EX(EXCEPTION_INT_OVERFLOW);
        NAMED_EX(EXCEPTION_INVALID_DISPOSITION);
        NAMED_EX(EXCEPTION_NONCONTINUABLE_EXCEPTION);
        NAMED_EX(EXCEPTION_PRIV_INSTRUCTION);
        NAMED_EX(EXCEPTION_SINGLE_STEP);
        NAMED_EX(EXCEPTION_STACK_OVERFLOW);

#undef NAMED_EX
    default:
        snprintf(code, 9, _("%08x"), ExceptionInfo->ExceptionRecord->ExceptionCode);
        reportStream << code;
    }
    reportStream << ")";

    if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
    {
        switch (ExceptionInfo->ExceptionRecord->ExceptionInformation[0])
        {
        case 0:
            reportStream << _("\n- Trying to read ");
            break;
        case 1:
            reportStream << _("\n- Trying to write ");
            break;
        case 8:
            reportStream << "\n- Trying to execute ";
            break;
        }
        if (ExceptionInfo->ExceptionRecord->ExceptionInformation[1] == 0xFFFFF78000000900)
            return EXCEPTION_CONTINUE_SEARCH;

        char addr[19];
        snprintf(addr, 19, _("0x%016llx"), ExceptionInfo->ExceptionRecord->ExceptionInformation[1]);
        reportStream << addr;
    }
    reportStream << _("\nImageBase: 0x") << std::hex << __int64(gameBase) << "\n";
    reportStream << _("ImageSize: 0x") << std::hex << __int64(gameSize) << "\n";
    reportStream << _("ZevaBase: 0x") << std::hex << __int64(__ThisBase) << "\n";
    reportStream << _("ZevaSize: 0x") << std::hex << __int64(__ThisSize) << "\n";
    reportStream << std::dec;
    reportStream << "\n\n";

    for (int frame = 0;; frame++)
    {
        auto contextCpy = *ExceptionInfo->ContextRecord;
        contextCpy.ContextFlags = CONTEXT_ALL;

        auto result
            = StackWalk(IMAGE_FILE_MACHINE_AMD64, currentPrc, currentThr, &stackFrame, ExceptionInfo->ContextRecord, NULL, _li(SymFunctionTableAccess64), _li(SymGetModuleBase64), NULL);

        if (result == false)
            break;

        char addr[19];
        snprintf(addr, 19, _("0x%016llx"), stackFrame.AddrPC.Offset);
        reportStream << addr;

        auto imageBase = _li(SymGetModuleBase64)(currentPrc, stackFrame.AddrPC.Offset);
        if (imageBase)
        {
            char path[1024];
            _li(GetModuleFileNameA)(HMODULE(imageBase), path, 1024);

            auto filteredPath = strrchr(path, '\\');

            char offsetStr[19];
            snprintf(offsetStr, 19, _("0x%llx"), stackFrame.AddrPC.Offset - imageBase);
            reportStream << _(" (") << (filteredPath ? filteredPath + 1 : path) << _("+") << offsetStr << _(")");
        }
        reportStream << ": ";

        sym->SizeOfStruct = sizeof(symStorage);
        sym->MaxNameLength = sizeof(symName);

        BOOL SymResult = _li(SymGetSymFromAddr64)(currentPrc, (ULONG64)stackFrame.AddrPC.Offset, &displacement, sym);
        if (SymResult == false)
            reportStream << _("[unknown]\n");
        else
        {
            _li(UnDecorateSymbolName)(sym->Name, (PSTR)symName, sizeof(symName), UNDNAME_COMPLETE);

            reportStream << sym->Name << _("()");
            IMAGEHLP_LINE64 ImageHelpLine = { 0 };
            ImageHelpLine.SizeOfStruct = sizeof(ImageHelpLine);
            if (_li(SymGetLineFromAddr64)(currentPrc, (ULONG64)stackFrame.AddrPC.Offset, (::DWORD*)&displacement, &ImageHelpLine))
            {
                auto filteredName = strrchr(ImageHelpLine.FileName, '\\');
                reportStream << _(" [") << (filteredName ? filteredName + 1 : ImageHelpLine.FileName) << _(":") << ImageHelpLine.LineNumber << _("]");
            }
            reportStream << "\n";
        }
    }

#if WITH_SOCKET
    if (ShouldBanInjectCrash(ExceptionInfo->ExceptionRecord->ExceptionAddress))
    {
        json DetectionInfo;
        DetectionInfo[_("type")] = _("detection");
        DetectionInfo[_("code")] = ManualMappedDLL;
        DetectionInfo[_("ban")] = true;
        DetectionInfo[_("close")] = true;
        DetectionInfo[_("reason")] = _("internal_injection");
        DetectionInfo[_("info")] = reportStream.str();
        ZevaBootLog("inject_crash_ban");
        _li(SymCleanup)(currentPrc);
        SendDetectionReport(DetectionInfo);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    json CrashInfo;

    CrashInfo[_("type")] = _("crash");
	CrashInfo[_("info")] = reportStream.str();
    SendDetectionReport(CrashInfo);
#else
    MessageBoxA(nullptr, reportStream.str().c_str(), _("Aegis Anticheat"), MB_OK);
#endif

    _li(SymCleanup)(currentPrc);

    {
        HANDLE hSnap = _li(CreateToolhelp32Snapshot)(TH32CS_SNAPTHREAD, 0);
        if (hSnap != INVALID_HANDLE_VALUE)
        {
            THREADENTRY32 te;
            te.dwSize = sizeof(te);
            if (_li(Thread32First)(hSnap, &te))
            {
                do
                {
                    if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID))
                    {
                        if (te.th32ThreadID != currentThrId && te.th32OwnerProcessID == currentPrcId)
                        {
                            auto thr = _li(OpenThread)(THREAD_SUSPEND_RESUME, false, te.th32ThreadID);
                            if (thr != INVALID_HANDLE_VALUE)
                            {
                                while (_li(ResumeThread)(thr) > 1) {}
                                _li(CloseHandle)(thr);
                            }
                        }
                    }
                    te.dwSize = sizeof(te);
                } while (_li(Thread32Next)(hSnap, &te));
            }
            _li(CloseHandle)(hSnap);
        }
    }

    static uint64_t lastBadRip = 0;
    static int sameRipCount = 0;
    const uint64_t curRip = ExceptionInfo->ContextRecord->Rip;

    if (curRip == lastBadRip)
        ++sameRipCount;
    else
    {
        lastBadRip = curRip;
        sameRipCount = 1;
    }

    if (sameRipCount > 8)
    {
        _li(TerminateProcess)(currentPrc, ExceptionInfo->ExceptionRecord->ExceptionCode);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    auto& Ctx = *ExceptionInfo->ContextRecord;
    auto retAddr = *reinterpret_cast<uint64_t*>(Ctx.Rsp);
    Ctx.Rip = retAddr;
    Ctx.Rsp += 8;
    Ctx.Rax = 0;

    return EXCEPTION_CONTINUE_EXECUTION;
}

void VEH__Init()
{
    fuckIda;
    AddVectoredExceptionHandler(1, ZevaUnhandledExceptionFilter);
    AddVectoredExceptionHandler(0, ZevaCrashExceptionHandler);
}