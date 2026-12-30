#include "FlightReports.h"

#include "CoreMinimal.h"
#if PLATFORM_WINDOWS && !WITH_EDITOR && !UE_SERVER
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "SessionMarker.h"
#endif

namespace FlightReports
{
static Notice Current = Notice::None;

void Begin()
{
#if PLATFORM_WINDOWS && !WITH_EDITOR && !UE_SERVER
    // SettingsPath already excludes scripted checks, headless runs and -nowrite.
    // Ignore any explicit profile override as well. Never use it as a report path.
    static bool Started = false;
    const TCHAR* Args = FCommandLine::Get();
    if (Started || !FPlatformProperties::RequiresCookedData() || !FApp::IsGame() ||
        IsRunningCommandlet() || IsRunningDedicatedServer() || FApp::IsUnattended() ||
        !FApp::CanEverRender() || FParse::Param(Args, TEXT("DorbitTour")) ||
        FCString::Stristr(Args, TEXT("UserDir=")) || FCString::Stristr(Args, TEXT("DorbitIssued="))) return;
    Started = true;
    static SessionMarker Session;
    Current = Session.start(FPlatformProcess::UserSettingsDir());
    FCoreDelegates::OnPreExit.AddLambda([] { Session.finish(); });
#endif
}

Notice Pending() { return Current; }
void Dismiss() { Current = Notice::None; }
}
