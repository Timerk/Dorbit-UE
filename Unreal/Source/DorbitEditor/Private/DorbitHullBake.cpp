#include "DorbitHullBake.h"

#include "Async/ParallelFor.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Math/RandomStream.h"
#include "StaticMeshAttributes.h"

namespace DorbitMesh
{
namespace HullBake
{
constexpr double Cell = 12.;     // Edge lookup grid.
constexpr double Band = 9.;      // Widest wear any hull material asks for.
constexpr float Clear = 1000.f;  // No exposed edge within the band.
constexpr int32 Rays = 24;

struct FFace
{
    int32 Id[3];
    FVector P[3];
    FVector N;
    FVector Shade[3];
    bool bValid = false;
};

struct FEdge
{
    FVector A, B;
    int32 Side[2];
};

FIntVector Slot(const FVector& P)
{
    return {FMath::FloorToInt32(P.X / Cell), FMath::FloorToInt32(P.Y / Cell), FMath::FloorToInt32(P.Z / Cell)};
}

// The vertices of a chamfer keep one shared normal or split it at the crease.
// Barrel facets are smooth and shallow, so ask more of a smooth joint.
bool Exposed(const FFace& A, const FFace& B)
{
    const double Turn = FVector::DotProduct(A.N, B.N);
    const FVector Reach = (B.P[0] + B.P[1] + B.P[2] - A.P[0] - A.P[1] - A.P[2]) / 3.;
    if (Turn > .914 || FVector::DotProduct(A.N, Reach) >= 0.) return false;
    double Shared = 1.;
    for (int32 I = 0; I < 3; ++I)
        for (int32 J = 0; J < 3; ++J)
            if (A.Id[I] == B.Id[J]) Shared = FMath::Min(Shared, FVector::DotProduct(A.Shade[I], B.Shade[J]));
    return Shared < .985 || Turn < .829;
}

// A signed distance from the edge's line, growing across the given face.
bool Measure(const FFace& Face, const TArray<FFace>& Faces, const FEdge& Edge, FVector3f& Out, double& Gap)
{
    const FFace* Owner = nullptr;
    for (int32 Side : Edge.Side)
        if (FVector::DotProduct(Faces[Side].N, Face.N) > .97) Owner = &Faces[Side];
    if (!Owner || FMath::Abs(FVector::DotProduct(Face.N, Edge.A - Face.P[0])) > .6 ||
        FMath::Abs(FVector::DotProduct(Face.N, Edge.B - Face.P[0])) > .6) return false;
    FVector In = FVector::CrossProduct(Face.N, Edge.B - Edge.A).GetSafeNormal();
    if (FVector::DotProduct(In, (Owner->P[0] + Owner->P[1] + Owner->P[2]) / 3. - Edge.A) < 0.) In = -In;
    double Most = 0.;
    for (int32 I = 0; I < 3; ++I)
    {
        const double D = FVector::DotProduct(In, Face.P[I] - Edge.A);
        if (D < -.6) return false;
        Out[I] = float(FMath::Max(D, 0.));
        Most = FMath::Max(Most, D);
    }
    if (Most < .05) return false;
    Gap = MAX_dbl;
    for (const FVector& End : {Edge.A, Edge.B, (Edge.A + Edge.B) * .5})
        Gap = FMath::Min(Gap, FVector::Dist(End, FMath::ClosestPointOnTriangleToPoint(End, Face.P[0], Face.P[1], Face.P[2])));
    // Reject a short edge whose line runs on across a larger concave plate.
    for (int32 I = 0; I < 6; ++I)
    {
        const FVector P = I < 3 ? Face.P[I] : (Face.P[I - 3] + Face.P[(I - 2) % 3]) * .5;
        const double Reach = FMath::PointDistToSegment(P, Edge.A, Edge.B);
        Gap = FMath::Min(Gap, Reach);
        if (FVector::DotProduct(In, P - Edge.A) < 2. && Reach > 12.) return false;
    }
    return Gap < Band;
}
}

int32 BakeHull(FMeshDescription& Description)
{
    using namespace HullBake;
    using namespace UE::Geometry;
    FStaticMeshAttributes Attributes(Description);
    const auto Positions = Attributes.GetVertexPositions();
    const auto Normals = Attributes.GetVertexInstanceNormals();
    auto UVs = Attributes.GetVertexInstanceUVs();
    auto Colors = Attributes.GetVertexInstanceColors();
    bool bUnwrap = false, bWhite = true;
    for (const FVertexInstanceID Corner : Description.VertexInstances().GetElementIDs())
    {
        bUnwrap |= !UVs.Get(Corner, 1).IsZero();
        bWhite &= Colors[Corner].Equals(FVector4f(1.f, 1.f, 1.f, 1.f), .001f);
    }
    const int32 Channel = bUnwrap ? 2 : 1;
    // Painted orchard machines keep their pigments and use UV2 for exposure.
    if (bUnwrap || !bWhite) UVs.SetNumChannels(3);
    check(bWhite || !bUnwrap);

    // Parts share no vertices across material sections. Weld by position.
    TMap<FIntVector, int32> Welded;
    TArray<FTriangleID> Triangles;
    TArray<FFace> Faces;
    for (const FTriangleID Triangle : Description.Triangles().GetElementIDs())
    {
        FFace& Face = Faces.AddDefaulted_GetRef();
        Triangles.Add(Triangle);
        const auto Corners = Description.GetTriangleVertexInstances(Triangle);
        for (int32 I = 0; I < 3; ++I)
        {
            Face.P[I] = FVector(Positions[Description.GetVertexInstanceVertex(Corners[I])]);
            Face.Shade[I] = FVector(Normals[Corners[I]]);
            const FIntVector Key(FMath::RoundToInt32(Face.P[I].X * 50.), FMath::RoundToInt32(Face.P[I].Y * 50.),
                FMath::RoundToInt32(Face.P[I].Z * 50.));
            Face.Id[I] = Welded.FindOrAdd(Key, Welded.Num());
        }
        Face.N = FVector::CrossProduct(Face.P[2] - Face.P[0], Face.P[1] - Face.P[0]).GetSafeNormal(1e-10);
        Face.bValid = !Face.N.IsZero() && Face.Id[0] != Face.Id[1] && Face.Id[1] != Face.Id[2] && Face.Id[0] != Face.Id[2];
    }

    TArray<int32> Parent;
    for (int32 I = 0; I < Welded.Num(); ++I) Parent.Add(I);
    const auto Root = [&Parent](int32 I)
    {
        while (Parent[I] != I) I = Parent[I] = Parent[Parent[I]];
        return I;
    };
    TMap<uint64, FIntVector> Joints; // Two faces and a count.
    for (int32 F = 0; F < Faces.Num(); ++F)
    {
        const FFace& Face = Faces[F];
        for (int32 I = 0; I < 3; ++I)
        {
            const int32 A = Face.Id[I], B = Face.Id[(I + 1) % 3];
            Parent[Root(A)] = Root(B);
            if (!Face.bValid) continue;
            auto& Joint = Joints.FindOrAdd(uint64(FMath::Min(A, B)) << 32 | uint32(FMath::Max(A, B)), FIntVector(F, F, 0));
            Joint.Y = F;
            ++Joint.Z;
        }
    }

    TArray<FEdge> Edges;
    TMap<FIntVector, TArray<int32>> Grid;
    for (const auto& [Key, Joint] : Joints)
    {
        if (Joint.Z != 2 || !Exposed(Faces[Joint.X], Faces[Joint.Y])) continue;
        const FFace& Face = Faces[Joint.X];
        FEdge Edge{FVector::ZeroVector, FVector::ZeroVector, {Joint.X, Joint.Y}};
        for (int32 I = 0; I < 3; ++I)
        {
            if (Face.Id[I] == int32(Key >> 32)) Edge.A = Face.P[I];
            if (Face.Id[I] == int32(uint32(Key))) Edge.B = Face.P[I];
        }
        const int32 Index = Edges.Add(Edge);
        const int32 Steps = FMath::CeilToInt32(FVector::Dist(Edge.A, Edge.B) / (Cell * .5)) + 1;
        for (int32 I = 0; I <= Steps; ++I) Grid.FindOrAdd(Slot(FMath::Lerp(Edge.A, Edge.B, double(I) / Steps))).AddUnique(Index);
    }

    // Exposure per corner, sampled just inside its own face.
    FDynamicMesh3 Solid;
    FBox Bounds(ForceInit);
    for (const FFace& Face : Faces)
    {
        int32 Id[3];
        for (int32 I = 0; I < 3; ++I)
        {
            Id[I] = Solid.AppendVertex(Face.P[I]);
            Bounds += Face.P[I];
        }
        if (Face.bValid) Solid.AppendTriangle(Id[0], Id[1], Id[2]);
    }
    const FDynamicMeshAABBTree3 Tree(&Solid);
    const double Range = Bounds.GetSize().GetMax() * .11;
    FVector Fan[Rays];
    for (int32 I = 0; I < Rays; ++I)
    {
        const double Z = FMath::Sqrt((I + .5) / Rays), Turn = I * 2.399963;
        const double Flat = FMath::Sqrt(1. - Z * Z);
        Fan[I] = FVector(FMath::Cos(Turn) * Flat, FMath::Sin(Turn) * Flat, Z);
    }

    TArray<FVector2f> Distance;
    TArray<float> Sky;
    Distance.SetNum(Faces.Num() * 3);
    Sky.SetNum(Faces.Num() * 3);
    ParallelFor(Faces.Num(), [&](int32 F)
    {
        const FFace& Face = Faces[F];
        FVector3f Best[2] = {FVector3f(Clear), FVector3f(Clear)};
        double Score[2] = {MAX_dbl, MAX_dbl};
        if (Face.bValid)
        {
            FBox Box(Face.P, 3);
            Box = Box.ExpandBy(Band);
            const FIntVector Low = Slot(Box.Min), High = Slot(Box.Max);
            TSet<int32> Seen;
            for (int32 X = Low.X; X <= High.X; ++X)
                for (int32 Y = Low.Y; Y <= High.Y; ++Y)
                    for (int32 Z = Low.Z; Z <= High.Z; ++Z)
                        if (const auto* Near = Grid.Find(FIntVector(X, Y, Z)))
                            for (int32 Index : *Near)
                            {
                                bool bSeen = false;
                                Seen.Add(Index, &bSeen);
                                FVector3f D;
                                double Gap;
                                if (bSeen || !Measure(Face, Faces, Edges[Index], D, Gap)) continue;
                                Gap += .01 * D.GetMax();
                                // Collinear pieces of one long edge count once.
                                if (D.Equals(Best[0], .3f))
                                {
                                    Score[0] = FMath::Min(Score[0], Gap);
                                }
                                else if (Gap < Score[0])
                                {
                                    Best[1] = Best[0]; Score[1] = Score[0];
                                    Best[0] = D; Score[0] = Gap;
                                }
                                else if (Gap < Score[1])
                                {
                                    Best[1] = D; Score[1] = Gap;
                                }
                            }
        }
        const FVector Middle = (Face.P[0] + Face.P[1] + Face.P[2]) / 3.;
        for (int32 I = 0; I < 3; ++I)
        {
            Distance[F * 3 + I] = FVector2f(Best[0][I], Best[1][I]);
            float& Open = Sky[F * 3 + I];
            Open = 1.f;
            if (!Face.bValid) continue;
            FVector U, V;
            Face.N.FindBestAxisVectors(U, V);
            const FVector From = Face.P[I] + Face.N * .3 + (Middle - Face.P[I]).GetClampedToMaxSize(1.5) * .5;
            double Blocked = 0.;
            for (const FVector& Ray : Fan)
            {
                IMeshSpatial::FQueryOptions Options;
                Options.MaxDistance = Range;
                double Hit = MAX_dbl;
                int32 Triangle = IndexConstants::InvalidID;
                FVector3d Weights;
                if (Tree.FindNearestHitTriangle(FRay3d(From, U * Ray.X + V * Ray.Y + Face.N * Ray.Z), Hit, Triangle, Weights, Options))
                    Blocked += FMath::Square(1. - FMath::Min(Hit / Range, 1.));
            }
            Open = 1.f - float(Blocked / Rays);
        }
    });

    for (int32 F = 0; F < Faces.Num(); ++F)
    {
        const auto Corners = Description.GetTriangleVertexInstances(Triangles[F]);
        for (int32 I = 0; I < 3; ++I)
        {
            UVs.Set(Corners[I], Channel, Distance[F * 3 + I]);
            // Identical source order gives each part the same tone on every import.
            const float Tone = FRandomStream(Root(Faces[F].Id[0]) * 7919 + 17).GetFraction();
            if (!bWhite)
            {
                UVs.Set(Corners[I], 2, FVector2f(Sky[F * 3 + I], Tone));
                continue;
            }
            Colors[Corners[I]] = FVector4f(FLinearColor::FromSRGBColor(FColor(
                uint8(FMath::RoundToInt32(FMath::Clamp(Sky[F * 3 + I], 0.f, 1.f) * 255.f)), uint8(Tone * 255.f), 255, 255)));
        }
    }
    return Channel;
}

void BakeExposure(FMeshDescription& Description)
{
    using namespace UE::Geometry;
    constexpr int32 Count = 20;
    constexpr double Near = 1100., Far = 9000.;
    FStaticMeshAttributes Attributes(Description);
    const auto Positions = Attributes.GetVertexPositions();
    auto UVs = Attributes.GetVertexInstanceUVs();
    FDynamicMesh3 Solid;
    TArray<FTriangleID> Triangles;
    TArray<FVector> Normals;
    for (const FTriangleID Triangle : Description.Triangles().GetElementIDs())
    {
        const auto Corners = Description.GetTriangleVertices(Triangle);
        const FVector A(Positions[Corners[0]]), B(Positions[Corners[1]]), C(Positions[Corners[2]]);
        const FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal(1e-10);
        if (N.IsZero()) continue;
        const int32 First = Solid.AppendVertex(A);
        Solid.AppendVertex(B);
        Solid.AppendVertex(C);
        Solid.AppendTriangle(First, First + 1, First + 2);
        Triangles.Add(Triangle);
        Normals.Add(N);
    }
    const FDynamicMeshAABBTree3 Tree(&Solid);
    FVector Fan[Count];
    for (int32 I = 0; I < Count; ++I)
    {
        const double Z = FMath::Sqrt((I + .5) / Count), Turn = I * 2.399963, Flat = FMath::Sqrt(1. - Z * Z);
        Fan[I] = FVector(FMath::Cos(Turn) * Flat, FMath::Sin(Turn) * Flat, Z);
    }
    TArray<float> Sky;
    Sky.SetNum(Triangles.Num() * 3);
    ParallelFor(Triangles.Num(), [&](int32 F)
    {
        FVector P[3], U, V;
        for (int32 I = 0; I < 3; ++I) P[I] = Solid.GetVertex(F * 3 + I);
        Normals[F].FindBestAxisVectors(U, V);
        for (int32 I = 0; I < 3; ++I)
        {
            // Step off the corner so a flush neighbour does not swallow it.
            const FVector Inward = (P[0] + P[1] + P[2]) / 3. - P[I];
            const FVector From = P[I] + Normals[F] * 3. + Inward.GetClampedToMaxSize(12.) * .5;
            double Blocked = 0.;
            int32 Buried = 0;
            for (const FVector& Ray : Fan)
            {
                const FVector Along = U * Ray.X + V * Ray.Y + Normals[F] * Ray.Z;
                IMeshSpatial::FQueryOptions Options;
                Options.MaxDistance = Far;
                double Hit = MAX_dbl;
                int32 Triangle = IndexConstants::InvalidID;
                FVector3d Weights;
                if (!Tree.FindNearestHitTriangle(FRay3d(From, Along), Hit, Triangle, Weights, Options)) continue;
                Buried += FVector::DotProduct(Along, Normals[Triangle]) > 0.;
                Blocked += .62 * FMath::Max(1. - Hit / Near, 0.) + .38 * FMath::Max(1. - Hit / Far, 0.);
            }
            // Corners sunk into another part are never seen. Leave them neutral, as
            // their value still blends across the visible part of the face.
            Sky[F * 3 + I] = Buried > Count / 2 ? .55f : 1.f - float(Blocked / Count);
        }
    });
    for (int32 F = 0; F < Triangles.Num(); ++F)
    {
        const auto Corners = Description.GetTriangleVertexInstances(Triangles[F]);
        for (int32 I = 0; I < 3; ++I)
            UVs.Set(Corners[I], 1, FVector2f(Sky[F * 3 + I], UVs.Get(Corners[I], 1).Y));
    }
}
}
