#include "StationKit.h"
#include "FoundryBalance.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "GameFramework/HUD.h"
// A preceding Windows header in a unity build can redirect ImageUtils::LoadImage.
#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "OrbitalHUD.h"
THIRD_PARTY_INCLUDES_START
#include "nanosvg.h"
#include "nanosvgrast.h"
THIRD_PARTY_INCLUDES_END

FLinearColor FStationKit::Hex(uint32 V,float Alpha)
{
    return Color::FromSRGBColor(FColor(V>>16,(V>>8)&255,V&255)).CopyWithNewOpacity(Alpha);
}
const FLinearColor FStationKit::Ink = Hex(0xe0e5ec), FStationKit::Muted = Hex(0x93a5b5),
    FStationKit::Amber = Hex(0xff880b), FStationKit::LineColor = Hex(0x34434b), FStationKit::Field = Hex(0x111a20),
    FStationKit::Selected = Hex(0x30251a), FStationKit::Ready = Hex(0xa7e277), FStationKit::Gain = Hex(0x6ae9bb),
    FStationKit::Loss = Hex(0xff8176), FStationKit::Black = Hex(0x090e11), FStationKit::Rail = Hex(0x0a1014),
    FStationKit::Header = Hex(0x0c1217), FStationKit::Disabled = Hex(0xaebccb);

FString FStationKit::Number(double Value)
{
    FString S = FString::Printf(TEXT("%.2f"),FMath::Abs(Value));
    while (S.EndsWith(TEXT("0"))) S.LeftChopInline(1);
    if (S.EndsWith(TEXT("."))) S.LeftChopInline(1);
    int32 I;
    if (!S.FindChar('.',I)) I = S.Len();
    for (I-=3; I>0; I-=3) S.InsertAt(I,TEXT(","));
    return Value < 0 ? TEXT("-")+S : S;
}

int FStationKit::Tier(int Model,bool Laser)
{
    constexpr int Ranks[] = {1,2,3,3,4,5,6,1,2,3,4,5,6,1};
    return Laser ? Model+1 : Ranks[Model];
}

FLinearColor FStationKit::Rank(int Tier)
{
    constexpr uint32 Colors[] = {0xa7b9cc,0x68ddad,0x56bcff,0xbc95ff,0xff8761,0xffce58};
    return Hex(Colors[Tier-1]);
}

namespace StationArt
{
// The equipment and research sheets use a near-uniform blue studio
// background. Only remove matching pixels connected to the outside edge.
// Keep enclosed dark metal and bleed colour out one texel for linear sampling.
void RemoveMatte(FImage& Image)
{
    auto Pixels=Image.AsBGRA8();
    const int W=Image.SizeX,H=Image.SizeY;
    const auto Key=Pixels[2*W+2];
    TArray<int> Fringe;
    Fringe.Reserve(W*H);
    const auto Visit=[&](int N)
    {
        auto& C=Pixels[N];
        if (!C.A || FMath::Abs(C.R-Key.R)>7 || FMath::Abs(C.G-Key.G)>7 ||
            FMath::Abs(C.B-Key.B)>8 || C.B-C.R<7) return;
        C.A=0;
        Fringe.Add(N);
    };
    for (int I=0;I<W;++I) { Visit(I); Visit((H-1)*W+I); }
    for (int I=0;I<H;++I) { Visit(I*W); Visit((I+1)*W-1); }
    for (int I=0;I<Fringe.Num();++I)
    {
        const int N=Fringe[I];
        if (N%W) Visit(N-1);
        if (N%W!=W-1) Visit(N+1);
        if (N>=W) Visit(N-W);
        if (N<W*(H-1)) Visit(N+W);
    }
    for (const int N : Fringe)
    {
        if (N<W || N>=W*(H-1)) continue;
        for (const int Delta : {-W,-1,1,W})
            if (Pixels[N+Delta].A)
            {
                Pixels[N]=Pixels[N+Delta];
                Pixels[N].A=0;
                break;
            }
    }
}

bool Decode(const FString& Path,FImage& Image)
{
    TArray64<uint8> Bytes;
    return FFileHelper::LoadFileToArray(Bytes,*Path) &&
        FImageUtils::DecompressImage(Bytes.GetData(),Bytes.Num(),Image);
}
}

void FStationKit::LoadArt()
{
    if (!Art.IsEmpty()) return;
    const FString Root = FPaths::ProjectContentDir()/TEXT("Trial/Data/Console");
    Art.Add(TEXT("bay"),FImageUtils::ImportFileAsTexture2D(Root/TEXT("hangar-background.png")));
    auto* Raster = nsvgCreateRasterizer();
    const auto Icon = [&](const FString& Name)
    {
        if (Art.Contains(Name)) return;
        TArray<uint8> Data;
        if (!FFileHelper::LoadFileToArray(Data,*(Root/(Name+TEXT(".svg"))))) return;
        Data.Add(0);
        auto* Svg = nsvgParse(reinterpret_cast<char*>(Data.GetData()),"px",96.f);
        if (!Svg) return;
        constexpr int N = 64;
        TArray64<uint8> Pixels;
        Pixels.SetNumZeroed(N*N*4);
        nsvgRasterize(Raster,Svg,0.f,0.f,N/Svg->width,Pixels.GetData(),N,N,N*4);
        nsvgDelete(Svg);
        for (int I=0;I<N*N;++I)
            Pixels[I*4]=Pixels[I*4+1]=Pixels[I*4+2]=255;
        auto* Texture=UTexture2D::CreateTransient(N,N,PF_B8G8R8A8,NAME_None,Pixels);
        Texture->UpdateResource();
        Art.Add(Name,Texture);
    };
    for (const auto& Entry : Station::Rail) Icon(UTF8_TO_TCHAR(Entry.icon));
    Icon(TEXT("wallet"));
    Icon(TEXT("speed"));
    nsvgDeleteRasterizer(Raster);
}

void FStationKit::Image(const FString& Name,Rect Area,Color Tint) const
{
    if (auto* Texture = Art.FindRef(Name).Get())
    {
        Tint.A *= Opacity;
        Hud.DrawTexture(Texture,(Area.x+Shift)*Scale,Area.y*Scale,Area.w*Scale,Area.h*Scale,0,0,1,1,Tint);
    }
}

void FStationKit::Gear(int Model,bool Laser,Rect Area,float Alpha)
{
    const int Cell = Laser ? 0 : Model < 7 ? 1 : 2;
    const int Level = Tier(Model,Laser);
    const FString Id = FString::Printf(TEXT("gear%d-%d"),Cell,Level);
    if (!Art.Contains(Id))
    {
        // Key the studio blue, then tint saturated lights and enamel in sRGB.
        // Generate only the variants this page uses. The same cutout serves all sizes.
        static const FImage Atlas = [] {
            FImage Image;
            // Windows headers may rename LoadImage in a combined build, so decode the bytes.
            TArray64<uint8> Bytes;
            if (!FFileHelper::LoadFileToArray(Bytes,*(FPaths::ProjectContentDir()/TEXT("Trial/Data/Console/equipment-atlas.png"))) ||
                !FImageUtils::DecompressImage(Bytes.GetData(),Bytes.Num(),Image)) return Image;
            Image.ChangeFormat(ERawImageFormat::BGRA8,EGammaSpace::sRGB);
            return Image;
        }();
        const int N = Atlas.SizeX/2;
        if (!N || Atlas.SizeY != N*2) return;
        const auto Pixels = Atlas.AsBGRA8();
        const auto Tint = Rank(Level).ToFColorSRGB();
        TArray64<FColor> Out;
        Out.SetNumUninitialized(N*N);
        for (int Y=0;Y<N;++Y)
            for (int X=0;X<N;++X)
            {
                const auto P = Pixels[(Y+N*(Cell/2))*2*N+X+N*(Cell%2)];
                const float R=P.R/255.f, G=P.G/255.f, B=P.B/255.f;
                const float Hi=FMath::Max3(R,G,B), Lo=FMath::Min3(R,G,B);
                const float Light=.299f*R+.587f*G+.114f*B;
                const float Glow=FMath::SmoothStep(.4f,.75f,(Hi-Lo)/FMath::Max(.001f,Hi))*FMath::SmoothStep(.3f,.75f,Hi);
                const float Band=((X+.32f*Y)/N-.71f+Level*.035f)/.07f;
                const float Stripe = Band>=0 && Band<Level ?
                    (1-FMath::SmoothStep(.19f,.36f,FMath::Abs(FMath::Frac(Band)-.5f))) *
                    FMath::SmoothStep(.08f,.24f,Hi)*(1-FMath::SmoothStep(.7f,.98f,Hi))*.85f : 0.f;
                const auto Channel = [&](float Base,float Dye)
                {
                    return uint8(FMath::Clamp(FMath::Lerp(FMath::Lerp(Base,Dye*(Light*1.32f+.07f),Stripe),
                        Dye*(Light*1.55f+.12f),Glow),0.f,255.f));
                };
                const float Distance = FVector3f(R-.031f,G-.078f,B-.124f).Size();
                Out[Y*N+X]=FColor(Channel(P.R,Tint.R),Channel(P.G,Tint.G),Channel(P.B,Tint.B),
                    uint8(P.A*FMath::SmoothStep(.025f,.085f,Distance)));
            }
        auto* Texture=UTexture2D::CreateTransient(N,N,PF_B8G8R8A8,NAME_None,
            TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Out.GetData()),Out.Num()*4));
        Texture->UpdateResource();
        Art.Add(Id,Texture);
    }
    Image(Id,Area,FLinearColor::White.CopyWithNewOpacity(Alpha));
}

void FStationKit::Box(Rect R,Color Fill) const
{
    Fill.A *= Opacity;
    if (R.w<=0 || R.h<=0) return;
    Hud.DrawRect(Fill,(R.x+Shift)*Scale,R.y*Scale,FMath::Max(1.,R.w*Scale),FMath::Max(1.,R.h*Scale));
}

void FStationKit::Line(double X,double Y,double X2,double Y2,Color Tint,double Width) const
{
    Tint.A *= Opacity;
    // Canvas line items force opaque blending. Use two textured triangles so
    // the frame and its halo really follow the tween's fractional opacity.
    const FVector2D A(X+Shift,Y), B(X2+Shift,Y2);
    const FVector2D Normal=FVector2D(Y-Y2,X2-X).GetSafeNormal()*(FMath::Max(Width,1./Scale)*.5);
    FCanvasTriangleItem Shape(FCanvasUVTri{},Mask->GetResource());
    Shape.TriangleList.Reset(2);
    for (const double Sign : {1.,-1.})
    {
        FCanvasUVTri T{};
        T.V0_Pos=(A-Normal)*Scale;
        T.V1_Pos=(B+Normal)*Scale;
        T.V2_Pos=(Sign>0 ? A+Normal : B-Normal)*Scale;
        T.V0_UV=T.V1_UV=T.V2_UV={.25,.25};
        T.V0_Color=T.V1_Color=T.V2_Color=Tint;
        Shape.TriangleList.Add(T);
    }
    Shape.BlendMode=SE_BLEND_Translucent;
    Canvas.DrawItem(Shape);
}

void FStationKit::Plate(Rect R,Color Fill,Color Edge,double Cut,bool Both) const
{
    const FVector2D V[]={{Both ? Cut : 0.,0},{R.w,0},{R.w,R.h-Cut},{R.w-Cut,R.h},{0,R.h},{0,Cut}};
    const int Count=Both ? 6 : 5;
    if (Fill.A>0.)
    {
        const FVector2D Base(R.x+Shift,R.y);
        FCanvasTriangleItem Shape(FCanvasUVTri{},Mask->GetResource());
        Shape.TriangleList.Reset(Count-2);
        Fill.A *= Opacity;
        for (int I=1;I<=Count-2;++I)
        {
            FCanvasUVTri T{};
            T.V0_Pos=(Base+V[0])*Scale;
            T.V1_Pos=(Base+V[I])*Scale;
            T.V2_Pos=(Base+V[I+1])*Scale;
            T.V0_Color=T.V1_Color=T.V2_Color=Fill;
            T.V0_UV=T.V1_UV=T.V2_UV={.25,.25};
            Shape.TriangleList.Add(T);
        }
        Shape.BlendMode=SE_BLEND_Translucent;
        Canvas.DrawItem(Shape);
    }
    for (int I=0;I<Count;++I)
        Line(R.x+V[I].X,R.y+V[I].Y,R.x+V[(I+1)%Count].X,R.y+V[(I+1)%Count].Y,Edge);
}

void FStationKit::Glass(Rect R)
{
    const double T = Reduced ? 0. : State.now;
    TGuardValue<double> Fade(Opacity,Opacity*Station::Entrance{State.now-State.changed,Reduced}.card(Card++));
    Plate(R,Hex(0x0c1217,.94f),LineColor,18);
    for (int Y=int(T*6)%3+2;Y<R.h-18;Y+=3)
    {
        const double Noise=FMath::Frac(FMath::Abs(FMath::Sin((Y+int(T*12)*13)*78.233)*43758.5453));
        Box({R.x+1,R.y+Y,R.w-2,1},Hex(0x5c7386,.015f+Noise*.013f));
        const double X=1600.*FMath::Frac(T*.11+1.-Y*.6/1600.);
        if (X+92<R.w) Box({R.x+X,R.y+Y,92,1},Hex(0x8597ab,.015f));
    }
}

void FStationKit::Tile(Rect R,bool Active) const
{
    Plate(R,Active ? Selected : Hex(0x0f171d),Active ? Amber : LineColor);
    if (Active) Box({R.x,R.y,3,R.h},Amber);
}

double FStationKit::Text(const FString& Value,double X,double Y,Color Tint,double Size,double Align,
    double Track,double Limit,bool Heavy) const
{
    if (Value.IsEmpty()) return 0.;
    struct Run : FCanvasTextStringViewItem
    {
        using FCanvasTextStringViewItem::FCanvasTextStringViewItem;
        using FCanvasTextStringViewItem::GetTextSize;
    };
    auto Info = (Heavy ? Bold : Regular)->GetLegacySlateFontInfo();
    Info.Size = FMath::Max(1.,FMath::RoundToDouble(Size*Scale)*.75);
    Tint.A *= Opacity;
    Run Item(FVector2D::ZeroVector,FStringView(Value),Info,Tint);
    const auto Measured = Item.GetTextSize(1.f);
    double Width = Measured.X/Scale;
    if (Track)
    {
        Width = -Track;
        for (int I=0;I<Value.Len();++I)
        {
            Item.Text = FStringView(*Value+I,1);
            Width += Item.GetTextSize(1.f).X/Scale+Track;
        }
    }
    const double Fit = Limit > 0 && Width > Limit ? Limit/Width : 1.;
    Item.Scale.X = Fit;
    X = (X+Shift-Align*Width*Fit)*Scale;
    Y = FMath::RoundToDouble(Y*Scale-Measured.Y*.5);
    for (int I=0;I<Value.Len();++I)
    {
        if (Track) Item.Text = FStringView(*Value+I,1);
        Item.Position = {FMath::RoundToDouble(X),Y};
        if (!Track || Value[I]!=' ') Canvas.DrawItem(Item);
        if (!Track) break;
        // Canvas measures the glyph with Item.Scale already applied.
        X += Item.GetTextSize(1.f).X+Track*Scale*Fit;
    }
    return Width*Fit;
}

double FStationKit::Paragraph(const FString& Value,double X,double Y,double Width,Color Tint,double Size) const
{
    struct Run : FCanvasTextStringViewItem
    {
        using FCanvasTextStringViewItem::FCanvasTextStringViewItem;
        using FCanvasTextStringViewItem::GetTextSize;
    };
    auto Info=Regular->GetLegacySlateFontInfo();
    Info.Size=FMath::Max(1.,FMath::RoundToDouble(Size*Scale)*.75);
    TArray<FString> Paragraphs;
    Value.ParseIntoArrayLines(Paragraphs);
    for (const auto& Block : Paragraphs)
    {
        TArray<FString> Words;
        Block.ParseIntoArrayWS(Words);
        FString Row;
        for (const auto& Word : Words)
        {
            const FString Next=Row.IsEmpty() ? Word : Row+TEXT(" ")+Word;
            Run Candidate(FVector2D::ZeroVector,FStringView(Next),Info,Tint);
            if (!Row.IsEmpty() && Candidate.GetTextSize(1.f).X>Width*Scale)
            {
                Text(Row,X,Y,Tint,Size,0,0,Width);
                Y+=Size+5;
                Row=Word;
            }
            else Row=Next;
        }
        Text(Row,X,Y,Tint,Size,0,0,Width);
        Y+=Size+5;
    }
    return Y;
}

void FStationKit::Section(const FString& Value,double X,double Y,double Right) const
{
    const double End=X+Text(Value,X,Y,Muted,19,0,4,Right-X-20)+15;
    Box({End,Y,Right-End,1},LineColor);
}

void FStationKit::Title(const FString& Group,const FString& Name) const
{
    Text(Group,312,141,Amber,19,0,5);
    Text(Name.ToUpper(),312,182,Ink,58,0,6,870,true);
}

void FStationKit::Chip(const FString& Value,double X,double Y,Color Tint) const
{
    const double W = Value.Len()*12.+26;
    Plate({X,Y,W,30},Field,LineColor,2.);
    Text(Value,X+W*.5,Y+15,Tint,17,.5,3,W-16);
}

void FStationKit::Hint(Rect R,const FString& Key,const FString& Description) const
{
    if (Description.IsEmpty() && R.h>=36.)
    {
        Button(R,Key);
        return;
    }
    const double W = Description.IsEmpty() ? R.w-3. : 17.+Key.Len()*9.;
    Plate({R.x,R.y+4,W,25},Field,Hex(0x4a5a64),1.);
    Text(Key,R.x+W*.5,R.y+17,Muted,19,.5,0,W-6);
    Text(Description,R.x+W+8,R.y+17,Muted,19,0,0,R.w-W-8);
}

void FStationKit::Pair(Rect Left,const FString& Keys,const FString& Description) const
{
    // One labelled cap with two independently clickable halves. Rajdhani
    // has no reliable arrow glyphs on cooked builds.
    const double W=2*Left.w, Y=Left.y+17;
    Plate({Left.x,Left.y+4,W,26},Field,Hex(0x4a5a64),1.);
    Box({Left.x+Left.w,Y-8,1,16},LineColor);
    for (int I=0;I<2;++I)
    {
        const double X=Left.x+(I+.5)*Left.w;
        if (Keys==TEXT("LR") || Keys==TEXT("UD"))
        {
            const bool Vertical=Keys==TEXT("UD");
            const double D=I ? 1. : -1.;
            const FVector2D Axis=Vertical ? FVector2D(0,D) : FVector2D(D,0);
            const FVector2D Side(-Axis.Y,Axis.X);
            const auto Segment=[&](double A,double B)
            {
                const auto Tip=FVector2D(X,Y)+Axis*6.;
                const auto End=FVector2D(X,Y)+Axis*A+Side*B;
                Line(Tip.X,Tip.Y,End.X,End.Y,Muted,1.5);
            };
            Segment(-6.,0.);
            Segment(1.,-4.);
            Segment(1.,4.);
        }
        else Text(Keys.Mid(I,1),X,Y,Muted,18,.5);
    }
    Text(Description,Left.x+W+10,Y,Muted,19);
}

void FStationKit::Button(Rect R,const FString& Value,bool Primary,bool Enabled,const FString& Key) const
{
    const bool Hot = State.glow.to == R && State.glow.opacity.target;
    const Color Fill = !Enabled ? Hex(0x1a242c) : !Primary ? Field :
        Hot ? Hex(State.glow.flash(State.now,Reduced)>.4 ? 0xe97600 : 0xffa32b) : Amber;
    const Color Face = Enabled ? Primary ? Black : Ink : Disabled;
    Plate(R,Fill,Primary && Enabled ? Fill : LineColor,Primary ? 16 : 7);
    const double Cap=Key.Len()>1 ? 14.+11*Key.Len() : 24.;
    const double Mid = R.y+R.h*.5, X = R.x+R.w*.5-(Key.IsEmpty()?0.:8.+Cap*.5);
    const double Width = Text(Primary ? Value.ToUpper() : Value,X,Mid,Face,Primary ? 32 : 21,.5,
        Primary ? 4 : 0,R.w-(Key.IsEmpty()?18:40+Cap),Primary);
    if (!Key.IsEmpty())
    {
        Plate({X+Width*.5+15,Mid-12,Cap,24},Fill,Face.CopyWithNewOpacity(.45f),1);
        Text(Key,X+Width*.5+15+Cap*.5,Mid,Face,19,.5);
    }
}

void FStationKit::Columns(const FString& A,const FString& B,double Y) const
{
    Text(A.ToUpper(),1631,Y,Muted,16,1,2,96);
    Text(B.ToUpper(),1741,Y,Muted,16,1,2,103);
    Text(TEXT("CHANGE"),1849,Y,Muted,16,1,2);
    Box({1340,Y+15,509,1},Hex(0x1c272e));
}

void FStationKit::Compare(const FString& Label,double X,double Y,double A,double B,bool Empty) const
{
    Text(Label,X,Y,Muted,22,0,0,1530-X);
    Text(Empty ? FString(TEXT("Empty")) : Number(A),1631,Y,Muted,22,1,0,101);
    Text(Number(B),1741,Y,Ink,22,1,0,104,true);
    const double Delta = B-A;
    Text(FMath::IsNearlyZero(Delta) ? TEXT("same") : (Delta>0 ? TEXT("+") : TEXT(""))+Number(Delta),
        1849,Y,FMath::IsNearlyZero(Delta) ? Muted : Delta>0 ? Gain : Loss,22,1,0,103);
    Box({X,Y+22,1849-X,1},Hex(0x1c272e));
}

void FStationKit::Focus() const
{
    const auto& Glow=State.glow;
    const auto R=Glow.at(State.now,Reduced);
    const double Alpha=Glow.alpha(State.now,Reduced);
    if (Alpha<=0 || R.w<=0) return;
    const double Flash=Glow.flash(State.now,Reduced);
    for (int I=7;I>=1;--I)
    {
        const Color C=Amber.CopyWithNewOpacity(Alpha*.22f*(8-I)/7.);
        Plate({R.x-I,R.y-I,R.w+2*I,R.h+2*I},FLinearColor::Transparent,C,11+I);
    }
    Plate(R,Amber.CopyWithNewOpacity(Alpha*(.05+Flash*.18)),Amber.CopyWithNewOpacity(Alpha*(.6+Flash*.4)));
    Box({R.x,R.y,3,R.h},Amber.CopyWithNewOpacity(.6*Alpha));
    Line(R.x+R.w-11,R.y+R.h,R.x+R.w,R.y+R.h-11,Hex(0xffc27a,Alpha),2);
    if (State.keyboard)
        for (int X : {-1,1}) for (int Y : {-1,1})
        {
            const double A=R.x+(X<0 ? R.w-5 : 5), B=R.y+(Y<0 ? R.h-5 : 5);
            Line(A,B,A+X*11,B,Hex(0x84f4ff,Alpha),3);
            Line(A,B,A,B+Y*11,Hex(0x84f4ff,Alpha),3);
        }
}

// Full-size station painting, bounded textures for the small transparent cutouts.
// Load only the pages visited and cache them on the HUD.
void FStationKit::Picture(const FString& Name,Rect Area,Color Tint) const
{
    if (!Art.Contains(Name))
    {
        const auto Path=FPaths::ProjectContentDir()/TEXT("Trial/Data/Console")/(Name+TEXT(".png"));
        UTexture2D* Texture=nullptr;
        FImage Source, Raster;
        if (StationArt::Decode(Path,Source))
        {
            if (Name==TEXT("station"))
            {
                Source.CopyTo(Raster,ERawImageFormat::BGRA8,EGammaSpace::sRGB);
                // Godot foundry_rings.gdshader, evaluated once in painting UVs.
                // Match only the blue and green emissive pixels, retaining metal.
                auto Pixels=Raster.AsBGRA8();
                for (int Y=int(.36*Raster.SizeY);Y<.62*Raster.SizeY;++Y)
                    for (int X=int(.65*Raster.SizeX);X<.70*Raster.SizeX;++X)
                    {
                        auto& Pixel=Pixels[Y*Raster.SizeX+X];
                        const auto C=Color::FromSRGBColor(Pixel);
                        const bool Upper=Y<.49*Raster.SizeY;
                        const float Glow=Upper ? C.B-C.R : C.G-FMath::Max(C.R,C.B);
                        auto Ring=OreColor(Upper ? 4 : 6)*FMath::Max(C.G,C.B);
                        Ring.A=C.A;
                        Pixel=FMath::Lerp(C,Ring,FMath::SmoothStep(.035f,.15f,Glow)).ToFColorSRGB();
                    }
            }
            else FImageCore::ResizeImageAllocDest(Source,Raster,384,384,ERawImageFormat::BGRA8,EGammaSpace::sRGB);
            if (Name.Contains(TEXT("_")) || Name.StartsWith(TEXT("rep-")) || Name.EndsWith(TEXT("-cpu")) ||
                Name==TEXT("repair-auto") || Name==TEXT("slot-cpu-1") || Name==TEXT("cargo-expander"))
                StationArt::RemoveMatte(Raster);
            Texture=UTexture2D::CreateTransient(Raster.SizeX,Raster.SizeY,PF_B8G8R8A8,NAME_None,Raster.RawData);
            Texture->UpdateResource();
        }
        Art.Add(Name,Texture);
    }
    Image(Name,Area,Tint);
}

FString FStationKit::OreName(int I) { return UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]); }
FStationKit::Color FStationKit::OreColor(int I)
{
    constexpr uint32 Colors[]={0xef704b,0xb4d7e9,0xd6df56,0xf6a5d5,0x7be3b0,0xeee8d8,0xffc55d,0xab83ff};
    return Hex(Colors[I]);
}
void FStationKit::Ore(int I,Rect Area) const
{
    const TCHAR* Names[]={TEXT("prometium"),TEXT("endurium"),TEXT("terbium"),TEXT("prometid"),
        TEXT("duranium"),TEXT("xenomit"),TEXT("promerium"),TEXT("seprom")};
    Picture(Names[I],Area);
}
void FStationKit::Meter(Rect R,double Used,double Limit,Color Tint) const
{
    Box(R,Hex(0x1c2a33));
    if (Limit>0 && Used>0) Box({R.x,R.y,FMath::Clamp(R.w*Used/Limit,2.,R.w),R.h},Tint);
}
void FStationKit::Stat(const FString& Name,const FString& Value,double X,double Y,double Right,Color Tint) const
{
    Text(Name,X,Y,Muted,22,0,0,(Right-X)*.54);
    Text(Value,Right,Y,Tint,23,1,0,(Right-X)*.45,true);
    Box({X,Y+20,Right-X,1},LineColor);
}
