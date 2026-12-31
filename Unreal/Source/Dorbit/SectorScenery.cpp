#include "FlightSector.h"
#include "ArenaScenery.h"
#include "Expedition.h"
#include "SectorGeometry.h"
#include "GateNavigation.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#endif

// Named so that combined compilation keeps these short names in this file.
namespace SectorDressing
{
constexpr double SkyScale = 4000. / 1200.;

struct FSectorSky
{
    FVector Planet;
    double Radius;
    FVector SunAxis;
    FLinearColor DustTint;
};

// SectorBackdrop's planet positions, sizes and sun rotations, in local space.
FSectorSky SectorSky(uint32 Id)
{
    auto Axis = [](double Pitch, double Yaw) { return FRotator(-Pitch, 180. - Yaw, 0).Vector(); };
    switch (Id)
    {
    case 1: return {{2000,1020,-3550}, 1350, Axis(-30,-35), {.11f,.062f,.018f}};
    case 2: return {{-1830,570,-4290}, 865, Axis(-43,-4), {.12f,.032f,.012f}};
    case 3: return {{-4450,935,-920}, 1350, Axis(-13,144), {.058f,.059f,.073f}};
    case 4: return {{-1250,830,-3600}, 840, Axis(-15,35), {.094f,.018f,.16f}};
    case 5: return {{1750,640,-3900}, 1550, Axis(-30,-25), {.088f,.0253f,.0044f}};
    case 6: return {{-950,640,-3950}, 740, Axis(-18,20), {.015f,.13f,.12f}};
    case 7: return {{-2327.5,855,-3610}, 1615, Axis(-29,103), {.012f,.092f,.065f}};
    default: return {{-1900,1050,-3400}, 1300, FVector(-.414,-.792,.45).GetSafeNormal(), {}};
    }
}

FVector ToScene(DorbitFlight::Vector V)
{
    return FVector(V.x, V.y, V.z);
}

FLinearColor AsColor(FVector V)
{
    return FLinearColor(V.X, V.Y, V.Z);
}

// Existing Map One kit. Blocks and cylinders are a metre across before scaling.
constexpr const TCHAR* Frame = TEXT("Kit0394659ff");
constexpr const TCHAR* Steel = TEXT("Kit08495a7ff");
constexpr const TCHAR* Pearl = TEXT("Kit0c4cbd0ff");
constexpr const TCHAR* Copper = TEXT("Kit0ad663dff");
constexpr const TCHAR* Guide = TEXT("Kit050ffe680");
constexpr const TCHAR* Amber = TEXT("Kit0ffe7a480");
constexpr const TCHAR* Enamel = TEXT("Kit0468b9bf2");
constexpr const TCHAR* Collar = TEXT("Kit1394659ff");
constexpr const TCHAR* Rim = TEXT("Kit1d99642ff");
constexpr const TCHAR* Ice = TEXT("Kit147eaff80");
constexpr const TCHAR* Cone = TEXT("Kit38495a7ff");
constexpr const TCHAR* Basalt[] = {TEXT("BasaltFragmentA"), TEXT("BasaltWedge"), TEXT("BasaltFragmentC")};

struct FSectorAssembly
{
    TMap<FString, TArray<FTransform>> Batches;

    void Add(const TCHAR* Mesh, FVector P, FVector Size, FQuat Q = FQuat::Identity)
    {
        Batches.FindOrAdd(Mesh).Emplace(Q, P, Size);
    }

    // Positions are UE centimetres. Dimensions are metres in UE axis order.
    void Mill(FVector P, FVector S)
    {
        // Kepler's drums sit in pairs on the ore, with a smaller one below.
        // Fit all radial parts to the narrower dimension of each box.
        const double D = FMath::Min(S.X, S.Y);
        const double H = S.Z;
        const FVector Drum(D, D, H);
        const FVector Z = FVector::UpVector;
        Add(Cone, P - Z * (H * 2.), FVector(D * .94, D * .94, H * .96));
        Add(Collar, P, FVector(D * .89, D * .89, H * .64));
        Add(Ice, P, FVector(D * .91, D * .91, 2));
        for (double Side : {-1., 1.})
            Add(Rim, P + Z * (Side * H * 32.), FVector(D, D, 7));

        // Only the tall top drum has an exposed loading hatch.
        if (H > D)
        {
            Add(Collar, P + Z * (H * 46.), FVector(D * .73, D * .73, H * .04));
            Add(Rim, P + Z * (H * 48.), FVector(D * .56, D * .56, H * .022));
            Add(Collar, P + Z * (H * 49.), FVector(D * .50, D * .50, H * .02));
        }

        // Eight load-bearing clamps bridge the two copper races. Between
        // clamps, lit control rooms overlook the exposed drive band.
        for (int32 I = 0; I < 16; ++I)
        {
            const FQuat Q(Z, I * UE_DOUBLE_TWO_PI / 16.);
            auto Panel = [&](const TCHAR* Mesh, FVector Offset, FVector Size)
            {
                Add(Mesh, P + Q.RotateVector(Offset * Drum * 100.), Size * Drum, Q);
            };
            if (I % 2 == 0)
            {
                Panel(Pearl, {.445,0,0}, {.092,.15,.76});
                Panel(Frame, {.483,0,0}, {.024,.093,.52});
                Panel(Copper, {.494,0,0}, {.008,.041,.40});
            }
            else
            {
                Panel(Steel, {.445,0,.16}, {.054,.205,.18});
                Panel(Frame, {.470,0,.17}, {.018,.18,.092});
                for (double Side : {-1., 1.})
                    Panel(Amber, {.480,Side * .04,.17}, {.008,.063,.017});
            }
        }
    }

    void Trestle(FVector P, FVector S)
    {
        // Inset the transfer tunnel to leave room for both truss faces.
        Add(Frame, P, S - FVector(14, 0, 10));
        constexpr int32 Bays = 10;
        const double Pitch = S.Y / Bays;
        const double Rise = S.Z - 10.;
        const double Angle = FMath::Atan2(Rise, Pitch - 6.);
        const double Length = FVector2D(Pitch - 6., Rise).Size();
        for (double Side : {-1., 1.})
        {
            Add(Steel, P + FVector(0, 0, Side * Rise * 50.), FVector(S.X - 2., S.Y, 10));
            const FVector Face = P + FVector(Side * (S.X - 7.) * 50., 0, 0);
            for (int32 I = 0; I < Bays; ++I)
            {
                const FVector Bay = Face + FVector(0, (I + .5 - Bays * .5) * Pitch * 100., 0);
                Add(Pearl, Bay, FVector(6, Length, 5), FQuat(FVector::ForwardVector, I % 2 ? Angle : -Angle));
                Add(Amber, Bay + FVector(0, 0, Rise * 50.), FVector(6, Pitch * .48, 2));
                if (I % 2 == 0)
                    Add(Copper, Bay + FVector(0, Pitch * 50., 0), FVector(7, 7, S.Z - 1));
            }
        }
    }

    // Four chords carry the Orchard's service walk and the transverse
    // hoists. The shorter bays contain the pressure locks.
    void Gallery(FVector P, FVector S, bool bCrane)
    {
        const FQuat Axis = bCrane ? FQuat(FVector::UpVector, UE_DOUBLE_HALF_PI) : FQuat::Identity;
        const double L = bCrane ? S.Y : S.X, W = bCrane ? S.X : S.Y, H = S.Z;
        const double Web = FMath::Min(H,W)*.115;
        const double Y = W*.42, Z = H*.4;
        auto Deck = [&](const TCHAR* Mesh, FVector At, FVector Size)
        {
            Add(Mesh,P+Axis.RotateVector(At*100.),Size,Axis);
        };
        auto Beam = [&](const TCHAR* Mesh, FVector A, FVector B, double D)
        {
            Stay(Mesh,P,Axis.RotateVector(A),Axis.RotateVector(B),D);
        };
        Deck(Frame,{0,0,-Z},{L,W*.39,H*.15});
        Deck(Steel,{0,0,Z},{L,W*.26,H*.1});
        for (double Side : {-1.,1.})
        {
            Deck(Steel,{0,Side*Y,Z},{L,W*.14,H*.18});
            Deck(Frame,{0,Side*Y,-Z},{L,W*.15,H*.2});
            Deck(Copper,{0,Side*W*.16,-H*.47},{L*.974,W*.031,H*.056});
            Deck(Copper,{0,Side*W*.14,H*.46},{L*.99,W*.027,H*.058});
            Deck(Frame,{Side*(L-Web)*.5,0,Z},{Web,W*.9,H*.15});
            Beam(Steel,{Side*(L-Web)*.5,-Y,-Z},{Side*(L-Web)*.5,Y,Z},Web);
        }
        const int32 Bays = FMath::Max(3,FMath::RoundToInt32(L / (bCrane ? 88. : 122.)));
        double A = -L*.5 + Web*.5;
        for (int32 I=0; I<Bays; ++I)
        {
            const double T = (I+1.+(I+1==Bays ? 0. : I%2 ? -.135 : .105))/Bays;
            const double B = (T-.5)*(L-Web);
            const double X = (A+B)*.5, Span = B-A;
            const bool bLock = I%4==1;
            if (bLock)
            {
                Deck(Frame,{X,0,0},{Span*.94,W*.77,H*.88});
                Deck(Steel,{X,0,H*.39},{Span*.86,W*.7,H*.134});
            }
            Deck(Steel,{B,0,Z},{Web,W*.86,Web});
            Deck(Steel,{B,0,-Z},{Web,W*.86,Web});
            if (bLock || I==0)
                Deck(Amber,{X,0,-H*.48},{Span*.35,W*.045,H*.032});
            for (double Side : {-1.,1.})
            {
                const double Start = I%2 ? Z : -Z;
                Beam(bLock ? Copper : Steel,{A,Side*Y,Start},{B,Side*Y,-Start},Web);
                Deck(Frame,{A,Side*Y,0},{Web,Web,H*.84});
                Deck(Amber,{X,Side*W*.15,H*.472},{Span*(bLock ? .17 : .37),W*.029,H*.048});
                if (bLock)
                    Deck(Amber,{X,Side*W*.386,H*.19},{Span*.54,W*.018,H*.049});
            }
            A = B;
        }
    }

    void Lifeboat(FVector P, double Gap)
    {
        const double Top = 87.+Gap;
        // The carriage spans both lower chords. Two rods and a split
        // yoke support the drum above the lit germination bands.
        Add(Frame,P+FVector(0,0,(Top+4.)*100.),{92,24,10});
        Add(Steel,P+FVector(0,0,8340),{53,14,7});
        Add(Collar,P,{48,48,162});
        Add(TEXT("Kit18495a7ff"),P+FVector(0,0,-800),{55,55,96});
        Add(Cone,P+FVector(0,0,6400),{54,54,30});
        Add(TEXT("Kit1ffe7a480"),P+FVector(0,0,4460),{50,50,6});
        for (double Side : {-1.,1.})
        {
            Add(Rim,P+FVector(0,0,Side*5630),{58,58,7});
            Add(Collar,P+FVector(0,0,Side*8000),{44,44,14});
            Add(Pearl,P+FVector(Side*2200,0,(174.+Gap)*50.),{5.5,5.5,Gap});
            Stay(Copper,P,{Side*22,0,Top-13},{Side*39,0,Top+2},5.);
        }
        for (int32 I=0; I<6; ++I)
        {
            const FQuat Q(FVector::UpVector,I*UE_DOUBLE_TWO_PI/6.);
            Add(Frame,P+Q.RotateVector({2700,0,-680}),{4,9,92},Q);
            if (!(I%2)) Add(Amber,P+Q.RotateVector({2870,0,260}),{1,4,43},Q);
        }
    }

    // Coordinates in metres relative to one collision box. Connect the
    // endpoints of each stay, even when the box or its taper changes size.
    void Stay(const TCHAR* Mesh, FVector P, FVector A, FVector B, double Width)
    {
        Add(Mesh, P + (A+B)*50., {(B-A).Size(),Width,Width}, (B-A).ToOrientationQuat());
    }

    void DriveBank(FVector P, FVector S, int32 Index)
    {
        // Ashfall's stripped engines point their exhaust along -X. The raised
        // nacelle skins stop short of the exposed plumbing and the bell.
        const FVector X = FVector::ForwardVector;
        const FQuat Axis = FRotationMatrix::MakeFromZ(X).ToQuat();
        const double D = S.Y, L = S.X;
        auto Sleeve = [&](const TCHAR* Mesh, double At, double Diameter, double Length)
        {
            Add(Mesh,P+X*(At*L*100.),{D*Diameter,D*Diameter,L*Length},Axis);
        };
        Sleeve(Collar,.034,.66,.82);
        Sleeve(Cone,-.348,.99,.204);
        Sleeve(Rim,-.438,.985,.034);
        Sleeve(Collar,-.464,.92,.061);
        Sleeve(Rim,-.489,.78,.019);
        Sleeve(Collar,-.493,.71,.014);
        Sleeve(Rim,-.245,.89,.031);
        Sleeve(Rim,.196,.86,.036);
        Sleeve(Cone,.346,.94,.18);
        Sleeve(Collar,.424,.74,.109);
        Sleeve(Rim,.467,.76,.024);
        Sleeve(Collar,.483,.52,.034);
        for (int32 I=0; I<8; ++I)
        {
            const FQuat Q(X,I*UE_DOUBLE_TWO_PI/8.);
            auto Panel = [&](const TCHAR* Mesh, FVector At, FVector Size)
            {
                Add(Mesh,P+Q.RotateVector(At*100.),Size,Q);
            };
            const bool bBare = (I+Index)%4 == 0;
            Panel(Frame,{-6,35,0},{139,10,19});
            Panel(bBare ? Copper : Steel,{-25,40,0},{80,9,bBare ? 7. : 23.});
            if (!bBare) Panel(I%3 ? Frame : Pearl,{-34,45,0},{42,5,14});
            Panel(Copper,{41,40,0},{72,7,6});
            Panel(Pearl,{67,42,0},{26,9,16});
            Panel(Frame,{-101,43,0},{39,10,9});
        }
    }

    void YardCrane(FVector P, FVector S, double Out)
    {
        const bool bSheared = (P.Y>200000. && Out<0.) || (FMath::Abs(P.Y-162000.)<100. && Out>0.);
        auto Block = [&](const TCHAR* Mesh, FVector At, FVector Size)
        {
            Add(Mesh,P+At*100.,Size);
        };
        if (S.Z > S.X)
        {
            // Telescoping foot, twin uprights and alternating open webs.
            Block(Frame,{0,0,-66},{38,34,136});
            Block(Cone,{0,0,-98},{44,39,75});
            Block(Copper,{0,0,-12},{43,38,19});
            if (bSheared)
            {
                for (double Side : {-1.,1.})
                {
                    Stay(Steel,P,{0,Side*12,-8},{-Out*9,Side*12,68},14.);
                    Stay(Copper,P,{-Out*9,Side*12,65},{Out*11,Side*12,96+Side*22},9.);
                    Stay(Frame,P,{Out*11,Side*12,-8},{Out*14,Side*12,38-Side*11},9.);
                    Block(Steel,{Out*16,Side*11,-73},{7,10,109});
                }
                Block(Frame,{0,0,-104},{42,36,13});
                Block(Copper,{Out*18,0,-104},{6,26,6});
                Stay(Steel,P,{-Out*9,-12,56},{-Out*8,12,31},6.);
                return;
            }
            for (double Side : {-1.,1.})
            {
                Block(Steel,{0,Side*13,57},{28,9,141});
                Block(Pearl,{Out*14,Side*13,64},{5,7,130});
                for (int32 I=0; I<5; ++I)
                {
                    const double Y = I%2 ? 11. : -11.;
                    const double Z = I*25.;
                    Stay(I%2 ? Copper : Steel,P,{Side*10,Y,Z},{Side*10,-Y,Z+25},I%2 ? 4.6 : 4.);
                }
            }
            for (int32 I=0; I<4; ++I)
                Block(Steel,{Out*19,0,-105.+23*I},{5,31,11});
            Block(Frame,{0,0,119},{39,37,18});
            Block(Amber,{Out*19.5,0,119},{3,21,4});
        }
        else
        {
            if (bSheared)
            {
                Stay(Frame,P,{Out*34,0,-10},{-Out*26,0,9},13.);
                Block(Copper,{Out*27,0,-7},{15,39,11});
                return;
            }
            // The hoist carriage sits at the inboard end of the boom.
            Block(Frame,{0,0,0},{68,34,20});
            Block(Copper,{Out*8,0,8},{53,36,9});
            Block(Pearl,{-Out*26,0,0},{17,43.5,26.2});
            Block(Frame,{-Out*34,0,1},{3,32,14});
            Block(Amber,{-Out*35.5,0,2},{1,24,4});
            for (double Side : {-1.,1.})
            {
                Block(Steel,{Out*5,Side*18,0},{55,6,15});
                Block(Copper,{Out*16,Side*21.5,0},{9,2,12});
                Block(Frame,{Out*12,Side*8,12},{42,7,4});
            }
        }
    }

    void Yard(FVector P, FVector S, double Out)
    {
        auto Plate = [&](const TCHAR* Mesh, FVector At, FVector Size)
        {
            Add(Mesh,P+At*100.,Size);
        };
        const FQuat Across(FVector::ForwardVector,-UE_DOUBLE_HALF_PI);
        if (S.Y < 50.)
        {
            YardCrane(P,S,Out);
            return;
        }
        if (S.Y < 200.)
        {
            // Offset bridge, dark wraparound glazing and roof aerials.
            Plate(Frame,{0,0,-10},{89,130,58});
            Plate(Steel,{0,0,16},{76,110,29});
            Plate(Pearl,{0,0,29},{89,118,8});
            for (double Side : {-1.,1.})
            {
                Plate(Copper,{Side*41,0,-1},{11,137,19});
                Plate(Frame,{Side*38,0,20},{7,106,13});
                for (int32 I=0; I<5; ++I)
                    Plate(I==3 ? Guide : Amber,{Side*42,20.*I-40.,19},{2,14,4});
                Plate(Frame,{Side*22,0,35},{17,88,9});
            }
            return;
        }
        if (S.Z < 60.)
        {
            // Twin maintenance rails under the keel. Boxed machinery only
            // occupies alternate truss bays, leaving a visible shadow line.
            Plate(Frame,{0,0,0},{98,812,28});
            const double Pitch = S.Y / 14.;
            for (double Side : {-1.,1.})
            {
                for (double Face : {-1.,1.})
                    Plate(Steel,{Side*95,0,Face*16},{25,814,9});
                Add(Collar,P+FVector(Side*3800,0,-1000),{23,23,808},Across);
                Plate(Copper,{Side*18,0,-15},{4,795,6});
                for (int32 I=0; I<14; ++I)
                {
                    const double Y = (I-6.5)*Pitch;
                    const double Z = I%2 ? 15. : -15.;
                    Plate(I%3 ? Frame : Copper,{Side*69,Y,-4},{39,Pitch-3,29});
                    if (I%3==0) Plate(Steel,{Side*49,Y,-17},{83,11,8});
                    Stay(I%2 ? Pearl : Copper,P,{Side*99,Y-26,Z},{Side*99,Y+26,-Z},6.);
                    if (I%2) Plate(Steel,{Side*89,Y,0},{19,39,31});
                    if (I%3 == 1) Plate(Amber,{Side*107, Y,16},{2,26,3});
                }
            }
            return;
        }

        // Wide flight deck at the stern. Remove alternate sections of the
        // bow armour to expose radial bulkheads, pipes and diagonal stays.
        Plate(Frame,{0,-7,-2},{111,625,61});
        for (double Side : {-1.,1.})
        {
            Add(Collar,P+FVector(Side*4100,-450,-3400),{26,26,706},Across);
            Plate(Steel,{Side*32,0,34},{11,758,16});
            Plate(Copper,{Side*32,0,42},{6,742,4});
        }
        for (int32 I=0; I<12; ++I)
        {
            const double Y = (I-5.5)*62.;
            const bool bOpen = I == 0 || I == 6 || I == 8 || I >= 10;
            if (I && I<11) Add(Collar,P+FVector(0,100.*(Y-27),0),{157,103,10},Across);
            Plate(bOpen ? Frame : Steel,{0,Y,-37},{62,56,19});
            if (!bOpen) Plate(I%3 ? Steel : Copper,{0,Y,35},{51,55,26});
            for (double Side : {-1.,1.})
            {
                if (bOpen)
                {
                    Stay(Copper,P,{Side*67,Y-27,-27},{Side*67,Y+35,27},8.);
                    Plate(Steel,{Side*68,Y,29},{9,61,9});
                    Plate(Frame,{Side*68,Y,-29},{11,59,11});
                    continue;
                }
                Plate(I%4 == 2 ? Pearl : Steel,{Side*56,Y,0},{34,54,76});
                Plate(Frame,{Side*72,Y,4},{11,44,32});
                Plate(I==3 || I==7 ? Amber : Copper,{Side*77,Y,12},{4,32,4});
                Plate(I%4 ? Steel : Copper,{Side*50,Y,37},{30,49,19});
                Plate(Frame,{Side*50,Y,46},{17,35,6});
            }
        }
        // A torn bay with the deck below the missing pressure wall.
        for (double End : {-1.,1.})
        {
            Plate(TEXT("Kit00d1421ff"),{0,End*325,0},{124,9,83});
            Plate(Frame,{0,End*352,-38},{125,65,13});
            Plate(Steel,{-15,End*365,-43},{79,45,7});
            Plate(Copper,{24,End*371,-41},{7,34,8});
            for (double Side : {-1.,1.})
            {
                Plate(Frame,{Side*58,End*352,0},{14,65,80});
                for (double At : {337.,361.,379.})
                {
                    Plate(Steel,{Side*49,End*At,-1},{8,6,69});
                    Stay(Copper,P,{Side*49,End*At,11},{Side*30,End*At,36},6.);
                }
                Stay(Steel,P,{Side*57,End*379,36},{Side*14,End*382,25+Side*13},9.);
                Plate(Frame,{Side*26,End*353,37},{43,63,12});
                if (Side>0.) Plate(Amber,{Side*34,End*380,28},{23,5,4});
            }
            Stay(Copper,P,{-25,End*374,35},{-8,End*384,4},4.);
            Stay(Steel,P,{-49,End*361,-26},{-22,End*382,-12},7.);
        }
    }

    void Resonator(FVector P, FVector S)
    {
        // Both ranks of the relay use the same split ceramic shell. The
        // smaller field reeds keep the exposed conductor and fewer stays.
        const bool bRelay = S.X > 60.;
        const bool bLead = S.Z > 600.;
        const double D = FMath::Min(S.X,S.Y);
        const double H = S.Z;
        const double W = FMath::Min(D*.078,H*.025);
        const FVector Z = FVector::UpVector;
        Add(Collar,P,S*FVector(.79,.79,.139));
        Add(Collar,P,S*FVector(.211,.211,.883));
        for (double End : {-1.,1.})
        {
            const FQuat Tip = End > 0 ? FQuat::Identity : FQuat(FVector::ForwardVector,UE_DOUBLE_PI);
            auto Band = [&](const TCHAR* Mesh, double Height, double Span, double Depth)
            {
                Add(Mesh,P+Z*(End*Height*H*100.),S*FVector(Span,Span,Depth),Tip);
            };
            Band(Ice,.045,.84,.009);
            Band(Cone,.192,.675,.25);
            Band(Collar,.295,.526,.036);
            Band(Ice,.318,.44,.011);
            Band(Cone,.411,.305,.123);
            Band(Collar,.462,.268,.044);
            Band(Ice,.483,.213,.012);
            Band(Collar,.493,.148,.014);
            if (bRelay)
            {
                Band(Rim,.062,.826,.009);
                Band(Collar,.138,.683,.029);
                Band(Cone,.36,.33,.041);
            }
            // The outer rails diverge from the core, then converge on its
            // socket. Preserve the openings on oblique and axial views.
            for (int32 I=0; I<4; ++I)
            {
                const FVector Axis = I%2 ? FVector::RightVector : FVector::ForwardVector;
                const double Width = I%2 ? S.Y : S.X;
                auto Node = [&](double At, double R)
                {
                    return Axis*((I<2 ? 1. : -1.)*R*Width) + Z*(End*At*H);
                };
                const auto Foot = Node(.052,.37), Elbow = Node(.196,.423);
                const auto Fork = Node(.32,.33), TipBase = Node(.465,.091);
                Stay(I%2 ? Enamel : Pearl,P,Foot,Elbow,W*1.22);
                Stay(I%2 ? Pearl : Enamel,P,Elbow,Fork,W);
                Stay(bRelay ? Pearl : Steel,P,Fork,TipBase,W*.74);
                if (bRelay)
                {
                    Add(Frame,P+Elbow*100.,{W*1.6,W*1.6,W*3.});
                    Add(I%2 ? Guide : Enamel,P+(Elbow+Axis*(I<2 ? W*.82 : -W*.82))*100.,
                        I%2 ? FVector(W*.62,W*.24,W*1.9) : FVector(W*.24,W*.62,W*1.9));
                    Stay(Enamel,P,Node(.128,.25),Node(.196,.422),W*.65);
                }
            }
        }
        if (!bLead) return;
        // A stepped iris under each stage beacon on the two tallest pipes.
        const FQuat Lens = FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat();
        for (double Side : {-1.,1.})
        {
            auto Socket = [&](const TCHAR* Mesh, double Depth, double Diameter, double Length)
            {
                Add(Mesh,P+FVector(Side*Depth*100.,0,0),{Diameter,Diameter,Length},Lens);
            };
            Socket(Collar,26,52,15);
            Socket(Rim,33,45,5);
            Socket(Collar,35,39,4);
            Socket(Ice,36.5,26,2);
            for (int32 I=0; I<8; ++I)
            {
                const FQuat Q(FVector::ForwardVector,I*UE_DOUBLE_TWO_PI/8.);
                Add(I%2 ? Pearl : Enamel,P+Q.RotateVector({Side*3070,2450,0}),{8,8,7},Q);
            }
        }
    }

    void SurveySite(FVector P, FVector S, bool bSplice)
    {
        // Survey hulls are much smaller than the main yards. Fit details
        // to fractions of each box so even a tug's thruster stays inside.
        auto Fit = [&](const TCHAR* Mesh, FVector At, FVector Size)
        {
            Add(Mesh,P+At*S*100.,Size*S);
        };
        if (bSplice)
        {
            // Human cable, enamel ferrule and armoured end connectors.
            const FQuat Across(FVector::ForwardVector,-UE_DOUBLE_HALF_PI);
            Add(Collar,P,{S.X*.78,S.Z*.78,S.Y},Across);
            const bool bCable = S.Y > S.X;
            for (int32 I=-2; I<=2; ++I)
                Add(I%2 ? Rim : bCable ? Ice : Collar,P+FVector(0,I*S.Y*18.,0),
                    {S.X*.92,S.Z*.92,S.Y*(bCable ? .035 : .123)},Across);
            if (!bCable)
                for (double Side : {-1.,1.})
                {
                    Fit(Enamel,{Side*.4,0,0},{.15,.88,.53});
                    Fit(Frame,{Side*.46,0,0},{.06,.53,.27});
                    Fit(Guide,{Side*.492,0,0},{.016,.34,.075});
                }
            return;
        }
        if (S.X > S.Y*2.)
        {
            // Towline's paired pressure tanks have a recessed rear coupler.
            const FQuat Axis = FRotationMatrix::MakeFromZ(FVector::ForwardVector).ToQuat();
            Add(Collar,P,{S.Y*.82,S.Z*.82,S.X},Axis);
            for (int32 I=-2; I<=2; ++I)
                Add(I%2 ? Rim : Cone,P+FVector(I*18.*S.X,0,0),{S.Y,S.Z,S.X*.15},Axis);
            Fit(Copper,{0,0,.4},{.85,.19,.16});
            return;
        }
        if (S.Z > S.X*3. || S.Y > S.X*6.)
        {
            // Cradle 14's lattice mast and crossbeam.
            const bool bTall = S.Z > S.Y;
            auto Point = [&](double T, double Cross, double Side)
            {
                return FVector(Side*.34,bTall ? Cross : T,bTall ? T : Cross)*S;
            };
            for (double Side : {-1.,1.})
            {
                for (double Edge : {-1.,1.})
                    Add(Frame,P+Point(0,Edge*.34,Side)*100.,
                        bTall ? FVector(.23,.23,1)*S : FVector(.23,1,.23)*S);
                for (int32 I=0; I<6; ++I)
                {
                    const double K = I%2 ? .34 : -.34;
                    Stay(Copper,P,Point(-.48+I*.16,K,Side),Point(-.32+I*.16,-K,Side),S.X*(I%2 ? .14 : .17));
                }
            }
            Fit(Steel,{0,0,0},bTall ? FVector(.84,.9,.13) : FVector(.94,.13,.86));
            return;
        }
        // Glazed bridge on Iris, segmented decoy wings and the tug cabin.
        const bool bWing = S.Y > S.X*3.;
        const int32 Bays = S.Y > 65. ? 7 : 3;
        Fit(Frame,{0,0,0},{.78,.99,.82});
        for (int32 I=0; I<Bays; ++I)
        {
            const double Y = (I+.5)/Bays-.5;
            Fit(I%3 ? Steel : Copper,{0,Y,.36},{.91,.91/Bays,.28});
            Fit(bWing ? Pearl : Steel,{0,Y,-.37},{.87,.85/Bays,.23});
            Fit(I%3 == 2 ? Amber : Guide,{-.393,Y,.07},{.035,.68/Bays,.18});
            Fit(Frame,{.411,Y,0},{.116,.87/Bays,.59});
            Fit(Steel,{.476,Y,0},{.048,.61/Bays,.17});
        }
        for (double Side : {-1.,1.})
            Fit(Pearl,{-.398,Side*.456,0},{.2,.087,.76});
    }

    void Dress(const DorbitFlight::SectorGeometry::Piece& Piece, FVector P, int32 Index, uint32 MapId)
    {
        using DorbitFlight::SectorGeometry::Part;
        const FVector S(Piece.size.z, Piece.size.x, Piece.size.y);
        const FVector X = FVector::ForwardVector;
        switch (Piece.part)
        {
        case Part::Rock:
            Add(Basalt[Index % 3], P, FVector(2. * Piece.radius), FRotator(Index * 41., Index * 65., Index * 21.).Quaternion());
            break;
        case Part::Ore:
            Add(Basalt[Index % 3], P, S);
            break;
        case Part::Mill:
            Mill(P, S);
            break;
        case Part::Trestle:
            Trestle(P, S);
            break;
        case Part::Engine:
            DriveBank(P,S,Index);
            break;
        case Part::Keel:
        case Part::Gantry:
            Gallery(P,S,Piece.part == Part::Gantry);
            break;
        case Part::Dock:
            Yard(P,S,Piece.center.z < 1910. ? 1. : -1.);
            break;
        case Part::Survey:
        {
            if (MapId == 2 || MapId == 3)
            {
                SurveySite(P,S,MapId == 3);
                break;
            }
            Add(Steel, P, S);
            // Reinforcing ribs and navigation strips on both working faces.
            const int32 Bays = FMath::Max(1, FMath::RoundToInt32(S.Y / 46.));
            for (int32 I = 0; I < Bays; ++I)
            {
                const FVector Beam = P + FVector(0, ((I + .5) / Bays - .5) * S.Y * 100., 0);
                Add(Frame, Beam, FVector(S.X + 1, FMath::Min(6., S.Y * .2), S.Z + 1));
            }
            for (double Side : {-1., 1.})
                Add(Amber, P + FVector(Side * S.X * 50., 0, S.Z * 33.), FVector(1.5, S.Y * .85, 1));
            break;
        }
        case Part::Spindle:
            Resonator(P,S);
            break;
        case Part::Boat:
        {
            const double Gap = (Piece.center.z > -1750 ? 147. : 243.) - 28. - Piece.center.y - S.Z * .5;
            Lifeboat(P,Gap);
            break;
        }
        case Part::Ring:
        {
            // The ring is a pair of rolling tracks with a diagonal web.
            const FVector Radial = FVector(0, P.Y, P.Z).GetSafeNormal();
            const FQuat Q = FRotationMatrix::MakeFromZX(Radial, X).ToQuat();
            const double Width = FVector(0, P.Y, P.Z).Size() * .004;
            Add(Frame, P-Radial*1890., FVector(62,Width*.946,20), Q);
            Add(Amber, P-Radial*2920., FVector(8,Width*.855,1.3), Q);
            for (double Side : {-1.,1.})
            {
                const auto Face = P+X*(Side*2600.);
                Add(Steel,Face+Radial*2100.,{16,Width*1.12,16},Q);
                Add(Copper,Face+Radial*2820.,{7,Width*1.12,4},Q);
                const double Y = (Index%2 ? .5 : -.5)*Width;
                Stay(Steel,Face,Q.RotateVector({0,-Y,-19}),Q.RotateVector({0,Y,21}),10.);
                if (Index%4==0)
                {
                    Add(Frame,Face,{21,Width*.48,59},Q);
                    Add(Amber,Face+X*(Side*1050),{1.5,Width*.27,5},Q);
                }
            }
            break;
        }
        }
    }
};
}

void AFlightSector::SetBackdrop(uint32 MapId)
{
    using namespace SectorDressing;
    const FSectorSky Theme = SectorSky(MapId);
    // Keep the eye-centred sky behind the arena structures even during
    // a drive out past the radiation boundary.
    Sky->SetWorldScale3D(FVector(DorbitFlight::GalaxyGates::find(MapId) ? 110000. : 60000.));
    Dust->SetCustomPrimitiveDataFloat(0, float(MapId));
    Grit->SetCustomPrimitiveDataFloat(0, float(MapId));
    const FVector Moon = MapId == 7 ? FVector(3020,1570,-4320) : FVector(-Theme.Planet.X * .45,1250,-4600);
    // M_Orbit solves a fixed 1300 m sphere. Scale the whole eye-to-centre
    // vector to keep the limb aligned with the actual opaque mesh in flight.
    PlanetScale = 1300. / Theme.Radius;
    PlanetOffset = FVector(-Theme.Planet.Z, Theme.Planet.X, Theme.Planet.Y);
    MoonOffset = FVector(-Moon.Z, Moon.X, Moon.Y);
    Colony->SetWorldLocation(MapPoint(Theme.Planet * SkyScale));
    Colony->SetWorldScale3D(FVector(2. * Theme.Radius * SkyScale));
    SkySurface->SetVectorParameterValue(TEXT("SunDirection"), AsColor(Theme.SunAxis));
    Sun->SetWorldRotation((-Theme.SunAxis).Rotation());
    SetBounce(Theme.DustTint, MapId);
    LightSector(MapId);
}

void AFlightSector::GateEffects(const FTransform& Gate)
{
    using namespace SectorDressing;
    const FVector P = Gate.GetLocation();
    const FVector Axis = Gate.GetUnitAxis(EAxis::X);
    auto* Aperture = Model(TEXT("/Engine/BasicShapes/Plane.Plane"), P, 25.2);
    Aperture->SetWorldRotation(FRotationMatrix::MakeFromZ(Axis).Rotator());
    Aperture->SetCastShadow(false);
    auto* Energy = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_Aperture.M_Aperture"));
    Aperture->SetMaterial(0, Energy);
    bAssetsReady &= Energy != nullptr;
    for (int32 Side : {-1, 1})
        Lamp(P + Axis * (Side * 515.), FLinearColor(.025f,.72f,1.f), 3100, 90000);
}

// Register the M1 portal independently of the cached station components.
// Only the authority can open it. Arena exits belong to their own scenery.
void AFlightSector::ShowRift(uint32 MapId)
{
    using namespace SectorDressing;
    if (VisibleRift == MapId) return;
    if (VisibleRift)
        for (auto* Component : Rifts.FindChecked(VisibleRift)) Component->UnregisterComponent();
    VisibleRift = MapId;
    if (!MapId) return;
    if (auto* Cached = Rifts.Find(MapId))
    {
        for (auto* Component : *Cached) Component->RegisterComponent();
        return;
    }
    const auto Before = GetComponents();
    const auto P = ToScene(DorbitFlight::GalaxyGates::find(MapId)->portal);
    auto* Portal = Model(TEXT("TransitGate"), P, 1.);
    Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(MapPoint(FVector::ZeroVector) - P, FVector::UpVector).Rotator());
    GateEffects(Portal->GetComponentTransform());
    auto& Added = Rifts.Add(MapId);
    for (auto* Component : GetComponents())
        if (!Before.Contains(Component) && Component->IsRegistered()) Added.Add(Component);
}

void AFlightSector::BuildDestination(uint32 MapId)
{
    using namespace SectorDressing;
    const auto& Data = *DorbitFlight::SectorGeometry::layout(MapId);
    FSectorAssembly Kit;
    for (int32 I = 0; I < int32(Data.pieces.size()); ++I)
    {
        const auto& Piece = Data.pieces[I];
        const auto& Hull = Data.shapes[I];
        const FVector P = MapPoint(ToScene(Piece.center));
        UShapeComponent* Shape;
        if (Hull.radius > 0.)
        {
            auto* Ball = NewObject<USphereComponent>(this);
            Ball->InitSphereRadius(Hull.radius);
            Shape = Ball;
        }
        else
        {
            auto* Box = NewObject<UBoxComponent>(this);
            Box->InitBoxExtent(ToScene(Hull.extent));
            Shape = Box;
        }
        Shape->SetWorldLocation(P);
        Shape->SetCollisionProfileName(TEXT("BlockAll"));
        Shape->SetGenerateOverlapEvents(false);
        Shape->RegisterComponent();
        Kit.Dress(Piece, P, I, MapId);
    }

    const FVector Origin = MapPoint(FVector::ZeroVector);
    for (const auto& Gate : DorbitFlight::SectorRoutes::Gates)
    {
        if (Gate.source != MapId) continue;
        const FVector P = ToScene(Gate.position);
        auto* Portal = Model(TEXT("TransitGate"), P, 1.);
        Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(Origin - P, FVector::UpVector).Rotator());
        GateEffects(Portal->GetComponentTransform());
    }

    const auto* ExitGate = DorbitFlight::GalaxyGates::portal(MapId, 0);
    if (ExitGate)
    {
        const auto P = ToScene(ExitGate->position);
        auto* Portal = Model(TEXT("TransitGate"), P, 1.);
        Portal->SetCustomPrimitiveDataFloat(0, float(MapId));
        Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(Origin - P, FVector::UpVector).Rotator());
        GateEffects(Portal->GetComponentTransform());
    }

    const FSectorSky Theme = SectorSky(MapId);
    // Keep scenery beyond the flight boundary. The closer dust banks are
    // translucent and share the Map One volumetric material.
    auto Distant = [this](const TCHAR* Name, FVector At, double Scale, FRotator Rotation)
    {
        auto* Mesh = Model(Name, MapPoint(At * SkyScale), Scale * SkyScale);
        Mesh->SetWorldRotation(Rotation);
        Mesh->SetCastShadow(false);
    };
    if (MapId == 1)
    {
        Distant(TEXT("OrbitalDebris"), Theme.Planet, Theme.Radius / 1300., FRotator(15,7,-12));
        Distant(TEXT("Derelict"), {-1800,-520,-1320}, 2.8, FRotator(17,40,29));
        Distant(TEXT("Derelict"), {1350,180,1500}, 1.5, FRotator(6,-34,14));
    }
    else if (MapId == 2)
    {
        Distant(TEXT("Derelict"), {-1950,-340,-980}, 4.5, FRotator(-19,36,-13));
        Distant(TEXT("Debris0"), {-1800,-300,-980}, 1., FRotator(0,40,0));
        Distant(TEXT("Gantry"), {1590,325,-1520}, 2., FRotator(12,65,41));
    }
    else if (MapId == 3)
    {
        Distant(TEXT("OrbitalDebris"), Theme.Planet, 1.1, FRotator(63,90,25));
        Distant(TEXT("Gantry"), {-1500,-160,-2150}, 1., FRotator(0,90,0));
    }
    else if (!ExitGate)
    {
        Distant(TEXT("Debris0"), {-1800,-300,-2100}, 1., FRotator::ZeroRotator);
        Distant(TEXT("Debris1"), {1800,-300,-2100}, 1., FRotator::ZeroRotator);
    }

    PlaceKit(Kit.Batches);
    FSectorAssembly Horizon;
    if (ExitGate) ArenaScenery::Build(MapId, Horizon.Batches);
    FRandomStream Stream(4671 + MapId * 41);
    for (int32 I = 0; I < 480; ++I)
    {
        const double Angle = Stream.FRand() * UE_DOUBLE_TWO_PI;
        const double Range = Stream.FRandRange(1950.f, 2600.f);
        const double Height = Stream.FRandRange(-640.f, -220.f) + FMath::Sin(2. * Angle) * 140.;
        const FVector Location(Range * FMath::Cos(Angle), Height, Range * FMath::Sin(Angle));
        const double Radius = I % 23 ? 5.5 + 59.5 * FMath::Square(Stream.FRand()) : Stream.FRandRange(90.f, 138.f);
        const double Scale = ExitGate ? 10. : SkyScale;
        const FVector Cut = MapId == DorbitFlight::GalaxyGates::Vashar ? FVector(.59,.62,1.43) : FVector::OneVector;
        const FQuat Turn = Stream.VRand().Rotation().Quaternion();
        // Korrath's belt lies beyond its planet. The sky material keeps the
        // lighting of rocks behind it, so leave out the ones it should hide.
        if (MapId == DorbitFlight::GalaxyGates::Korrath)
        {
            const double Apart = FMath::Acos(FVector::DotProduct(Location.GetSafeNormal(), Theme.Planet.GetSafeNormal()));
            if (Apart < FMath::Asin(Theme.Radius / Theme.Planet.Size()) + Radius / Range + .09) continue;
        }
        Horizon.Add(Basalt[I % 3], MapPoint(Location * Scale), Cut*(2. * Radius * Scale), Turn);
    }
    // No solar shadow passes for the distant belt or arena backdrop.
    TArray<UInstancedStaticMeshComponent*> DistantParts;
    PlaceKit(Horizon.Batches, &DistantParts);

    auto* CloudMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_Dust.M_Dust"));
    bAssetsReady &= CloudMaterial != nullptr;
    Stream.Initialize(9203 + MapId * 67);
    for (int32 I = 0; CloudMaterial && I < 16; ++I)
    {
        const FVector Axis = Stream.VRand() * FVector(1.,.35,1.);
        const FVector Centre = MapPoint(Axis.GetSafeNormal() * Stream.FRandRange(350.f,1500.f) * SkyScale);
        const FVector Radii = FVector(1.,.85,.54) * Stream.FRandRange(260.f,560.f) * SkyScale * 100.;
        auto* Shell = Model(TEXT("/Engine/BasicShapes/Sphere.Sphere"), Centre, 1.);
        Shell->SetWorldScale3D(Radii / 50.);
        Shell->SetCastShadow(false);
        auto* Cloud = Shell->CreateDynamicMaterialInstance(0, CloudMaterial);
        Cloud->SetVectorParameterValue(TEXT("Centre"), AsColor(Centre));
        Cloud->SetVectorParameterValue(TEXT("Radii"), AsColor(Radii));
        // Frontier's banks belong to the violet gas. Its bounce light stays icy.
        Cloud->SetVectorParameterValue(TEXT("Tint"), MapId == 3 ? FLinearColor(.021f,.014f,.052f) : Theme.DustTint);
    }
}

void AFlightSector::PlaceKit(TMap<FString, TArray<FTransform>>& Batches, TArray<UInstancedStaticMeshComponent*>* Parts)
{
    using namespace SectorDressing;
    for (auto& Entry : Batches)
    {
        const FString& Name = Entry.Key;
        const FString Asset = FString::Printf(TEXT("/Game/Trial/%s.%s"), *Name, *Name);
        auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Asset);
        if (!Mesh)
        {
            UE_LOG(LogTemp, Error, TEXT("Missing sector mesh %s"), *Name);
            bAssetsReady = false;
            continue;
        }
        auto* Batch = NewObject<UInstancedStaticMeshComponent>(this);
        if (Parts)
        {
            Batch->SetMobility(EComponentMobility::Movable);
            Batch->SetCastShadow(false);
            Parts->Add(Batch);
        }
        Batch->SetStaticMesh(Mesh);
#if WITH_EDITOR
        // This surface first loads on arrival, after the startup shader wait.
        if (Name == TEXT("SylithArch"))
            if (auto* Material = Mesh->GetMaterial(0)) Material->GetBaseMaterial()->EnsureIsComplete();
#endif
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCanEverAffectNavigation(false);
        if (Name.StartsWith(TEXT("Basalt")))
        {
            const FString Solid = FString::Printf(TEXT("/Game/Trial/M_Solid_%s.M_Solid_%s"), *Name, *Name);
            auto* Surface = LoadObject<UMaterialInterface>(nullptr, *Solid);
            bAssetsReady &= Surface != nullptr;
            Batch->SetMaterial(0, Surface);
            // The rock pivots and dimensions vary. Fit each irregular mesh to
            // its own collision bounds before applying its orientation.
            const FBoxSphereBounds Bounds = Mesh->GetBounds();
            for (FTransform& Pose : Entry.Value)
            {
                Pose.SetScale3D(Pose.GetScale3D() * 50. / Bounds.BoxExtent);
                Pose.AddToTranslation(-Pose.TransformVector(Bounds.Origin));
            }
        }
        Batch->AddInstances(Entry.Value, false, true, false);
        Batch->RegisterComponent();
    }
}

void AFlightSector::UpdateConstruction(const DorbitFlight::Expedition::View& Log, bool bLit)
{
    using namespace SectorDressing;
    namespace Field = DorbitFlight::Expedition;
    uint32 Key = (VisibleSector << 1) | uint32(bLit);
    for (const auto Stage : Log.stages) Key = (Key << 2) | Stage;
    if (Key == ConstructionKey) return;
    ConstructionKey = Key;
    Sweep = nullptr;
    for (auto* Part : Fixtures) Part->DestroyComponent();
    Fixtures.Reset();
    if (Field::index(VisibleSector) < 0) return;
    const auto Before = GetComponents();
    FSectorAssembly Kit;
    const auto Stage = Log.stages[VisibleSector];
    const FLinearColor Colors[] = {{1.f,.095f,.013f}, {1.f,.54f,.08f}, {.04f,.78f,1.f}, {1.f,.02f,.04f}};
    const FLinearColor Hue = Colors[Stage];
    const auto Strip = [](int32 Level) { return Level == 2 ? Guide : Level == 3 ? Copper : Amber; };
    const FVector Centre = ToScene(Field::location(VisibleSector, Field::Hub));
    if (VisibleSector == 0)
    {
        for (auto* Circuit : ApproachLamps)
        {
            Circuit->SetVisibility(bLit);
            if (bLit) continue;
            for (int32 I = 0; I < Circuit->GetInstanceCount(); ++I)
            {
                FTransform Pose;
                Circuit->GetInstanceTransform(I, Pose, true);
                Kit.Batches.FindOrAdd(Amber).Add(Pose);
            }
        }
        if (bLit)
        {
            const FLinearColor Green(.05f,1.f,.64f);
            Lamp(MapPoint(FVector(-217.17,21.47,435.96)), Green, 1000, 5200);
            if (!DishRim.IsEmpty())
            {
                Sweep = Glow(TEXT("/Engine/BasicShapes/Sphere.Sphere"), Green, TEXT("M_Beacon"));
                Sweep->SetWorldScale3D(FVector(3.));
                Sweep->SetWorldLocation(DishRim[0]);
            }
        }
        // Sensor banks, cargo racks, engineering panels and the decoder on
        // the aft wall of Outpost 01 mirror the first four facilities.
        const FVector Outpost = ToScene(DorbitFlight::Outpost01);
        auto Panel = [&](int32 Map, FVector Offset, double Width)
        {
            const int32 Level = Log.stages[Map];
            if (!Level) return;
            const FVector P = Outpost + Offset * 100.;
            Kit.Add(Frame, P, FVector(2, Width, 4));
            Kit.Add(Level == 1 ? Copper : Pearl, P - FVector(110,0,0), FVector(.4, Width * .85, 3));
            Kit.Add(Strip(Level), P - FVector(140,0,0), FVector(.3, Width * .72, .6));
        };
        for (double Side : {-1., 1.})
        {
            for (double X : {27.,37.8}) Panel(0, FVector(-56.53,Side*X,-18.4), 8.);
            for (int32 I = 0; I < 3; ++I) Panel(1, FVector(-56.74,Side*(21.+9.4*I),-36), 7.);
            for (int32 I = 0; I < 4; ++I) Panel(2, FVector(-55.65,Side*(5.4+10.8*I),-8.78), 9.);
        }
        Panel(3, FVector(-65.57,-7.6,-39.3), 5.);
        // Complete the missing supports and face plates on the torn ring.
        for (int32 I : {2,5,16,20})
        {
            if (!Stage) break;
            const FQuat Q(FVector::ForwardVector, I * UE_DOUBLE_TWO_PI / 32.);
            auto Plate = [&](const TCHAR* Mesh, FVector Offset, FVector Size)
            {
                Kit.Add(Mesh, Centre + Q.RotateVector(Offset * 100.), Size, Q);
            };
            for (double Side : {-1.,1.})
            {
                Plate(Steel, FVector(Side*17,0,304), FVector(32,47,18));
                if (Stage == 1) Plate(Copper, FVector(Side*32,0,320), FVector(4,52,5));
                else Plate(Pearl, FVector(Side*35,0,278), FVector(9,38,29));
                Plate(Strip(Stage), FVector(Side*41,0,278), FVector(3,28,5));
            }
        }
    }
    for (double Side : {-1., 1.})
        for (double Face : {-1., 1.})
        {
            FVector At;
            switch (VisibleSector)
            {
            case 0: At = FVector(1800,350,-1718) + (Face > 0 ? FVector(290*Side,0,0) : FVector(0,290*Side,0)); break;
            case 1: At = FVector(-2100 + Side * 223, -496, -1480 + Face * 109); break;
            case 2: At = FVector(Side > 0 ? 1708 : 1646, -580, 1910 + Face * 81); break;
            // The lead resonators have 75 m of depth. Place each active
            // beacon half a metre in front of its iris on that same face.
            case 3: At = FVector(-1750 + Side * 157, 638, 1850 + Face * 38); break;
            default: At = FVector(Side * 170, 0, -1750 + Face * 405); break;
            }
            Lamp(MapPoint(At), Hue, 10800, Stage == 3 ? 121600 : 380000);
            Beacon(MapPoint(At), Hue, VisibleSector ? 65 : 100);
            if (Stage) Kit.Add(Strip(Stage), MapPoint(At), FVector(4,4,Stage == 1 ? 12 : 26));
        }
    if (Stage >= 2)
    {
        // SurveyArt's 57 m arch. No collider in the central arrival lane.
        const FVector At = ToScene(Field::location(VisibleSector, Field::Beacon));
        for (int32 I = -10; I <= 10; ++I)
        {
            const FQuat Q(FVector::ForwardVector, I * UE_DOUBLE_TWO_PI / 32.);
            const FVector Radial = Q.GetAxisZ();
            auto Rail = [&](const TCHAR* Mesh, FVector Offset, FVector Dimensions)
            {
                Kit.Add(Mesh, At + Q.RotateVector(Offset * 100.), Dimensions, Q);
            };
            const bool bNode = I % 4 == 0 || FMath::Abs(I) >= 9;
            Rail(Frame, {0,0,57}, {13,11.25,8});
            Rail(TEXT("Kit0171f30ff"), {0,0,52}, {16,10.3,3});
            Rail(Strip(Stage), {0,0,50.4}, {9,9.4,.7});
            for (double Side : {-1.,1.})
            {
                Rail(Strip(Stage), {Side*7,0,52}, {3.5,9.8,1.4});
                Rail(Frame, {Side*7,0,57}, {4,10.5,6});
                Rail(Steel, {Side*7,0,60}, {5,10.2,1});
                Rail(Copper, {Side*7,0,62}, {1.8,11.2,1.8});
                if (bNode)
                {
                    Rail(Pearl, {Side*7,0,60}, {9,9.8,15});
                    Rail(Strip(Stage), {Side*11.6,0,57}, {.6,7,3});
                    Rail(Copper, {Side*11,0,64}, {2,9.8,2});
                }
                else if (I % 2)
                {
                    Rail(Pearl, {Side*10,0,57}, {3,7,7});
                    Rail(Frame, {Side*11.6,0,57}, {.5,5,1.4});
                }
                else Rail(Amber, {Side*9.5,0,60}, {1.3,5,.8});
                if (FMath::Abs(I) == 10)
                {
                    Rail(Frame, {Side*10,I*.6,63}, {4,6,16});
                    Rail(Amber, {Side*12,I*.6,60}, {1,1.5,9});
                }
            }
            if (!bNode) continue;
            Rail(Cone, {0,0,67}, {15,10,16});
            Rail(Copper, {0,0,73}, {11,7,5});
            Rail(Frame, {0,0,76}, {9,6,2});
            Rail(Strip(Stage), {0,0,77}, {6,3,1});
            Beacon(At + Radial * 7770., Hue, 20);
        }
    }
    PlaceKit(Kit.Batches);
    for (auto* Component : GetComponents())
        if (!Before.Contains(Component) && Component->IsRegistered()) Fixtures.Add(Component);
}

void AFlightSector::CacheScenery(uint32 MapId)
{
    using namespace SectorDressing;
    const auto Before = GetComponents();
    if (MapId == 0)
    {
        BuildStation();
        BuildField();
    }
    else
    {
        BuildDestination(MapId);
        LightWorks(MapId);
    }

    auto& Added = Scenery.Add(MapId);
    for (auto* Component : GetComponents())
    {
        if (Before.Contains(Component) || !Component->IsRegistered()) continue;
        if (MapId)
            if (auto* Batch = Cast<UInstancedStaticMeshComponent>(Component))
                Batch->SetCustomPrimitiveDataFloat(0, float(MapId));
        Added.Add(Component);
    }
}

void AFlightSector::ShowSector(uint32 MapId)
{
    using namespace SectorDressing;
    if (VisibleSector == MapId || (MapId != 0 && !DorbitFlight::SectorGeometry::layout(MapId))) return;

    // Unregister removes lights, render proxies and physics together. The
    // actor retains ownership, so revisiting a map reuses the same components.
    for (auto* Component : Scenery.FindChecked(VisibleSector)) Component->UnregisterComponent();
    if (auto* Cached = Scenery.Find(MapId))
    {
        for (auto* Component : *Cached) Component->RegisterComponent();
    }
    else CacheScenery(MapId);
    VisibleSector = MapId;
    RefreshContactModels();
    SetBackdrop(MapId);
    bHasEye = false;
    DriftSpeed = FVector::ZeroVector;
    ClearCombatFX();
}
