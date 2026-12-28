#include "pch.h"
#include "../../../Vendor/hmac.h"
#include "../../Headers/Shared.h"
#include <ncrypt.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <intrin.h>
#include <sddl.h>
#include <unordered_map>
#include <wincrypt.h>
#include <winioctl.h>
#include <windows.h>
#include <winternl.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")

typedef NTSTATUS(NTAPI* _NtFsControlFile)(HANDLE, HANDLE, PIO_APC_ROUTINE, PVOID, PIO_STATUS_BLOCK, ULONG, PVOID, ULONG, PVOID, ULONG);

__forceinline BOOL __stdcall __DeviceIoControl(
    HANDLE hDevice, DWORD dwIoControlCode, LPVOID lpInBuffer, DWORD nInBufferSize, LPVOID lpOutBuffer, DWORD nOutBufferSize, LPDWORD lpBytesReturned, LPOVERLAPPED lpOverlapped)
{
    _NtFsControlFile NtFsControlFile = (_NtFsControlFile)LI_FN_NO_DEF(NtFsControlFile).get();

    NTSTATUS status;
    IO_STATUS_BLOCK localIoStatus = { 0 };
    PIO_STATUS_BLOCK pIoStatus = lpOverlapped ? (PIO_STATUS_BLOCK)lpOverlapped : &localIoStatus;

    if (lpOverlapped)
    {
        lpOverlapped->Internal = STATUS_PENDING;
        PVOID apcContext = ((ULONG_PTR)lpOverlapped->hEvent & 1) ? NULL : lpOverlapped;

        if (HIWORD(dwIoControlCode) == 9)
            status = NtFsControlFile(hDevice, lpOverlapped->hEvent, NULL, apcContext, pIoStatus, dwIoControlCode, lpInBuffer, nInBufferSize, lpOutBuffer, nOutBufferSize);
        else
            status
                = _li(NtDeviceIoControlFile)(hDevice, lpOverlapped->hEvent, NULL, apcContext, pIoStatus, dwIoControlCode, lpInBuffer, nInBufferSize, lpOutBuffer, nOutBufferSize);

        if (status == STATUS_PENDING)
            return FALSE;
        if (NT_SUCCESS(status))
        {
            if (lpBytesReturned)
                *lpBytesReturned = (DWORD)pIoStatus->Information;
            return TRUE;
        }

        return FALSE;
    }

    if (HIWORD(dwIoControlCode) == 9)
        status = NtFsControlFile(hDevice, NULL, NULL, NULL, pIoStatus, dwIoControlCode, lpInBuffer, nInBufferSize, lpOutBuffer, nOutBufferSize);
    else
        status = _li(NtDeviceIoControlFile)(hDevice, NULL, NULL, NULL, pIoStatus, dwIoControlCode, lpInBuffer, nInBufferSize, lpOutBuffer, nOutBufferSize);

    if (status == STATUS_PENDING)
    {
        status = _li(NtWaitForSingleObject)(hDevice, FALSE, NULL);

        if (NT_SUCCESS(status))
            status = pIoStatus->Status;
    }

    if (NT_SUCCESS(status))
    {
        if (lpBytesReturned)
            *lpBytesReturned = (DWORD)pIoStatus->Information;
        return TRUE;
    }

    return FALSE;
}

__forceinline std::string GetDiskSerialNumber(const std::string drivePath)
{
    HANDLE deviceHandle = CreateFileA(drivePath.c_str(), 0, 0, NULL, OPEN_EXISTING, NULL, NULL);
    if (deviceHandle == INVALID_HANDLE_VALUE)
    {
        return "";
    }

    STORAGE_PROPERTY_QUERY storagePropertyQuery;
    memset(&storagePropertyQuery, 0, sizeof(STORAGE_PROPERTY_QUERY));
    storagePropertyQuery.PropertyId = StorageDeviceProperty;
    storagePropertyQuery.QueryType = PropertyStandardQuery;

    STORAGE_DESCRIPTOR_HEADER storageDescriptorHeader = { 0 };
    DWORD dwBytesReturned = 0;
    if (!__DeviceIoControl(deviceHandle, IOCTL_STORAGE_QUERY_PROPERTY, &storagePropertyQuery, sizeof(STORAGE_PROPERTY_QUERY), &storageDescriptorHeader,
            sizeof(STORAGE_DESCRIPTOR_HEADER), &dwBytesReturned, NULL))
    {
        CloseHandle(deviceHandle);
        return "";
    }

    if (!storageDescriptorHeader.Size)
        return "";

    const DWORD outBufferSize = storageDescriptorHeader.Size;
    auto outBuffer = new BYTE[outBufferSize];

    memset(outBuffer, 0, outBufferSize);

    if (!__DeviceIoControl(deviceHandle, IOCTL_STORAGE_QUERY_PROPERTY, &storagePropertyQuery, sizeof(STORAGE_PROPERTY_QUERY), outBuffer, outBufferSize, &dwBytesReturned, NULL))
    {
        CloseHandle(deviceHandle);
        return "";
    }

    CloseHandle(deviceHandle);

    std::string serial;

    const STORAGE_DEVICE_DESCRIPTOR* pDeviceDescriptor = (STORAGE_DEVICE_DESCRIPTOR*)outBuffer;
    if (pDeviceDescriptor->SerialNumberOffset && *(outBuffer + pDeviceDescriptor->SerialNumberOffset))
        serial = std::string(reinterpret_cast<char*>(outBuffer + pDeviceDescriptor->SerialNumberOffset));

    return serial;
}

typedef NTSTATUS(NTAPI* T_NtQueryInformationToken)(
    HANDLE TokenHandle, TOKEN_INFORMATION_CLASS TokenInformationClass, PVOID TokenInformation, ULONG TokenInformationLength, PULONG ReturnLength);

__forceinline BOOL __GetTokenInformation(HANDLE TokenHandle, TOKEN_INFORMATION_CLASS TokenInformationClass, LPVOID TokenInformation, DWORD TokenInformationLength, PDWORD ReturnLength)
{
    auto __NtQueryInformationToken = (T_NtQueryInformationToken)LI_FN_NO_DEF(NtQueryInformationToken).cached();
    NTSTATUS status = __NtQueryInformationToken(TokenHandle, TokenInformationClass, TokenInformation, (ULONG)TokenInformationLength, (PULONG)ReturnLength);

    return NT_SUCCESS(status);
}

__forceinline std::string GetSID()
{
    HANDLE hToken;
    PTOKEN_USER pTokenUser = NULL;
    DWORD dwLength = 0;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
        return "";

    __GetTokenInformation(hToken, TokenUser, NULL, dwLength, &dwLength);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        CloseHandle(hToken);
        return "";
    }

    pTokenUser = (PTOKEN_USER)malloc(dwLength);
    if (!pTokenUser)
    {
        CloseHandle(hToken);
        return "";
    }

    if (!__GetTokenInformation(hToken, TokenUser, pTokenUser, dwLength, &dwLength))
    {
        free(pTokenUser);
        CloseHandle(hToken);
        return "";
    }

    UNICODE_STRING sid;
    if (RtlConvertSidToUnicodeString(&sid, pTokenUser->User.Sid, true) < 0)
    {
        free(pTokenUser);
        CloseHandle(hToken);
        return "";
    }

    std::string sidStr = "";

    for (int i = 0; i < sid.Length; i++)
        sidStr.push_back((char)sid.Buffer[i]);

    free(pTokenUser);
    CloseHandle(hToken);
    RtlFreeUnicodeString(&sid);

    return sidStr;
}

__forceinline std::string HashHWID(std::string s)
{
    BYTE hashBytes[32];

    hmac_sha256(_ns("WfjSzC4zkr3clUsh5ikqviCya9N7fSyf"), 32, s.c_str(), s.size(), hashBytes, 32);

    std::stringstream ss2;

    ss2 << std::hex;

    for (int i = 0; i < 32; i++)
        ss2 << std::setw(2) << std::setfill('0') << (int)hashBytes[i];

    return ss2.str();
}

namespace
{
    constexpr int kTraceVersion = 1;
    constexpr const char* kTraceValueName = "ServiceGuid";
    constexpr const char* kTraceValueNameAlt = "InstallationId";
    constexpr const char* kTraceSignatureSecret = "ZevaTraceSecret::v1";

    struct RegistryTraceSlot
    {
        HKEY root;
        const char* subKey;
        const char* valueName;
        bool writeSlot;
    };

    struct FileTraceSlot
    {
        const char* envName;
        const char* relativePath;
        bool writeSlot;
    };

    struct TraceSnapshot
    {
        std::string payload;
        bool valid = false;
    };

    struct TraceState
    {
        std::string anchor;
        bool tampered = false;
        int validSources = 0;
        int invalidSources = 0;
    };

    const std::array<RegistryTraceSlot, 8> kRegistryTraceSlots = {
        RegistryTraceSlot { HKEY_CURRENT_USER, "Software\\EasyAegisGuard\\Service", kTraceValueName, true },
        RegistryTraceSlot { HKEY_CURRENT_USER, "Software\\EpicGames\\EOS\\Runtime", kTraceValueNameAlt, true },
        RegistryTraceSlot { HKEY_CURRENT_USER, "Software\\Chromium\\Crashpad", kTraceValueName, true },
        RegistryTraceSlot { HKEY_LOCAL_MACHINE, "SOFTWARE\\EasyAegisGuard\\Service", kTraceValueName, true },
        RegistryTraceSlot { HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\EasyAegisGuard\\Service", kTraceValueNameAlt, true },
        RegistryTraceSlot { HKEY_CURRENT_USER, "Software\\Zeva\\AegisGuard", "TraceState", false },
        RegistryTraceSlot { HKEY_CURRENT_USER, "Software\\Zeva\\Runtime", "TraceState", false },
        RegistryTraceSlot { HKEY_LOCAL_MACHINE, "SOFTWARE\\Zeva\\AegisGuard", "TraceState", false }
    };

    constexpr std::array<FileTraceSlot, 8> kFileTraceSlots = {
        FileTraceSlot { "LOCALAPPDATA", "EasyAegisGuard\\service\\cache.dat", true },
        FileTraceSlot { "LOCALAPPDATA", "EpicGames\\EOS\\Runtime\\install.id", true },
        FileTraceSlot { "APPDATA", "EasyAegisGuard\\Telemetry\\node.bin", true },
        FileTraceSlot { "PROGRAMDATA", "EasyAegisGuard\\Certificates\\service.cache", true },
        FileTraceSlot { "TEMP", "Crashpad\\reports\\pending.id", true },
        FileTraceSlot { "LOCALAPPDATA", "Zeva\\AegisGuard\\trace_state.dat", false },
        FileTraceSlot { "APPDATA", "Zeva\\Runtime\\trace_state.dat", false },
        FileTraceSlot { "PROGRAMDATA", "Zeva\\AegisGuard\\trace_state.dat", false }
    };

    std::string BytesToHex(const uint8_t* bytes, size_t len)
    {
        std::stringstream ss;
        ss << std::hex;
        for (size_t i = 0; i < len; ++i)
            ss << std::setw(2) << std::setfill('0') << static_cast<int>(bytes[i]);
        return ss.str();
    }

    std::string BuildTracePayload(const std::string& anchor, const std::string& sid, const std::string& smUuid)
    {
        const std::string signSource = std::to_string(kTraceVersion) + "|" + anchor + "|" + sid + "|" + smUuid;
        uint8_t mac[32] = {};
        hmac_sha256(kTraceSignatureSecret, strlen(kTraceSignatureSecret), signSource.data(), signSource.size(), mac, sizeof(mac));
        return std::to_string(kTraceVersion) + "|" + anchor + "|" + BytesToHex(mac, sizeof(mac));
    }

    std::string GenerateTraceAnchor(const std::string& sid, const std::string& smUuid)
    {
        LARGE_INTEGER perfCounter {};
        _li(QueryPerformanceCounter)(&perfCounter);

        std::stringstream seed;
        seed << sid << "|" << smUuid << "|" << _li(GetTickCount64)() << "|" << perfCounter.QuadPart << "|" << _li(GetCurrentProcessId)() << "|"
             << _li(GetCurrentThreadId)() << "|" << __rdtsc() << "|" << rand() << "|" << rand();

        uint8_t digest[32] = {};
        hmac_sha256(kTraceSignatureSecret, strlen(kTraceSignatureSecret), seed.str().data(), seed.str().size(), digest, sizeof(digest));
        return BytesToHex(digest, 24);
    }

    bool ParseTracePayload(const std::string& payload, int& version, std::string& anchor, std::string& signatureHex)
    {
        const size_t firstSep = payload.find('|');
        if (firstSep == std::string::npos)
            return false;

        const size_t secondSep = payload.find('|', firstSep + 1);
        if (secondSep == std::string::npos)
            return false;

        const std::string versionPart = payload.substr(0, firstSep);
        version = atoi(versionPart.c_str());
        anchor = payload.substr(firstSep + 1, secondSep - firstSep - 1);
        signatureHex = payload.substr(secondSep + 1);

        return version > 0 && !anchor.empty() && signatureHex.size() == 64;
    }

    bool ValidateTracePayload(const std::string& payload, const std::string& sid, const std::string& smUuid, std::string* anchorOut = nullptr)
    {
        int version = 0;
        std::string anchor;
        std::string signatureHex;
        if (!ParseTracePayload(payload, version, anchor, signatureHex))
            return false;

        if (version != kTraceVersion)
            return false;

        const std::string expected = BuildTracePayload(anchor, sid, smUuid);
        if (_stricmp(expected.c_str(), payload.c_str()) != 0)
            return false;

        if (anchorOut)
            *anchorOut = anchor;

        return true;
    }

    bool ReadRegistryTraceValue(const RegistryTraceSlot& slot, std::string& outValue)
    {
        HKEY hKey = {};
        if (_li(RegOpenKeyExA)(slot.root, slot.subKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
            return false;

        DWORD type = 0;
        char buffer[768] = {};
        DWORD outSize = sizeof(buffer) - 1;
        const LONG queryRes = _li(RegQueryValueExA)(hKey, slot.valueName, 0, &type, reinterpret_cast<LPBYTE>(buffer), &outSize);
        _li(RegCloseKey)(hKey);

        if (queryRes != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
            return false;

        buffer[std::clamp<DWORD>(outSize, 0, static_cast<DWORD>(sizeof(buffer) - 1))] = 0;
        outValue.assign(buffer);
        return !outValue.empty();
    }

    void WriteRegistryTraceValue(const RegistryTraceSlot& slot, const std::string& value)
    {
        if (!slot.writeSlot)
            return;

        HKEY hKey = {};
        if (_li(RegCreateKeyExA)(slot.root, slot.subKey, 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
            return;

        _li(RegSetValueExA)(hKey, slot.valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>(value.size() + 1));
        _li(RegCloseKey)(hKey);
    }

    std::filesystem::path GetEnvPath(const char* envName)
    {
        char* value = nullptr;
        size_t valueLen = 0;
        if (_dupenv_s(&value, &valueLen, envName) != 0 || !value || valueLen <= 1)
        {
            if (value)
                free(value);
            return {};
        }

        std::filesystem::path out(value);
        free(value);
        return out;
    }

    bool ReadTextTraceFile(const std::filesystem::path& path, std::string& outValue)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open())
            return false;

        std::stringstream buffer;
        buffer << input.rdbuf();
        outValue = buffer.str();

        outValue.erase(std::remove(outValue.begin(), outValue.end(), '\0'), outValue.end());
        while (!outValue.empty() && (outValue.back() == '\n' || outValue.back() == '\r' || outValue.back() == ' ' || outValue.back() == '\t'))
            outValue.pop_back();

        return !outValue.empty();
    }

    void WriteTextTraceFile(const std::filesystem::path& path, const std::string& value)
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);

        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output.is_open())
            return;

        output << value;
    }

    void CollectTraceSnapshots(const std::string& sid, const std::string& smUuid, std::vector<TraceSnapshot>& snapshots)
    {
        for (const auto& slot : kRegistryTraceSlots)
        {
            std::string payload;
            if (!ReadRegistryTraceValue(slot, payload))
                continue;

            snapshots.push_back({ payload, ValidateTracePayload(payload, sid, smUuid) });
        }

        for (const auto& slot : kFileTraceSlots)
        {
            const std::filesystem::path base = GetEnvPath(slot.envName);
            if (base.empty())
                continue;

            const std::filesystem::path fullPath = base / slot.relativePath;
            std::string payload;
            if (!ReadTextTraceFile(fullPath, payload))
                continue;

            snapshots.push_back({ payload, ValidateTracePayload(payload, sid, smUuid) });
        }
    }

    std::string SelectCanonicalPayload(const std::vector<TraceSnapshot>& snapshots, int& validSources, int& invalidSources, bool& divergentValidPayloads)
    {
        std::unordered_map<std::string, int> frequencies;
        validSources = 0;
        invalidSources = 0;

        for (const auto& snapshot : snapshots)
        {
            if (snapshot.valid)
            {
                ++validSources;
                frequencies[snapshot.payload]++;
            }
            else
            {
                ++invalidSources;
            }
        }

        divergentValidPayloads = frequencies.size() > 1;
        if (frequencies.empty())
            return {};

        const auto best = std::max_element(frequencies.begin(), frequencies.end(),
            [](const auto& lhs, const auto& rhs)
            {
                return lhs.second < rhs.second;
            });

        return best->first;
    }

    void PersistCanonicalPayload(const std::string& payload)
    {
        for (const auto& slot : kRegistryTraceSlots)
        {
            if (slot.writeSlot)
                WriteRegistryTraceValue(slot, payload);
        }

        for (const auto& slot : kFileTraceSlots)
        {
            if (!slot.writeSlot)
                continue;
            const std::filesystem::path base = GetEnvPath(slot.envName);
            if (base.empty())
                continue;

            WriteTextTraceFile(base / slot.relativePath, payload);
        }
    }

    TraceState EnsurePersistentTrace(const std::string& sid, const std::string& smUuid)
    {
        std::vector<TraceSnapshot> snapshots;
        CollectTraceSnapshots(sid, smUuid, snapshots);

        TraceState state {};
        bool divergentValidPayloads = false;
        std::string canonicalPayload = SelectCanonicalPayload(snapshots, state.validSources, state.invalidSources, divergentValidPayloads);

        if (canonicalPayload.empty())
        {
            const std::string anchor = GenerateTraceAnchor(sid, smUuid);
            canonicalPayload = BuildTracePayload(anchor, sid, smUuid);
        }

        PersistCanonicalPayload(canonicalPayload);

        int version = 0;
        std::string signatureHex;
        if (!ParseTracePayload(canonicalPayload, version, state.anchor, signatureHex))
            state.anchor = GenerateTraceAnchor(sid, smUuid);

        state.tampered = state.validSources > 0 && (divergentValidPayloads || state.invalidSources > 0);
        return state;
    }
}

struct RawSMBIOSData
{
    BYTE Used20CallingMethod;
    BYTE SMBIOSMajorVersion;
    BYTE SMBIOSMinorVersion;
    BYTE DmiRevision;
    DWORD Length;
    BYTE SMBIOSTableData[1];
};

enum class StructureType : BYTE
{
    SystemInformation = 0x01,
};

struct Header
{
    StructureType type;
    BYTE length;
    WORD handle;
};

struct SystemInformation : Header
{
    BYTE manufacturer;
    BYTE productName;
    BYTE version;
    BYTE serialNumber;
    BYTE uuid[16];
};

__forceinline UINT __GetSystemFirmwareTable(
    _In_ DWORD FirmwareTableProviderSignature, _In_ DWORD FirmwareTableID, _Out_writes_bytes_to_opt_(BufferSize, return) PVOID pFirmwareTableBuffer, _In_ DWORD BufferSize)
{
    auto Buffer = (DWORD*)malloc(BufferSize + 16);

    if (!Buffer)
        return 0;

    *Buffer = FirmwareTableProviderSignature;
    Buffer[2] = FirmwareTableID;
    Buffer[3] = BufferSize;
    Buffer[1] = 1;

    ULONG ReturnLength = 0;
    auto ReturnValue = _li(NtQuerySystemInformation)(SYSTEM_INFORMATION_CLASS(0x4C) , Buffer, BufferSize + 16, &ReturnLength);

    if (ReturnValue >= 0 && pFirmwareTableBuffer)
    {
        memcpy(pFirmwareTableBuffer, Buffer + 4, (unsigned int)Buffer[3]);
        ReturnValue = 0;
    }

    free(Buffer);

    return Buffer[3];
}

__forceinline std::string GetSmUUID()
{
    BYTE constexpr Terminator[] = { 0x00, 0x00 };

    const DWORD needed = __GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
    if (needed < sizeof(RawSMBIOSData))
        return {};

    std::vector<BYTE> buffer(needed);
    if (__GetSystemFirmwareTable('RSMB', 0, buffer.data(), static_cast<DWORD>(buffer.size())) < sizeof(RawSMBIOSData))
        return {};

    const auto rawData = reinterpret_cast<RawSMBIOSData const*>(buffer.data());
    if (!rawData || rawData->Length == 0 || rawData->Length > buffer.size())
        return {};

    for (auto it = rawData->SMBIOSTableData, itEnd = it + rawData->Length; it < itEnd;)
    {
        switch (auto const header = reinterpret_cast<Header const*>(it); header->type)
        {
        default:
            it = std::search(it + header->length, itEnd, std::begin(Terminator), std::end(Terminator)) + sizeof(Terminator);
            continue;
        case StructureType::SystemInformation:
            if (header->length >= sizeof(SystemInformation))
            {
                auto const uuid = static_cast<SystemInformation const*>(header)->uuid;
                uint8_t const correctUuid[16] = { uuid[0x0], uuid[0x1], uuid[0x2], uuid[0x3], uuid[0x4], uuid[0x5], uuid[0x6], uuid[0x7], uuid[0x8], uuid[0x9], uuid[0xa],
                    uuid[0xb], uuid[0xc], uuid[0xD], uuid[0xE], uuid[0xF] };

                if (auto const begin = std::begin(correctUuid), end = std::end(correctUuid);
                    !std::all_of(begin, end, std::bind_front(std::equal_to(), 0x00)) && !std::all_of(begin, end, std::bind_front(std::equal_to(), 0xFF)))
                {
                    std::stringstream ss2;

                    ss2 << std::hex;

                    for (int i = 0; i < 16; i++)
                        ss2 << std::setw(2) << std::setfill('0') << (int)correctUuid[i];

                    return ss2.str();
                }
            }

            break;
        }

        break;
    }

    return "";
}

__forceinline std::vector<BYTE> GetEK()
{
    NCRYPT_PROV_HANDLE hProvider = NULL;
    if (_li(NCryptOpenStorageProvider)(&hProvider, _ns(L"Microsoft Platform Crypto Provider"), 0) != ERROR_SUCCESS)
        return {};

    DWORD cbResult = 0;
    if (_li(NCryptGetProperty)(hProvider, _ns(L"PCP_EKPUB"), nullptr, 0, &cbResult, 0) != ERROR_SUCCESS)
        return {};

    std::vector<BYTE> ekPub(cbResult);
    if (_li(NCryptGetProperty)(hProvider, _ns(L"PCP_EKPUB"), ekPub.data(), cbResult, &cbResult, 0) != ERROR_SUCCESS)
        return {};

    DWORD cbEncoded = 0;
    if (!_li(CryptEncodeObjectEx)(X509_ASN_ENCODING, CNG_RSA_PUBLIC_KEY_BLOB, ekPub.data(), 0, nullptr, nullptr, &cbEncoded))
        return {};

    std::vector<BYTE> encodedEk(cbEncoded);
    if (!_li(CryptEncodeObjectEx)(X509_ASN_ENCODING, CNG_RSA_PUBLIC_KEY_BLOB, ekPub.data(), 0, nullptr, encodedEk.data(), &cbEncoded))
        return {};

    return encodedEk;
}

__declspec(noinline) void* GetNVML()
{
    return LI_MODULE("nvml.dll").get();
}

__forceinline std::vector<std::string> GetGpuUUIDs()
{
    auto nvml = GetNVML();

    if (!nvml)
        return {};

    auto nvmlInit_ = LI_FN_NO_DEF(nvmlInit).in_cached(nvml);
    auto nvmlDeviceGetUUID_ = LI_FN_NO_DEF(nvmlDeviceGetUUID).in_cached(nvml);
    void *nvmlDeviceGetCount_, *nvmlDeviceGetHandleByIndex_;

    if (!nvmlInit_)
    {
        nvmlInit_ = LI_FN_NO_DEF(nvmlInit).in_cached(nvml);
        nvmlDeviceGetCount_ = LI_FN_NO_DEF(nvmlDeviceGetCount).in_cached(nvml);
        nvmlDeviceGetHandleByIndex_ = LI_FN_NO_DEF(nvmlDeviceGetHandleByIndex).in_cached(nvml);
    }
    else
    {
        nvmlDeviceGetCount_ = LI_FN_NO_DEF(nvmlDeviceGetCount_v2).in_cached(nvml);
        nvmlDeviceGetHandleByIndex_ = LI_FN_NO_DEF(nvmlDeviceGetHandleByIndex_v2).in_cached(nvml);
    }

    auto nvmlShutdown_ = LI_FN_NO_DEF(nvmlShutdown).in(nvml);

    if (!nvmlInit_ || !nvmlDeviceGetCount_ || !nvmlDeviceGetHandleByIndex_ || !nvmlDeviceGetUUID_ || !nvmlShutdown_)
        return {};

    auto nvmlInit = (int (*)())nvmlInit_;
    auto nvmlDeviceGetCount = (int (*)(uint32_t*))nvmlDeviceGetCount_;
    auto nvmlDeviceGetHandleByIndex = (int (*)(uint32_t, void**))nvmlDeviceGetHandleByIndex_;
    auto nvmlDeviceGetUUID = (int (*)(void*, char*, int))nvmlDeviceGetUUID_;
    auto nvmlShutdown = (int (*)())nvmlShutdown_;

    if (nvmlInit())
        return {};

    unsigned int device_count;
    if (nvmlDeviceGetCount(&device_count))
        return {};

    std::vector<std::string> GpuUUIDs;
    for (unsigned int i = 0; i < device_count; i++)
    {
        void* device;
        char uuid[96] = { 0 };

        if (nvmlDeviceGetHandleByIndex(i, &device))
            continue;

        if (nvmlDeviceGetUUID(device, uuid, 96))
            continue;

        GpuUUIDs.push_back(uuid);
    }

    nvmlShutdown();
    return GpuUUIDs;
}

static void PushRegSzHash(std::vector<std::string>& out, HKEY root, const char* subKey, const char* valueName)
{
    HKEY hKey {};
    if (_li(RegOpenKeyExA)(root, subKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return;

    char data[256] {};
    DWORD outSize = sizeof(data) - 1;
    DWORD type = 0;
    if (_li(RegQueryValueExA)(hKey, valueName, 0, &type, (LPBYTE)data, &outSize) == ERROR_SUCCESS
        && (type == REG_SZ || type == REG_EXPAND_SZ) && outSize > 0)
    {
        data[std::clamp((int)outSize, 0, (int)sizeof(data) - 1)] = 0;
        if (data[0])
            out.push_back(HashHWID(std::string(valueName) + ":" + data));
    }
    _li(RegCloseKey)(hKey);
}

static void CollectVolumeSerials(std::vector<std::string>& out)
{
    const char* roots[] = { "C:\\", "D:\\", "E:\\", "F:\\" };
    for (const char* root : roots)
    {
        DWORD serial = 0;
        if (_li(GetVolumeInformationA)(root, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0) && serial)
        {
            char buf[64] {};
            sprintf_s(buf, "vol:%s:%08X", root, serial);
            out.push_back(HashHWID(buf));
        }
    }
}

static void CollectAdapterMacs(std::vector<std::string>& out)
{
    ULONG bufLen = 0;
    if (GetAdaptersInfo(nullptr, &bufLen) != ERROR_BUFFER_OVERFLOW || bufLen == 0)
        return;

    std::vector<BYTE> buffer(bufLen);
    auto info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
    if (GetAdaptersInfo(info, &bufLen) != ERROR_SUCCESS)
        return;

    for (auto* adapter = info; adapter; adapter = adapter->Next)
    {
        if (adapter->AddressLength < 6)
            continue;
        char mac[32] {};
        sprintf_s(mac, "mac:%02X%02X%02X%02X%02X%02X", adapter->Address[0], adapter->Address[1], adapter->Address[2],
            adapter->Address[3], adapter->Address[4], adapter->Address[5]);
        if (strcmp(mac, "mac:000000000000") == 0)
            continue;
        out.push_back(HashHWID(mac));
    }
}

static void CollectCpuBrand(std::vector<std::string>& out)
{
    int cpuInfo[4] {};
    char brand[0x40] {};
    __cpuid(cpuInfo, 0x80000000);
    const unsigned maxId = (unsigned)cpuInfo[0];
    if (maxId < 0x80000004)
        return;
    __cpuid((int*)brand, 0x80000002);
    __cpuid((int*)(brand + 16), 0x80000003);
    __cpuid((int*)(brand + 32), 0x80000004);
    brand[sizeof(brand) - 1] = 0;
    if (brand[0])
        out.push_back(HashHWID(std::string("cpu:") + brand));
}

static void CollectDisplayEdidHashes(std::vector<std::string>& out)
{
    HKEY hKey {};
    if (_li(RegOpenKeyExA)(HKEY_LOCAL_MACHINE, _ns("SYSTEM\\CurrentControlSet\\Enum\\DISPLAY"), 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return;

    char deviceName[128] {};
    for (DWORD i = 0; i < 16; ++i)
    {
        DWORD nameLen = sizeof(deviceName);
        if (_li(RegEnumKeyExA)(hKey, i, deviceName, &nameLen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
            break;

        HKEY hDev {};
        if (_li(RegOpenKeyExA)(hKey, deviceName, 0, KEY_READ, &hDev) != ERROR_SUCCESS)
            continue;

        char instanceName[128] {};
        DWORD instLen = sizeof(instanceName);
        if (_li(RegEnumKeyExA)(hDev, 0, instanceName, &instLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
        {
            HKEY hInst {};
            if (_li(RegOpenKeyExA)(hDev, instanceName, 0, KEY_READ, &hInst) == ERROR_SUCCESS)
            {
                HKEY hParams {};
                if (_li(RegOpenKeyExA)(hInst, _ns("Device Parameters"), 0, KEY_QUERY_VALUE, &hParams) == ERROR_SUCCESS)
                {
                    BYTE edid[256] {};
                    DWORD edidSize = sizeof(edid);
                    DWORD type = 0;
                    if (_li(RegQueryValueExA)(hParams, _ns("EDID"), 0, &type, edid, &edidSize) == ERROR_SUCCESS && edidSize > 16)
                        out.push_back(HashHWID(std::string("edid:") + HashHWID(std::string((char*)edid, edidSize))));
                    _li(RegCloseKey)(hParams);
                }
                _li(RegCloseKey)(hInst);
            }
        }
        _li(RegCloseKey)(hDev);
    }
    _li(RegCloseKey)(hKey);
}

__declspec(noinline) std::vector<std::string> GetHWIDs()
{
    fuckIda;

    if (IsHooked(_li(NtDeviceIoControlFile)) || IsHooked(LI_FN_NO_DEF(NtFsControlFile).cached()) || IsHooked(_li(NtQuerySystemInformation)) || IsHooked(_li(NtQuerySystemInformation))
        || IsHooked(_li(RtlConvertSidToUnicodeString))
        || IsHooked(_li(NCryptGetProperty)))
    {
        json DetectionInfo;

        DetectionInfo[_("type")] = _("detection");
        DetectionInfo[_("code")] = HWIDHook;
        DetectionInfo[_("ban")] = true;

        SendDetectionReport(DetectionInfo, false);
    }
    std::vector<std::string> HWIDs;

    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("SYSTEM\\CurrentControlSet\\Control\\SystemInformation"), _ns("ComputerHardwareId"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("SOFTWARE\\Microsoft\\SQMClient"), _ns("MachineId"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("SOFTWARE\\Microsoft\\Cryptography"), _ns("MachineGuid"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"), _ns("ProductId"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"), _ns("InstallDate"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("BIOSVendor"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("BIOSVersion"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("BaseBoardManufacturer"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("BaseBoardProduct"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("SystemManufacturer"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\BIOS"), _ns("SystemProductName"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"), _ns("ProcessorNameString"));
    PushRegSzHash(HWIDs, HKEY_LOCAL_MACHINE, _ns("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"), _ns("Identifier"));

    CollectVolumeSerials(HWIDs);
    CollectAdapterMacs(HWIDs);
    CollectCpuBrand(HWIDs);
    CollectDisplayEdidHashes(HWIDs);

    auto SID = GetSID();

    if (SID.size() > 0)
        HWIDs.push_back(HashHWID(SID));

    for (int i = 0; i < 15; i++)
    {
        auto diskSer = GetDiskSerialNumber(std::string(_ns("\\\\.\\PhysicalDrive")) + std::to_string(i));

        if (diskSer.size() > 0)
            HWIDs.push_back(HashHWID(diskSer));
    }

    auto SmUUID = GetSmUUID();

    if (SmUUID.size() > 0)
        HWIDs.push_back(HashHWID(SmUUID));

    const auto traceState = EnsurePersistentTrace(SID, SmUUID);

    if (!traceState.anchor.empty())
    {
        std::vector<std::string> withTraces;
        withTraces.push_back(std::string("Zeva_trace:") + HashHWID(std::string("trace_anchor:") + traceState.anchor));
        withTraces.push_back(std::string("Zeva_trace_sid:") + HashHWID(std::string("trace_anchor_sid:") + traceState.anchor + "|" + SID));
        withTraces.push_back(std::string("Zeva_trace_v2:") + HashHWID(std::string("trace_anchor_v2:") + traceState.anchor + "|" + SmUUID));
        withTraces.insert(withTraces.end(), HWIDs.begin(), HWIDs.end());
        HWIDs = std::move(withTraces);
    }

    if (traceState.tampered)
    {
        json DetectionInfo;
        DetectionInfo[_("type")] = _("detection");
        DetectionInfo[_("code")] = TraceStoreTampered;
        DetectionInfo[_("ban")] = true;
        DetectionInfo[_("info")] = _("Persistent trace mismatch detected (registry/file anchors).");
        SendDetectionReport(DetectionInfo, false);
    }

    auto EK = GetEK();

    if (EK.size() > 0)
    {
        std::stringstream ss2;

        ss2 << std::hex;

        for (int i = 0; i < EK.size(); i++)
            ss2 << std::setw(2) << std::setfill('0') << (int)EK[i];

        HWIDs.push_back(HashHWID(ss2.str()));
    }

    auto GpuUUIDs = GetGpuUUIDs();

    for (auto& GpuUUID : GpuUUIDs)
        if (GpuUUID.size() > 0)
            HWIDs.push_back(HashHWID(GpuUUID));

    return HWIDs;
}