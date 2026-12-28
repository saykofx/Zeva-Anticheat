#pragma once
#include "../../Vendor/lazy_api.h"
#include "../../Vendor/str_crypt.h"
#include "../../Vendor/helpers.h"
#include "../../pch.h"
#include <bitset>

namespace ProjectZeva
{
    namespace Bootstrapper
    {
        inline const char* exePath = nullptr;
        inline std::wstring GameFolder;
        inline LPVOID gameBase = nullptr;
        inline SIZE_T gameSize = 0;
        inline uint32_t gameTlsIndex = 0;
        inline bool bSetupGame = false;

        void ApplyGameLdrSpoof();
    }

    namespace Types
    {
        struct LIST_ENTRY_T
        {
            LIST_ENTRY_T* Flink;
            LIST_ENTRY_T* Blink;
        };

        struct UNICODE_STRING_T
        {
            unsigned short Length;
            unsigned short MaximumLength;
            wchar_t* Buffer;
        };

        struct PEB_LDR_DATA_T
        {
            unsigned long Length;
            unsigned long Initialized;
            const char* SsHandle;
            LIST_ENTRY_T InLoadOrderModuleList;
        };

        struct PEB_T
        {
            BOOLEAN InheritedAddressSpace;
            BOOLEAN ReadImageFileExecOptions;
            BOOLEAN BeingDebugged;
            BOOLEAN BitField;
            PVOID Mutant;
            PVOID ImageBaseAddress;
            PEB_LDR_DATA_T* Ldr;
            PRTL_USER_PROCESS_PARAMETERS ProcessParameters;
            PVOID SubSystemData;
            PVOID ProcessHeap;
            PVOID FastPebLock;
            PVOID AtlThunkSListPtr;
            PVOID IFEOKey;
            ULONG CrossProcessFlags;
            PVOID KernelCallbackTable;
            ULONG SystemReserved;
            ULONG AtlThunkSListPtr32;
            PVOID ApiSetMap;
            ULONG TlsExpansionCounter;
            PVOID TlsBitmap;
            ULONG TlsBitmapBits[2];
            PVOID ReadOnlySharedMemoryBase;
            PVOID HotpatchInformation;
            PVOID* TlsExpansionSlots;
        };

        struct LDR_DATA_TABLE_ENTRY_T
        {
            LIST_ENTRY_T InLoadOrderLinks;
            LIST_ENTRY_T InMemoryOrderLinks;
            LIST_ENTRY_T InInitializationOrderLinks;
            const char* DllBase;
            const char* EntryPoint;
            union
            {
                unsigned long SizeOfImage;
                const char* _dummy;
            };
            UNICODE_STRING_T FullDllName;
            UNICODE_STRING_T BaseDllName;
        };

        struct TEB_T
        {
            NT_TIB NtTib;
            PVOID EnvironmentPointer;
            CLIENT_ID ClientId;
            PVOID ActiveRpcHandle;
            VOID** ThreadLocalStoragePointer;
            PPEB ProcessEnvironmentBlock;
        };
    }
}