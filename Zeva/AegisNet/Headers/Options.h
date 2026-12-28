#pragma once
#include "../../Vendor/str_crypt.h"
#include "Unreal.h"

enum Tellurium__URLSet
{
    Default,
    Hybrid,
    Dev,
    All,
};

constexpr bool Console = false;
constexpr auto URLSet = Tellurium__URLSet::Default;
constexpr bool bHasPushWidget = false;

constexpr bool UseBackendParam = false;
constexpr bool ManualMapping = false; // if you're using EAC & a manual mapper, then enable this for the dll to work
constexpr bool FixMemLeak = true;
