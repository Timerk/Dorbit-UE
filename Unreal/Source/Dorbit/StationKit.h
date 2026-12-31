#pragma once

#include "CoreMinimal.h"
#include "StationConsole.h"

class AHUD;
class UCanvas;
class UFont;
class UTexture2D;

struct FStationKit
{
    using Rect = Station::Rect;
    using Color = FLinearColor;
    AHUD& Hud;
    UCanvas& Canvas;
    UTexture2D* Mask;
    UFont* Regular;
    UFont* Bold;
    TMap<FString,TObjectPtr<UTexture2D>>& Art;
    const Station::State& State;
    float Scale;
    bool Reduced;
    double Shift = 0., Opacity = 1.;
    int Card = 0;

    static Color Hex(uint32 Value,float Alpha = 1.f);
    static const Color Ink, Muted, Amber, LineColor, Field, Selected, Ready, Gain, Loss, Black, Rail, Header, Disabled;
    static FString Number(double Value);
    static FString Credits(double Value) { return Number(Value)+TEXT(" CR"); }
    static int Tier(int Model,bool Laser);
    static Color Rank(int Tier);
    void LoadArt();
    void Picture(const FString& Name,Rect Area,Color Tint = FLinearColor::White) const;
    static FString OreName(int Index);
    static Color OreColor(int Index);
    void Ore(int Index,Rect Area) const;
    void Meter(Rect Area,double Used,double Limit,Color Tint) const;
    void Stat(const FString& Name,const FString& Value,double X,double Y,double Right,Color Tint=Ink) const;
    void Image(const FString& Name,Rect Area,Color Tint = FLinearColor::White) const;
    void Gear(int Model,bool Laser,Rect Area,float Alpha = 1.f);
    void Box(Rect R,Color Fill) const;
    void Line(double X,double Y,double X2,double Y2,Color Tint,double Width = 1.) const;
    void Plate(Rect R,Color Fill,Color Edge,double Cut = 11.,bool Both=false) const;
    void Glass(Rect R);
    void Tile(Rect R,bool Active) const;
    double Text(const FString& Value,double X,double Y,Color Tint,double Size=21.,double Align=0.,
                double Track=0.,double Limit=0.,bool Heavy=false) const;
    double Paragraph(const FString& Value,double X,double Y,double Width,Color Tint,double Size=22.) const;
    void Section(const FString& Value,double X,double Y,double Right) const;
    void Title(const FString& Group,const FString& Name) const;
    void Chip(const FString& Value,double X,double Y,Color Tint) const;
    void Hint(Rect R,const FString& Key,const FString& Description = {}) const;
    void Pair(Rect Left,const FString& Keys,const FString& Description) const;
    void Button(Rect R,const FString& Value,bool Primary=false,bool Enabled=true,const FString& Key={}) const;
    void Compare(const FString& Label,double X,double Y,double A,double B,bool Empty=false) const;
    void Columns(const FString& A,const FString& B,double Y) const;
    void Focus() const;
};
