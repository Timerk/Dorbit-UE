#include "OrbitalFeedback.h"
#include "FlightContactHUD.h"
#include "FlightMenu.h"
#include "OrbitalHUD.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"

void FFlightFeedback::FMeter::Update(float Fraction, float Delta, bool bSnap, bool bShield)
{
    Fraction = FMath::Clamp(Fraction,0.f,1.f);
    if (bSnap)
    {
        *this = {};
        Target = Shown = Ghost = Fraction;
        return;
    }
    Since += Delta;
    if (Fraction < Target-.0005f)
    {
        Hold = .45f;
        if (!Fraction) Broken = .9f;
        if (!Fraction || (Target-Fraction >= .004f && Since >= .25f))
        {
            Flash = .35f;
            Since = 0;
        }
    }
    Target = Fraction;
    if (Target > 0) Broken = 0;
    Shown = FMath::Min(Target,Shown+Delta*FMath::Max(.6f,(Target-Shown)*8.f));
    if (Hold > 0) Hold = FMath::Max(0.f,Hold-Delta);
    else Ghost -= Delta*.9f;
    Ghost = FMath::Max(Shown,Ghost);
    if (bShield && !Target) Ghost = Hold = 0;
    Flash = FMath::Max(0.f,Flash-Delta);
    Broken = FMath::Max(0.f,Broken-Delta);
}

void FFlightFeedback::Spawn(const DorbitFlight::ContactView& Unit, float Loss, float Maximum, bool bLocked, bool bHull)
{
    int32 Lane = 0;
    FNumber* Newest = nullptr;
    for (auto& N : Numbers)
        if (N.Age >= 0 && N.Owner == Unit.id && N.Life == Unit.life)
        {
            ++Lane;
            if (!Newest || N.Age < Newest->Age) Newest = &N;
        }
    if (!Newest || Newest->Age >= .25f)
    {
        if (Newest) Newest->Fade = Newest->Age;
        Newest = &Numbers[Next];
        Next = (Next+1)%UE_ARRAY_COUNT(Numbers);
        Newest->Age = Newest->Loss = 0;
        Newest->Fade = Lifetime;
        Newest->Owner = Unit.id;
        Newest->Life = Unit.life;
        Newest->Lane = Lane;
        Newest->bLock = bLocked;
        Newest->bHull = false;
        Newest->Maximum = Maximum;
    }
    Newest->Point = FVector(Unit.position.x,Unit.position.y,Unit.position.z);
    Newest->Loss += Loss;
    Newest->Digits = FString::FromInt(FMath::RoundToInt(Newest->Loss));
    Newest->Pop = 0;
    Newest->bHull |= bHull;
    Newest->bKill = Unit.respawn != 0;
    if (bLocked)
    {
        HitTarget = Unit.id;
        Hit = HitTime;
    }
    if (Unit.respawn)
    {
        KillPoint = Newest->Point;
        Kill = KillTime;
        if (bLocked)
        {
            ConfirmationPoint = KillPoint;
            Confirmation = KillTime;
        }
        if (Unit.share || bLocked)
        {
            const auto& Stats = DorbitFlight::ContactCatalog[uint32(Unit.species)];
            Receipt = FString(UTF8_TO_TCHAR(Stats.model))+TEXT(" destroyed");
            if (Unit.share) Receipt += FString::Printf(TEXT(" / +%u CR"),Unit.share);
            PaidContact = Unit.id;
            Toast = 7.f;
        }
    }
}

void FFlightFeedback::Update(const DorbitFlight::EncounterView& View, uint32 Sector, uint32 Selected,
    float ShieldLevel, float HullLevel, float Delta, bool bReduce)
{
    const bool bEnter = !bFlying || Map != Sector || Life != View.life;
    const bool bReset = bEnter || bPaused || View.rescue;
    bFlying = !View.rescue;
    Map = Sector;
    Life = View.life;
    bReduced = bReduce;
    Clock += Delta;
    if (bEnter) Intro = 0;
    Intro = bReduced ? 1.2f : FMath::Min(1.2f,Intro+Delta);
    if (bReset)
    {
        for (auto& N : Numbers) N.Age = -1;
        Toast = Hit = Kill = Confirmation = 0;
        bShieldBroken = false;
    }
    Shield.Update(ShieldLevel,Delta,bReset || bReduced,true);
    Hull.Update(HullLevel,Delta,bReset || bReduced,false);
    if (ShieldLevel >= 1.f) bShieldBroken = false;
    if (ShieldLevel <= 0.f) bShieldBroken = true;
    for (int32 I=0; I<UE_ARRAY_COUNT(Health); ++I)
    {
        const auto& Unit = View.contacts[I];
        auto& Old = Health[I];
        if (!bReset && Old.bAlive && Old.Id == Unit.id && Old.Life == Unit.life && !Unit.returning)
        {
            const float Body = FMath::Max(0.f,Old.Hull-Unit.hull);
            const float Loss = Body+FMath::Max(0.f,Old.Shield-Unit.shield);
            if (Loss >= .5f)
            {
                const auto& Stats = DorbitFlight::ContactCatalog[uint32(Unit.species)];
                const double Factor = Unit.species == DorbitFlight::Species::Harbinger ?
                    DorbitFlight::Assault::durability(View.assault.pilots) : 1.;
                Spawn(Unit,Loss,(Stats.shield+Stats.hull)*Factor,
                    Unit.id == Selected || (Unit.respawn && Unit.id == Lock),Body > .5f);
            }
        }
        Old = {Unit.id,Unit.life,Unit.shield,Unit.hull,Unit.available()};
    }
    Lock = Selected;
    bPaused = false;
    for (auto& N : Numbers)
        if (N.Age >= 0)
        {
            N.Pop += Delta;
            N.Age += Delta;
            if (N.Age >= Lifetime) N.Age = -1;
        }
    for (float* Timer : {&Hit,&Kill,&Confirmation,&Toast}) *Timer = FMath::Max(0.f,*Timer-Delta);
}

float FFlightFeedback::Reveal(EPanel Panel) const
{
    if (bReduced || !bFlying || Intro >= 1.2f) return 1.f;
    return 1.f-FMath::Pow(1.f-FMath::Clamp((Intro-.07f*int32(Panel))/.42f,0.f,1.f),4.f);
}

float FFlightFeedback::Settle(ENotice Notice)
{
    if (!Seen[Notice] || Clock-Seen[Notice] > .25f) Appeared[Notice] = Clock;
    Seen[Notice] = Clock;
    return bReduced ? 1.f : 1.f-FMath::Pow(FMath::Max(0.f,1.f-(Clock-Appeared[Notice])/.32f),1.f/.3f);
}

FPanelReveal::FPanelReveal(const FOrbitalHUD& Art, float Amount, FVector2D Centre, bool bNotice)
    : Canvas(*Art.Canvas.Canvas), Before(Canvas.AlphaModulate), bMoving(Amount < 1.f)
{
    if (!bMoving) return;
    Canvas.AlphaModulate *= Amount;
    const FVector2D Half(Art.Canvas.SizeX*.5,Art.Canvas.SizeY*.5);
    const auto Offset = Centre*Art.Scale-Half;
    const bool bMiddle = !bNotice && FMath::Abs(Offset.X) < Half.X*.30;
    const FVector Edge = bMiddle ? FVector(0.,FMath::Sign(Offset.Y),0.) : FVector(FMath::Sign(Offset.X),0.,0.);
    Canvas.PushRelativeTransform(FTranslationMatrix(Edge*((bNotice ? 48. : 43.2)*(1.-Amount)*Art.Scale)));
}

FPanelReveal::~FPanelReveal()
{
    if (bMoving)
    {
        Canvas.PopTransform();
        Canvas.AlphaModulate = Before;
    }
}

void FFlightFeedback::Draw(const FOrbitalHUD& Art, APlayerController& PC, const FFlightMenu& Options,
    FlightContactHUD::FBounds& Reserved) const
{
    constexpr double Unit = 1.2;
    const FVector2D Screen(Art.Canvas.SizeX/Art.Scale,Art.Canvas.SizeY/Art.Scale);
    const auto Project = [&](const FVector& World, FVector2D& At)
    {
        if (!PC.ProjectWorldLocationToScreen(World,At,true)) return false;
        At /= Art.Scale;
        return At.X >= 0 && At.Y >= 0 && At.X < Screen.X && At.Y < Screen.Y;
    };
    FVector2D At;
    if (Kill > 0 && Project(KillPoint,At))
    {
        const float Fade = bReduced ? 1.f : Kill/KillTime;
        const auto Cross = Options.Tint(FFlightMenu::ERole::Hostile,Art.Danger).CopyWithNewOpacity(Fade);
        Art.Arc(At,(bReduced ? 52. : 52.-34.*Fade)*Unit,0.,2.*UE_DOUBLE_PI,Art.Amber.CopyWithNewOpacity(.8f*Fade),2.*Unit);
        for (int32 I=0; I<4; ++I)
        {
            const auto Axis = Art.Ray((I+.5)*UE_DOUBLE_PI*.5)*Unit;
            Art.Stroke(At+Axis*8.,At+Axis*20.,Cross,3.*Unit);
        }
    }
    if (Confirmation > 0 && Project(ConfirmationPoint,At))
    {
        const float Fade = bReduced ? 1.f : FMath::Min(1.f,Confirmation/.15f);
        const FVector2D Half(63,15);
        FVector2D Centre;
        if (FlightContactHUD::Place(At,35.,Half,Screen,Reserved,Centre))
        {
            Art.Plate(Centre-Half,Half*2.,6.,Art.Shadow.CopyWithNewOpacity(.9f*Fade),Art.Line.CopyWithNewOpacity(Fade));
            Art.Type(TEXT("DESTROYED"),Centre,Art.Amber.CopyWithNewOpacity(Fade),18.,.5,1.);
            Reserved.Emplace(Centre-Half,Centre+Half);
        }
    }
    static constexpr double Lanes[] = {0.,-26.,24.,-12.,14.,-34.};
    for (int32 I=0; I<UE_ARRAY_COUNT(Numbers); ++I)
    {
        const auto& N = Numbers[(Next+UE_ARRAY_COUNT(Numbers)-I-1)%UE_ARRAY_COUNT(Numbers)];
        if (N.Age < 0 || !Project(N.Point,At)) continue;
        const float T = N.Age/Lifetime;
        const float Weight = N.bKill ? 1.f : FMath::Min(1.f,N.Loss/FMath::Max(1.f,N.Maximum*.35f));
        const float Pop = bReduced ? 0.f : FMath::Max(0.f,1.f-N.Pop/.16f);
        const double Pixels = (N.bLock ? 22. : 15.)*Unit*(1.+.28*Weight+.12*N.bKill)*(1.+.45*Pop*Pop*Pop);
        const float Fade = bReduced ? float(N.Age <= N.Fade) :
            FMath::Min(1.f,N.Age/.04f)*(1.f-FMath::SmoothStep(.5f,1.f,T))*
            (1.f-FMath::Clamp((N.Age-N.Fade)/.04f,0.f,1.f));
        const float Alpha = Fade*(N.bLock ? 1.f : .6f);
        if (Alpha <= .001f) continue;
        const double Rise = bReduced ? .35 : T;
        At += FVector2D(Lanes[N.Lane%UE_ARRAY_COUNT(Lanes)]*(1.+.3*Rise),-30.-122.*Rise)*Unit;
        const FVector2D Half(.24*Pixels*N.Digits.Len()+4.,Pixels*.36+4.);
        for (int32 Step=0; Step<7; ++Step)
        {
            const FVector2D Centre = At-FVector2D(0.,Step*14.);
            if (Centre.Y < Half.Y || Centre.X < Half.X || Centre.X+Half.X > Screen.X ||
                !FlightContactHUD::Clear(Centre,Half,Reserved)) continue;
            const auto Base = N.bHull ? FLinearColor(FColor(255,179,64)) :
                Options.Tint(FFlightMenu::ERole::Pilot,FLinearColor(FColor(95,230,245)));
            const auto Fill = FMath::Lerp(Base,FLinearColor::White,.03f+.32f*Weight);
            Art.Mask(2,Centre,Half*1.9,Base.CopyWithNewOpacity(Alpha*(.10f+.14f*Weight)));
            Art.Type(N.Digits,Centre+FVector2D(1.,2.)*Unit,FLinearColor(0,0,0,Alpha*.6f),Pixels,.5);
            Art.Type(N.Digits,Centre,Fill.CopyWithNewOpacity(Alpha),Pixels,.5);
            Reserved.Emplace(Centre-Half,Centre+Half);
            break;
        }
    }
}

void FFlightFeedback::Rescue(const FOrbitalHUD& Art, int32 Ticks, FLinearColor Warning) const
{
    const FVector2D Centre(Art.Canvas.SizeX*.5/Art.Scale,Art.Canvas.SizeY*.5/Art.Scale);
    const auto At = Centre-FVector2D(252.,88.8);
    Art.HUD.DrawRect(Art.Shadow.CopyWithNewOpacity(.65f),0,0,Art.Canvas.SizeX,Art.Canvas.SizeY);
    Art.Plate(At,{504.,158.4},9.,Art.Shadow.CopyWithNewOpacity(.96f),Art.Line);
    const float Pulse = bReduced ? 1.f : .8f+.2f*FMath::Sin(Clock*2.f*UE_PI*.7f);
    Art.Stroke(At+FVector2D(9.,0.),At+FVector2D(504.,0.),Warning.CopyWithNewOpacity(Pulse),3.6);
    Art.Type(TEXT("RESCUE INBOUND"),At+FVector2D(252.,44.),Warning,38.4,.5);
    Art.Type(FString::Printf(TEXT("Returning to the outpost in %d..."),(Ticks+59)/60),
        At+FVector2D(252.,88.),Art.Ink,21.6,.5,0.,440.,false);
    for (int32 I=0; I<10; ++I)
    {
        const auto Start = At+FVector2D(33.6+I*43.68,123.6);
        Art.Stroke(Start,Start+FVector2D(41.,0.),Art.Line,7.2);
        Art.Stroke(Start,Start+FVector2D(41.*FMath::Clamp(10.-Ticks/18.-I,0.,1.),0.),Warning,7.2);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

void FFlightFeedback::Check(FAutomationTestBase& Test)
{
    FFlightFeedback History;
    DorbitFlight::EncounterView Snapshot;
    auto& Scout = Snapshot.contacts[0];
    Scout.id = Scout.life = 1;
    Scout.hull = 1000;
    Scout.shield = 500;
    const auto Step = [&](float Delta) { History.Update(Snapshot,0,1,1.f,1.f,Delta,false); };
    Step(.016f);
    Test.TestTrue(TEXT("Launch staggers instruments without a phantom hit"),
        !History.Next && History.Reveal(FFlightFeedback::Mission)>0 && History.Reveal(FFlightFeedback::Ammo)==0);
    Scout.shield -= 80;
    Step(.12f);
    Scout.hull -= 50;
    Step(.14f);
    Test.TestTrue(TEXT("One merged number, hull colour wins and pop restarts"),History.Next == 1 &&
        History.Numbers[0].Loss == 130 && History.Numbers[0].bHull && History.Numbers[0].Pop < .15f);
    Scout.hull -= 30;
    Step(.01f);
    Test.TestTrue(TEXT("Second volley takes another lane"),History.Next == 2 && History.Numbers[1].Lane == 1);
    History.bPaused = true;
    Scout.hull -= 500;
    Step(.02f);
    Test.TestTrue(TEXT("No accumulated damage after pause"),History.Next == 2 && History.Hit == 0);
    Scout.respawn = 1;
    Scout.share = 77;
    Scout.hull = 0;
    History.Update(Snapshot,0,0,.7f,1.f,.01f,false);
    Test.TestTrue(TEXT("A lost lock keeps the awarded share"),History.Confirmation>0 && History.Receipt.Contains(TEXT("+77 CR")));
    History.Update(Snapshot,1,0,.6f,1.f,.01f,false);
    Test.TestTrue(TEXT("A jump clears the previous sector"),!History.Kill && !History.Toast && History.Intro < .02f);
    Snapshot.rescue = 1;
    History.Update(Snapshot,1,0,0,0,.01f,false);
    Snapshot.rescue = 0;
    History.Update(Snapshot,1,0,1,1,.01f,false);
    Test.TestTrue(TEXT("Rescue restarts entrance with full meters"),History.Intro < .02f && History.Hull.Shown == 1);
    History.Update(Snapshot,1,0,.2f,.4f,.01f,true);
    Test.TestTrue(TEXT("Reduced motion settles all panels and bars"),History.Shield.Ghost == .2f &&
        !History.Hull.Flash && History.Reveal(FFlightFeedback::Ammo) == 1);
    FFlightFeedback::FMeter Bar;
    Bar.Update(.997f,.01f,false,true);
    Test.TestFalse(TEXT("Tiny losses never flash"),Bar.Flash>0);
    Bar.Update(.90f,.01f,false,true);
    Bar.Update(.86f,.1f,false,true);
    Test.TestTrue(TEXT("Consecutive hits share flash and hold high water"),Bar.Flash < .25f && Bar.Ghost == 1.f);
    Bar.Update(0,.01f,false,true);
    Test.TestTrue(TEXT("Break clears the shield trail"),Bar.Broken>0 && Bar.Ghost == 0);
}
#endif
