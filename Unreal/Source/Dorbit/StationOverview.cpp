#include "FlightPilot.h"
#include "StationKit.h"
#include "FlightLink.h"
#include "FlightReports.h"
#include "PilotAccount.h"
#include "StationComparison.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/ConfigCacheIni.h"
#include "CanvasTypes.h"
#include "Scalability.h"
#include "RHIGPUReadback.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "Math/Float16Color.h"

// Sample the actual inverse-opacity mask, including gaps between nacelles.
// Only the render command owns the readback. The pointer never waits for it.
struct FStationHullProbe
{
    TUniquePtr<FRHIGPUTextureReadback> Read;
    uint64 Pending=0;
    TAtomic<uint64> Last{0};
};

static bool OverConsoleHull(TSharedPtr<FStationHullProbe,ESPMode::ThreadSafe>& Probe,
    UTextureRenderTarget2D& Image,uint32 Model,int U,int V)
{
    if (U<0 || U>=Image.SizeX || V<0 || V>=Image.SizeY) return false;
    auto* Resource=Image.GameThread_GetRenderTargetResource();
    if (!Resource) return false;
    if (!Probe) Probe=MakeShared<FStationHullProbe,ESPMode::ThreadSafe>();
    const uint64 Key=(uint64(Model+1)<<32)|(uint64(V)<<16)|uint64(U);
    ENQUEUE_RENDER_COMMAND(StationHullMask)([Probe,Resource,Key,U,V](FRHICommandListImmediate& Cmd)
    {
        if (!Probe->Read) Probe->Read=MakeUnique<FRHIGPUTextureReadback>(TEXT("StationHullMask"));
        if (Probe->Pending)
        {
            if (!Probe->Read->IsReady()) return;
            int32 Pitch=0;
            const auto* Pixel=static_cast<const FFloat16Color*>(Probe->Read->Lock(Pitch));
            Probe->Last.Store(Pixel && Pixel->A.GetFloat()<.5f ? Probe->Pending : 0);
            Probe->Read->Unlock();
            Probe->Pending=0;
        }
        auto* Tex=Resource->GetRenderTargetTexture().GetReference();
        if (!Tex) return;
        Cmd.Transition(FRHITransitionInfo(Tex,ERHIAccess::Unknown,ERHIAccess::CopySrc));
        Probe->Read->EnqueueCopy(Cmd,Tex,FIntVector(U,V,0),0,FIntVector(1,1,1));
        Cmd.Transition(FRHITransitionInfo(Tex,ERHIAccess::CopySrc,ERHIAccess::SRVMask));
        Probe->Pending=Key;
    });
    const uint64 Hit=Probe->Last.Load();
    return Hit>>32==Key>>32 && FMath::Abs(int(Hit&65535)-U)<10 && FMath::Abs(int((Hit>>16)&65535)-V)<10;
}

#if WITH_EDITOR
// Gallery only. Isolate the two extra Canvas draws between GPU timestamps.
// RQT_AbsoluteTime is reported in microseconds on the trial's D3D12 backend.
static void MeasureConsoleDeck(FCanvas& Target,int Width,int Page,TFunctionRef<void()> Draw)
{
    Target.Flush_GameThread(true);
    auto Start=RHICreateRenderQuery(RQT_AbsoluteTime);
    auto End=RHICreateRenderQuery(RQT_AbsoluteTime);
    ENQUEUE_RENDER_COMMAND(StationDeckBegin)([Start](FRHICommandListImmediate& Cmd)
    {
        Cmd.EndRenderQuery(Start);
    });
    const double Begin=FPlatformTime::Seconds();
    Draw();
    const double CPUms=1000.*(FPlatformTime::Seconds()-Begin);
    Target.Flush_GameThread(true);
    ENQUEUE_RENDER_COMMAND(StationDeckEnd)([Start,End,Width,Page,CPUms](FRHICommandListImmediate& Cmd)
    {
        Cmd.EndRenderQuery(End);
        Cmd.ImmediateFlush(EImmediateFlushType::FlushRHIThread);
        uint64 A=0,B=0;
        if (RHIGetRenderQueryResult(Start,A,true) && RHIGetRenderQueryResult(End,B,true) && B>=A)
            UE_LOG(LogTemp,Display,TEXT("DORBIT_FLOOR width=%d page=%d cpu_ms=%.5f gpu_us=%llu"),Width,Page,CPUms,B-A);
    });
}
#endif

void AFlightHUD::DrawConsoleShip(AFlightPilot& P,FStationKit& K)
{
    if (!P.ViewerImage || P.ViewerPage!=P.ConsolePage()) return;
    if (!ConsoleShip)
        ConsoleShip = UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Trial/M_ConsoleShip.M_ConsoleShip")),this);
    if (!ConsoleShip) return;
    ConsoleShip->SetTextureParameterValue(TEXT("Capture"),P.ViewerImage);
    if (P.Hangar)
    {
        DrawMaterial(ConsoleShip,(313.+K.Shift)*K.Scale,285.*K.Scale,658.*K.Scale,398.*K.Scale,0,0,1,1);
        return;
    }
    const bool Home=P.ConsolePage()==Station::Overview;
    const bool Yard=P.ConsolePage()==int(EServicePanel::Shipyard);
    const double W=Home ? 1020 : Yard ? 1000 : 594;
    const double X=Home ? 1175 : Yard ? 817 : 642, Y=Home ? 553 : Yard ? 477 : 484;
    const double H=W*820./1200., Shadow=Y+(Home ? 82. : Yard ? 207. : 124.)*FMath::Min(P.ViewerZoom,1.15);
    DrawTexture(K.Mask,(X-W*.53+K.Shift)*K.Scale,(Shadow-W*.12)*K.Scale,1.06*W*K.Scale,.24*W*K.Scale,
        2./512.,.5+2./512.,252./512.,252./512.,K.Hex(0x000000,.9*K.Opacity));
    const auto& Fx=P.Console;
    if ((Home || Yard) && P.Deck.Quality!=0 && P.Deck.FXLevel!=0 && Scalability::GetQualityLevels().EffectsQuality>0)
    {
        if (!ConsoleReflection)
            ConsoleReflection=UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/Trial/M_ConsoleReflection.M_ConsoleReflection")),this);
        const auto DrawFloor=[&]()
        {
            DrawTexture(K.Mask,(X-W*.34+K.Shift)*K.Scale,(Shadow-W*.042)*K.Scale,.68*W*K.Scale,.084*W*K.Scale,
                2./512.,.5+2./512.,252./512.,252./512.,K.Hex(0x000000,.78*K.Opacity));
            if (!ConsoleReflection) return;
            const double Top=Shadow-10., Height=Home ? 142. : FMath::Min(155.,833.-Top);
            ConsoleReflection->SetTextureParameterValue(TEXT("Capture"),P.ViewerImage);
            ConsoleReflection->SetScalarParameterValue(TEXT("Contact"),.5+(Top-Y)/H);
            DrawMaterial(ConsoleReflection,(X-W*.5+K.Shift)*K.Scale,Top*K.Scale,W*K.Scale,Height*K.Scale,0,0,1,1);
        };
#if WITH_EDITOR
        if ((Fx.shot==0 || Fx.shot==1) && GSupportsTimestampRenderQueries)
            MeasureConsoleDeck(*Canvas->Canvas,Canvas->SizeX,Fx.shot,DrawFloor);
        else
#endif
            DrawFloor();
    }
    DrawMaterial(ConsoleShip,(X-W*.5+K.Shift)*K.Scale,(Y-H*.5)*K.Scale,W*K.Scale,H*K.Scale,0,0,1,1);
    if ((Home || Yard) && Fx.hover<0 && !Fx.keyboard && !P.Menu.Pad.bActive && !P.bTurningHull &&
        Station::viewport(P.ConsolePage()).contains(Fx.mouseX,Fx.mouseY) &&
        OverConsoleHull(HullProbe,*P.ViewerImage,P.ViewerModel,
            FMath::FloorToInt((.5+(Fx.mouseX-X-K.Shift)/W)*P.ViewerImage->SizeX),
            FMath::FloorToInt((.5+(Fx.mouseY-Y)/H)*P.ViewerImage->SizeY)))
    {
        const double Left=Home ? 1169. : 700., Top=Home ? 348. : 137.;
        K.Plate({Left,Top,584,42},K.Header,K.Amber.CopyWithNewOpacity(.55f));
        K.Text(TEXT("Drag to rotate your ship. Scroll to zoom. Double-click to reset the view."),
            Left+17,Top+21,K.Ink,20,0,0,550);
    }
}

void AFlightHUD::DrawOverview(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    using Stage = FFirstFlight::EStage;
    const auto& V = P.Combat.View;
    const auto& Trade=V.trade;
    const auto* Mission=V.campaign.state.current();
    const auto& Model=ShipCatalog[V.yard.active];
    const auto Fit=shipLoadout(ownerProfile(V),V.yard.active);
    const auto Stats=Comparison::stats(ownerProfile(V),V.yard.active,Fit,V.engineering.fitted[V.yard.active],true);
    const bool Resume = P.FirstFlight.Stage==Stage::Flying || P.FirstFlight.Stage==Stage::Unavailable ||
        (P.Link && P.FirstFlight.Stage==Stage::Fresh && !P.Drive.Ship.docked);
    const bool Busy = P.bSaveError || P.Action || P.Weapon || V.rescue;
    const bool Invite = Trade.partner && !Trade.invitation && !Trade.joined;
    const auto& Fx=P.Console;
    DrawConsoleShip(P,K);
    for (int I=0;I<80;++I)
        K.Box({264.+I*6,94,6,986},K.Hex(0x060b10,.57*(1-I/80.)));
    K.Box({312,323,4,125},K.Amber);
    K.Text(TEXT("ACTIVE SHIP"),340,330,K.Amber,17,0,5,0,true);
    K.Text(FString(UTF8_TO_TCHAR(Model.name)).ToUpper(),336,376,K.Ink,58,0,6,540,true);
    const FString Status=P.bSaveError ? TEXT("SAVE FAILED") : V.rescue ? TEXT("AWAITING RESCUE") :
        Busy ? TEXT("WAITING FOR STATION") : Resume ? P.Link ? TEXT("ONLINE IN FLIGHT") :
        TEXT("GUEST PAUSED") : TEXT("READY IN HANGAR");
    const auto Light=Busy ? K.Amber : K.Ready;
    K.Box({340,414,32.+Status.Len()*10.5,28},Light.CopyWithNewOpacity(.1f));
    K.Box({340,414,3,28},Light);
    K.Text(Status,352,428,Light,16,0,2.4,0,true);
    const auto Report=FlightReports::Pending();
    if (Report!=FlightReports::Notice::None)
    {
        K.Glass({310,110,740,84});
        K.Text(TEXT("Previous session ended unexpectedly"),330,132,K.Amber,22);
        K.Text(Report==FlightReports::Notice::Saved ? TEXT("UTC times saved locally in DorbitUE / Reports / LastSession.txt") :
            TEXT("Could not save a local report."),330,165,K.Ink,19);
        K.Text(P.Menu.Pad.bActive ? TEXT("X   Dismiss") : TEXT("D   Dismiss"),1022,132,K.Muted,19,1);
    }
    K.Glass({291,876,1075,149});
    K.Section(TEXT("SHIP SPECIFICATIONS"),312,904,1213);
    K.Box({312,925,67,4},K.Amber);
    K.Text(P.Menu.Pad.bActive ? TEXT("SERVICES") : TEXT("B   SERVICES"),1337,904,K.Muted,16,1,2,115);
    const auto Stat = [&](int I,const TCHAR* Icon,const TCHAR* Label,const FString& Value)
    {
        const double X=322.+I*209.;
        if (I) K.Box({X-15,954,1,48},K.LineColor);
        K.Image(Icon,{X,959,32,32},K.Muted);
        K.Text(Value,X+45,966,K.Ink,29,0,0,142,true);
        K.Text(Label,X+45,996,K.Muted,16,0,2.5);
    };
    Stat(0,TEXT("hull"),TEXT("HULL"),K.Number(V.pilotHull));
    Stat(1,TEXT("shield"),TEXT("SHIELD"),K.Number(V.pilotShield));
    Stat(2,TEXT("damage"),TEXT("DAMAGE"),K.Number(Stats.damage));
    Stat(3,TEXT("speed"),TEXT("CRUISE"),K.Number(Stats.generators.speed)+TEXT(" m/s"));
    Stat(4,TEXT("cargo"),TEXT("CARGO"),K.Number(V.cargo)+TEXT(" / ")+K.Number(shipHold(V)));
    K.Plate({1380,797,513,66},K.Hex(0x0d151a),K.LineColor);
    if (P.Link)
    {
        K.Text(Invite ? TEXT("REVIEW INVITATION") : TEXT("PLAYER TRADE"),1400,817,K.Ink,22,0,2,0,true);
        K.Text(Invite ? FString::Printf(TEXT("Pilot %u is waiting"),Trade.partner) :
            P.Drive.Ship.docked ? TEXT("Exchange equipment with a pilot") : TEXT("Dock to trade"),1400,843,K.Muted,17);
        K.Text(P.Menu.Pad.bActive ? TEXT("LT") : TEXT("F8"),1866,829,K.Amber,21,1);
    }
    else
    {
        bool On=true;
        if (P.Escort) On=P.Escort->enabled;
        else if (!P.Menu.Path.IsEmpty()) GConfig->GetBool(TEXT("Dorbit.Offline"),TEXT("Wingman"),On,GGameUserSettingsIni);
        K.Text(TEXT("AI WINGMAN"),1400,817,K.Ink,22,0,2,0,true);
        K.Text(On ? TEXT("AI ESCORT AT YOUR SIDE") : TEXT("FLY WITHOUT AN ESCORT"),1400,843,K.Muted,16,0,1.8);
        const auto Color=On ? K.Amber : K.Muted;
        const double A=1822, B=1873;
        for (int I=-13;I<=13;++I)
        {
            const double D=FMath::Sqrt(169.-I*I);
            K.Box({A+13-D,830.+I,B-A-26+2*D,1},Color.CopyWithNewOpacity(FMath::Abs(I)>=12 ? .9f : .22f));
            K.Box({A+13-D,830.+I,2,1},Color);
            K.Box({B-15+D,830.+I,2,1},Color);
            if (FMath::Abs(I)<=8)
            {
                const double Radius=FMath::Sqrt(64.-I*I);
                K.Box({(On ? B-13 : A+13)-Radius,830.+I,2*Radius,1},Color);
            }
        }
    }
    const auto R=P.ConsoleControls().find(Station::Start);
    const auto Fill=Busy ? K.Hex(0x1a242c) : Fx.glow.to==R && Fx.glow.opacity.target ?
        K.Hex(Fx.glow.flash(Fx.now,K.Reduced)>.4 ? 0xe97600 : 0xffa32b) : K.Amber;
    const auto Face=Busy ? K.Disabled : K.Black;
    if (!Busy)
        for (int I=14;I>0;--I) K.Plate({1380.-I,876.-I,513.+2*I,149.+2*I},
            FLinearColor::Transparent,K.Amber.CopyWithNewOpacity(.22*(15-I)/14),20+I,true);
    K.Plate(R,Fill,Fill,20,true);
    K.Text(Busy ? TEXT("WAIT") : Resume ? TEXT("RESUME") : TEXT("START"),1586,940,Face,64,.5,8,325,true);
    K.Line(1725,941,1780,941,Face,5);
    K.Line(1766,929,1780,941,Face,4);
    K.Line(1766,953,1780,941,Face,4);
    K.Text(Busy ? Status : Resume ? TEXT("CONTINUE FLIGHT") : TEXT("LAUNCH FROM OUTPOST 01"),
        1636,988,Face,17,.5,3.8,450,true);
    K.Text(Mission ? FString(TEXT("L   "))+UTF8_TO_TCHAR(Mission->title)+TEXT("   /   ")+UTF8_TO_TCHAR(Mission->objective) :
        FString(TEXT("Campaign complete")),312,1050,K.Muted,18,0,0,1036);
    K.Text(P.Link ? P.MainMenu.Endpoint() : FString(TEXT("OFFLINE GUEST")),1390,1050,K.Muted,16,0,2);
    K.Text(K.Number(V.lasers)+TEXT(" lasers   /   ")+K.Number(V.rounds)+TEXT(" rounds"),1890,1050,K.Muted,17,1);
}

void AFlightHUD::DrawConnection(AFlightPilot& P,FStationKit& K)
{
    using Page=FFlightLaunch::EPage;
    const auto& M=P.MainMenu;
    const auto C=P.ConsoleControls();
    const bool Pad=P.Menu.Pad.bActive;
    const bool Reset=M.Page==Page::ConfirmReset;
    const bool Waiting=M.Page==Page::Connecting;
    const bool Address=M.Page==Page::Address;
    K.Title(TEXT("SYSTEM"),Address || Waiting ? TEXT("CONNECTION") : Reset ? TEXT("RESET GUEST") : TEXT("QUIT DORBIT"));
    K.Glass({632,269,900,520});
    K.Section(Address || Waiting ? TEXT("PRIVATE MULTIPLAYER") : Reset ? TEXT("REPLACE OFFLINE PROGRESS?") :
        TEXT("END SESSION?"),670,320,1494);
    if (Address)
    {
        for (int I=0;I<2;++I)
        {
            const auto R=C.find(Station::Field+I);
            K.Tile(R,M.Row==I);
            K.Text(I ? TEXT("TCP PORT") : TEXT("IPv4"),R.x+20,R.y+32,K.Muted,20,0,2);
            const auto& Value=I ? M.Port : M.Host;
            K.Text(Value.IsEmpty() ? FString(TEXT("_")) : Value,R.x+225,R.y+32,K.Ink,31);
        }
        K.Button(C.find(Station::Connect),TEXT("Connect"),true);
        K.Button(C.find(Station::Back),TEXT("Back"));
        K.Text(TEXT("Set DORBIT_PILOT_FILE before launch. Use a trusted LAN or VPN. Traffic is unencrypted."),
            670,722,K.Muted,20,0,0,824);
        K.Text(Pad ? FString::Printf(TEXT("Left / Right    Digit %d      X    Enter digit      RB    Dot      Y    Erase      A    Next      B    Back"),M.AddressDigit) :
            FString(TEXT("Type to replace      Backspace to edit      Delete to clear      Esc to go back")),670,756,K.Ink,19);
    }
    else
    {
        K.Text(Waiting ? M.Endpoint() : Reset ? TEXT("All guest progression will restart.") :
            P.Link ? TEXT("Your private pilot will disconnect.") : TEXT("Leave the game?"),670,415,K.Ink,32);
        K.Text(Waiting ? TEXT("Authenticating pilot. Press Esc to cancel.") : Reset ?
            TEXT("A backup stays in Offline. Private pilots are unaffected.") :
            TEXT("Only saved progress carries over to the next session."),670,466,K.Muted,23);
        K.Button(C.find(Station::Field),Waiting ? TEXT("Cancel connection") : Reset ? TEXT("Keep current guest") : TEXT("Keep playing"));
        if (!Waiting)
        {
            K.Button(C.find(Station::Port),Reset ? TEXT("Start new guest") : TEXT("Quit to desktop"),true);
            K.Text(TEXT("Confirm within five seconds. Esc cancels."),670,699,K.Amber,20);
        }
    }
}
