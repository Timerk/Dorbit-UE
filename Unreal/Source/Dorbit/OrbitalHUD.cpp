#include "OrbitalHUD.h"
#include "OrbitalFeedback.h"
#include "BatchedElements.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "TextureResource.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "GameFramework/HUD.h"
#include "Fonts/SlateFontInfo.h"

const FLinearColor FOrbitalHUD::Ink(FColor(227,237,247));
const FLinearColor FOrbitalHUD::Muted(FColor(147,165,181));
const FLinearColor FOrbitalHUD::Amber(FColor(255,136,11));
const FLinearColor FOrbitalHUD::Line(FColor(82,100,113));
const FLinearColor FOrbitalHUD::Cyan(FColor(102,226,238));
const FLinearColor FOrbitalHUD::Mint(FColor(106,233,187));
const FLinearColor FOrbitalHUD::Danger(FColor(255,129,118));
const FLinearColor FOrbitalHUD::Shadow(.0001f,.001f,.002f,.78f);

UFont* FOrbitalHUD::Font(UObject* Outer, bool bBold, int32 Points)
{
    UFont* Face = NewObject<UFont>(Outer, NAME_None, RF_Transient);
    Face->FontCacheType = EFontCacheType::Runtime;
    Face->LegacyFontSize = Points;
    const auto Path = FPaths::ProjectContentDir() / TEXT("Trial/Data/Fonts") /
        (bBold ? TEXT("Rajdhani-Bold.ttf") : TEXT("Rajdhani-SemiBold.ttf"));
    Face->GetMutableInternalCompositeFont() = FCompositeFont(NAME_None, Path,
        EFontHinting::AutoLight, EFontLoadingPolicy::LazyLoad);
    return Face;
}

// Four white alpha masks, shared by every instrument. A two-texel inset
// isolates the disk, feather, glow and stroke ramp under bilinear filtering.
UTexture2D* FOrbitalHUD::CreateMask()
{
    TArray64<uint8> Data;
    Data.Init(255,512*512*4);
    for (int32 Y=0; Y<256; ++Y)
        for (int32 X=0; X<256; ++X)
        {
            const double U = FMath::Abs((X-127.5)/126.), V = FMath::Abs((Y-127.5)/126.);
            const double R = FMath::Sqrt(U*U+V*V);
            const auto Alpha = [&](int32 Cell, double A)
            {
                const int32 Index = (Y+(Cell/2)*256)*512+X+(Cell%2)*256;
                Data[Index*4+3] = FMath::RoundToInt(FMath::Clamp(A,0.,1.)*255.);
            };
            Alpha(0,(1.-R)*126.);
            Alpha(1,(1.-FMath::SmoothStep(.36,1.,U))*(1.-FMath::SmoothStep(.35,1.,V)));
            Alpha(2,FMath::Square(FMath::Max(0.,1.-R)));
            // The stroke ramp occupies the centre column. Its outer
            // quarter holds a squared falloff for the low-hull warning.
            Alpha(3,U > .5 ? FMath::Square(FMath::Max(0.,2.-U*2.)) : 1.-V);
        }
    auto* Texture = UTexture2D::CreateTransient(512,512,PF_B8G8R8A8,NAME_None,Data);
    Texture->Filter = TF_Bilinear;
    Texture->NeverStream = true;
    Texture->UpdateResource();
    return Texture;
}

FVector2D FOrbitalHUD::Ray(double Radians)
{
    return {FMath::Cos(Radians),FMath::Sin(Radians)};
}

void FOrbitalHUD::Mask(int32 Cell, FVector2D Centre, FVector2D Half, FLinearColor Tint) const
{
    const auto At = (Centre-Half)*Scale;
    HUD.DrawTexture(Atlas,At.X,At.Y,Half.X*2*Scale,Half.Y*2*Scale,
        (Cell%2)*.5+2./512.,(Cell/2)*.5+2./512.,252./512.,252./512.,Tint);
}

void FOrbitalHUD::Shade(FVector2D At, FVector2D Size, float Opacity) const
{
    if (bSolid)
        HUD.DrawRect(Shadow.CopyWithNewOpacity(.97f),At.X*Scale,At.Y*Scale,Size.X*Scale,Size.Y*Scale);
    else Mask(1,At+Size*.5,Size*.77+FVector2D(8.),Shadow.CopyWithNewOpacity(Opacity));
}

void FOrbitalHUD::Glass(FVector2D At, FVector2D Size, float Opacity) const
{
    // A flat centre with a feather only at the four edges, even on long lines.
    const auto Tint = Shadow.CopyWithNewOpacity(bSolid ? .97f : Opacity);
    for (int32 I=0; I<3; ++I)
        for (int32 J=0; J<3; ++J)
        {
            const double X[] = {At.X-6.,At.X+6.,At.X+Size.X-6.,At.X+Size.X+6.};
            const double Y[] = {At.Y-6.,At.Y+6.,At.Y+Size.Y-6.,At.Y+Size.Y+6.};
            const double U[] = {0.,.24,.26,.50};
            HUD.DrawTexture(Atlas,X[I]*Scale,Y[J]*Scale,(X[I+1]-X[I])*Scale,(Y[J+1]-Y[J])*Scale,
                U[I]+.5,U[J],U[I+1]-U[I],U[J+1]-U[J],Tint);
        }
}

void FOrbitalHUD::Notice(FVector2D At, FVector2D Size, FLinearColor Accent, float Glow) const
{
    Mask(1,At+Size*.5,Size*.56+FVector2D(18.),Accent.CopyWithNewOpacity(.13f*Glow));
    Plate(At,Size,12.,Shadow.CopyWithNewOpacity(bSolid ? .98f : .85f),Line.CopyWithNewOpacity(.72f));
    Stroke(At+FVector2D(0.,7.),At+FVector2D(0.,Size.Y-7.),Accent,3.6);
}

namespace
{
// Keep every tick and arc on the same canvas transform and texture. Rotating
// individual canvas tiles would break batching for each spoke of the dial.
struct FInstrumentStrip
{
    FBatchedElements& Batch;
    const FTexture* Texture;
    FHitProxyId Hit;
    FLinearColor Color;
    double Inner, Outer;
    int32 Previous[4]{};
    bool bStarted = false;

    FInstrumentStrip(FCanvas& Canvas, const FTexture* InTexture, FLinearColor Tint, double Width)
        : Batch(*Canvas.GetBatchedElements(FCanvas::ET_Triangle,nullptr,InTexture,SE_BLEND_Translucent)),
          Texture(InTexture), Hit(Canvas.GetHitProxyId()), Color(Tint),
          Inner(FMath::Max(0.,Width*.5-.5)), Outer(Inner+1.)
    { Color.A *= Canvas.AlphaModulate; }

    void Section(FVector2D Centre, FVector2D Normal)
    {
        const double Distance[] = {-Outer,-Inner,Inner,Outer};
        int32 Last = 0;
        for (int32 I=0; I<4; ++I)
        {
            const auto P = Centre+Normal*Distance[I];
            const int32 Index = Batch.AddVertexf(FVector4f(P.X,P.Y,0.f,1.f),
                FVector2f(.75f,I == 0 || I == 3 ? .995f : .75f),Color,Hit);
            if (I && bStarted && (I!=2 || Inner>0.))
            {
                Batch.AddTriangle(Last,Previous[I],Index,Texture,SE_BLEND_Translucent);
                Batch.AddTriangle(Last,Index,Previous[I-1],Texture,SE_BLEND_Translucent);
            }
            Last = Previous[I];
            Previous[I] = Index;
        }
        bStarted = true;
    }
};
}

void FOrbitalHUD::Stroke(FVector2D A, FVector2D B, FLinearColor Tint, double Width) const
{
    const auto Axis = (B-A).GetSafeNormal();
    if (Axis.IsZero()) return;
    const FVector2D Normal(-Axis.Y,Axis.X);
    FInstrumentStrip Strip(*Canvas.Canvas,Atlas->GetResource(),Tint,Width*Scale);
    Strip.Section(A*Scale-Axis*.35,Normal);
    Strip.Section(B*Scale+Axis*.35,Normal);
}

void FOrbitalHUD::Arc(FVector2D C, double R, double Start, double Span, FLinearColor Tint, double Width) const
{
    if (FMath::Abs(Span)<.0001) return;
    const int32 Count = FMath::Max(1,FMath::CeilToInt(FMath::Abs(Span)*FMath::Sqrt(R*Scale*1.6)));
    FInstrumentStrip Strip(*Canvas.Canvas,Atlas->GetResource(),Tint,Width*Scale);
    for (int32 I=0; I<=Count; ++I)
    {
        const auto Axis = Ray(Start+Span*I/Count);
        Strip.Section((C+Axis*R)*Scale,Axis);
    }
}

void FOrbitalHUD::Plate(FVector2D At, FVector2D Size, double Cut, FLinearColor Fill, FLinearColor Rim, double Width) const
{
    const FVector2D Points[] = {{0.,Cut},{Cut,0.},{Size.X,0.},{Size.X,Size.Y-Cut},{Size.X-Cut,Size.Y},{0.,Size.Y}};
    auto* Texture = Atlas->GetResource();
    auto& Batch = *Canvas.Canvas->GetBatchedElements(FCanvas::ET_Triangle,nullptr,Texture,SE_BLEND_Translucent);
    int32 Index[6];
    Fill.A *= Canvas.Canvas->AlphaModulate;
    for (int32 I=0; I<6; ++I)
    {
        const auto Point = (At+Points[I])*Scale;
        Index[I] = Batch.AddVertexf(FVector4f(Point.X,Point.Y,0.f,1.f),FVector2f(.25f,.25f),Fill,Canvas.Canvas->GetHitProxyId());
        if (I >= 2) Batch.AddTriangle(Index[0],Index[I-1],Index[I],Texture,SE_BLEND_Translucent);
    }
    for (int32 I=0; I<6; ++I) Stroke(At+Points[I],At+Points[(I+1)%6],Rim,Width);
}

void FOrbitalHUD::Type(const FString& Text, FVector2D At, FLinearColor Tint, double Pixels,
    double Align, double Tracking, double Limit, bool bBold, UFont* Face) const
{
    if (Text.IsEmpty() || Canvas.Canvas->AlphaModulate <= .001f) return;
    if (!Face) Face = bBold ? Bold : Regular;
    // Rasterize each weight at the requested pixel size. Scaling a single
    // small glyph cache up to the lock title softens the vertical strokes.
    struct FRun : FCanvasTextStringViewItem
    {
        using FCanvasTextStringViewItem::FCanvasTextStringViewItem;
        using FCanvasTextStringViewItem::GetTextSize;
    };
    auto Info = Face->GetLegacySlateFontInfo();
    Info.Size = FMath::Max(1.,FMath::RoundToDouble(Pixels*Scale)*.75);
    if (Face != Bold && bBold && Pixels >= 36.) Info.SkewAmount = .10f;
    FRun Item(FVector2D::ZeroVector,FStringView(Text),Info,Tint);
    const auto Measured = Item.GetTextSize(1.f);
    const double Total = Measured.X+(Text.Len()-1)*Tracking*Scale;
    const double Fit = Limit > 0. && Total > Limit*Scale ? Limit*Scale/Total : 1.;
    At.X -= Align*Total*Fit/Scale;
    At.Y -= Measured.Y*.5/Scale;
    if (bSolid && Tint != FLinearColor::Black)
        Shade(At-FVector2D(2.,0.),{Total*Fit/Scale+4.,Measured.Y/Scale});
    Item.Scale.X = Fit;
    Item.bOutlined = Tint != FLinearColor::Black;
    Item.OutlineColor = Shadow.CopyWithNewOpacity(Shadow.A*Tint.A*Canvas.Canvas->AlphaModulate);
    const auto Draw = [&]()
    {
        Item.Position = {FMath::RoundToDouble(At.X*Scale),FMath::RoundToDouble(At.Y*Scale)};
        Canvas.DrawItem(Item);
    };
    if (!Tracking) return Draw();
    for (int32 I=0; I<Text.Len(); ++I)
    {
        Item.Text = FStringView(*Text+I,1);
        if (Text[I] != ' ') Draw();
        At.X += Item.GetTextSize(1.f).X/Scale+Tracking*Fit;
    }
}

void FOrbitalHUD::Glyph(FVector2D C, double R, bool bShield, FLinearColor Tint) const
{
    const FVector2D Shield[] = {{0.,-1.},{.78,-.72},{.72,.18},{0.,1.},{-.72,.18},{-.78,-.72}};
    const auto Vertex = [&](int32 I) { return C+(bShield ? Shield[I%6] : Ray((I/3.-.5)*UE_DOUBLE_PI))*R; };
    for (int32 I=0; I<6; ++I)
    {
        Stroke(Vertex(I),Vertex(I+1),Tint,1.8);
        if (!bShield && I%2) Stroke(C,Vertex(I),Tint,1.35);
    }
}

void FOrbitalHUD::Dial(FVector2D C, const FFlightFeedback& State, double Energy,
    FLinearColor ShieldTint, FLinearColor HullTint) const
{
    Mask(0,C,FVector2D(112.),Shadow.CopyWithNewOpacity(.90f));
    const auto Rim = State.Hull.Target <= .30f ? FMath::Lerp(Muted,HullTint,.55f) : Muted;
    Arc(C,112,0.,2*UE_DOUBLE_PI,Rim.CopyWithNewOpacity(.65f),1.4);
    Arc(C,112,1.05*UE_DOUBLE_PI,.4*UE_DOUBLE_PI,Ink.CopyWithNewOpacity(.55f),1.6);
    for (int32 I=0; I<60; ++I)
    {
        const auto Axis = Ray(I*UE_DOUBLE_PI/30.);
        Stroke(C+Axis*(I%5 ? 86. : 83.),C+Axis*89.,Line.CopyWithNewOpacity(I%5 ? .52f : .91f));
        if (I%15 == 7) Stroke(C+Axis*110.,C+Axis*115.,Muted);
    }
    const auto Gauge = [&](double Start, double Span, int32 Count, double Width, double Ratio, FLinearColor Tint, const FFlightFeedback::FMeter* Meter)
    {
        Start *= UE_DOUBLE_PI;
        Span *= UE_DOUBLE_PI;
        const double Step = Span/Count;
        const double Fill = FMath::Clamp(Ratio,0.,1.);
        const auto Track = FLinearColor(FColor(37,49,60));
        Arc(C,99,Start,Span,Track,Width);
        if (Meter)
        {
            if (Meter->Ghost > Fill)
                Arc(C,99,Start,Span*Meter->Ghost,FLinearColor(1.f,.85f,.69f,.5f),Width);
            if (Meter->Broken > 0) Arc(C,99,Start,Span,Tint.CopyWithNewOpacity(Meter->Broken/.9f*.6f),Width+6.);
            Tint = FMath::Lerp(Tint,FLinearColor::White,Meter->Flash/.35f*.5f);
        }
        if (Fill>0.) Arc(C,99,Start,Span*Fill,Tint,Width);
        for (int32 I=1; I<Count; ++I)
        {
            const auto Axis = Ray(Start+Step*I);
            Stroke(C+Axis*(99.-Width*.5),C+Axis*(99.+Width*.5),Shadow.CopyWithNewOpacity(.28f));
        }
        const auto Tip = Ray(Start+Span*Fill);
        if (Fill>0.) Stroke(C+Tip*(97.-Width*.5),C+Tip*(101.+Width*.5),Ink,2.);
    };
    Gauge(.8,.66,26,12,State.Shield.Shown,ShieldTint,&State.Shield);
    Gauge(.2,-.66,26,12,State.Hull.Shown,HullTint,&State.Hull);
    Gauge(.715,-.43,17,8,Energy*.01,Amber,nullptr);
    Glyph(C+FVector2D(-72.,68.),7.5,true,ShieldTint);
    Glyph(C+FVector2D(72.,68.),7.5,false,HullTint);
}

void FOrbitalHUD::Sight(FVector2D C, const FFlightFeedback& State, FLinearColor ShieldTint,
    FLinearColor HullTint, bool bBattle) const
{
    const double Hull = State.Hull.Shown, Shield = State.Shield.Shown;
    bBattle |= State.Shield.Flash > 0 || State.Hull.Flash > 0;
    if (bBattle || Shield < 1. || Hull < 1.)
    {
        const auto Half = [&](bool bLeft, double Fraction, FLinearColor Tint)
        {
            const double Start = bLeft ? UE_DOUBLE_PI-.74 : .74;
            const double Span = bLeft ? 1.48 : -1.48;
            const float Alpha = bBattle || Hull < .30 ? 1.f : .45f;
            Arc(C,64.,Start,Span,Shadow.CopyWithNewOpacity(Alpha*.74f),6.);
            Arc(C,64.,Start,Span,Muted.CopyWithNewOpacity(Alpha*.38f),3.5);
            const auto& Meter = bLeft ? State.Shield : State.Hull;
            if (Meter.Ghost > Fraction) Arc(C,64.,Start,Span*Meter.Ghost,FLinearColor(1.f,.85f,.69f,.55f*Alpha),3.5);
            Tint = FMath::Lerp(Tint,FLinearColor::White,.5f*Meter.Flash/.35f);
            Arc(C,64.,Start,Span*FMath::Clamp(Fraction,0.,1.),Tint.CopyWithNewOpacity(Alpha),3.5);
            for (double Angle : {Start,Start+Span})
                Stroke(C+Ray(Angle)*60.,C+Ray(Angle)*68.,Muted.CopyWithNewOpacity(Alpha));
            const auto At = C+FVector2D(bLeft ? -79. : 79.,0.);
            Mask(2,At,FVector2D(18.),Shadow);
            Glyph(At,6.6,bLeft,Tint.CopyWithNewOpacity(Alpha));
        };
        Half(true,Shield,ShieldTint);
        Half(false,Hull,HullTint);
    }
    for (int32 I=0; I<4; ++I)
    {
        const auto V=Ray(I*.5*UE_DOUBLE_PI);
        Stroke(C+V*4.,C+V*(bBattle ? 16. : 13.),Shadow,4.);
        Stroke(C+V*5.,C+V*12.,FLinearColor::White,2.);
        if (bBattle) Stroke(C+V*12.,C+V*15.,Amber,2.);
    }
    Mask(0,C,FVector2D(2.4),Shadow);
    Mask(0,C,FVector2D(1.3),FLinearColor::White);
}

void FOrbitalHUD::Critical(FVector2D Size, FLinearColor Tint, float Strength) const
{
    // Four trapezoids share their corners so a pulse never adds twice.
    const double Depth = Size.GetMin()*.16;
    auto* Texture = Atlas->GetResource();
    auto& Batch = *Canvas.Canvas->GetBatchedElements(FCanvas::ET_Triangle,nullptr,Texture,SE_BLEND_Translucent);
    int32 Vertex[8];
    for (int32 I=0; I<8; ++I)
    {
        const double D = I%2 ? Depth : 0.;
        const float X = ((I>=2 && I<6) ? Size.X-D : D)*Scale;
        const float Y = (I>=4 ? Size.Y-D : D)*Scale;
        Vertex[I] = Batch.AddVertexf(FVector4f(X,Y,0.f,1.f),FVector2f(.25f,.25f),
            Tint.CopyWithNewOpacity(I%2 ? 0.f : Strength),Canvas.Canvas->GetHitProxyId());
    }
    for (int32 I=0; I<8; I+=2)
    {
        Batch.AddTriangle(Vertex[I],Vertex[I+1],Vertex[(I+2)%8],Texture,SE_BLEND_Translucent);
        Batch.AddTriangle(Vertex[I+1],Vertex[(I+3)%8],Vertex[(I+2)%8],Texture,SE_BLEND_Translucent);
    }
}

void FOrbitalHUD::Bracket(FVector2D C, double R, FLinearColor Tint, bool bLock, double Phase, double Progress, double Aspect, float Hit,
    TFunctionRef<bool(FVector2D,FVector2D)> Clear) const
{
    const double Spin = bLock ? (1.-Progress)*UE_DOUBLE_PI*.5 : 0.;
    const double Arm = bLock ? FMath::Min(10.8*(2.-Progress),R*.36)/UE_DOUBLE_SQRT_2 : 5.;
    if (bLock && Aspect == 1. && Progress<1. && Clear(C,FVector2D(R+12.)))
        Arc(C,R+12.*(1.-Progress),0.,2*UE_DOUBLE_PI,Tint.CopyWithNewOpacity(.5*(1.-Progress)),1.5);
    else if (bLock && Aspect == 1. && Clear(C,FVector2D(R+9.)))
        for (int32 I=0; I<3; ++I)
            Arc(C,R+8.,Phase+2.*UE_DOUBLE_PI*I/3.,.60,Tint.CopyWithNewOpacity(.64f),1.25);
    for (int32 I=0; I<4; ++I)
    {
        const auto V = Ray((I*.5+(bLock ? .25 : 0.))*UE_DOUBLE_PI+Spin);
        const auto P = C+FVector2D(V.X,V.Y*Aspect)*R*(bLock ? UE_SQRT_2 : 1.);
        // Test the inward-facing arms, including the dark outline.
        if (bLock && !Clear(P-V*Arm,FVector2D(Arm*V.GetAbs().GetMax()+2.5))) continue;
        for (double Side : {-1.,1.})
        {
            const auto Q = P-(V+FVector2D(-V.Y,V.X)*Side)*Arm;
            Stroke(P,Q,Shadow,bLock ? 5. : 2.);
            Stroke(P,Q,Tint,bLock ? 3.4 : 1.5);
            if (Hit > 0) Stroke(P,Q,Ink.CopyWithNewOpacity(Hit),4.2);
        }
    }
}

void FOrbitalHUD::Mission(FVector2D At, const FString& Title, const FString& Progress, double Width) const
{
    const float Unit = Scale*1.2f;
    const FOrbitalHUD Header{HUD,Canvas,Unit,Atlas,Regular,Bold,bSolid};
    At = (At+FVector2D(5.,4.))/1.2;
    Width /= 1.2;
    for (double Side : {-1.,1.})
    {
        Header.Stroke(At+FVector2D(12.,16.),At+FVector2D(12.+Side*11.,8.),Amber,4.);
        Header.Stroke(At+FVector2D(12.+Side*10.,9.),At+FVector2D(12.+Side*7.,16.),Amber,2.);
        Header.Stroke(At+FVector2D(12.,21.),At+FVector2D(12.+Side*7.,16.),Amber,2.);
    }
    Header.Stroke(At+FVector2D(29.,27.),At+FVector2D(34.,5.),Amber,1.75);
    Header.Stroke(At+FVector2D(29.,30.),At+FVector2D(Width-10.,30.),Line);
    Header.Stroke(At+FVector2D(Width-10.,30.),At+FVector2D(Width,24.),Line);
    Header.Type(Title,At+FVector2D(40.,16.),Ink,16.,0.,2.,Width-(Progress.IsEmpty() ? 44. : 106.));
    Header.Type(Progress,At+FVector2D(Width-6.,16.),Ink,17.,1.,0.,55.);
}
