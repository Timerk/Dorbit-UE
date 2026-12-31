#include "FlightSector.h"

#if !UE_BUILD_SHIPPING
#include "BossMotion.h"
#include "FlightPilot.h"
#include "PilotAccount.h"
#include "SectorWorld.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"

// CheckDefense has placed the guest and cleared the escort. From here the
// normal pilot tick advances the fight, saves awards and presents each hit.
void AFlightSector::CheckBossMotion(AFlightPilot& Pilot, APlayerController& PC)
{
    using namespace DorbitFlight;
    namespace B = DorbitFlight::BossMotion;
    const auto& View = Pilot.Combat.View;
    auto& World = *Pilot.Solo;
    auto& Live = World.pilot(0);
    const int32 Tick = MotionTick++;
    const unsigned Index = B::current(Tick);
    const auto& Cue = B::Cues[Index];
    const auto Fail = [&](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("Boss take failed at tick %d (%s), stage=%u drones=%u shots=%u volley=%u: %s"),
            Tick, UTF8_TO_TCHAR(Cue.name), unsigned(View.assault.stage), unsigned(View.assault.escorts),
            View.shots, unsigned(View.volley), Reason);
        UKismetSystemLibrary::QuitGame(this, &PC, EQuitPreference::Quit, true);
    };
    if (!Tick)
    {
        BossStart = World.campaignTick();
        BossShots = View.shots;
        BossDamage = Live.fittedDamage;
        BossResearch = View.points;
        BossAmmo = View.pulse[2];
        DefenseCredits = View.credits + 71200; // Three drones, boss and full four-wave payout.
    }
    if (!bAssetsReady || World.campaignTick() != BossStart + uint32(Tick) ||
        Pilot.bStation || Pilot.Drive.Navigator.enabled() || Pilot.Menu.bOpen || Pilot.Chart.bOpen ||
        Pilot.Deck.bOpen || !View.assault.visible(View.campaign.state.step) || !B::matches(View, Tick, BossShots))
        return Fail(TEXT("authority or HUD"));
    if (!FittingsMatch(Cue.hull ? 1 : 0, int32(Cue.drones)))
        return Fail(TEXT("contact fitting pose or retirement"));
    if (Tick == B::Ticks)
    {
        const auto& Saved = Pilot.Guest->profile;
        if (View.credits != DefenseCredits || View.points != BossResearch + 4 || View.pulse[2] != BossAmmo + 5000 ||
            Saved.credits != View.credits || Saved.points != View.points || Saved.arms.pulse != View.pulse)
            return Fail(TEXT("victory payment"));
        UE_LOG(LogTemp, Display, TEXT("DORBIT_BOSS_OK frames=%d ticks=%d volleys=%u victory=15 hud=1"),
            Tick / 2, Tick, View.shots - BossShots);
        UKismetSystemLibrary::QuitGame(this, &PC, EQuitPreference::Quit, true);
        return;
    }

    const auto OnScreen = [&](unsigned Slot, Species Kind)
    {
        const unsigned Contact = WorldContacts + Slot;
        const auto& Unit = View.contacts[Contact];
        const auto* Mesh = Contacts[Contact].Get();
        FVector2D Pixel;
        float Radius;
        return Unit.species == Kind && Unit.available() && Mesh->IsVisible() && Mesh->GetStaticMesh() &&
            Pilot.ProjectContact(PC, Unit.id, Pixel, Radius) && Pixel.Y > 190. && Pixel.Y < 900. &&
            (Slot ? Pixel.X > 120. && Pixel.X < 1800. : Pixel.X > 640. && Pixel.X < 1350.);
    };
    if (Cue.hull)
    {
        if (!OnScreen(0, Species::Harbinger)) return Fail(TEXT("boss outside view"));
        Pilot.SetActorRotation((TargetPosition(WorldContacts + 1) - Pilot.GetActorLocation()).Rotation());
    }
    if (Tick == Cue.tick)
    {
        for (unsigned I = 5 - Cue.drones; I < 5; ++I)
            if (!OnScreen(I, Species::ShieldDrone)) return Fail(TEXT("missing drone"));
        if (Index)
        {
            const bool bKill = Cue.slot || !Cue.hull;
            if (View.volley != Volley::Fired || ImpactTarget != View.shotTarget || !bShowBeams ||
                Beams.Num() != 2 || !Beams[0]->IsVisible() || !Beams[1]->IsVisible() ||
                bShieldStrike != (Cue.shield != 0 && !bKill) || ShowingKillFlash(ImpactTarget) != bKill)
                return Fail(TEXT("missing pulse or impact"));
        }
        UE_LOG(LogTemp, Display, TEXT("DORBIT_BOSS_CUE frame=%d name=%s drones=%u shield=%u hull=%u"),
            Tick / 2, UTF8_TO_TCHAR(Cue.name), unsigned(View.assault.escorts),
            unsigned(View.contacts[WorldContacts].shield), unsigned(View.contacts[WorldContacts].hull));
    }
    Pilot.Combat.bAuto = false;
    Live.fittedDamage = BossDamage;
    if (Index + 1 < std::size(B::Cues))
    {
        const auto& Next = B::Cues[Index + 1];
        Pilot.SelectTarget(WorldContacts + 1 + Next.slot);
        if (Pilot.Combat.Selected != WorldContacts + 1 + Next.slot) return Fail(TEXT("missing lock"));
        if (Tick + 1 == Next.tick)
        {
            if (Live.reload || !OnScreen(Next.slot, Next.slot ? Species::ShieldDrone : Species::Harbinger))
                return Fail(TEXT("target or reload"));
            Live.fittedDamage = Next.power;
            Pilot.Combat.bAuto = true;
        }
    }
    if (Tick % 2 == 0)
    {
        const auto File = FString::Printf(TEXT("Boss-%lld/Frame-%03d.png"), BossRun, Tick / 2);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
}
#endif
