#include "SnowmanWeather.h"

#include "SnowmanTerrain.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "SnowmanPlayerController.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionFmod.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPerInstanceRandom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

namespace
{
constexpr float RainHalf = 1800.f, RainHeight = 1600.f;
constexpr float SnowHalf = 1500.f, SnowHeight = 1200.f;
constexpr float SnowAltitude = 42000.f; // cm above the start meadow where rain turns to snow
constexpr float SnowBlendHeight = 8000.f;
constexpr float StarDistance = 1500000.f; // 15 km dome around the camera
constexpr float MoonDistance = 1200000.f;

// Sun elevation in degrees for an hour of the day: up from 6:00 to 19:30.
float SunElevation(float Hour)
{
	const float T = (Hour - 6.f) / 13.5f;
	return (T >= 0.f && T <= 1.f) ? FMath::Sin(T * PI) * 55.f : -FMath::Sin(FMath::Clamp((Hour < 6.f ? Hour + 24.f - 19.5f : Hour - 19.5f) / 10.5f, 0.f, 1.f) * PI) * 40.f;
}

// Moon path: rises around 19:00 and sets around 6:30, in the opposite part of the sky.
float MoonElevation(float Hour, float Offset)
{
	float T = (Hour - 19.f - Offset + 24.f);
	T = FMath::Fmod(T, 24.f) / 11.5f;
	return (T >= 0.f && T <= 1.f) ? FMath::Sin(T * PI) * 50.f : -10.f;
}

FVector SkyDir(float ElevationDeg, float AzimuthDeg)
{
	const float E = FMath::DegreesToRadians(ElevationDeg), A = FMath::DegreesToRadians(AzimuthDeg);
	return FVector(FMath::Cos(E) * FMath::Cos(A), FMath::Cos(E) * FMath::Sin(A), FMath::Sin(E));
}

// Unlit translucent material that makes each instance fall through a box of
// height BoxHeight in a loop (offset by a per-instance random phase) and sway
// sideways. Editor builds only, like the other runtime materials.
UMaterialInterface* PrecipMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	using snowman_world::NewExpr;
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanPrecip"));
	Mat->BlendMode = BLEND_Translucent;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->bUsedWithInstancedStaticMeshes = true;

	auto Scalar = [Mat](const TCHAR* Name, float Default)
	{
		UMaterialExpressionScalarParameter* P = NewExpr<UMaterialExpressionScalarParameter>(Mat);
		P->ParameterName = Name;
		P->DefaultValue = Default;
		return P;
	};
	UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(0.6f, 0.65f, 0.72f);
	UMaterialExpressionScalarParameter* Opacity = Scalar(TEXT("Opacity"), 0.3f);
	UMaterialExpressionScalarParameter* Speed = Scalar(TEXT("FallSpeed"), 900.f);
	UMaterialExpressionScalarParameter* BoxH = Scalar(TEXT("BoxHeight"), 1600.f);
	UMaterialExpressionScalarParameter* Sway = Scalar(TEXT("Sway"), 0.f);

	UMaterialExpressionTime* Time = NewExpr<UMaterialExpressionTime>(Mat);
	UMaterialExpressionPerInstanceRandom* Rand = NewExpr<UMaterialExpressionPerInstanceRandom>(Mat);

	// Z offset = -fmod(Time * Speed + Rand * BoxH, BoxH)
	UMaterialExpressionMultiply* Fall = NewExpr<UMaterialExpressionMultiply>(Mat);
	Fall->A.Connect(0, Time);
	Fall->B.Connect(0, Speed);
	UMaterialExpressionMultiply* Phase = NewExpr<UMaterialExpressionMultiply>(Mat);
	Phase->A.Connect(0, Rand);
	Phase->B.Connect(0, BoxH);
	UMaterialExpressionAdd* Total = NewExpr<UMaterialExpressionAdd>(Mat);
	Total->A.Connect(0, Fall);
	Total->B.Connect(0, Phase);
	UMaterialExpressionFmod* Wrapped = NewExpr<UMaterialExpressionFmod>(Mat);
	Wrapped->A.Connect(0, Total);
	Wrapped->B.Connect(0, BoxH);
	UMaterialExpressionMultiply* Down = NewExpr<UMaterialExpressionMultiply>(Mat);
	Down->A.Connect(0, Wrapped);
	Down->ConstB = -1.f;

	// Sideways drift = sin(Time * 0.5 + Rand * 7) * Sway
	UMaterialExpressionMultiply* SlowTime = NewExpr<UMaterialExpressionMultiply>(Mat);
	SlowTime->A.Connect(0, Time);
	SlowTime->ConstB = 0.5f;
	UMaterialExpressionMultiply* RandPhase = NewExpr<UMaterialExpressionMultiply>(Mat);
	RandPhase->A.Connect(0, Rand);
	RandPhase->ConstB = 7.f;
	UMaterialExpressionAdd* SwayIn = NewExpr<UMaterialExpressionAdd>(Mat);
	SwayIn->A.Connect(0, SlowTime);
	SwayIn->B.Connect(0, RandPhase);
	UMaterialExpressionSine* Sin = NewExpr<UMaterialExpressionSine>(Mat);
	Sin->Input.Connect(0, SwayIn);
	UMaterialExpressionMultiply* SwayX = NewExpr<UMaterialExpressionMultiply>(Mat);
	SwayX->A.Connect(0, Sin);
	SwayX->B.Connect(0, Sway);
	UMaterialExpressionMultiply* SwayY = NewExpr<UMaterialExpressionMultiply>(Mat);
	SwayY->A.Connect(0, SwayX);
	SwayY->ConstB = 0.6f;
	UMaterialExpressionAppendVector* XY = NewExpr<UMaterialExpressionAppendVector>(Mat);
	XY->A.Connect(0, SwayX);
	XY->B.Connect(0, SwayY);
	UMaterialExpressionAppendVector* Offset = NewExpr<UMaterialExpressionAppendVector>(Mat);
	Offset->A.Connect(0, XY);
	Offset->B.Connect(0, Down);

	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
	Mat->GetEditorOnlyData()->Opacity.Connect(0, Opacity);
	Mat->GetEditorOnlyData()->WorldPositionOffset.Connect(0, Offset);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

bool ParseWeather(const FString& Name, ESnowmanWeather& Out)
{
	struct FWeatherName { const TCHAR* Key; ESnowmanWeather Value; };
	static const FWeatherName Names[] = {
		{ TEXT("Clear"), ESnowmanWeather::Clear }, { TEXT("Overcast"), ESnowmanWeather::Overcast },
		{ TEXT("Rain"), ESnowmanWeather::Rain }, { TEXT("Storm"), ESnowmanWeather::Storm },
		{ TEXT("Snow"), ESnowmanWeather::Snowfall }, { TEXT("Snowfall"), ESnowmanWeather::Snowfall },
	};
	for (const auto& N : Names)
	{
		if (Name.Equals(N.Key, ESearchCase::IgnoreCase))
		{
			Out = N.Value;
			return true;
		}
	}
	return false;
}
} // namespace

ASnowmanWeather::ASnowmanWeather()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	auto MakePrecip = [this](const TCHAR* Name, UStaticMesh* Mesh)
	{
		UInstancedStaticMeshComponent* Comp = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Comp->SetupAttachment(Root);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetBoundsScale(20.f); // instances move far in the material
		return Comp;
	};
	RainStreaks = MakePrecip(TEXT("Rain"), Cube.Object);
	SnowFlakes = MakePrecip(TEXT("Snow"), Sphere.Object);
	Wisps = MakePrecip(TEXT("Wisps"), Sphere.Object);
	Fireflies = MakePrecip(TEXT("Fireflies"), Sphere.Object);
	Stars = MakePrecip(TEXT("Stars"), Sphere.Object);
	Stars->SetBoundsScale(1.f);
	BrightStars = MakePrecip(TEXT("BrightStars"), Sphere.Object);
	BrightStars->SetBoundsScale(1.f);
	NebulaViolet = MakePrecip(TEXT("NebulaViolet"), Sphere.Object);
	NebulaViolet->SetBoundsScale(1.f);
	NebulaPink = MakePrecip(TEXT("NebulaPink"), Sphere.Object);
	NebulaPink->SetBoundsScale(1.f);

	auto MakeMoon = [this](const TCHAR* Name, UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Comp->SetupAttachment(Root);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetMobility(EComponentMobility::Movable);
		return Comp;
	};
	BigMoon = MakeMoon(TEXT("BigMoon"), Sphere.Object);
	SmallMoon = MakeMoon(TEXT("SmallMoon"), Sphere.Object);
	SkyDome = MakeMoon(TEXT("SkyDome"), Sphere.Object);
}

void ASnowmanWeather::FillBox(UInstancedStaticMeshComponent* Comp, int32 Count, float HalfSize, float Height)
{
	const bool bRain = Comp == RainStreaks;
	TArray<FTransform> Xf;
	Xf.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector At(FMath::FRandRange(-HalfSize, HalfSize), FMath::FRandRange(-HalfSize, HalfSize), Height);
		// Basic shapes are 1 m: rain is a thin 70 cm streak, snow a 3-5 cm flake.
		const FVector Scale = bRain ? FVector(0.012f, 0.012f, 0.7f) : FVector(FMath::FRandRange(0.03f, 0.05f));
		Xf.Add(FTransform(FRotator::ZeroRotator, At, Scale));
	}
	Comp->AddInstances(Xf, false);
}

void ASnowmanWeather::Init(ASnowmanTerrain* InTerrain)
{
	Terrain = InTerrain;
	FParse::Value(FCommandLine::Get(), TEXT("NightExposure="), NightExposure);
	FParse::Value(FCommandLine::Get(), TEXT("DayExposure="), DayExposure);
	FParse::Value(FCommandLine::Get(), TEXT("Fog="), FogScale);
	FParse::Value(FCommandLine::Get(), TEXT("DayAmbient="), DayAmbient);
	Exposure = NewObject<UPostProcessComponent>(this, TEXT("Exposure"));
	Exposure->SetupAttachment(Root);
	Exposure->bUnbound = true;
	Exposure->Priority = 1.f;
	{
		FPostProcessSettings& S = Exposure->Settings;
		S.bOverride_AutoExposureMethod = true;
		S.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		S.AutoExposureApplyPhysicalCameraExposure = false;
		S.bOverride_AutoExposureBias = true;
		S.AutoExposureBias = 0.f;
	}
	Exposure->RegisterComponent();
	for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It) { SunActor = *It; break; }
	for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It) { SkyActor = *It; break; }
	if (SkyActor.IsValid())
	{
		// The template's sky light captures the sky live, and the sky is black at
		// night, so the ground got no ambient light at all. Light it from a fixed
		// ambient cubemap instead and tint and scale it ourselves (blue-violet
		// starlight at night).
		USkyLightComponent* SkyC = SkyActor->GetLightComponent();
		UTextureCube* Ambient = nullptr;
		for (const TCHAR* Path : { TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap"),
			TEXT("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap"),
			TEXT("/Engine/MapTemplates/Sky/NightAmbientCubemap.NightAmbientCubemap") })
		{
			Ambient = LoadObject<UTextureCube>(nullptr, Path);
			if (Ambient) break;
		}
		if (Ambient)
		{
			SkyC->SetMobility(EComponentMobility::Movable);
			SkyC->bRealTimeCapture = false;
			SkyC->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
			SkyC->SetCubemap(Ambient);
			SkyC->bLowerHemisphereIsBlack = false;
			SkyC->SetLowerHemisphereColor(FLinearColor(0.08f, 0.08f, 0.1f));
			SkyC->RecaptureSky();
			SkyC->MarkRenderStateDirty();
			bFixedAmbient = true;
		}
		else
		{
			UE_LOG(LogSnowmanWorld, Warning, TEXT("No engine ambient cubemap found; night ambient comes from the captured sky"));
		}
	}
	for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It) { FogActor = *It; break; }
	// The template's volumetric cloud layer covers the whole sky: it hid the
	// stars and moons and shadowed the moonlight off the ground. It's hidden at night.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->FindComponentByClass<UVolumetricCloudComponent>())
		{
			CloudActors.Add(*It);
		}
	}
	if (FogActor.IsValid())
	{
		// No fog past 10 km, so the stars, star clouds and moons (12-15 km out)
		// aren't hidden behind it. The map itself is only 8 km across.
		FogActor->GetComponent()->SetFogCutoffDistance(1000000.f);
	}
	if (SunActor.IsValid())
	{
		SunColor = SunActor->GetLightComponent()->GetLightColor();
	}

	if (UMaterialInterface* Base = PrecipMaterial())
	{
		RainMat = UMaterialInstanceDynamic::Create(Base, this);
		RainMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.55f, 0.6f, 0.68f));
		RainMat->SetScalarParameterValue(TEXT("FallSpeed"), 1100.f);
		RainMat->SetScalarParameterValue(TEXT("BoxHeight"), RainHeight);
		RainMat->SetScalarParameterValue(TEXT("Sway"), 15.f);
		RainStreaks->SetMaterial(0, RainMat);

		SnowMat = UMaterialInstanceDynamic::Create(Base, this);
		SnowMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.9f, 0.93f, 1.f));
		SnowMat->SetScalarParameterValue(TEXT("FallSpeed"), 110.f);
		SnowMat->SetScalarParameterValue(TEXT("BoxHeight"), SnowHeight);
		SnowMat->SetScalarParameterValue(TEXT("Sway"), 60.f);
		SnowFlakes->SetMaterial(0, SnowMat);
	}
	FillBox(RainStreaks, 7000, RainHalf, RainHeight);
	FillBox(SnowFlakes, 6000, SnowHalf, SnowHeight);

	// Zone motes: drifting ghost-lights in the haunted forest, fireflies and
	// golden pollen in the bright meadows.
	if (UMaterialInterface* Base = PrecipMaterial())
	{
		WispMat = UMaterialInstanceDynamic::Create(Base, this);
		WispMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 1.6f, 1.1f));
		WispMat->SetScalarParameterValue(TEXT("FallSpeed"), 8.f);
		WispMat->SetScalarParameterValue(TEXT("BoxHeight"), 900.f);
		WispMat->SetScalarParameterValue(TEXT("Sway"), 260.f);
		Wisps->SetMaterial(0, WispMat);
		FireflyMat = UMaterialInstanceDynamic::Create(Base, this);
		FireflyMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.6f, 1.9f, 0.45f));
		FireflyMat->SetScalarParameterValue(TEXT("FallSpeed"), 5.f);
		FireflyMat->SetScalarParameterValue(TEXT("BoxHeight"), 500.f);
		FireflyMat->SetScalarParameterValue(TEXT("Sway"), 120.f);
		Fireflies->SetMaterial(0, FireflyMat);
	}
	{
		TArray<FTransform> W, F;
		for (int32 I = 0; I < 260; ++I)
		{
			W.Add(FTransform(FRotator::ZeroRotator, FVector(FMath::FRandRange(-2500.f, 2500.f), FMath::FRandRange(-2500.f, 2500.f), FMath::FRandRange(300.f, 1300.f)), FVector(FMath::FRandRange(0.04f, 0.1f))));
		}
		for (int32 I = 0; I < 900; ++I)
		{
			F.Add(FTransform(FRotator::ZeroRotator, FVector(FMath::FRandRange(-2200.f, 2200.f), FMath::FRandRange(-2200.f, 2200.f), FMath::FRandRange(250.f, 800.f)), FVector(FMath::FRandRange(0.03f, 0.06f))));
		}
		Wisps->AddInstances(W, false);
		Fireflies->AddInstances(F, false);
	}

	// Night sky: stars on a dome, and two moons (a big pale one and a small violet one).
	if (UMaterialInterface* Base = PrecipMaterial())
	{
		auto StillGlow = [this, Base](const FLinearColor& Color)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Color"), Color);
			M->SetScalarParameterValue(TEXT("FallSpeed"), 0.f);
			M->SetScalarParameterValue(TEXT("BoxHeight"), 1.f);
			M->SetScalarParameterValue(TEXT("Sway"), 0.f);
			M->SetScalarParameterValue(TEXT("Opacity"), 0.f);
			return M;
		};
		StarMat = StillGlow(FLinearColor(12.f, 12.f, 14.f));
		Stars->SetMaterial(0, StarMat);
		BigMoonMat = StillGlow(FLinearColor(2.2f, 3.6f, 8.f));   // blue moon
		BigMoon->SetMaterial(0, BigMoonMat);
		SmallMoonMat = StillGlow(FLinearColor(8.f, 1.4f, 1.0f)); // red moon
		SmallMoon->SetMaterial(0, SmallMoonMat);
		BrightStarMat = StillGlow(FLinearColor(25.f, 25.f, 28.f));
		SkyDomeMat = StillGlow(FLinearColor(0.016f, 0.014f, 0.05f));
		SkyDome->SetMaterial(0, SkyDomeMat);
		BrightStars->SetMaterial(0, BrightStarMat);
		NebulaVioletMat = StillGlow(FLinearColor(1.0f, 0.65f, 2.6f));
		NebulaViolet->SetMaterial(0, NebulaVioletMat);
		NebulaPinkMat = StillGlow(FLinearColor(3.2f, 1.0f, 1.8f));
		NebulaPink->SetMaterial(0, NebulaPinkMat);
	}
	{
		TArray<FTransform> Xf;
		// Dense starfield. At 15 km a star needs about 25 m to cover a pixel or two.
		FRandomStream Rng(31337);
		// The star cloud band: a tilted great circle across the sky.
		const FVector BandN = FVector(0.35f, -0.55f, 0.76f).GetSafeNormal();
		const FVector BandA = FVector::CrossProduct(BandN, FVector::UpVector).GetSafeNormal();
		const FVector BandB = FVector::CrossProduct(BandN, BandA);
		auto UpperDir = [](FVector Dir)
		{
			Dir.Z = FMath::Abs(Dir.Z) * 0.95f + 0.04f;
			return Dir.GetSafeNormal();
		};
		auto BandDir = [&](float Spread)
		{
			const float T = Rng.FRandRange(0.f, 2.f * PI);
			const float Off = (Rng.FRand() + Rng.FRand() + Rng.FRand() - 1.5f) * Spread;
			return UpperDir((BandA * FMath::Cos(T) + BandB * FMath::Sin(T) + BandN * Off).GetSafeNormal());
		};
		for (int32 I = 0; I < 9000; ++I)
		{
			// A third of the stars crowd into the band, like the reference sky.
			const FVector Dir = (I % 3 == 0) ? BandDir(0.35f) : UpperDir(Rng.GetUnitVector());
			Xf.Add(FTransform(FRotator::ZeroRotator, Dir * StarDistance, FVector(Rng.FRandRange(18.f, 45.f))));
		}
		Stars->AddInstances(Xf, false);
		TArray<FTransform> Bright;
		for (int32 I = 0; I < 700; ++I)
		{
			Bright.Add(FTransform(FRotator::ZeroRotator, UpperDir(Rng.GetUnitVector()) * StarDistance, FVector(Rng.FRandRange(50.f, 110.f))));
		}
		BrightStars->AddInstances(Bright, false);
		// Soft glowing clouds along the band (many faint overlapping puffs), with a
		// pink-violet core where it's densest.
		TArray<FTransform> Violet, Pink;
		const float NebulaDist = StarDistance * 1.02f;
		for (int32 I = 0; I < 520; ++I)
		{
			Violet.Add(FTransform(FRotator::ZeroRotator, BandDir(0.22f) * NebulaDist, FVector(Rng.FRandRange(500.f, 1500.f))));
		}
		const float CoreT = 0.9f;
		const FVector Core = UpperDir((BandA * FMath::Cos(CoreT) + BandB * FMath::Sin(CoreT)).GetSafeNormal());
		for (int32 I = 0; I < 160; ++I)
		{
			const FVector Dir = (Core + Rng.GetUnitVector() * Rng.FRandRange(0.f, 0.22f)).GetSafeNormal();
			Pink.Add(FTransform(FRotator::ZeroRotator, Dir * NebulaDist, FVector(Rng.FRandRange(400.f, 1200.f))));
		}
		NebulaViolet->AddInstances(Violet, false);
		NebulaPink->AddInstances(Pink, false);
	}
	BigMoon->SetRelativeScale3D(FVector(MoonDistance * 0.15f / 100.f));
	// Negative X scale flips the faces so the dome is seen from inside.
	SkyDome->SetRelativeScale3D(FVector(-StarDistance * 2.1f / 100.f, StarDistance * 2.1f / 100.f, StarDistance * 2.1f / 100.f));
	SkyDome->SetTranslucentSortPriority(-10);
	SmallMoon->SetRelativeScale3D(FVector(MoonDistance * 0.1f / 100.f));

	float StartHour = 20.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("Time="), StartHour))
	{
		Hour = FMath::Fmod(FMath::Max(StartHour, 0.f), 24.f);
	}
	else
	{
		Hour = StartHour;
	}
	float Minutes = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("DayMinutes="), Minutes) && Minutes > 0.5f)
	{
		DayMinutes = Minutes;
	}

	ESnowmanWeather Start = ESnowmanWeather::Clear;
	FString Forced;
	if (FParse::Value(FCommandLine::Get(), TEXT("Weather="), Forced))
	{
		ParseWeather(Forced, Start);
	}
	SetWeather(Start, true);
}

ASnowmanWeather::FLook ASnowmanWeather::LookFor(ESnowmanWeather W)
{
	FLook L;
	switch (W)
	{
	case ESnowmanWeather::Clear:
		break;
	case ESnowmanWeather::Overcast:
		L.Sun = 1.2f; L.Sky = 0.45f; L.Fog = 0.035f; L.FogColor = FLinearColor(0.12f, 0.14f, 0.17f);
		break;
	case ESnowmanWeather::Rain:
		L.Rain = 0.7f; L.Sun = 0.6f; L.Sky = 0.35f; L.Fog = 0.05f; L.Wet = 0.8f;
		L.SnowCover = 0.6f; L.SnowLine = SnowAltitude; L.FogColor = FLinearColor(0.09f, 0.11f, 0.13f);
		break;
	case ESnowmanWeather::Storm:
		L.Rain = 1.f; L.Sun = 0.3f; L.Sky = 0.25f; L.Fog = 0.06f; L.Wet = 1.f;
		L.SnowCover = 0.8f; L.SnowLine = SnowAltitude; L.FogColor = FLinearColor(0.06f, 0.07f, 0.09f);
		break;
	case ESnowmanWeather::Snowfall:
		L.Rain = 0.85f; L.SnowOnly = 1.f; L.Sun = 0.9f; L.Sky = 0.55f; L.Fog = 0.05f; L.Wet = 0.15f;
		L.SnowCover = 1.f; L.SnowLine = 2000.f; L.FogColor = FLinearColor(0.32f, 0.35f, 0.40f);
		break;
	}
	return L;
}

ASnowmanWeather::FLook ASnowmanWeather::Blend(const FLook& A, const FLook& B, float T)
{
	FLook L;
	L.Rain = FMath::Lerp(A.Rain, B.Rain, T);
	L.SnowOnly = FMath::Lerp(A.SnowOnly, B.SnowOnly, T);
	L.Sun = FMath::Lerp(A.Sun, B.Sun, T);
	L.Sky = FMath::Lerp(A.Sky, B.Sky, T);
	L.Fog = FMath::Lerp(A.Fog, B.Fog, T);
	L.Wet = FMath::Lerp(A.Wet, B.Wet, T);
	L.SnowCover = FMath::Lerp(A.SnowCover, B.SnowCover, T);
	// Snow line moves in log space so it glides down the mountains.
	L.SnowLine = FMath::Exp(FMath::Lerp(FMath::Loge(FMath::Max(A.SnowLine, 1000.f)), FMath::Loge(FMath::Max(B.SnowLine, 1000.f)), T));
	L.FogColor = FMath::Lerp(A.FogColor, B.FogColor, T);
	return L;
}

void ASnowmanWeather::SetWeather(ESnowmanWeather Next, bool bInstant)
{
	Current = Next;
	From = Now;
	To = LookFor(Next);
	BlendT = bInstant ? 1.f : 0.f;
	if (bInstant)
	{
		Now = To;
		From = To;
		SnowCoverNow = To.SnowCover;
	}
	UntilChange = FMath::FRandRange(150.f, 300.f);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Weather: %s"), *UEnum::GetValueAsString(Next));
}

void ASnowmanWeather::NextWeather()
{
	SetWeather(static_cast<ESnowmanWeather>((static_cast<uint8>(Current) + 1) % 5));
}

void ASnowmanWeather::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const ASnowmanPlayerController* SPC = Cast<ASnowmanPlayerController>(PC);
	const bool bKeys = PC && !PC->bShowMouseCursor && !(SPC && SPC->IsInDuel());
	if (bKeys && PC->WasInputKeyJustPressed(EKeys::N))
	{
		NextWeather();
	}
	if (bKeys && PC->WasInputKeyJustPressed(EKeys::T))
	{
		Hour = FMath::Fmod(Hour + 3.f, 24.f);
		UE_LOG(LogSnowmanWorld, Log, TEXT("Time of day: %.1f"), Hour);
	}
	Hour = FMath::Fmod(Hour + DeltaSeconds * 24.f / (DayMinutes * 60.f), 24.f);

	UntilChange -= DeltaSeconds;
	if (UntilChange <= 0.f)
	{
		// Weighted toward fair weather; snowstorms are rarer.
		const float Roll = FMath::FRand();
		SetWeather(Roll < 0.35f ? ESnowmanWeather::Clear : Roll < 0.55f ? ESnowmanWeather::Overcast : Roll < 0.78f ? ESnowmanWeather::Rain : Roll < 0.9f ? ESnowmanWeather::Storm : ESnowmanWeather::Snowfall);
	}
	if (BlendT < 1.f)
	{
		BlendT = FMath::Min(1.f, BlendT + DeltaSeconds / BlendSeconds);
		Now = Blend(From, To, FMath::SmoothStep(0.f, 1.f, BlendT));
	}
	Apply(Now, DeltaSeconds);
}

void ASnowmanWeather::Apply(const FLook& L, float DeltaSeconds)
{
	// Keep the rain and snow boxes around the camera.
	FVector Cam = GetActorLocation();
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			Cam = PC->PlayerCameraManager->GetCameraLocation();
		}
	}
	SetActorLocation(Cam - FVector(0.f, 0.f, RainHeight * 0.35f));

	// Rain becomes snow high up (or everywhere in a snowstorm).
	const float Base = Terrain.IsValid() ? Terrain->GetActorLocation().Z : 0.f;
	const float HighUp = FMath::Clamp((Cam.Z - Base - SnowAltitude) / SnowBlendHeight + 0.5f, 0.f, 1.f);
	const float SnowFrac = FMath::Max(HighUp, L.SnowOnly);
	// No rain or snow under the ground (cave, underworld).
	const bool bUnderground = Terrain.IsValid() && Cam.Z < Terrain->GroundZ(Cam.X, Cam.Y) - 500.f;
	const float Open = bUnderground ? 0.f : 1.f;

	// Which zone the camera is in (soft weights).
	float Haunted = 0.f, Bright = 0.f, Desert = 0.f, Fae = 0.f, City = 0.f;
	if (Terrain.IsValid() && Terrain->GetGenerator())
	{
		const FVector Local = (Cam - Terrain->GetActorLocation()) / 100.0;
		const terrain::ZoneWeights ZW = Terrain->GetGenerator()->Zones(Local.X, Local.Y);
		Haunted = bUnderground ? 0.f : static_cast<float>(ZW.Haunted);
		Bright = bUnderground ? 0.f : static_cast<float>(ZW.Bright);
		Desert = static_cast<float>(ZW.Desert);
		City = bUnderground ? 0.f : static_cast<float>(FMath::Clamp(ZW.City * 1.6, 0.0, 1.0));
		Fae = bUnderground ? 0.f : static_cast<float>(ZW.Fae);
	}
	// The desert's secret lair is underground too, but it isn't the hellish cavern.
	const bool bHell = bUnderground && Desert < 0.5f;
	// It almost never rains or snows over the dunes.
	const float Dry = 1.f - Desert;
	// The city is the rain city: it always rains there. High in the mountains
	// it always snows a little.
	const float RainAmt = FMath::Max(L.Rain, 0.8f * City) * (1.f - SnowFrac) * Open * Dry;
	// Underground the snow flakes become drifting ash and embers.
	const float SnowAmt = bHell ? 0.7f : FMath::Max(L.Rain * SnowFrac, 0.55f * HighUp) * Open * Dry;
	if (SnowMat && bHell != bEmbers)
	{
		bEmbers = bHell;
		SnowMat->SetVectorParameterValue(TEXT("Color"), bEmbers ? FLinearColor(4.f, 0.8f, 0.1f) : FLinearColor(0.9f, 0.93f, 1.f));
		SnowMat->SetScalarParameterValue(TEXT("FallSpeed"), bEmbers ? 45.f : 110.f);
	}
	if (RainMat) { RainMat->SetScalarParameterValue(TEXT("Opacity"), 0.35f * RainAmt); }
	if (SnowMat) { SnowMat->SetScalarParameterValue(TEXT("Opacity"), (bEmbers ? 0.6f : 0.9f) * SnowAmt); }
	RainStreaks->SetVisibility(RainAmt > 0.01f);
	SnowFlakes->SetVisibility(SnowAmt > 0.01f);

	// Settling snow builds up slowly and melts slowly.
	SnowCoverNow = FMath::FInterpConstantTo(SnowCoverNow, L.SnowCover, DeltaSeconds, 1.f / 60.f);
	if (Terrain.IsValid())
	{
		Terrain->SetWeatherLook(L.Wet, SnowCoverNow, Base + L.SnowLine);
	}

	// Storm lightning: two quick bright flashes.
	float Flash = 0.f;
	if (Current == ESnowmanWeather::Storm && BlendT > 0.5f)
	{
		UntilLightning -= DeltaSeconds;
		if (UntilLightning <= 0.f)
		{
			FlashTime = 0.f;
			UntilLightning = FMath::FRandRange(6.f, 16.f);
		}
	}
	if (FlashTime >= 0.f)
	{
		FlashTime += DeltaSeconds;
		Flash = (FlashTime < 0.07f || (FlashTime > 0.16f && FlashTime < 0.24f)) ? 1.f : 0.f;
		if (FlashTime > 0.3f)
		{
			FlashTime = -1.f;
		}
	}

	// Day and night. One directional light is the sun by day and the big moon's light by night.
	const float SunElev = SunElevation(Hour);
	const float SunAz = -135.f + (Hour - 12.f) * 12.f;
	const float BigElev = MoonElevation(Hour, 0.f), SmallElev = MoonElevation(Hour, 1.5f);
	const float BigAz = 60.f + (Hour - 24.f) * 10.f, SmallAz = 100.f + (Hour - 24.f) * 13.f;
	const float Day = FMath::SmoothStep(-4.f, 8.f, SunElev);
	// (FMath::SmoothStep needs its edges in rising order: the old reversed call
	// returned 1 all day and 0 all night, which put the stars and the night
	// exposure into the noon sky and turned the moonlight off at night.)
	const float Night = 1.f - FMath::SmoothStep(-10.f, -2.f, SunElev);
	NightAmount = FMath::Max(Night, 1.f - FMath::SmoothStep(-2.f, 6.f, SunElev)); // lamps light at dusk
	const float Clouds = FMath::Clamp(1.f - L.Sun / 4.5f, 0.f, 1.f); // 0 clear .. ~1 storm
	const float SunUp = FMath::SmoothStep(10.f, 40.f, SunElev);

	if (ADirectionalLight* Sun = SunActor.Get())
	{
		ULightComponent* Light = Sun->GetLightComponent();
		FVector LightFrom;
		float Intensity;
		FLinearColor Color;
		if (SunElev > -3.f)
		{
			LightFrom = SkyDir(FMath::Max(SunElev, 1.f), SunAz);
			Intensity = L.Sun * Day * (1.f - 0.5f * Haunted) * (1.f - 0.55f * City) * (1.f + 0.45f * Bright) * (1.f + 0.3f * Desert);
			Color = FMath::Lerp(SunColor, FLinearColor(1.f, 0.94f, 0.86f), SunUp);
		}
		else
		{
			LightFrom = SkyDir(FMath::Max(BigElev, 2.f), BigAz);
			Intensity = 2.f * Night * FMath::Max(FMath::SmoothStep(0.f, 10.f, BigElev), 0.6f) * (1.f - 0.4f * Clouds);
			Color = FLinearColor(0.58f, 0.58f, 1.f); // blue-violet starlight
		}
		Sun->SetActorRotation((-LightFrom).Rotation());
		// Only the real sun drives the sky atmosphere; as the moon light the
		// atmosphere would dim and redden it to almost nothing near the horizon.
		if (UDirectionalLightComponent* Dir = Cast<UDirectionalLightComponent>(Light))
		{
			const bool bSun = SunElev > -3.f;
			if (Dir->IsUsedAsAtmosphereSunLight() != bSun)
			{
				Dir->SetAtmosphereSunLight(bSun);
			}
		}
		Light->SetIntensity(Intensity + Flash * 25.f);
		Light->SetLightColor(Flash > 0.f ? FLinearColor(0.75f, 0.82f, 1.f) : Color);
	}
	if (ASkyLight* Sky = SkyActor.Get())
	{
		// The sky light isn't blocked by rock, so turn it almost off underground.
		// Starlight: a cool blue-violet fill over the whole land at night.
		Sky->GetLightComponent()->SetLightColor(FMath::Lerp(FLinearColor(0.7f, 0.78f, 1.f), FLinearColor(0.62f, 0.56f, 1.f), Night));
		// With the fixed cubemap the night fill is a set level, not the black sky.
		// The ambient cubemap is far brighter than the live-captured sky was, so
		// by day it is scaled way down (it washed noon out to white).
		const float NightFill = bFixedAmbient ? 1.6f : 1.1f;
		const float DayFill = bFixedAmbient ? DayAmbient : 1.f;
		Sky->GetLightComponent()->SetIntensity((L.Sky * FMath::Lerp(NightFill, DayFill, Day) * (1.f - 0.35f * Haunted) * (1.f + 0.35f * Bright) + Flash * 2.f) * (bUnderground ? 0.04f : 1.f));
	}

	// Eyes adjust: open the exposure up at night and underground. Eased so a
	// walk into a cave doesn't snap.
	if (Exposure)
	{
		const float Target = FMath::Lerp(DayExposure, NightExposure * (1.f - 0.25f * Haunted), Night) + (bUnderground ? 1.5f : 0.f);
		ExposureNow = FMath::FInterpTo(ExposureNow, Target, DeltaSeconds, 1.5f);
		Exposure->Settings.AutoExposureBias = ExposureNow;
	}

	const bool bWantClouds = Night < 0.5f;
	if (bWantClouds != bCloudsShown)
	{
		bCloudsShown = bWantClouds;
		for (const TWeakObjectPtr<AActor>& Cloud : CloudActors)
		{
			if (AActor* A = Cloud.Get())
			{
				A->SetActorHiddenInGame(!bWantClouds);
				if (UVolumetricCloudComponent* VC = A->FindComponentByClass<UVolumetricCloudComponent>())
				{
					VC->SetVisibility(bWantClouds);
				}
			}
		}
	}

	// Zone motes follow the camera.
	Wisps->SetWorldLocation(Cam - FVector(0.f, 0.f, 600.f));
	Fireflies->SetWorldLocation(Cam - FVector(0.f, 0.f, 400.f));
	const float WispAmt = Haunted * (0.35f + 0.65f * Night);
	// Golden fireflies in Sunmeadow, pink-violet fairy motes in the Fairy Glade.
	const float FlyAmt = FMath::Max(Bright * (0.15f + 0.85f * Night), Fae * (0.5f + 0.5f * Night));
	if (FireflyMat && FMath::Abs(Fae - LastFaeTint) > 0.05f)
	{
		LastFaeTint = Fae;
		FireflyMat->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FLinearColor(2.6f, 1.9f, 0.45f), FLinearColor(2.4f, 0.9f, 2.8f), Fae));
	}
	if (WispMat) { WispMat->SetScalarParameterValue(TEXT("Opacity"), 0.7f * WispAmt); }
	if (FireflyMat) { FireflyMat->SetScalarParameterValue(TEXT("Opacity"), 0.9f * FlyAmt); }
	Wisps->SetVisibility(WispAmt > 0.02f);
	Fireflies->SetVisibility(FlyAmt > 0.02f);

	// Stars and moons sit far out around the camera.
	const float SkyClear = (1.f - Clouds) * Night;
	if (StarMat) { StarMat->SetScalarParameterValue(TEXT("Opacity"), SkyClear); }
	if (BrightStarMat) { BrightStarMat->SetScalarParameterValue(TEXT("Opacity"), SkyClear); }
	if (NebulaVioletMat) { NebulaVioletMat->SetScalarParameterValue(TEXT("Opacity"), 0.09f * SkyClear); }
	if (NebulaPinkMat) { NebulaPinkMat->SetScalarParameterValue(TEXT("Opacity"), 0.11f * SkyClear); }
	if (SkyDomeMat) { SkyDomeMat->SetScalarParameterValue(TEXT("Opacity"), Night); }
	SkyDome->SetVisibility(Night > 0.01f && !bUnderground);
	SkyDome->SetWorldLocation(Cam);
	for (UInstancedStaticMeshComponent* SkyPart : { Stars.Get(), BrightStars.Get(), NebulaViolet.Get(), NebulaPink.Get() })
	{
		SkyPart->SetVisibility(SkyClear > 0.01f && !bUnderground);
		SkyPart->SetWorldLocation(Cam);
	}
	const float MoonShow = Night * (1.f - 0.85f * Clouds);
	BigMoon->SetWorldLocation(Cam + SkyDir(BigElev, BigAz) * MoonDistance);
	SmallMoon->SetWorldLocation(Cam + SkyDir(SmallElev, SmallAz) * MoonDistance);
	if (BigMoonMat) { BigMoonMat->SetScalarParameterValue(TEXT("Opacity"), MoonShow); }
	if (SmallMoonMat) { SmallMoonMat->SetScalarParameterValue(TEXT("Opacity"), MoonShow); }
	BigMoon->SetVisibility(MoonShow > 0.01f && BigElev > -5.f);
	SmallMoon->SetVisibility(MoonShow > 0.01f && SmallElev > -5.f);

	if (AExponentialHeightFog* FogA = FogActor.Get())
	{
		UExponentialHeightFogComponent* Fog = FogA->GetComponent();
		// Low mist thickens at night.
		// Volumetric fog: lamps and campfires glow through the mist at night.
		Fog->SetVolumetricFog(true);
		Fog->SetVolumetricFogScatteringDistribution(0.4f);
		Fog->SetVolumetricFogExtinctionScale(1.2f);
		if (bUnderground && !bHell)
		{
			// Dusty, still air in the sealed lair.
			Fog->SetFogDensity(0.004f);
			Fog->SetFogInscatteringColor(FLinearColor(0.025f, 0.018f, 0.010f));
		}
		else if (bUnderground)
		{
			// Thin smoky red haze (height fog gets very dense this far down).
			Fog->SetFogDensity(0.005f);
			Fog->SetFogInscatteringColor(FLinearColor(0.035f, 0.007f, 0.002f));
		}
		else
		{
			// Haunted forest: thick grey-violet fog. Bright meadows: thin golden haze.
			// Clear up close everywhere except the Haunted Forest, where fog hugs you.
			Fog->SetStartDistance(FMath::Lerp(30000.f, 1500.f, Haunted));
			Fog->SetFogDensity(FogScale * L.Fog * FMath::Lerp(1.f, 1.2f, Night) * (1.f + 3.5f * Haunted) * (1.f - 0.5f * Bright) * (1.f + 0.6f * Desert));
			// Night: a luminous blue-violet starlit haze, so the land stays readable.
			FLinearColor FogC = FMath::Lerp(L.FogColor, FLinearColor(0.07f, 0.065f, 0.17f), Night);
			FogC = FMath::Lerp(FogC, FLinearColor(0.06f, 0.05f, 0.075f), Haunted);
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.30f, 0.26f, 0.16f), FLinearColor(0.05f, 0.07f, 0.12f), Night), Bright);
			// Rain city: grey drizzle haze.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.10f, 0.11f, 0.13f), FLinearColor(0.04f, 0.05f, 0.08f), Night), City * 0.7f);
			// Fairy Glade: lilac mist.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.22f, 0.17f, 0.30f), FLinearColor(0.09f, 0.06f, 0.18f), Night), Fae * 0.8f);
			// Desert: warm dust haze by day, cold blue at night.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.34f, 0.25f, 0.14f), FLinearColor(0.04f, 0.05f, 0.09f), Night), Desert);
			Fog->SetFogInscatteringColor(FogC);
		}
	}
}
