#include "FlightPilot.h"
#include "FlightLayout.h"
#include "OrbitalHUD.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "SectorWorld.h"

void AFlightHUD::DrawGauge(const AFlightPilot& Pilot, const FBox2D& Area, float Scale,
    FLinearColor ShieldTint, FLinearColor IntegrityTint, const DorbitFlight::GeneratorStats& GeneratorStats)
{
    using FX = FFlightFeedback;
    const auto& Drive = Pilot.Drive;
    const auto& Fight = Pilot.Combat.View;
    const auto& ActiveHull = DorbitFlight::ShipCatalog[Fight.yard.active];
    const float ShieldLevel = Feedback.Shield.Target, HullLevel = Feedback.Hull.Target;
    const FOrbitalHUD Art{*this,*Canvas,Scale,InstrumentMask,LabelFont,KeyFont,Pilot.Menu.bSolidText};
    constexpr double Unit = 1.2;
    Scale *= float(Unit);
    const bool bShort = Area.GetSize().Y < 287.;
    const double Height = bShort ? Area.GetSize().Y/Unit-40. : 236.;
    const double Radius = Height*.5-6.;
    const double Pitch = FMath::Lerp(24.,38.,(Height-112.)/124.);
    const auto Dial = Area.Min/Unit+FVector2D(bShort ? Height*.5 : 136./Unit);
    const double X = Dial.X+Radius+(bShort ? 12. : 16.);
    const double Y = bShort ? Dial.Y-Pitch : Dial.Y-63.;
    const double TitleY = Y-(bShort ? 26. : 35.);
    {
        FPanelReveal Reveal(Art,Feedback.Reveal(FX::Ship),Dial);
        Art.Shade({X-11,TitleY-14},{144.,Pitch*2.+68.});
        Art.Glass({X-7,TitleY-10},{132,Pitch*2.+63.},.45f);
        {
            const double Ratio = Radius/112.;
            TGuardValue<float> DialScale(Scale,Scale*Ratio);
            const auto Centre = Dial/Ratio;
            Art.Dial(Centre,Feedback,Drive.Ship.energy,ShieldTint,IntegrityTint);
            if (auto* Icon = HullIcons[Fight.yard.active].Get())
                DrawTexture(Icon,(Centre.X-64)*Scale,(Centre.Y-64)*Scale,128*Scale,128*Scale,0,0,1,1);
        }
        Art.Stroke(Dial+Art.Ray(-.28*UE_DOUBLE_PI)*Radius,{X+118,TitleY+11.},Art.Line);
        const bool bDown = GeneratorStats.shield > 0. && Fight.pilotShield <= 0.;
        const bool bRegen = !bDown && Feedback.bShieldBroken && ShieldLevel < 1.f;
        const FString Name = HullLevel <= .30f ? FString(TEXT("HULL CRITICAL")) :
            bDown ? FString(TEXT("SHIELDS DOWN")) : bRegen ? FString(TEXT("SHIELD REGEN")) :
            FString(UTF8_TO_TCHAR(ActiveHull.name)).ToUpper();
        Art.Type(Name,{X,TitleY},HullLevel <= .30f ? IntegrityTint : bDown || bRegen ? ShieldTint : Art.Ink,
            16.,0.,2.,122.);
        const auto Vital = [&](double Row, float Fraction, float Value, FLinearColor Tint, bool bShield)
        {
            Art.Glyph({X+7,Row},7.5,bShield,Tint);
            const float Flash = (bShield ? Feedback.Shield : Feedback.Hull).Flash;
            const auto Lit = FMath::Lerp(Fraction > 0 ? Tint : Art.Muted,FLinearColor::White,Flash/.35f*.6f);
            Art.Type(FFlightLayout::Share(Fraction),{X+22,Row},Lit,24.,0.,0.,47.,true,GaugeFont);
            Art.Type(FText::AsNumber(FMath::RoundToInt(Value)).ToString(),{X+118,Row+4},Art.Ink,14.,1.,0.,45.);
        };
        Vital(Y,ShieldLevel,Fight.pilotShield,ShieldTint,true);
        Vital(Y+Pitch,HullLevel,Fight.pilotHull,IntegrityTint,false);
        for (double At : {X+2,X+8})
            for (double Side : {-6.,6.}) Art.Stroke({At,Y+Pitch*2+Side},{At+5,Y+Pitch*2},Art.Amber,2.);
        Art.Type(FString::Printf(TEXT("%.0f"),Drive.Ship.energy),{X+22,Y+Pitch*2},Art.Ink,24.,0.,0.,0.,true,GaugeFont);
        Art.Type(Drive.Ship.energy <= 1.f ? TEXT("REGEN") : TEXT("BOOST"),{X+118,Y+Pitch*2+4},Art.Muted,12.,1.,2.,0.,false);
    }
    const double SpeedY = Area.Max.Y/Unit-42.;
    FPanelReveal SpeedReveal(Art,Feedback.Reveal(FX::Speed),{X+70,SpeedY-2});
    Art.Glass({X,SpeedY-20},{137,58},.45f);
    Art.Type(FString::Printf(TEXT("%.0f"),Pilot.SpeedMetres()),{X+78,SpeedY},Art.Ink,38.,1.,0.,78.,true,SpeedFont);
    Art.Type(TEXT("m/s"),{X+84,SpeedY+9},Art.Muted);
    for (double Side : {-6.,6.}) Art.Stroke({X+126+Side,SpeedY+3},{X+126,SpeedY-6},Art.Ink,2.4);
    Art.Stroke({X+2,SpeedY+22},{X+128,SpeedY+22},Art.Line);
    Art.Stroke({X+128,SpeedY+22},{X+138,SpeedY+14},Art.Line);
    const float Top = Drive.Ship.cruising ? GeneratorStats.speed+240. : GeneratorStats.boost;
    Art.Stroke({X+2,SpeedY+22},{X+2+126*FMath::Clamp(float(Pilot.SpeedMetres()/Top),0.f,1.f),SpeedY+22},Art.Amber,2.);
    Art.Type(Drive.Ship.cruising ? TEXT("CRUISE") : Drive.Ship.boost ? TEXT("BOOSTING") : TEXT("FLIGHT ASSIST"),
        {X+4,SpeedY+32},Drive.Ship.cruising || Drive.Ship.boost ? Art.Amber : Art.Muted,12.,0.,2.,130.,false);
}

void AFlightHUD::DrawWingman(const AFlightPilot& Pilot, const FOrbitalHUD& Art, FVector2D At, double Width,
    const FString& Heading, FLinearColor Violet, FLinearColor ShieldTint, bool bNotice)
{
    const auto& Wing = *Pilot.Escort;
    const auto& Bot = Pilot.Solo->pilot(Wing.Slot);
    const bool bExtra = Wing.receiptTicks || bNotice;
    const FVector2D Size(Width,bExtra ? 137. : 110.);
    Art.Glass(At,Size,.85f);
    Art.Type(Heading,At+FVector2D(14.,16.),Violet,18.,0.,1.5,Width-28.);
    Art.Stroke(At+FVector2D(14.,30.),At+FVector2D(Width-14.,30.),Art.Line);
    const auto Vital = [&](double Y, double Amount, double Maximum, bool bShield)
    {
        const auto Tint = bShield ? ShieldTint : Pilot.Menu.Tint(FFlightMenu::ERole::Station,Art.Mint);
        const auto Start = At+FVector2D(38.,Y);
        const double Length = Width-128.;
        Art.Glyph(At+FVector2D(21.,Y),7.5,bShield,Tint);
        Art.Stroke(Start,Start+FVector2D(Length,0.),Art.Line,6.);
        Art.Stroke(Start,Start+FVector2D(Length*FMath::Clamp(Amount/FMath::Max(1.,Maximum),0.,1.),0.),Tint,6.);
        Art.Type(FText::AsNumber(FMath::RoundToInt(Amount)).ToString(),At+FVector2D(Width-14.,Y),Art.Ink,17.,1.,0.,70.);
    };
    Vital(46.,Bot.shield,Bot.boosts.stats(Bot.baseStats).shield,true);
    Vital(68.,Bot.hull,Bot.maximumHull(),false);
    Art.Type(FString::Printf(TEXT("ROUNDS   %d"),Bot.rounds),At+FVector2D(14.,92.),Art.Muted,16.,0.,1.);
    if (bExtra)
        Art.Type(bNotice && !Wing.receiptTicks ? FString(TEXT("Join multiplayer to fly with other pilots.")) :
            Wing.reward ? FString::Printf(TEXT("AI assist    +%d CR"), Wing.reward) :
            FString(TEXT("Bot kill alone    /    Deal damage to earn credits and loot")),
            At+FVector2D(14.,119.),Violet,16.,0.,0.,Width-28.,false);
}
