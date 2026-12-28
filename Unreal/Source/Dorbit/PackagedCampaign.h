#pragma once

#if !UE_BUILD_SHIPPING
#include "CampaignJourney.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"

namespace DorbitFlight
{
// A cooked rules run with two independent stores. Only a numeric automation
// ID can select the directory. No path to an ordinary pilot is accepted.
inline bool checkPackagedCampaign(Field field)
{
    uint64 Run = 0;
    if (!FApp::IsUnattended() || !FParse::Value(FCommandLine::Get(), TEXT("DorbitCampaignRun="), Run) || !Run)
        return false;
    const bool bResume = FParse::Param(FCommandLine::Get(), TEXT("DorbitResumeCampaign"));
    const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() /
        TEXT("DorbitUE/Automation/Campaign") / LexToString(Run));
    if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
    for (const auto Ending : {Campaign::Channel::Public, Campaign::Channel::Private})
    {
        const TCHAR* Name = Ending == Campaign::Channel::Public ? TEXT("Public") : TEXT("Private");
        const FString Path = Root / (FString(Name) + TEXT(".profile"));
        std::string Report;
        const bool bOk = runCampaignJourney(field, TCHAR_TO_UTF8(*Path), Ending, bResume, Report);
        TArray<FString> Lines;
        FString(UTF8_TO_TCHAR(Report.c_str())).ParseIntoArrayLines(Lines);
        for (const auto& Line : Lines)
            UE_LOG(LogTemp, Display, TEXT("DORBIT_MISSION %s %s"), Name, *Line);
        if (!bOk) return false;
        UE_LOG(LogTemp, Display, TEXT("DORBIT_STORY_OK channel=%s resume=%d"), Name, int32(bResume));
    }
    return true;
}
}
#endif
