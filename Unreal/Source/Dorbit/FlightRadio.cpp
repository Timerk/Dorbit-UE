#include "FlightRadio.h"

#include "Encounter.h"
#include "CampaignState.h"
#include "Expedition.h"
#include "RollCall.h"
#include "Components/AudioComponent.h"
#include "Decoders/VorbisAudioInfo.h"
#include "HAL/FileManager.h"
#include "Interfaces/IAudioFormat.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Sound/SoundWaveProcedural.h"
#include "Tasks/Task.h"
#include <atomic>

namespace FlightRadio
{
using namespace DorbitFlight;
constexpr int Maps[] = {0, 1, 2, 3, Campaign::LastLight};
constexpr int MaxQueued = 32;

FString Mission(int32 Step, const TCHAR* Part)
{
    return FString::Printf(TEXT("%s_%s"), UTF8_TO_TCHAR(Campaign::Steps[Step].id), Part);
}

FString Case(int32 Job, const TCHAR* Part)
{
    return FString::Printf(TEXT("roll_%d_%s"), Job, Part);
}

FString RecordId(int32 Map, int32 Slot)
{
    return Slot == 4 ? FString::Printf(TEXT("memory_%d"), Map) :
        FString::Printf(TEXT("archive_%d"), Map * 4 + Slot);
}

// Keep names derived from the pinned local story tables. Exclude cue sounds
// and all other audio, even when other files exist in the staged directory.
const TSet<FString>& Catalog()
{
    static const TSet<FString> Bank = []
    {
        TSet<FString> Ids;
        for (int32 I = 0; I < Campaign::Count; ++I)
        {
            Ids.Add(Mission(I, TEXT("briefing")));
            Ids.Add(Mission(I, TEXT("done")));
            if (*Campaign::Steps[I].site.warning) Ids.Add(Mission(I, TEXT("warning")));
        }
        for (int32 J = 0; J < RollCall::Count; ++J)
        {
            for (const TCHAR* Part : {TEXT("brief"), TEXT("decision"), TEXT("after_1"), TEXT("after_2")})
                Ids.Add(Case(J, Part));
            for (int32 I = 0; I < RollCall::Length[J]; ++I)
                Ids.Add(FString::Printf(TEXT("roll_%d_flight_%d"), J, I));
        }
        for (int32 I = 0; I < 8; ++I)
            Ids.Add(FString::Printf(TEXT("roll_end_%d%d%d"), 1 + (I >> 2), 1 + ((I >> 1) & 1), 1 + (I & 1)));
        for (int32 Map : Maps)
            for (int32 Slot = 0; Slot < 5; ++Slot) Ids.Add(RecordId(Map, Slot));
        return Ids;
    }();
    return Bank;
}

TArray<FString> Outcome(int32 Job, const RollCall::State& State)
{
    const auto& E = State.endings;
    TArray<FString> Lines{Case(Job, E[Job] == 1 ? TEXT("after_1") : TEXT("after_2"))};
    if (E[0] && E[1] && E[2])
        Lines.Add(FString::Printf(TEXT("roll_end_%d%d%d"), int32(E[0]), int32(E[1]), int32(E[2])));
    return Lines;
}
}

static bool DecodeLine(const FString& Id, TArray<uint8>& Samples, FSoundQualityInfo& Info)
{
    const FString* Known = FlightRadio::Catalog().Find(Id);
    if (!Known) return false;
    const FString File = FPaths::ProjectContentDir() / TEXT("Trial/Data/Radio") / (*Known + TEXT(".ogg"));
    const int64 Size = IFileManager::Get().FileSize(*File);
    if (Size < 32 || Size > 2 * 1024 * 1024) return false;
    TArray<uint8> Ogg;
    if (!FFileHelper::LoadFileToArray(Ogg, *File) || Ogg.Num() != Size) return false;
    TUniquePtr<ICompressedAudioInfo> Decoder = MakeUnique<FVorbisAudioInfo>();
    if (!Decoder->ReadCompressedInfo(Ogg.GetData(), Ogg.Num(), &Info) ||
        Info.NumChannels < 1 || Info.NumChannels > 2 || Info.SampleRate < 8000 || Info.SampleRate > 48000 ||
        !Info.SampleDataSize || Info.SampleDataSize > 8 * 1024 * 1024 ||
        Info.SampleDataSize % (2 * Info.NumChannels) != 0 ||
        !FMath::IsFinite(Info.Duration) || Info.Duration <= 0.f || Info.Duration > 60.f) return false;
    Samples.SetNumZeroed(Info.SampleDataSize);
    Decoder->ExpandFile(Samples.GetData(), &Info);
    return !Decoder->HasError();
}

#if !UE_BUILD_SHIPPING
bool FFlightRadio::CheckVoiceBank(double& LongestLineMs)
{
    const auto& Bank = FlightRadio::Catalog();
    LongestLineMs = 0.;
    for (const FString& Id : Bank)
    {
        const double Start = FPlatformTime::Seconds();
        TArray<uint8> PCM;
        FSoundQualityInfo Info;
        if (!DecodeLine(Id, PCM, Info)) return false;
        if (Id == TEXT("countermeasures_briefing"))
            LongestLineMs = (FPlatformTime::Seconds() - Start) * 1000.;
    }
    return Bank.Num() == 201 && LongestLineMs > 0.;
}
#endif

struct FDecodedRadioLine
{
    TArray<uint8> Samples;
    FSoundQualityInfo Info;
    bool bSuccess = false;
    std::atomic<bool> Ready{false};
};

bool FFlightRadio::Play(const UObject* Context, const FString& Id)
{
    if (!Context || bMuted || !Level || !FApp::CanEverRenderAudio() ||
        Id.Len() > 96 || !FlightRadio::Catalog().Contains(Id)) return false;
    Stop();
    Current = Id;
    Decoding = MakeShared<FDecodedRadioLine, ESPMode::ThreadSafe>();
    // A worker owns only the requested ID and its private result. A hold,
    // warning or session reset drops our reference without waiting on I/O.
    UE::Tasks::Launch(UE_SOURCE_LOCATION, [Line = Decoding, Id]()
    {
        Line->bSuccess = DecodeLine(Id, Line->Samples, Line->Info);
        Line->Ready.store(true, std::memory_order_release);
    }, UE::Tasks::ETaskPriority::BackgroundNormal);
    return true;
}

bool FFlightRadio::IsBusy() const
{
    return Decoding.IsValid() || (Voice.IsValid() && Voice->IsPlaying());
}

void FFlightRadio::Stop()
{
    Decoding.Reset();
    if (auto* Player = Voice.Get()) Player->Stop();
    Voice.Reset();
    Current.Reset();
}

void FFlightRadio::Interrupt()
{
    // A paused UE component still consumes its delayed-stop timer. Release
    // the voice and restart the whole line when automatic playback resumes.
    if (bManual || Current.IsEmpty()) return;
    const FString Interrupted = Current;
    Stop();
    if (Pending.Num() >= FlightRadio::MaxQueued) Pending.Pop();
    Pending.Insert(Interrupted, 0);
}

void FFlightRadio::Clear()
{
    Captions.Reset();
    Silence();
}

void FFlightRadio::Silence()
{
    Stop();
    Pending.Reset();
    Manual.Reset();
    ReplayId.Reset();
    bManual = false;
}

void FFlightRadio::Load(bool bSave, bool bMute)
{
    bPersist = bSave;
    bMuted = bMute;
    if (bPersist)
    {
        GConfig->GetInt(TEXT("Dorbit.Radio"), TEXT("Level"), Level, GGameUserSettingsIni);
        Level = FMath::Clamp(Level, 0, 100);
    }
}

void FFlightRadio::SetMaster(int32 Percent)
{
    if (Master == Percent) return;
    Master = Percent;
    if (auto* Player = Voice.Get()) Player->SetVolumeMultiplier(Level * Master * .0001f);
}

void FFlightRadio::Adjust(int32 Delta)
{
    Level = FMath::Clamp(Level + Delta, 0, 100);
    if (!Level) Silence();
    else if (auto* Player = Voice.Get()) Player->SetVolumeMultiplier(Level * Master * .0001f);
    if (bPersist)
    {
        GConfig->SetInt(TEXT("Dorbit.Radio"), TEXT("Level"), Level, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}

void FFlightRadio::Enqueue(const FString& Id)
{
    if (Pending.Num() < FlightRadio::MaxQueued && Id != Current && !Manual.Contains(Id))
        Pending.AddUnique(Id);
}

void FFlightRadio::Observe(const DorbitFlight::EncounterView& Old, const DorbitFlight::EncounterView& View,
    bool bInitial, bool bSkipped)
{
    using namespace DorbitFlight;
    using namespace FlightRadio;
    if (bMuted || !Level) return;
    const int32 Before = Old.campaign.state.step, After = View.campaign.state.step;
    if (After < 0 || After > Campaign::Count) return;
    if (bInitial || bSkipped || Before != After)
    {
        if (bSkipped)
        {
            Pending.Reset();
            if (!bManual) Stop();
        }
        if (!bInitial && Before < After)
        {
            const FString Stale = Mission(Before, TEXT("briefing"));
            // Preserve a briefing that arrived behind a menu. Its matching
            // caption and recording still need their first turn in flight.
            if (!Captions.ContainsByPredicate([&](const FCaption& Page)
                { return !Page.bSeen && Page.Briefing == Stale; }))
            {
                Pending.Remove(Stale);
                if (!bManual && Current == Stale) Stop();
            }
        }
        if (!bInitial && !bSkipped)
            for (int32 I = FMath::Max(0, Before); I < After; ++I)
                Enqueue(Mission(I, TEXT("done")));
        if (After < Campaign::Count) Enqueue(Mission(After, TEXT("briefing")));
    }
    const uint32 Warning = View.campaign.intercept;
    if (Warning && Warning <= uint32(Campaign::Count) && (bInitial || Warning != Old.campaign.intercept) &&
        *Campaign::Steps[Warning - 1].site.warning)
    {
        const FString Alert = Mission(Warning - 1, TEXT("warning"));
        if (Current != Alert && !Manual.Contains(Alert) && Manual.Num() < MaxQueued)
        {
            Interrupt();
            Manual.Insert(Alert, 0);
        }
    }
    // Historical records in the first confirmed snapshot are not discoveries.
    if (bInitial) return;
    const auto& A = Old.jobs.state;
    const auto& B = View.jobs.state;
    if (A != B && B.valid())
    {
        if (A.tracked != B.tracked)
        {
            if (A.tracked >= 0)
            {
                const FString Stale = Case(A.tracked, TEXT("brief"));
                Pending.Remove(Stale);
                if (!bManual && Current == Stale) Stop();
            }
            if (B.tracked >= 0 && !B.steps[B.tracked]) Enqueue(Case(B.tracked, TEXT("brief")));
        }
        for (int32 J = 0; J < RollCall::Count; ++J)
        {
            for (int32 I = A.steps[J]; I < B.steps[J]; ++I)
            {
                Enqueue(FString::Printf(TEXT("roll_%d_flight_%d"), J, I));
                if (I + 1 == RollCall::Length[J]) Enqueue(Case(J, TEXT("decision")));
            }
            if (!A.endings[J] && B.endings[J])
                for (const auto& Line : Outcome(J, B)) Enqueue(Line);
        }
    }
    const auto& Previous = Old.expedition.state;
    const auto& Log = View.expedition.state;
    if (Previous.archive != Log.archive || Previous.memories != Log.memories)
        for (int32 Map : Maps)
        {
            const int32 Local = Expedition::index(Map);
            for (int32 I = 0; I < 4; ++I)
                if ((Log.archive & ~Previous.archive) & Expedition::State::bit(Local, I))
                    Enqueue(RecordId(Map, I));
            if (Log.recovered(Local) && !Previous.recovered(Local)) Enqueue(RecordId(Map, 4));
        }
}

void FFlightRadio::Listen(TArray<FString> Lines)
{
    if (bMuted || !Level || Lines.IsEmpty()) return;
    if (!bManual && !Current.IsEmpty() && Pending.Num() < FlightRadio::MaxQueued)
        Pending.Insert(Current, 0);
    Stop();
    Manual.Reset();
    if (ReplayId == Lines[0]) { ReplayId.Reset(); return; }
    ReplayId = Lines[0];
    for (const auto& Line : Lines) Pending.Remove(Line);
    Manual = MoveTemp(Lines);
}

#if !UE_BUILD_SHIPPING
bool FFlightRadio::QueuedBriefing(int32 Page) const
{
    return Page >= 0 && Page < DorbitFlight::Campaign::Count && !Manual.IsEmpty() &&
        Manual[0] == FlightRadio::Mission(Page, TEXT("briefing"));
}
#endif

void FFlightRadio::Replay(const DorbitFlight::EncounterView& View, int32 Page, bool bJob)
{
    using namespace DorbitFlight;
    using namespace FlightRadio;
    if (Page < 0) return;
    if (bJob)
    {
        const auto& Data = View.jobs.state;
        if (Page >= RollCall::Count || !Data.valid()) return;
        if (Data.endings[Page]) Listen(Outcome(Page, Data));
        else Listen({Case(Page, Data.ready(Page) ? TEXT("decision") : TEXT("brief"))});
        return;
    }
    if (Page >= Campaign::Count || Page > int32(View.campaign.state.step)) return;
    TArray<FString> Lines{Mission(Page, TEXT("briefing"))};
    if (Page < int32(View.campaign.state.step)) Lines.Add(Mission(Page, TEXT("done")));
    Listen(MoveTemp(Lines));
}

void FFlightRadio::Record(const DorbitFlight::EncounterView& View, uint32 Map, int32 Slot)
{
    namespace Field = DorbitFlight::Expedition;
    const int32 Local = Field::index(Map);
    if (Local < 0 || Slot < 0 || Slot > 4) return;
    if (View.expedition.state.recording(Local, Slot == 4 ? Field::Search : Slot) == Slot)
        Listen({FlightRadio::RecordId(Map, Slot)});
}

bool FFlightRadio::IsReplayingRecord(uint32 Map, int32 Slot) const
{
    return ReplayId == FlightRadio::RecordId(Map, Slot);
}

bool FFlightRadio::HasVoice(const FCaption& Page) const
{
    const auto Waiting = [&](const FString& Id)
    {
        return !Id.IsEmpty() && (Current == Id || Pending.Contains(Id));
    };
    return Waiting(Page.Debrief) || Waiting(Page.Briefing);
}

void FFlightRadio::Caption(FString Text, int32 Step, bool bReset)
{
    using namespace DorbitFlight;
    if (bReset) Captions.Reset();
    if (Text.IsEmpty() || Step < 0 || Step > Campaign::Count) return;
    if (Captions.Num() == 1 && Captions[0].bSeen && !Captions[0].bMore && !HasVoice(Captions[0]))
        Captions.Reset();
    auto& Page = Captions.AddDefaulted_GetRef();
    Page.Text = MoveTemp(Text);
    if (!bReset && Step) Page.Debrief = FlightRadio::Mission(Step - 1, TEXT("done"));
    if (Step < Campaign::Count) Page.Briefing = FlightRadio::Mission(Step, TEXT("briefing"));
    // Dorbit story_sites.gd at 8f50b76e. Split the reading time across
    // measured pages, allowing a minimum of four seconds for a short tail.
    Page.Duration = Step ? FMath::Clamp(2. + Page.Text.Len() / 15., 8., 26.) : 8.;
}

void FFlightRadio::ReadPage(int32 Rows, double Seconds)
{
    if (Captions.IsEmpty()) return;
    auto& Page = Captions[0];
    if (Rows <= Page.First) { Captions.RemoveAt(0); return; }
    Page.bMore = Page.First + PageRows < Rows;
    if (!Page.bSeen)
    {
        const int32 Count = FMath::Min(PageRows, Rows - Page.First);
        Page.Seconds = FMath::Max(4., Page.Duration * Count / Rows);
        Page.bSeen = true;
    }
    Page.Seconds -= Seconds;
    if (!Page.bMore)
    {
        if (HasVoice(Page)) Page.Seconds = FMath::Max(Page.Seconds, .4);
        else if (Captions.Num() > 1 && HasVoice(Captions[1])) Page.Seconds = FMath::Min(Page.Seconds, .4);
    }
    if (Page.Seconds > 0.) return;
    if (!Page.bMore) { Captions.RemoveAt(0); return; }
    Page.First += PageRows;
    Page.bSeen = false;
}

void FFlightRadio::Tick(const UObject* Context, bool bHeld, bool bMute)
{
    bMuted = bMute;
    if (bMute || !Level) { Silence(); return; }
    if (IsBusy())
    {
        if (bHeld && !bManual) { Interrupt(); return; }
        if (!Decoding || !Decoding->Ready.load(std::memory_order_acquire)) return;
        const auto Line = MoveTemp(Decoding);
        if (!Context || !Line->bSuccess) { Stop(); return; }
        // Only the game thread creates and touches the sound objects.
        auto* Wave = NewObject<USoundWaveProcedural>();
        Wave->NumChannels = Line->Info.NumChannels;
        Wave->SetSampleRate(Line->Info.SampleRate);
        Wave->Duration = Line->Info.Duration;
        Wave->bLooping = false;
        Wave->QueueAudio(Line->Samples.GetData(), Line->Samples.Num());
        auto* Player = UGameplayStatics::SpawnSound2D(Context, Wave, Level * Master * .0001f);
        if (!Player) { Stop(); return; }
        Player->StopDelayed(Line->Info.Duration + .1f);
        Voice = Player;
        return;
    }
    Current.Reset();
    bManual = !Manual.IsEmpty();
    if (!bManual) ReplayId.Reset();
    if (!bManual && bHeld) return;
    auto& Queue = bManual ? Manual : Pending;
    if (Queue.IsEmpty()) return;
    const FString Next = Queue[0];
    Queue.RemoveAt(0);
    Play(Context, Next);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightRadioTest, "Dorbit.Flight.Radio",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightRadioTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    const auto& Bank = FlightRadio::Catalog();
    TestEqual(TEXT("Only pinned dialogue"), Bank.Num(), 201);
    TestFalse(TEXT("Reject unrelated files"), Bank.Contains(TEXT("../signal")) || Bank.Contains(TEXT("scan")));
    TestTrue(TEXT("Last Light uses map 7"), Bank.Contains(TEXT("archive_31")) && Bank.Contains(TEXT("memory_7")));
    FFlightRadio Receiver;
    auto Deferred = MakeShared<FDecodedRadioLine, ESPMode::ThreadSafe>();
    Receiver.Current = TEXT("roll_0_brief");
    Receiver.Decoding = Deferred;
    Receiver.Tick(nullptr, true, false);
    TestTrue(TEXT("A hold requeues even before decoding finishes"), !Receiver.IsBusy() &&
        Receiver.Pending.Num() == 1 && Receiver.Pending[0] == TEXT("roll_0_brief"));
    Receiver.Clear();
    Deferred->Ready.store(true);
    Receiver.Tick(nullptr, false, false);
    TestTrue(TEXT("Late completion cannot cross a session reset"), !Receiver.IsBusy() &&
        Receiver.Current.IsEmpty() && Receiver.Pending.IsEmpty());
    Receiver.Current = TEXT("roll_0_brief");
    Receiver.Decoding = Deferred;
    Receiver.Tick(nullptr, false, false);
    TestTrue(TEXT("A failed decode releases the line"), !Receiver.IsBusy() && Receiver.Current.IsEmpty());
    Receiver.Current = TEXT("roll_0_brief");
    Receiver.Decoding = MakeShared<FDecodedRadioLine, ESPMode::ThreadSafe>();
    Receiver.Listen({TEXT("archive_0")});
    TestTrue(TEXT("Manual replay replaces a pending decode"), !Receiver.IsBusy() &&
        Receiver.Pending.Num() == 1 && Receiver.Pending[0] == TEXT("roll_0_brief") &&
        Receiver.Manual.Num() == 1 && Receiver.Manual[0] == TEXT("archive_0"));
    Receiver.Clear();
    EncounterView Old{}, New{};
    New.expedition.state.archive = 1;
    Receiver.Observe(Old, New, true, false);
    TestTrue(TEXT("No old discoveries on login"), Receiver.Pending.Num() == 1 &&
        Receiver.Pending[0] == TEXT("comms_check_briefing"));
    New.campaign.state.step = 1;
    New.expedition.state.memories = 1;
    New.jobs.state.tracked = 0;
    Receiver.Observe(Old, New, false, false);
    TestTrue(TEXT("Confirmed progress queues receipts and discoveries"),
        !Receiver.Pending.Contains(TEXT("comms_check_briefing")) &&
        Receiver.Pending.Contains(TEXT("comms_check_done")) && Receiver.Pending.Contains(TEXT("roll_0_brief")) &&
        Receiver.Pending.Contains(TEXT("archive_0")) && Receiver.Pending.Contains(TEXT("memory_0")));
    Receiver.Replay(New, 0, false);
    TestTrue(TEXT("Replay completed entry"), Receiver.Manual.Num() == 2 &&
        !Receiver.Pending.Contains(TEXT("comms_check_done")));
    Receiver.Replay(New, 0, false);
    TestTrue(TEXT("Replay again stops it"), Receiver.Manual.IsEmpty());
    Receiver.Clear();
    Old = New;
    New.jobs.state.steps[0] = 2;
    Receiver.Observe(Old, New, false, false);
    TestTrue(TEXT("Batched legs retain decision"), Receiver.Pending.Num() == 3 &&
        Receiver.Pending[0] == TEXT("roll_0_flight_0") && Receiver.Pending[2] == TEXT("roll_0_decision"));
    Old = New;
    New.jobs.state.tracked = -1;
    New.jobs.state.steps = {2,5,4};
    New.jobs.state.endings = {1,1,1};
    Receiver.Observe(Old, New, false, false);
    TestTrue(TEXT("Settled cases and epilogue"), Receiver.Pending.Contains(TEXT("roll_0_after_1")) &&
        Receiver.Pending.Contains(TEXT("roll_end_111")));
    Receiver.Clear();
    Receiver.Current = TEXT("comms_check_briefing");
    New.campaign.intercept = Campaign::index("bill_of_lading") + 1;
    Receiver.Observe(Old, New, false, false);
    Receiver.Observe(Old, New, false, false);
    TestTrue(TEXT("Warning keeps interrupted line and does not repeat"), Receiver.Manual.Num() == 1 &&
        Receiver.Manual[0] == TEXT("bill_of_lading_warning") && Receiver.Pending.Contains(TEXT("comms_check_briefing")));
    Receiver.Tick(nullptr, false, true);
    TestTrue(TEXT("Mute empties both queues"), Receiver.Pending.IsEmpty() && Receiver.Manual.IsEmpty());

    EncounterView Journal{};
    Receiver.Tick(nullptr, true, false);
    for (int32 Map : FlightRadio::Maps)
    {
        const int32 Index = Expedition::index(Map);
        for (int32 Slot = 0; Slot <= 4; ++Slot)
        {
            Receiver.Record(Journal, Map, Slot);
            TestTrue(TEXT("An undiscovered recording stays locked"), Receiver.Manual.IsEmpty());
            if (Slot == 4) Journal.expedition.state.memories |= 1u << Index;
            else Journal.expedition.state.archive |= Expedition::State::bit(Index, Slot);
            Receiver.Record(Journal, Map, Slot);
            TestTrue(TEXT("A remote discovery plays the corresponding clip"),
                Receiver.IsReplayingRecord(Map, Slot) && Receiver.Manual.Num() == 1 &&
                Bank.Contains(Receiver.Manual[0]));
            Receiver.Record(Journal, Map, Slot);
            TestTrue(TEXT("Stop the selected recording"), Receiver.Manual.IsEmpty() &&
                !Receiver.IsReplayingRecord(Map, Slot));
        }
    }
    Receiver.Record(Journal, 4, 0);
    Receiver.Record(Journal, 7, 5);
    TestTrue(TEXT("No arena or nonexistent recording"), Receiver.Manual.IsEmpty());
    Receiver.Adjust(-100);
    Receiver.Record(Journal, 7, 4);
    TestTrue(TEXT("Speech at zero disables replay"), Receiver.Manual.IsEmpty());
    Receiver.Caption(TEXT("First receipt"), 1, true);
    Receiver.Caption(TEXT("Second receipt"), 2, false);
    Receiver.Tick(nullptr, true, true);
    TestTrue(TEXT("Muted or covered receipts wait for the HUD"), Receiver.Captions.Num() == 2 &&
        Receiver.Caption() && Receiver.Caption()->Text == TEXT("First receipt") && !Receiver.Caption()->bSeen);
    Receiver.ReadPage(5, 6.5);
    TestTrue(TEXT("Long exchanges continue past row four"), Receiver.Caption() && Receiver.Caption()->First == 4);
    Receiver.ReadPage(5, 4.1);
    TestTrue(TEXT("The next receipt follows its predecessor"), Receiver.Caption() &&
        Receiver.Caption()->Text == TEXT("Second receipt"));
    Receiver.Caption(TEXT("Skip"), 12, true);
    TestTrue(TEXT("Skip supersedes unseen receipts"), Receiver.Captions.Num() == 1 &&
        Receiver.Caption() && Receiver.Caption()->Text == TEXT("Skip"));
    Receiver.Clear();
    TestFalse(TEXT("New sessions inherit no caption"), Receiver.Caption() != nullptr);
    Receiver.Adjust(90);
    Receiver.Tick(nullptr, false, false);
    EncounterView Docked{}, Progressed{};
    Progressed.campaign.state.step = 1;
    Receiver.Observe({}, Docked, true, false);
    Receiver.Caption(TEXT("Opening"), 0, true);
    Receiver.Observe(Docked, Progressed, false, false);
    TestTrue(TEXT("A covered briefing keeps its matching voice"),
        Receiver.Pending.Contains(TEXT("comms_check_briefing")) && Receiver.Pending.Contains(TEXT("comms_check_done")));
    Receiver.Clear();
    Receiver.Caption(TEXT("Opening"), 0, true);
    Receiver.Current = TEXT("comms_check_briefing");
    Receiver.ReadPage(1, 8.5);
    TestTrue(TEXT("An active voice holds the caption"), Receiver.Caption() != nullptr);
    Receiver.Current.Reset();
    Receiver.ReadPage(1, .5);
    TestFalse(TEXT("The caption releases after the voice"), Receiver.Caption() != nullptr);
    return true;
}
#endif
