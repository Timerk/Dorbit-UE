#include "FlightLink.h"
#include "SectorRoutes.h"
#include "SectorGeometry.h"

#include "FlightPilot.h"
#include "FlightRemoteDrive.h"
#include "FlightExhaust.h"
#include "FlightSector.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/App.h"
#include "FlightTiming.h"
#include "PilotAccount.h"
#include "PilotProof.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "IPAddress.h"
#include "Misc/CommandLine.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFlightLink, Log, All);

static bool LoadPilotCredential(const FString& Path, DorbitFlight::PilotAccess::Credential& Result)
{
    TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
    if (!File) return false;
    const int64 Size = File->TotalSize();
    if (Size <= 0 || Size > 1024) return false;
    char Text[1024];
    File->Serialize(Text, Size);
    const bool bValid = !File->IsError() &&
        DorbitFlight::PilotAccess::parseCredential(std::string_view(Text, size_t(Size)), Result);
    OPENSSL_cleanse(Text, sizeof(Text));
    return bValid;
}

FString FFlightLink::ProfileRoot(bool bAutomation)
{
    // Never ship a packaged build's real users or their resume keys with the game.
    FString Override;
    if (bAutomation || !FPlatformProperties::RequiresCookedData() ||
        FParse::Value(FCommandLine::Get(), TEXT("UserDir="), Override))
        return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DorbitUE"));
    return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("DorbitUE"));
}

FFlightLink::FFlightLink(const FString& InEndpoint, bool bRequireIssued) : Endpoint(InEndpoint)
{
    // Separate local tokens for each private server. Never send the guest profile.
    FString Name = Endpoint.Replace(TEXT(":"), TEXT("-"));
    if (Name.Contains(TEXT("/")) || Name.Contains(TEXT("\\"))) return;
    bPairTest = FParse::Param(FCommandLine::Get(), TEXT("DorbitPairTest"));
    bNetStats = FParse::Param(FCommandLine::Get(), TEXT("DorbitNetStats"));
    if (bPairTest && !bRequireIssued && Endpoint.StartsWith(TEXT("127.0.0.1:")))
    {
        int32 Lag = 0, Jitter = 0, Stall = 0;
        FParse::Value(FCommandLine::Get(), TEXT("DorbitNetLag="), Lag);
        FParse::Value(FCommandLine::Get(), TEXT("DorbitNetJitter="), Jitter);
        FParse::Value(FCommandLine::Get(), TEXT("DorbitNetStall="), Stall);
        Simulation = DorbitFlight::FlightNetwork::Options::bounded(Lag, Jitter, Stall);
        bNetStats |= Simulation.active();
    }
    if (bRequireIssued || !bPairTest)
    {
        const FString File = FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_PILOT_FILE"));
        if (bRequireIssued || !File.IsEmpty())
        {
            bIssued = true;
            bCredentialReady = !File.IsEmpty() && LoadPilotCredential(File, Credential);
            return; // A configured credential must never fall back to a test key.
        }
    }
    const FString Root = ProfileRoot(bPairTest) / TEXT("Connections");
    const FString Path = Root / (Name + TEXT(".key"));
    FString Value;
    if (FPaths::FileExists(Path))
    {
        if (!FFileHelper::LoadFileToString(Value, *Path) || !FGuid::Parse(Value, Profile)) Profile.Invalidate();
    }
    else
    {
        Profile = FGuid::NewGuid();
        if (!IFileManager::Get().MakeDirectory(*Root, true) ||
            !FFileHelper::SaveStringToFile(Profile.ToString(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                &IFileManager::Get(), FILEWRITE_NoReplaceExisting)) Profile.Invalidate();
    }
    if (bPairTest)
    {
        FParse::Value(FCommandLine::Get(), TEXT("PairCapture="), Capture);
        if (FParse::Param(FCommandLine::Get(), TEXT("DorbitTenPilots"))) ExpectedPilots = 10;
        if (!IsWingman()) FrameMs.Reserve(90 * 60);
    }
}

#if WITH_EDITOR
FFlightLink::FFlightLink(const FString& InEndpoint, const FString& PilotFile) : Endpoint(InEndpoint)
{
    bIssued = true;
    bCredentialReady = !PilotFile.IsEmpty() && LoadPilotCredential(PilotFile, Credential);
}
#endif

FFlightLink::~FFlightLink()
{
    if (IsInGameThread()) ClearViews();
    OPENSSL_cleanse(Credential.verifier.data(), Credential.verifier.size());
}

bool FFlightLink::IsWingman()
{
    static const bool bWingman = FParse::Param(FCommandLine::Get(), TEXT("DorbitWingman")) &&
        FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
    return bWingman;
}

DorbitFlight::Input FFlightLink::Follow(const DorbitFlight::Snapshot& State, bool bPairOnly)
{
    // Both pilots fly through the same command protocol. The server owns motion and collisions.
    const DorbitFlight::Ship* Self = nullptr;
    const DorbitFlight::Ship* Leader = nullptr;
    for (const auto& Ship : State.ships)
    {
        if (!Ship.id) continue;
        if (Ship.id == State.owner) Self = &Ship;
        else if (!Leader && (!bPairOnly || &Ship == &State.ships[1])) Leader = &Ship;
    }
    DorbitFlight::Input Command;
    if (!Self || !Leader) return Command;
    Command.life = Self->life;
    Command.pitch = Leader->pitch;
    Command.yaw = Leader->yaw;
    const FRotator Facing(Command.pitch, Command.yaw, 0.);
    const FVector Offset = Facing.RotateVector(FVector(0., Self < Leader ? -480. : 480., 0.));
    const FVector Error = Offset + FVector(Leader->x - Self->x, Leader->y - Self->y, Leader->z - Self->z);
    const FVector LeaderSpeed(Leader->vx, Leader->vy, Leader->vz);
    const FVector Closing = FVector(Self->vx, Self->vy, Self->vz) - LeaderSpeed;
    const FVector Braking = Closing * (Closing.Size() / 12000.); // v² / (2 * 60 m/s²)
    const FVector LocalDemand = Facing.UnrotateVector(LeaderSpeed + (Error - Braking) * 1.6);
    // Coast inside a small dead band to avoid toggling thrust at rest.
    auto Axis = [](double Demand) -> int8 { return Demand > 100. ? 1 : Demand < -100. ? -1 : 0; };
    Command.forward = Axis(LocalDemand.X);
    Command.right = Axis(LocalDemand.Y);
    Command.up = Axis(LocalDemand.Z);
    Command.cruise = Leader->cruising && LocalDemand.X > 0.;
    Command.boost = !Command.cruise && (Leader->boost || Error.SizeSquared() > 1500. * 1500.);
    return Command;
}

void FFlightLink::Connect()
{
#if !UE_BUILD_SHIPPING
    bClosedAfterProof = false;
#endif
    ConnectedAt = LastPacket = FPlatformTime::Seconds();
    FString Host, PortText;
    int32 Port = 0;
    ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
    if (!Sockets || !Endpoint.Split(TEXT(":"), &Host, &PortText) || !PortText.IsNumeric() ||
        !LexTryParseString(Port, *PortText) || Port < 1 || Port > 65535)
    {
        UE_LOG(LogFlightLink, Error, TEXT("Use -FlightServer=IPv4:port"));
        Disconnect();
        return;
    }
    TSharedRef<FInternetAddr> Address = Sockets->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
    bool bValid = false;
    Address->SetIp(*Host, bValid);
    Address->SetPort(Port);
    Socket = Sockets->CreateUniqueSocket(NAME_Stream, TEXT("Dorbit flight"), FNetworkProtocolTypes::IPv4);
    if (!bValid || !Socket || !Socket->SetNonBlocking() || !Socket->SetNoDelay() || !Socket->Connect(*Address))
        Disconnect();
}

void FFlightLink::ClearViews()
{
    for (auto& View : Views)
    {
        if (View.Mesh.IsValid()) View.Mesh->DestroyComponent();
        View = {};
    }
    if (RemoteJets.IsValid()) RemoteJets->DestroyComponent();
    RemoteJets.Reset();
    RemoteDrives.Reset();
}

void FFlightLink::Disconnect(bool bPlanned)
{
    if (bPairTest && !bPlanned)
    {
        UE_LOG(LogFlightLink, Error, TEXT("Unexpected pair disconnect"));
        FPlatformMisc::RequestExit(false);
    }
    if (!bPlanned) UE_LOG(LogFlightLink, Warning, TEXT("Flight server connection closed"));
    Socket.Reset();
    ClearViews();
    Pilots = Received = 0;
    SentThrough = 0;
    Outgoing.Reset();
    Owner = {};
    Receiving = World = {};
    Network = {};
    bReportedNetwork = false;
    Delayed.entries.clear();
    bConnected = false;
    bProofSent = false;
    ProofBytes = 0;
    Challenge = {};
    Response = {};
    RetryAt = FPlatformTime::Seconds() + 1.;
}

FString FFlightLink::Status() const
{
    if (bIssued)
    {
        if (!bCredentialReady) return TEXT("Cannot read pilot credential    /    Check DORBIT_PILOT_FILE");
        if (!Socket && RetryAt) return TEXT("Join failed    /    Check server, pilot file or existing login    /    Retrying");
        if (!World.owner) return TEXT("Authenticating pilot");
    }
    else if (!Profile.IsValid()) return TEXT("Cannot open server profile key");
    if (!WarmupFrames && !Socket) return TEXT("Disconnected    /    Retrying connection");
    if (!World.owner) return TEXT("Connecting to flight server");
    return FString::Printf(TEXT("Online    /    Pilot %u    /    %d in sector"), World.owner, Pilots);
}

FString FFlightLink::Diagnostics() const
{
    if (!bNetStats || !Network.samples) return {};
    return FString::Printf(TEXT("%sACK %.0f ms    Jitter %.0f ms    Pending %d    Correction %.2f m    Snaps %u"),
        Simulation.active() ? TEXT("SIM    ") : TEXT(""), Network.ackMs, Network.jitterMs,
        Owner.size, Network.correction, Network.snaps) +
        FString::Printf(TEXT("    Projection %.0f ms    Remote gap %.2f m"), Network.projectionMs, Network.gap);
}

void FFlightLink::ReportNetwork()
{
    if (!bNetStats || bReportedNetwork) return;
    bReportedNetwork = true;
    if (Network.largest > 0.)
    {
        const auto& Peak = Network.peak;
        UE_LOG(LogFlightLink, Display, TEXT("DORBIT_CORRECTION pilot=%u metres=%.3f tick=%u tick_delta=%u ack=%u ack_delta=%u pending=%d replay_speed_mps=%.2f"),
            World.owner, Network.largest, Peak.tick, Peak.tickDelta, Peak.ack, Peak.ackDelta, Peak.pending, Peak.speed);
    }
    UE_LOG(LogFlightLink, Display, TEXT("DORBIT_NETWORK pilot=%u lag=%d jitter=%d stall=%d snapshots=%u acks=%u mean_ack_ms=%.2f max_jitter_ms=%.2f peak_pending=%d max_correction_m=%.3f snaps=%u remote_samples=%u max_gap_m=%.3f stalls_up=%u stalls_down=%u"),
        World.owner, Simulation.lag, Simulation.jitter, Simulation.stall, Network.snapshots, Network.samples,
        Network.samples ? Network.sumMs / Network.samples : 0., Network.worstJitterMs, Network.peakPending,
        Network.largest, Network.snaps, Network.remoteFrames, Network.largestGap, Network.up.stalls, Network.down.stalls);
}

bool FFlightLink::AcceptSnapshot(const DorbitFlight::Snapshot& Incoming, double Now, DorbitFlight::Field Field)
{
    if (Incoming.version != DorbitFlight::Version || !Incoming.owner ||
        (World.owner && Incoming.owner != World.owner)) return false;
    const auto& Fight = Incoming.encounter;
    uint32 MapId = DorbitFlight::SectorRoutes::None;
    for (const auto& Ship : Incoming.ships)
    {
        if (!Ship.id) continue;
        if (!DorbitFlight::rosterSize(Ship.map) ||
            Ship.jumpCooldown > DorbitFlight::SectorRoutes::StabilizingTicks ||
            (MapId != DorbitFlight::SectorRoutes::None && MapId != Ship.map)) return false;
        MapId = Ship.map;
    }
    if (!DorbitFlight::validRoster(Fight, MapId) || !Fight.trade.valid(Incoming.owner)) return false;
    for (const auto& Unit : Fight.contacts)
    {
        if (!Unit.warning) continue;
        if (!Unit.available() || Unit.target != Incoming.owner ||
            (Unit.phase != DorbitFlight::LancePhase::WindUp && Unit.phase != DorbitFlight::LancePhase::Locked))
            return false;
        const auto Attack = DorbitFlight::ContactCatalog[uint32(Unit.species)].attack;
        if (Attack == DorbitFlight::AttackKind::Laser) return false;
        if (Unit.phase == DorbitFlight::LancePhase::Locked &&
            (Unit.warning > 24 || (Attack != DorbitFlight::AttackKind::Burst && Fight.signals.locked != Unit.id)))
            return false;
    }
    for (int32 I = 0; I < DorbitFlight::Capacity; ++I)
    {
        const auto& Source = Fight.signals.weapons[I];
        const auto& Ship = Incoming.ships[I];
        if (!Source.shooter) continue;
        if (Source.shooter != Ship.id || Source.life != Ship.life || Ship.rescue || Ship.docked) return false;
        const auto& Pulse = Source.events[0];
        if (Pulse.target && Ship.id != Incoming.owner && Fight.signals.tick - Pulse.tick > 10) return false;
        // A hit can retire a target in the firing tick. Keep the flash,
        // but an active trajectory must still be tracking a live contact.
        for (const auto& Event : Source.events)
            if (Event.target)
            {
                const auto& Target = Fight.contacts[Event.target - 1];
                if (Target.returning || (Event.active && !Target.available())) return false;
            }
    }
    if (Fight.repairing > 1 || !DorbitFlight::finitePoint(Fight.projectile) || Fight.inFlight > 20 || Fight.loaded > Fight.capacity || Fight.capacity > 5 ||
        !DorbitFlight::finitePoint(Fight.target) || !DorbitFlight::finitePoint(Fight.bolt) || !DorbitFlight::finitePoint(Fight.drop) ||
        !FMath::IsFinite(Fight.hull) || !FMath::IsFinite(Fight.shield) ||
        !FMath::IsFinite(Fight.pilotHull) || !FMath::IsFinite(Fight.pilotShield) ||
        Fight.respawn < 0 || Fight.respawn > DorbitFlight::rosterSlot(MapId, 0).stats().respawn || Fight.rescue < 0 || Fight.rescue > 180) return false;
    const DorbitFlight::Ship* Self = nullptr;
    Pilots = 0;
    for (const auto& Ship : Incoming.ships)
    {
        if (!Ship.id) continue;
        if (!FMath::IsFinite(Ship.x) || !FMath::IsFinite(Ship.y) || !FMath::IsFinite(Ship.z) ||
            !FMath::IsFinite(Ship.yaw) || !FMath::IsFinite(Ship.pitch) || !FMath::IsFinite(Ship.energy) ||
            !FMath::IsFinite(Ship.vx) || !FMath::IsFinite(Ship.vy) || !FMath::IsFinite(Ship.vz)) return false;
        ++Pilots;
        if (!FMath::IsFinite(Ship.budget) || Ship.budget < 0 || Ship.budget > DorbitFlight::TurnLimit ||
            FMath::Abs(Ship.pitch) > DorbitFlight::PitchLimit || FMath::Abs(Ship.yaw) > 180.f ||
            Ship.model >= DorbitFlight::ShipCatalog.size() ||
            Ship.speed < DorbitFlight::ShipCatalog[Ship.model].speed * 100 ||
            Ship.speed > (DorbitFlight::ShipCatalog[Ship.model].speed + 11 * DorbitFlight::ShipCatalog[Ship.model].generators) * 120 ||
            Ship.energy < 0 || Ship.energy > 100 || Ship.boost > 1 || Ship.cruising > 1 || Ship.braking > 1 ||
            Ship.burst > 18 || Ship.cooldown > 150 || Ship.velocity().squared() > 60000. * 60000.) return false;
        if (Ship.id == Incoming.owner)
        {
            if (Self || !DorbitFlight::validOwner(Fight, Ship)) return false;
            Self = &Ship;
        }
    }
    const auto Predicted = Owner.ship.position();
    const auto Smoothed = Predicted + Owner.offset;
    const bool bContinuous = Owner.ship.id && Owner.ship.life == Fight.life;
    if (!Self || Self->life != Fight.life || Incoming.ack > SentThrough ||
        !Owner.reconcile(*Self, Incoming.ack, DorbitFlight::sectorField(MapId, Field),
            Fight.boosts.groups[DorbitFlight::EngineBoost], DorbitFlight::shipStats(DorbitFlight::ownerProfile(Fight)).generators)) return false;
    if (bPairTest)
    {
        // Empty authority, wingman first. The player reconnects in slot one
        // before the launcher adds any traffic. Never substitute another ship.
        if (Self != &Incoming.ships[IsWingman() ? 0 : 1]) return false;
        const auto& Partner = Fight.signals.weapons[IsWingman() ? 1 : 0];
        if (Partner.shooter)
        {
            bSawPartnerPulse |= Partner.events[0].target == 1;
            bSawPartnerRocket |= Partner.events[1].target == 1 && Partner.events[1].active;
        }
        if (PairPassed && !IsWingman())
        {
            for (int32 I = 0; I < ExpectedPilots; ++I)
                if (!Incoming.ships[I].id || Incoming.ships[I].id != World.ships[I].id) return false;
        }
    }
    if (!World.owner) UE_LOG(LogFlightLink, Display, TEXT("Joined as pilot %u"), Incoming.owner);
    if (bNetStats) Network.accept(Now, Owner, bContinuous, Predicted, Smoothed, Fight.campaign.tick);
    LastPacket = Now;
    World = Incoming;
    return true;
}

bool FFlightLink::Authenticate()
{
    if (!ProofBytes)
    {
        if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::Zero())) return true;
        int32 Bytes = 0;
        if (!Socket->Recv(reinterpret_cast<uint8*>(&Challenge) + Received, int32(sizeof(Challenge)) - Received, Bytes)
            || Bytes <= 0) return false;
        Received += Bytes;
        if (Received < int32(sizeof(Challenge))) return true;
        if (!DorbitFlight::PilotAccess::answer(Credential, Challenge, Response)) return false;
        Received = 0;
        ProofBytes = sizeof(Response);
    }
    if (!Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::Zero())) return true;
    int32 Bytes = 0;
    if (!Socket->Send(reinterpret_cast<const uint8*>(&Response) + sizeof(Response) - ProofBytes, ProofBytes, Bytes)
        || Bytes <= 0) return false;
    ProofBytes -= Bytes;
    bProofSent = !ProofBytes;
    return true;
}

bool FFlightLink::Exchange(double Now, DorbitFlight::Field Field)
{
    if (bIssued && !World.owner && Now - ConnectedAt >= DorbitFlight::PilotAccess::TimeoutSeconds) return false;
    if (!bConnected)
    {
        const auto State = Socket->GetConnectionState();
        if (State == SCS_ConnectionError) return false;
        if (State != SCS_Connected) return Now - ConnectedAt < 15.;
        bConnected = true;
    }
    if (bIssued && !bProofSent) return Authenticate();
    const int32 Eligible = Simulation.active() ?
        Network.eligible(Now, SentThrough, Owner.sequence, Outgoing.Num()) : Outgoing.Num();
    if (Eligible < 0) return false;
    if (Eligible && Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::Zero()))
    {
        int32 Bytes = 0;
        if (!Socket->Send(Outgoing.GetData(), Eligible, Bytes) || Bytes <= 0) return false;
        Outgoing.RemoveAt(0, Bytes, EAllowShrinking::No);
        SentThrough = Owner.sequence - FMath::DivideAndRoundUp(Outgoing.Num(), int32(sizeof(DorbitFlight::Input)));
    }
#if WITH_EDITOR
    // Leave the invitation acknowledgement on the socket until F7 has
    // closed the panel, even when the authority is on this machine.
    if (bDeferTradeSnapshots) return Now - LastPacket <= 15.;
#endif
    for (int32 I = 0; I < 16 && Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::Zero()); ++I)
    {
        int32 Bytes = 0;
        const bool bRead = Socket->Recv(reinterpret_cast<uint8*>(&Receiving) + Received, sizeof(Receiving) - Received, Bytes);
        if (!bRead || Bytes <= 0)
        {
#if !UE_BUILD_SHIPPING
            // The issued server closes without a rejection packet. Exclude timeouts,
            // would-block, partial snapshots and failures after a successful join.
            bClosedAfterProof = !bRead && !Bytes && bProofSent && !Received && !World.owner;
#endif
            return false;
        }
        Received += Bytes;
        if (Received == sizeof(Receiving))
        {
            if (Simulation.active() && World.owner)
            {
                if (!Delayed.push(Network.down.schedule(Now, Simulation), Receiving)) return false;
            }
            else if (!AcceptSnapshot(Receiving, Now, Field)) return false;
            Received = 0;
        }
    }
    if (!Delayed.entries.empty())
    {
        DorbitFlight::Snapshot Packet;
        while (Delayed.pop(Now, Packet))
            if (!AcceptSnapshot(Packet, Now, Field)) return false;
    }
    // A long rendering stall can leave valid snapshots queued on the socket.
    return Now - LastPacket <= (World.owner ? 15. : 60.);
}

bool FFlightLink::IsFormationFrame(const FImage& Frame, FIntPoint Player, FIntPoint Wingman)
{
    if (Frame.SizeX != 1920 || Frame.SizeY != 1080 || Frame.Format != ERawImageFormat::BGRA8) return false;
    const auto Pixels = Frame.AsBGRA8();
    auto Brightness = [&](int32 X, int32 Y)
    {
        const auto& Pixel = Pixels[Y * Frame.SizeX + X];
        return FMath::Max3(Pixel.R, Pixel.G, Pixel.B);
    };
    // A black viewport can already contain a fully rendered HUD. Sample broad
    // areas of the docks away from the top and bottom instrument strips.
    for (int32 Left : {240, 1380})
    {
        int32 Lit = 0;
        for (int32 Y = 304; Y < 656; Y += 16)
            for (int32 X = Left; X < Left + 304; X += 16)
                Lit += Brightness(X, Y) > 20;
        if (Lit < 140) return false; // One third of 19 x 22 samples.
    }
    // Require distinct, in-frame projections with detail around both hulls.
    if (FMath::Abs(Player.X - Wingman.X) < 128) return false;
    for (const FIntPoint Centre : {Player, Wingman})
    {
        if (Centre.X < 64 || Centre.Y < 64 || Centre.X >= Frame.SizeX - 64 || Centre.Y >= Frame.SizeY - 64)
            return false;
        int32 Dark = 0, Bright = 0;
        for (int32 Y = Centre.Y - 64; Y < Centre.Y + 64; Y += 4)
            for (int32 X = Centre.X - 64; X < Centre.X + 64; X += 4)
            {
                const auto Value = Brightness(X, Y);
                Dark += Value < 72;
                Bright += Value > 96;
            }
        if (Dark < 16 || Bright < 16) return false;
    }
    return true;
}

void FFlightLink::CaptureFormation(AFlightPilot& Pilot, const UStaticMeshComponent& Hull, const UStaticMeshComponent& Remote)
{
    if (FScreenshotRequest::IsScreenshotRequested()) return;
    // The launcher adds its eight traffic pilots as soon as Formation.png
    // exists. Keep it private until a completed frame passes verification.
    const FString Probe = FPaths::ChangeExtension(Capture, TEXT("pending.png"));
    if (FormationFrames == 20)
    {
        FImage Frame;
        TArray64<uint8> Encoded;
        if (FFileHelper::LoadFileToArray(Encoded, *Probe) && !Encoded.IsEmpty() &&
            FImageUtils::DecompressImage(Encoded.GetData(), Encoded.Num(), Frame) &&
            IsFormationFrame(Frame, PlayerPixel, WingmanPixel) &&
            IFileManager::Get().Move(*Capture, *Probe))
        {
            bCaptured = true;
            UE_LOG(LogFlightLink, Display, TEXT("DORBIT_FORMATION_OK"));
            UE_LOG(LogFlightLink, Display, TEXT("DORBIT_CAPTURE elapsed_ms=%.3f"),
                (FPlatformTime::Seconds() - CaptureStarted) * 1000.);
            return;
        }
        UE_LOG(LogFlightLink, Warning, TEXT("Formation not visible yet, retrying before departure"));
        FormationFrames = 0;
    }
    if (!Hull.IsVisible() || !Remote.IsVisible() || !Hull.GetStaticMesh() ||
        Hull.GetLastRenderTimeOnScreen() <= 0.f || Remote.GetLastRenderTimeOnScreen() <= 0.f) return;
    auto* PC = CastChecked<APlayerController>(Pilot.GetController());
    FVector2D Local, Other;
    if (!PC->ProjectWorldLocationToScreen(Hull.GetComponentLocation(), Local, true) ||
        !PC->ProjectWorldLocationToScreen(Remote.GetComponentLocation(), Other, true)) return;
    if (++FormationFrames < 20) return;
    PlayerPixel = Local.IntPoint();
    WingmanPixel = Other.IntPoint();
    CaptureStarted = FPlatformTime::Seconds();
    FScreenshotRequest::RequestScreenshot(Probe, false, false);
}

void FFlightLink::Update(AFlightPilot& Pilot, UStaticMeshComponent& Hull, FWaymarkDrive& Drive,
    DorbitFlight::Input Command, DorbitFlight::Field Field, float Seconds)
{
    if (bIssued ? !bCredentialReady : !Profile.IsValid()) return;
    if (WarmupFrames > 0 && --WarmupFrames > 0) return;
    const double Now = FPlatformTime::Seconds();
    if (!PairStarted) PairStarted = Now;
    if (bTestRoute && PreviousPilot)
    {
        if (Drive.Navigator.enabled() || !Pilot.GetActorRotation().Equals(FRotator(8., 37., 0.), .01))
        {
            UE_LOG(LogFlightLink, Error, TEXT("Link loss retained guidance or reset the camera"));
            FPlatformMisc::RequestExit(false);
            return;
        }
        bTestRoute = false;
        Pilot.SetActorRotation(FRotator::ZeroRotator);
    }
    if (!Socket)
    {
        if (Now < RetryAt) return;
        Connect();
        if (!Socket) return;
    }
    if (bPairTest && Now - PairStarted > 90.)
    {
        UE_LOG(LogFlightLink, Error, TEXT("Timed out waiting for the hunt and return to station"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    if (IsWingman()) Command = Follow(World, bPairTest);
    if (bPairTest && World.owner)
    {
        const auto& Fight = World.encounter;
        // A private check starts with fresh test IDs. Buy and fit a second laser
        // through the normal command path before leaving station protection.
        if (Fight.revision == 1 && !BoughtAt) BoughtAt = Now;
        if (Fight.revision == 0 || (Fight.revision == 1 && Now - BoughtAt > .25))
        {
            Command.action = Fight.revision == 0 ? 2 : 3;
            Command.request = Fight.handled + 1;
            Command.transaction = Fight.revision + 1;
        }
        if (!IsWingman()) Command.forward = !FightPassed && bCaptured && Pilots == ExpectedPilots &&
            Fight.revision == 2 && Owner.ship.x < 15300;
        if (Owner.ship.x >= 16000 && Fight.revision == 2 && !Fight.kills)
        {
            Command.fire = 1;
            Command.target = 1;
            Command.encounter = Fight.encounter;
            if (Fight.rockets[0] == 100)
            {
                Command.weapon = 1;
                Command.rocketTarget = 1;
                Command.rocketLife = Fight.encounter;
                Command.press = Fight.handledPress + 1;
            }
        }
        if (Fight.kills == 1 && Fight.credits == 8750 && Fight.share == 750 &&
            Fight.shots && Fight.rockets[0] == 99 && Fight.rounds == 10000 - 2 * int(Fight.shots) && !FightPassed)
        {
            FightPassed = Now;
            if (!IsWingman())
            {
                Drive.Destination = 0;
                Drive.Target = DorbitFlight::Outpost01;
                Drive.Navigator.start(Owner.ship, 0, true);
            }
            UE_LOG(LogFlightLink, Display, TEXT("DORBIT_HUNT_OK pilot=%u share=%d shots=%u rounds=%d pilots=%d remote_pulse=%d remote_rocket=%d"),
                World.owner, Fight.share, Fight.shots, Fight.rounds, Pilots, int32(bSawPartnerPulse), int32(bSawPartnerRocket));
        }
    }
    if (bIssued) FMemory::Memzero(Command.profile);
    else FMemory::Memcpy(Command.profile, &Profile, sizeof(Command.profile));
    // The first authoritative snapshot acknowledges login. Wait for it before
    // predicting or sending inputs on an issued connection.
    if (bConnected && (!bIssued || World.owner))
    {
        for (int32 Step = Drive.Steps(Seconds); Step > 0; --Step)
        {
            Command.evade = Drive.ConsumeEvade();
            Drive.Guide(Command, Owner.ship, DorbitFlight::sectorField(Owner.ship.map, Field));
            const auto Before = Owner.ship.position() + Owner.offset;
            const auto Sample = Owner.predict(Command, DorbitFlight::sectorField(Owner.ship.map, Field));
            const auto Delta = Owner.ship.position() + Owner.offset - Before;
            Drive.StepDelta = FVector(Delta.x, Delta.y, Delta.z);
            if (bNetStats) Network.record(Now, Sample.sequence, World.owner ? Simulation : DorbitFlight::FlightNetwork::Options{});
            Outgoing.Append(reinterpret_cast<const uint8*>(&Sample), sizeof(Sample));
        }
    }
    if (Outgoing.Num() > int32(sizeof(Command)) * DorbitFlight::Prediction::History || !Exchange(Now, Field))
    {
        Disconnect();
        Drive = {};
        return;
    }
    if (!World.owner) return;
    if (bPairTest && !IsWingman() && !PreviousPilot)
    {
        // Lose the real socket on a guided frame with a non-default view.
        if (!bTestRoute)
        {
            Drive.Ship = Owner.ship;
            Drive.Destination = 1;
            Drive.Target = DorbitFlight::OuterPatrolGate;
            Drive.Navigator.start(Owner.ship, 1, false);
            Pilot.SetActorRotation(FRotator(8., 37., 0.));
            bTestRoute = true;
            return;
        }
        if (!Drive.Navigator.enabled())
        {
            UE_LOG(LogFlightLink, Error, TEXT("Missing guidance before planned disconnect"));
            FPlatformMisc::RequestExit(false);
            return;
        }
        PreviousPilot = World.owner;
        Disconnect(true);
        Drive = {};
        return;
    }
    // Report the rejoined player's startup separately. This includes the
    // synchronous formation capture before both pilots have moved.
    if (bPairTest && !PairPassed && !IsWingman())
    {
        if (LastFrame) FrameMs.Add((Now - LastFrame) * 1000.);
        LastFrame = Now;
    }
    // Advance the presentation by at most one server tick between updates.
    const double Age = FMath::Clamp(Now - LastPacket, 0., .05);
    if (bNetStats) Network.frame(Age);
    bool bSelfMoved = false, bOtherMoved = false;
    const auto* Sector = !IsWingman() && FApp::CanEverRender() ? Pilot.GetFlightSector().Get() : nullptr;
    RemoteDrives.Reset();
    if (Sector)
    {
        const auto* PC = Cast<APlayerController>(Pilot.GetController());
        RemoteDrives.Camera = PC && PC->PlayerCameraManager ?
            PC->PlayerCameraManager->GetCameraLocation() : Pilot.GetActorLocation();
    }
    for (int32 I = 0; I < DorbitFlight::Capacity; ++I)
    {
        const auto& Ship = World.ships[I];
        auto& View = Views[I];
        const FVector Target = FVector(Ship.x, Ship.y, Ship.z) + FVector(Ship.vx, Ship.vy, Ship.vz) * Age;
        const bool bNew = View.Id != Ship.id;
        if (bNew)
        {
            if (View.Mesh.IsValid()) View.Mesh->DestroyComponent();
            View = {nullptr, Ship.id, Target};
        }
        if (!Ship.id) continue;
        if (Ship.id == World.owner)
        {
            if (Drive.Ship.life != Owner.ship.life) Drive.StepDelta = {};
            Drive.Ship = Owner.ship;
            Drive.VisualOffset = FVector(Owner.offset.x, Owner.offset.y, Owner.offset.z);
            Pilot.SetActorLocation(Drive.Position());
            bSelfMoved = Ship.x - View.Start.X > 1500. && World.ack > 0 && World.owner != PreviousPilot;
            continue;
        }
        if (IsWingman())
        {
            bOtherMoved |= I == 1 && Target.X - View.Start.X > 1500.;
            continue;
        }
        if (bNew)
        {
            auto* Remote = NewObject<UStaticMeshComponent>(&Pilot);
            Remote->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Remote->SetWorldLocation(Target);
            Remote->RegisterComponent();
            View.Mesh = Remote;
        }
        if (auto* Remote = View.Mesh.Get())
        {
            const bool bNewPose = View.Life != Ship.life || View.Map != Ship.map;
            if (bNewPose || View.Model != Ship.model) View.Throttle = 0.f;
            if (View.Model != Ship.model)
            {
                Remote->SetStaticMesh(AFlightPilot::LoadHull(Ship.model));
                View.Model = Ship.model;
            }
            Remote->SetVisibility(!Ship.rescue && !Ship.docked);
            Remote->SetWorldLocationAndRotation(bNewPose ? Target :
                FMath::VInterpTo(Remote->GetComponentLocation(), Target, Seconds, 16.f),
                FRotator(Ship.pitch, Ship.yaw, 0.));
            if (bNetStats && !bNewPose && Remote->IsVisible())
                Network.remote(FVector::Distance(Remote->GetComponentLocation(), Target));
            View.Life = Ship.life;
            View.Map = Ship.map;
            if (Sector && Remote->IsVisible() && Remote->GetStaticMesh() &&
                FVector::DistSquared(RemoteDrives.Camera, Remote->GetComponentLocation()) < FMath::Square(150000.))
            {
                const auto& Pose = Remote->GetComponentTransform();
                const FVector Nose = Pose.GetUnitAxis(EAxis::X);
                const double Forward = FVector::DotProduct(FVector(Ship.vx, Ship.vy, Ship.vz), Nose);
                View.Throttle = DorbitFlight::remoteThrottle(Ship, Forward, View.Throttle, Seconds);
                const auto Engine = DorbitFlight::Exhaust::ForHull(Ship.model);
                const auto RGB = Engine.Ion;
                const auto Hue = FLinearColor::FromSRGBColor(FColor(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB)));
                const float Boost = FMath::SmoothStep(.55f, 1.f, View.Throttle);
                const auto Light = Hue * (.23f + 2.17f * FMath::SmoothStep(0.f, .72f, View.Throttle));
                for (const auto& Port : Sector->GetExhausts(Ship.model))
                    RemoteDrives.Append(Pose.TransformPosition(Port.Origin), -Nose, Port.Radius * Engine.Width,
                        Engine.Extent(Port.Radius, FMath::Max(.12f, View.Throttle), Boost), Light);
            }
            else View.Throttle = 0.f;
            if (bPairTest && I == 0 && Remote->IsRegistered() && Remote->GetStaticMesh())
            {
                const FVector Position = Remote->GetComponentLocation();
                bOtherMoved |= Position.X - View.Start.X > 1500.;
                if (!bCaptured && !bNew && Pilots == 2 && !Capture.IsEmpty())
                    CaptureFormation(Pilot, Hull, *Remote);
            }
        }
    }
    if (Sector && !RemoteDrives.IsEmpty() && !RemoteJets.IsValid())
        RemoteJets = Sector->NewRemoteJets(Pilot);
    if (auto* Batch = RemoteJets.Get()) RemoteDrives.Flush(*Batch);
    if (bPairTest && !PairPassed && Pilots == ExpectedPilots && bSelfMoved && bOtherMoved)
    {
        UE_LOG(LogFlightLink, Display, TEXT("DORBIT_PAIR_OK pilot=%u pilots=%d ack=%u previous=%u"), World.owner, Pilots, World.ack, PreviousPilot);
        if (!IsWingman() && FrameMs.Num())
        {
            const auto Startup = DorbitFlight::summarizeTiming(FrameMs.GetData(), FrameMs.Num(), 50.);
            UE_LOG(LogFlightLink, Display, TEXT("DORBIT_PAIR_START frames=%d mean_ms=%.3f p99_ms=%.3f worst_ms=%.3f hitches_gt50ms=%d"),
                FrameMs.Num(), Startup.mean, Startup.p99, Startup.worst, Startup.over);
            FrameMs.Reset();
        }
        LastFrame = 0.;
        PairPassed = Now;
    }
    // Keep the formation at full load through the player's confirmed return.
    if (FightPassed && IsWingman() && !World.ships[1].id)
    {
        ReportNetwork();
        FPlatformMisc::RequestExit(false);
    }
    if (PairPassed && !IsWingman())
    {
        if (LastFrame) FrameMs.Add((Now - LastFrame) * 1000.);
        LastFrame = Now;
        if (Now - PairPassed >= 10. && FightPassed &&
            Drive.Navigator.status() == DorbitFlight::FlightAutopilot::Status::Arrived)
        {
            // Confirm the server saw the return, not just the predicted owner.
            for (const auto& Ship : World.ships)
            {
                if (Ship.id != World.owner) continue;
                if ((Ship.position() - DorbitFlight::Outpost01).squared() > 5200. * 5200. ||
                    Ship.velocity().squared() >= 100. * 100.) return;
                UE_LOG(LogFlightLink, Display, TEXT("DORBIT_RETURN_OK pilot=%u"), Ship.id);
            }
            ReportNetwork();
            const auto Stats = DorbitFlight::summarizeTiming(FrameMs.GetData(), FrameMs.Num(), 50.);
            UE_LOG(LogFlightLink, Display, TEXT("DORBIT_PAIR_FPS %.1f frames=%d mean_ms=%.3f p95_ms=%.3f p99_ms=%.3f worst_ms=%.3f hitches_gt50ms=%d"),
                1000. / Stats.mean, FrameMs.Num(), Stats.mean, Stats.p95, Stats.p99, Stats.worst, Stats.over);
            FPlatformMisc::RequestExit(false);
        }
    }
}
