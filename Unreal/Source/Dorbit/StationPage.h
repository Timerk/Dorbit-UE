#pragma once
#include "FlightPilot.h"
#include "StationKit.h"
#include "PilotAccount.h"

struct FStationPage
{
    AFlightPilot& P;
    FStationKit& K;
    Station::Controls C;
    Station::UI::Layout L;
    FStationPage(AFlightPilot& Pilot,FStationKit& Kit)
        : P(Pilot),K(Kit),C(Pilot.ConsoleControls()),L(Pilot.ServiceLayout()) {}
    int index(int N) { return Station::LayoutMap{C,L,{}}.index(Station::UI::Kind::Command,N); }
    Station::Rect order(int N) { return C.find(Station::ServiceBase+index(N)); }
    Station::Rect row(int N) { return C.find(Station::ServiceBase+
        Station::LayoutMap{C,L,{}}.index(Station::UI::Kind::Select,N)); }
    void action(int N,const FString& Text,const FString& Key={},bool Primary=false,bool Enabled=true)
    {
        const int I=index(N);
        const auto R=order(N);
        if (I<0 || !R.w) return;
        const bool Armed=P.ServicePointer.confirmed(I,P.ServiceOffer(),FPlatformTime::Seconds());
        K.Button(R,Armed ? TEXT("Confirm  /  ")+Text : Text,Primary,
            Enabled && L.buttons[I].key!=Station::UI::Key::None && !P.Action && !P.Weapon && !P.bSaveError,Key);
    }
    void quantity(int N,int Value,const FString& Label=TEXT("Quantity"),int Step=10,const FString& Max=TEXT("Max"))
    {
        const auto R=order(N);
        K.Text(Label+TEXT("   ")+K.Number(Value),R.x-16,R.y+21,K.Ink,22,1,0,184,true);
        const FString Names[]={TEXT("-"),TEXT("+"),TEXT("-")+K.Number(Step),TEXT("+")+K.Number(Step),TEXT("Reset"),Max};
        for (int I=0;I<6;++I) K.Hint(order(N+I),Names[I]);
    }
    void industry(bool WithStation);
    void hold();
    void radio(int N,bool Primary=false)
    {
        const auto R=order(N);
        K.Text(TEXT("Voice    ")+K.Number(P.Radio.Level)+TEXT("%"),R.x,R.y+88,K.Muted,22);
        action(N,P.Radio.Level ? TEXT("Listen / stop") : TEXT("Voice muted"),TEXT("Home"),Primary,P.Radio.Level>0);
        action(N+1,TEXT("-"),{},false,P.Radio.Level>0);
        action(N+2,TEXT("+"),{},false,P.Radio.Level<100);
    }
    void footer(const FString& Caption)
    {
        K.Text(Caption,312,1050,K.Muted,20,0,0,980);
        K.Text(P.Menu.Pad.bActive ? TEXT("LB + RB    Focus controls") : TEXT("Shift + Tab    Focus controls"),
            1698,1050,K.Muted,19,1);
    }
    static FString time(int Seconds)
    {
        if (Seconds<0) return TEXT("-");
        if (Seconds<60) return FStationKit::Number(Seconds)+TEXT(" s");
        if (Seconds<3600) return FString::Printf(TEXT("%dm %02ds"),Seconds/60,Seconds%60);
        return FString::Printf(TEXT("%dh %02dm"),Seconds/3600,Seconds/60%60);
    }
};
