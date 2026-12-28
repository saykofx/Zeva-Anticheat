#include "pch.h"
#include "../../../AegisBoot/Headers/Shared.h"
#include "../../Headers/Shared.h"
#include <thread>
LATE_MODULE(BuildingOptions);

void (*CompleteBuildingEditInteraction)(void*);
inline void (*SelectResetOG)(void*) = nullptr;
inline void (*SelectEditOG)(void*) = nullptr;

static volatile LONG gEditOnRelease = 0;
static volatile LONG gEorFireLogged = 0;

void SoftKill_SetEditOnRelease(bool enabled)
{
    const LONG prev = InterlockedExchange(&gEditOnRelease, enabled ? 1 : 0);
    if (enabled && prev == 0)
        InterlockedExchange(&gEorFireLogged, 0);
}

bool SoftKill_GetEditOnRelease()
{
    return InterlockedCompareExchange(&gEditOnRelease, 0, 0) != 0;
}

static bool UseEditOnRelease()
{
    return SoftKill_GetEditOnRelease();
}

static void MaybeLogEorFire(const char* tag)
{
    if (InterlockedCompareExchange(&gEorFireLogged, 1, 0) == 0)
        ZevaBootLog(tag);
}

void SelectEditHook(void* a1)
{
    SelectEditOG(a1);

    if (UseEditOnRelease() && CompleteBuildingEditInteraction)
    {
        MaybeLogEorFire("zeva_eor_fire_select");
        CompleteBuildingEditInteraction(a1);
    }
}

void SelectResetHook(void* a1)
{
    SelectResetOG(a1);

    if (UseEditOnRelease() && CompleteBuildingEditInteraction)
    {
        MaybeLogEorFire("zeva_eor_fire_reset");
        CompleteBuildingEditInteraction(a1);
    }
}

static bool FindCompleteBuildingEditInteraction(Memcury::Scanner EditModeInputComponent)
{
    auto byName = Memcury::Scanner::FindStringRef(_("CompleteBuildingEditInteraction"), false);
    if (byName.Get())
    {
        auto fn = byName.ScanFor({ 0x48, 0x89, 0x5C }, false);
        if (!fn.Get())
            fn = byName.ScanFor({ 0x40, 0x53 }, false);
        if (!fn.Get())
            fn = byName.ScanFor({ 0x48, 0x83, 0xEC }, false);
        if (fn.Get())
        {
            CompleteBuildingEditInteraction = fn.GetAs<void (*)(void*)>();
            ZevaBootLog("zeva_eor_complete_byname");
            return CompleteBuildingEditInteraction != nullptr;
        }
    }

    auto rdataSect = Memcury::PE::Section::GetSection(_(".rdata"));
    for (int i = 1; i < 0x5000; i++)
    {
        auto Addr = (uint8_t*)EditModeInputComponent.Get() + i;

        if (*Addr == 0x48 && *(Addr + 1) == 0x8D)
        {
            auto Rel = Memcury::Scanner(Addr).RelativeOffset(3);

            if (rdataSect.isInSection(Rel.Get()) && strcmp((char*)Rel.Get(), _("CompleteBuildingEditInteraction")) == 0)
            {
                CompleteBuildingEditInteraction =
                    Memcury::Scanner(Addr).ScanFor({ 0x48, 0x8D }, false).RelativeOffset(3).GetAs<void (*)(void*)>();
                if (CompleteBuildingEditInteraction)
                {
                    ZevaBootLog("zeva_eor_complete_walk");
                    return true;
                }
            }
        }
    }
    return false;
}

static void InstallEditOnReleaseHooks(Memcury::Scanner EditModeInputComponent, bool hookSelectEdit, bool hookSelectReset)
{
    if (!EditModeInputComponent.Get())
    {
        ZevaBootLog("zeva_eor_editmode_miss");
        return;
    }

    if (!FindCompleteBuildingEditInteraction(EditModeInputComponent))
    {
        ZevaBootLog("zeva_eor_complete_miss");
        return;
    }

    auto SelectEditScanner = EditModeInputComponent;
    SelectEditScanner.ScanFor({ 0x48, 0x8D, 0x05 }, true, 1);

    if (hookSelectEdit)
    {
        auto SelectEdit = SelectEditScanner.RelativeOffset(3).Get();
        if (SelectEdit)
            Hook(SelectEdit, SelectEditHook, SelectEditOG);
        else
            ZevaBootLog("zeva_eor_select_miss");
    }

    if (hookSelectReset)
    {
        auto SelectResetScanner = SelectEditScanner;
        auto SelectReset = SelectResetScanner.ScanFor({ 0x48, 0x8D, 0x05 }, true).RelativeOffset(3).Get();
        if (SelectReset)
            Hook(SelectReset, SelectResetHook, SelectResetOG);
        else
            ZevaBootLog("zeva_eor_reset_miss");
    }

    ZevaBootLog("zeva_eor_hooks");
}

void BuildingOptions__LateInit()
{
    fuckIda;
    std::string sCmdLine(_li(GetCommandLineA)());
    auto EorPos = sCmdLine.find(_("-eor"));
    auto RorPos = sCmdLine.find(_("-ror"));

    const bool softKillStorm = (FortniteCL == 18675304);

    if (softKillStorm
        || (VersionInfo.FortniteVersion < 24.30 && (EorPos != std::string::npos || RorPos != std::string::npos)))
    {
        auto EditModeInputComponent = Memcury::Scanner::FindStringRef<const wchar_t*>(_(L"EditModeInputComponent0"));

        if (softKillStorm)
        {
            InstallEditOnReleaseHooks(EditModeInputComponent, true, true);
            SoftKill_SetEditOnRelease(false);
        }
        else if (EorPos != std::string::npos || RorPos != std::string::npos)
        {
            const bool hookEdit = (VersionInfo.FortniteVersion < 11 && EorPos != std::string::npos);
            const bool hookReset =
                (RorPos != std::string::npos) || (EorPos != std::string::npos && VersionInfo.FortniteVersion >= 11);
            InstallEditOnReleaseHooks(EditModeInputComponent, hookEdit, hookReset);
            SoftKill_SetEditOnRelease(true);
        }
    }

    wipeFunction(BuildingOptions__LateInit);
}
