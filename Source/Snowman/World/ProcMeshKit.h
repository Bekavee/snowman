#pragma once

// Tiny helpers for building flat-shaded procedural meshes out of boxes, prisms,
// spikes and rings, with a vertex color per face (alpha = glow). Positions are
// in meters; ToUU converts when the section is handed to a mesh component.
#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

namespace procmesh
{
inline FColor Col(float R, float G, float B, float Glow = 0.f)
{
	auto Q = [](float V) { return static_cast<uint8>(FMath::Clamp(V, 0.f, 1.f) * 255.f + 0.5f); };
	return FColor(Q(R), Q(G), Q(B), Q(Glow));
}

inline FColor Mix(const FColor& A, const FColor& B, float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	auto L = [T](uint8 X, uint8 Y) { return static_cast<uint8>(FMath::RoundToInt(X + (Y - X) * T)); };
	return FColor(L(A.R, B.R), L(A.G, B.G), L(A.B, B.B), L(A.A, B.A));
}

struct FSection
{
	TArray<FVector> Verts; // meters until Commit
	TArray<FVector> Normals;
	TArray<FColor> Colors;
	TArray<int32> Tris;

	int32 Num() const { return Verts.Num(); }

	// A flat quad A-B-C-D (any winding); the face points along Want.
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Color, const FVector& Want)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		const bool bFlip = FVector::DotProduct(N, Want) < 0.0;
		if (bFlip)
		{
			N = -N;
		}
		const int32 I = Verts.Num();
		Verts.Append({ A, B, C, D });
		Normals.Append({ N, N, N, N });
		Colors.Append({ Color, Color, Color, Color });
		// Unreal's front faces wind clockwise seen from the front.
		if (bFlip)
		{
			Tris.Append({ I, I + 1, I + 2, I, I + 2, I + 3 });
		}
		else
		{
			Tris.Append({ I, I + 2, I + 1, I, I + 3, I + 2 });
		}
	}

	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Color, const FVector& Want)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		const bool bFlip = FVector::DotProduct(N, Want) < 0.0;
		if (bFlip)
		{
			N = -N;
		}
		const int32 I = Verts.Num();
		Verts.Append({ A, B, C });
		Normals.Append({ N, N, N });
		Colors.Append({ Color, Color, Color });
		if (bFlip)
		{
			Tris.Append({ I, I + 1, I + 2 });
		}
		else
		{
			Tris.Append({ I, I + 2, I + 1 });
		}
	}

	// Box from its center, half extents and yaw (degrees). Shade varies the
	// color a touch per face so flat walls don't look like one plastic slab.
	void Box(const FVector& Center, const FVector& Half, float YawDeg, const FColor& Color, bool bBottom = false)
	{
		const FQuat Q(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
		auto P = [&](double X, double Y, double Z) { return Center + Q.RotateVector(FVector(X * Half.X, Y * Half.Y, Z * Half.Z)); };
		const FVector X = Q.RotateVector(FVector::ForwardVector), Y = Q.RotateVector(FVector::RightVector);
		Quad(P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1), Color, X);
		Quad(P(-1, -1, -1), P(-1, 1, -1), P(-1, 1, 1), P(-1, -1, 1), Mix(Color, FColor::Black, 0.12f), -X);
		Quad(P(-1, 1, -1), P(1, 1, -1), P(1, 1, 1), P(-1, 1, 1), Mix(Color, FColor::Black, 0.06f), Y);
		Quad(P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1), Mix(Color, FColor::Black, 0.18f), -Y);
		Quad(P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1), Mix(Color, FColor::White, 0.04f), FVector::UpVector);
		if (bBottom)
		{
			Quad(P(-1, -1, -1), P(1, -1, -1), P(1, 1, -1), P(-1, 1, -1), Color, FVector::DownVector);
		}
	}

	// Prism (or frustum, or pointed spike when TopRadius is 0) standing on Base.
	void Prism(const FVector& Base, double Radius, double TopRadius, double Height, int32 Sides, const FColor& Color, bool bCap = true, float RotDeg = 0.f)
	{
		const FVector Top = Base + FVector(0.0, 0.0, Height);
		auto RingAt = [&](const FVector& C, double R, int32 K)
		{
			const double A = FMath::DegreesToRadians(RotDeg) + 2.0 * PI * K / Sides;
			return C + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.0);
		};
		for (int32 K = 0; K < Sides; ++K)
		{
			const FVector B0 = RingAt(Base, Radius, K), B1 = RingAt(Base, Radius, K + 1);
			const FVector Mid = (B0 + B1) * 0.5 - Base;
			const FColor Shade = Mix(Color, FColor::Black, 0.1f * (K % 3));
			if (TopRadius <= 0.0)
			{
				Triangle(B0, B1, Top, Shade, Mid);
			}
			else
			{
				Quad(B0, B1, RingAt(Top, TopRadius, K + 1), RingAt(Top, TopRadius, K), Shade, Mid);
				if (bCap)
				{
					Triangle(RingAt(Top, TopRadius, K), RingAt(Top, TopRadius, K + 1), Top, Mix(Color, FColor::White, 0.04f), FVector::UpVector);
				}
			}
		}
	}

	// Flat ring (annulus) lying in a plane: Center, the plane's two axes, radii.
	void Ring(const FVector& Center, const FVector& AxisA, const FVector& AxisB, double Inner, double Outer, double Thick, int32 Segs, const FColor& Color)
	{
		const FVector Nrm = FVector::CrossProduct(AxisA, AxisB).GetSafeNormal();
		for (int32 K = 0; K < Segs; ++K)
		{
			const double A0 = 2.0 * PI * K / Segs, A1 = 2.0 * PI * (K + 1) / Segs;
			const FVector D0 = AxisA * FMath::Cos(A0) + AxisB * FMath::Sin(A0);
			const FVector D1 = AxisA * FMath::Cos(A1) + AxisB * FMath::Sin(A1);
			const FVector F = Nrm * (Thick * 0.5);
			Quad(Center + D0 * Inner + F, Center + D1 * Inner + F, Center + D1 * Outer + F, Center + D0 * Outer + F, Color, Nrm);
			Quad(Center + D0 * Inner - F, Center + D1 * Inner - F, Center + D1 * Outer - F, Center + D0 * Outer - F, Color, -Nrm);
			Quad(Center + D0 * Outer - F, Center + D1 * Outer - F, Center + D1 * Outer + F, Center + D0 * Outer + F, Color, D0 + D1);
			Quad(Center + D0 * Inner - F, Center + D1 * Inner - F, Center + D1 * Inner + F, Center + D0 * Inner + F, Color, -(D0 + D1));
		}
	}

	// Hands the section to a mesh component (meters -> Unreal units).
	void Commit(UProceduralMeshComponent* Mesh, int32 Index, bool bCollision)
	{
		TArray<FVector> UU;
		UU.Reserve(Verts.Num());
		for (const FVector& V : Verts)
		{
			UU.Add(V * 100.0);
		}
		Mesh->CreateMeshSection(Index, UU, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), bCollision);
	}
};
} // namespace procmesh
