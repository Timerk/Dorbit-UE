#pragma once

#include "StationKit.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

// Local presentation for panels outside the station's input loop. Use the
// existing hit rectangles, independent of the short entrance translation.
struct FFlightPanels
{
    using Rect = Station::Rect;
    Station::State& Fx;
    FStationKit& K;
    FVector2D Mouse{-1.,-1.};
    Rect Selected, Hover;
    bool Press = false;
    Station::Entrance Entry;

    FFlightPanels(Station::State& State,FStationKit& Kit,APlayerController& PC,int Page,bool Pad)
        : Fx(State), K(Kit), Entry{0.,Kit.Reduced}
    {
        const double Now=PC.GetWorld()->GetTimeSeconds();
        if (Now-Fx.now>.3) { Fx.page=-1; Fx.glow={}; }
        Fx.now=Now;
        Fx.change(Page,Now);
        Entry.age=Now-Fx.changed;
#if WITH_EDITOR
        if (Fx.shot>=0)
        {
            Fx.keyboard=Fx.shot==2;
        }
        else
#endif
        {
            const auto Tap=[&](FKey Key){ return PC.WasInputKeyJustPressed(Key); };
            Press=Tap(EKeys::LeftMouseButton);
            FVector2D Pixel;
            if (!Pad && PC.GetMousePosition(Pixel.X,Pixel.Y))
            {
                Mouse=Pixel/K.Scale;
                if (Press || Mouse.X!=Fx.mouseX || Mouse.Y!=Fx.mouseY) Fx.keyboard=false;
                Fx.mouseX=Mouse.X;
                Fx.mouseY=Mouse.Y;
            }
            if (Pad || Tap(EKeys::F5) || Tap(EKeys::F8) || Tap(EKeys::Tab) || Tap(EKeys::Up) || Tap(EKeys::Down) || Tap(EKeys::Left) ||
                Tap(EKeys::Right) || Tap(EKeys::Enter) || Tap(EKeys::One)) Fx.keyboard=true;
            Press |= Tap(EKeys::Enter) || Tap(EKeys::Gamepad_FaceButton_Bottom) || Tap(EKeys::One);
        }
        K.Shift=Entry.slide();
        K.Opacity=Entry.fade();
    }

    void Track(Rect R,bool Active=false,bool Sample=false)
    {
        if (Active) Selected=R;
        if (R.contains(Mouse.X,Mouse.Y) || (Sample && Fx.shot==1)) Hover=R;
    }

    void Finish(Rect Bounds)
    {
        const double T=Entry.sweep();
        if (T<1.)
        {
            const double Trail=FMath::Min(26.,Bounds.h*T);
            K.Box({Bounds.x,Bounds.y+Bounds.h*T-Trail,Bounds.w,Trail},K.Amber.CopyWithNewOpacity(.035*(1.-T)));
            K.Box({Bounds.x,Bounds.y+Bounds.h*T,Bounds.w,1},K.Amber.CopyWithNewOpacity(.45*(1.-T)));
        }
        const auto R=Fx.keyboard ? Selected : Hover;
        Fx.glow.point(R,Fx.now,K.Reduced);
        if (Press && R.w) Fx.glow.pressed=Fx.now;
        K.Focus();
    }
};
