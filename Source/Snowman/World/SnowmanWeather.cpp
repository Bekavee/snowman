#include "SnowmanWeather.h"

#include "SnowmanTerrain.h"
#include "TerrainGen.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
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
#include "GameFramework/Pawn.h"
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
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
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

// Sky materials, built from one HLSL snippet each. Shared inputs: Color, Color2,
// Opacity, Shape, Twinkle (scalars/vectors), N (vertex normal), V (view ray from
// the camera to the pixel), T (time), R (per-instance random).
enum class ESkyMat : uint8 { Glow, Moon, Dome };

UMaterialInterface* SkyMaterial(ESkyMat Kind)
{
	static TStrongObjectPtr<UMaterialInterface> Cached[3];
	static bool bTried[3] = { false, false, false };
	const int32 Idx = static_cast<int32>(Kind);
	if (Cached[Idx].IsValid() || bTried[Idx])
	{
		return Cached[Idx].Get();
	}
	bTried[Idx] = true;
#if WITH_EDITOR
	using snowman_world::NewExpr;
	static const TCHAR* Names[] = { TEXT("M_SnowmanSkyGlow"), TEXT("M_SnowmanMoon"), TEXT("M_SnowmanSkyDome") };
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), Names[Idx]);
	Mat->BlendMode = Kind == ESkyMat::Glow ? BLEND_Additive : BLEND_Translucent;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->bUsedWithInstancedStaticMeshes = true;
	Mat->TwoSided = Kind == ESkyMat::Dome;

	auto Scalar = [Mat](const TCHAR* Name, float Default)
	{
		UMaterialExpressionScalarParameter* P = NewExpr<UMaterialExpressionScalarParameter>(Mat);
		P->ParameterName = Name;
		P->DefaultValue = Default;
		return P;
	};
	auto Vector = [Mat](const TCHAR* Name, const FLinearColor& Default)
	{
		UMaterialExpressionVectorParameter* P = NewExpr<UMaterialExpressionVectorParameter>(Mat);
		P->ParameterName = Name;
		P->DefaultValue = Default;
		return P;
	};
	UMaterialExpressionCustom* Emit = NewExpr<UMaterialExpressionCustom>(Mat);
	Emit->OutputType = CMOT_Float4;
	Emit->Description = TEXT("Sky");
	// Facing: 1 at the centre of a sphere as seen from the camera, 0 at its rim.
	static const TCHAR* Header = TEXT(R"HLSL(
float3 v = -normalize(V);
float facing = saturate(dot(-v, normalize(N)));
)HLSL");
	FString Body;
	switch (Kind)
	{
	case ESkyMat::Glow:
		// Soft round glow (stars, star clouds, moon halos), optional twinkle.
		Body = TEXT(R"HLSL(
float tw = lerp(1.0, 0.6 + 0.4 * sin(T * (1.3 + R * 3.1) + R * 47.0), Twinkle);
float a = pow(facing, Shape) * Opacity * tw;
return float4(Color.rgb * a, 1);
)HLSL");
		break;
	case ESkyMat::Moon:
		// A moon disc: darker grey seas and bright highlands from value noise on
		// the surface normal, craters as small dark spots, and limb darkening.
		Body = TEXT(R"HLSL(
float3 p = normalize(N) * 3.0 + Shape;
float n = 0.0; float amp = 0.55; float tot = 0.0;
for (int o = 0; o < 5; o++)
{
	float3 i = floor(p); float3 f = frac(p); f = f * f * (3.0 - 2.0 * f);
	float h000 = frac(sin(dot(i + float3(0,0,0), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h100 = frac(sin(dot(i + float3(1,0,0), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h010 = frac(sin(dot(i + float3(0,1,0), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h110 = frac(sin(dot(i + float3(1,1,0), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h001 = frac(sin(dot(i + float3(0,0,1), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h101 = frac(sin(dot(i + float3(1,0,1), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h011 = frac(sin(dot(i + float3(0,1,1), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float h111 = frac(sin(dot(i + float3(1,1,1), float3(127.1, 311.7, 74.7))) * 43758.5453);
	float val = lerp(lerp(lerp(h000, h100, f.x), lerp(h010, h110, f.x), f.y), lerp(lerp(h001, h101, f.x), lerp(h011, h111, f.x), f.y), f.z);
	n += val * amp; tot += amp; amp *= 0.5; p *= 2.13;
}
n /= tot;
float seas = smoothstep(0.42, 0.62, n);
float albedo = lerp(1.0, 0.62, seas) * (0.88 + 0.24 * frac(sin(dot(floor(normalize(N) * 40.0), float3(12.9, 78.2, 37.7))) * 43758.5));
float limb = 0.45 + 0.55 * pow(facing, 0.45);
float edge = smoothstep(0.0, 0.08, facing);
return float4(Color.rgb * albedo * limb, Opacity * edge);
)HLSL");
		break;
	case ESkyMat::Dome:
		// Night sky backdrop: deep violet overhead, a paler blue glow near the horizon.
		Body = TEXT(R"HLSL(
float up = saturate(v.z);
float horizon = pow(1.0 - up, Shape);
float3 c = lerp(Color.rgb, Color2.rgb, horizon);
return float4(c, Opacity);
)HLSL");
		break;
	}
	Emit->Code = FString(Header) + Body;
	Emit->Inputs.Reset();
	auto AddIn = [Emit](const TCHAR* Name, UMaterialExpression* From)
	{
		FCustomInput In;
		In.InputName = Name;
		In.Input.Connect(0, From);
		Emit->Inputs.Add(In);
	};
	// Camera vector points from the pixel back to the camera; the HLSL flips it.
	UMaterialExpressionCameraVectorWS* View = NewExpr<UMaterialExpressionCameraVectorWS>(Mat);
	AddIn(TEXT("Color"), Vector(TEXT("Color"), FLinearColor::White));
	AddIn(TEXT("Color2"), Vector(TEXT("Color2"), FLinearColor::Black));
	AddIn(TEXT("Opacity"), Scalar(TEXT("Opacity"), 1.f));
	AddIn(TEXT("Shape"), Scalar(TEXT("Shape"), 1.f));
	AddIn(TEXT("Twinkle"), Scalar(TEXT("Twinkle"), 0.f));
	AddIn(TEXT("N"), NewExpr<UMaterialExpressionVertexNormalWS>(Mat));
	AddIn(TEXT("V"), View);
	AddIn(TEXT("T"), NewExpr<UMaterialExpressionTime>(Mat));
	AddIn(TEXT("R"), NewExpr<UMaterialExpressionPerInstanceRandom>(Mat));

	UMaterialExpressionComponentMask* Rgb = NewExpr<UMaterialExpressionComponentMask>(Mat);
	Rgb->Input.Connect(0, Emit);
	Rgb->R = Rgb->G = Rgb->B = 1;
	Rgb->A = 0;
	UMaterialExpressionComponentMask* Alpha = NewExpr<UMaterialExpressionComponentMask>(Mat);
	Alpha->Input.Connect(0, Emit);
	Alpha->R = Alpha->G = Alpha->B = 0;
	Alpha->A = 1;
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Rgb);
	if (Kind != ESkyMat::Glow)
	{
		Mat->GetEditorOnlyData()->Opacity.Connect(0, Alpha);
	}
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached[Idx].Reset(Mat);
#endif
	return Cached[Idx].Get();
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
	BigHalo = MakeMoon(TEXT("BigHalo"), Sphere.Object);
	SmallHalo = MakeMoon(TEXT("SmallHalo"), Sphere.Object);

	// (No second directional light for the red moon: two movable directional
	// lights compete for the forward/translucent/fog light slot and Unreal warns.)

	Bolt = MakePrecip(TEXT("Bolt"), Cube.Object);
	Bolt->SetBoundsScale(1.f);
	Bolt->SetVisibility(false);
	// The bolt and its light stay where they strike while the actor follows the camera.
	Bolt->SetUsingAbsoluteLocation(true);
	Bolt->SetUsingAbsoluteRotation(true);
	// "Hero light": a soft, shadowless light that follows the player so you can
	// always see your character at night and underground (most MMOs do this).
	// Cool moonlight-colored up top; warm lava glow from below underground,
	// since the lava itself doesn't cast light without Lumen.
	PlayerFill = CreateDefaultSubobject<UPointLightComponent>(TEXT("PlayerFill"));
	PlayerFill->SetupAttachment(Root);
	PlayerFill->SetUsingAbsoluteLocation(true);
	PlayerFill->SetMobility(EComponentMobility::Movable);
	PlayerFill->SetIntensityUnits(ELightUnits::Candelas);
	PlayerFill->SetIntensity(0.f);
	PlayerFill->SetAttenuationRadius(2500.f);
	PlayerFill->SetSourceRadius(150.f);
	PlayerFill->SetCastShadows(false);
	PlayerFill->SetVolumetricScatteringIntensity(0.f);
	PlayerFill->SetSpecularScale(0.3f);

	StrikeLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("StrikeLight"));
	StrikeLight->SetupAttachment(Root);
	StrikeLight->SetUsingAbsoluteLocation(true);
	StrikeLight->SetMobility(EComponentMobility::Movable);
	StrikeLight->SetIntensityUnits(ELightUnits::Candelas);
	StrikeLight->SetIntensity(0.f);
	StrikeLight->SetAttenuationRadius(90000.f);
	StrikeLight->SetSourceRadius(2000.f);
	StrikeLight->SetLightColor(FLinearColor(0.78f, 0.84f, 1.f));
	StrikeLight->SetCastShadows(false);
	StrikeLight->SetVolumetricScatteringIntensity(2.f);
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
		// A more photographic finish: bloom only on truly bright things (no
		// screen-wide glow from emissive circles at night), real ambient
		// occlusion in creases, a gentle vignette and a touch of contrast.
		S.bOverride_BloomIntensity = true;
		S.BloomIntensity = 0.35f;
		S.bOverride_BloomThreshold = true;
		S.BloomThreshold = 1.5f;
		S.bOverride_AmbientOcclusionIntensity = true;
		S.AmbientOcclusionIntensity = 0.7f;
		S.bOverride_AmbientOcclusionRadius = true;
		S.AmbientOcclusionRadius = 120.f;
		S.bOverride_VignetteIntensity = true;
		S.VignetteIntensity = 0.3f;
		S.bOverride_ColorContrast = true;
		S.ColorContrast = FVector4(1.06f, 1.06f, 1.06f, 1.f);
		S.bOverride_ColorSaturation = true;
		S.ColorSaturation = FVector4(1.05f, 1.05f, 1.05f, 1.f);
		S.bOverride_LensFlareIntensity = true;
		S.LensFlareIntensity = 0.f;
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
		FogFalloff = FMath::Max(FogActor->GetComponent()->FogHeightFalloff, 0.2f);
		FogBaseZ = FogActor->GetActorLocation().Z;
		// Movable so the Haunted Forest's ground fog can sit on the ground under you.
		FogActor->GetComponent()->SetMobility(EComponentMobility::Movable);
	}
	if (SunActor.IsValid())
	{
		SunColor = SunActor->GetLightComponent()->GetLightColor();
		// Realistic sun: shadows reach further out, a soft sun disc, tiny contact
		// shadows under feet and grass, and god rays through the haze.
		if (UDirectionalLightComponent* Dir = Cast<UDirectionalLightComponent>(SunActor->GetLightComponent()))
		{
			Dir->SetMobility(EComponentMobility::Movable);
			Dir->DynamicShadowDistanceMovableLight = 30000.f;
			Dir->DynamicShadowCascades = 4;
			Dir->ContactShadowLength = 0.03f;
			Dir->SetVolumetricScatteringIntensity(1.2f);
			Dir->MarkRenderStateDirty();
		}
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

	// Night sky: a soft-glow starfield that twinkles, soft star clouds, a
	// gradient backdrop and two moon discs with surface detail and halos.
	{
		UMaterialInterface* Glow = SkyMaterial(ESkyMat::Glow);
		UMaterialInterface* MoonBase = SkyMaterial(ESkyMat::Moon);
		UMaterialInterface* DomeBase = SkyMaterial(ESkyMat::Dome);
		auto GlowMat = [this, Glow](const FLinearColor& Color, float Shape, float Twinkle)
		{
			UMaterialInstanceDynamic* M = Glow ? UMaterialInstanceDynamic::Create(Glow, this) : nullptr;
			if (M)
			{
				M->SetVectorParameterValue(TEXT("Color"), Color);
				M->SetScalarParameterValue(TEXT("Shape"), Shape);
				M->SetScalarParameterValue(TEXT("Twinkle"), Twinkle);
				M->SetScalarParameterValue(TEXT("Opacity"), 0.f);
			}
			return M;
		};
		StarMat = GlowMat(FLinearColor(9.f, 9.5f, 12.f), 1.5f, 0.6f);
		BrightStarMat = GlowMat(FLinearColor(22.f, 22.f, 26.f), 2.5f, 0.35f);
		NebulaVioletMat = GlowMat(FLinearColor(0.55f, 0.32f, 1.5f), 2.2f, 0.f);
		NebulaPinkMat = GlowMat(FLinearColor(1.6f, 0.45f, 0.9f), 2.5f, 0.f);
		BigHaloMat = GlowMat(FLinearColor(0.35f, 0.6f, 1.6f), 3.5f, 0.f);
		SmallHaloMat = GlowMat(FLinearColor(1.6f, 0.25f, 0.18f), 3.5f, 0.f);
		Stars->SetMaterial(0, StarMat);
		BrightStars->SetMaterial(0, BrightStarMat);
		NebulaViolet->SetMaterial(0, NebulaVioletMat);
		NebulaPink->SetMaterial(0, NebulaPinkMat);
		BigHalo->SetMaterial(0, BigHaloMat);
		SmallHalo->SetMaterial(0, SmallHaloMat);
		if (MoonBase)
		{
			BigMoonMat = UMaterialInstanceDynamic::Create(MoonBase, this);   // blue moon
			BigMoonMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.4f, 3.6f, 7.f));
			BigMoonMat->SetScalarParameterValue(TEXT("Shape"), 3.7f);
			BigMoon->SetMaterial(0, BigMoonMat);
			SmallMoonMat = UMaterialInstanceDynamic::Create(MoonBase, this); // red moon
			SmallMoonMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(7.f, 1.5f, 1.0f));
			SmallMoonMat->SetScalarParameterValue(TEXT("Shape"), 11.2f);
			SmallMoon->SetMaterial(0, SmallMoonMat);
		}
		BoltMat = GlowMat(FLinearColor(30.f, 32.f, 45.f), 0.25f, 0.f);
		Bolt->SetMaterial(0, BoltMat);
		if (DomeBase)
		{
			SkyDomeMat = UMaterialInstanceDynamic::Create(DomeBase, this);
			SkyDomeMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.010f, 0.009f, 0.035f));  // zenith
			SkyDomeMat->SetVectorParameterValue(TEXT("Color2"), FLinearColor(0.035f, 0.04f, 0.085f)); // horizon glow
			SkyDomeMat->SetScalarParameterValue(TEXT("Shape"), 4.f);
			SkyDomeMat->SetScalarParameterValue(TEXT("Opacity"), 0.f);
			SkyDome->SetMaterial(0, SkyDomeMat);
		}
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
		for (int32 I = 0; I < 900; ++I)
		{
			Violet.Add(FTransform(FRotator::ZeroRotator, BandDir(0.2f) * NebulaDist, FVector(Rng.FRandRange(500.f, 1700.f))));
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
	BigHalo->SetRelativeScale3D(FVector(MoonDistance * 0.15f * 3.2f / 100.f));
	SmallHalo->SetRelativeScale3D(FVector(MoonDistance * 0.1f * 3.2f / 100.f));
	// Draw order, back to front: backdrop, star clouds and stars, halos, moons.
	BigHalo->SetTranslucentSortPriority(1);
	SmallHalo->SetTranslucentSortPriority(1);
	BigMoon->SetTranslucentSortPriority(2);
	SmallMoon->SetTranslucentSortPriority(2);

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

	FString CityDay;
	if (FParse::Value(FCommandLine::Get(), TEXT("CityDay="), CityDay))
	{
		ForcedCityDay = CityDay.Equals(TEXT("Storm"), ESearchCase::IgnoreCase) ? 1 : 0;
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
		DayCount += Hour + 3.f >= 24.f ? 1 : 0;
		Hour = FMath::Fmod(Hour + 3.f, 24.f);
		UE_LOG(LogSnowmanWorld, Log, TEXT("Time of day: %.1f"), Hour);
	}
	const float NextHour = Hour + DeltaSeconds * 24.f / (DayMinutes * 60.f);
	if (NextHour >= 24.f)
	{
		++DayCount;
		UE_LOG(LogSnowmanWorld, Log, TEXT("New day %d: the city has a %s day"), DayCount, IsCityStormDay() ? TEXT("thunderstorm") : TEXT("rainy"));
	}
	Hour = FMath::Fmod(NextHour, 24.f);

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
	float Haunted = 0.f, Bright = 0.f, Desert = 0.f, Fae = 0.f, City = 0.f, Peak = 0.f;
	if (Terrain.IsValid() && Terrain->GetGenerator())
	{
		const FVector Local = (Cam - Terrain->GetActorLocation()) / 100.0;
		const terrain::ZoneWeights ZW = Terrain->GetGenerator()->Zones(Local.X, Local.Y);
		Haunted = bUnderground ? 0.f : static_cast<float>(ZW.Haunted);
		Bright = bUnderground ? 0.f : static_cast<float>(ZW.Bright);
		Desert = static_cast<float>(ZW.Desert);
		City = bUnderground ? 0.f : static_cast<float>(FMath::Clamp(ZW.City * 1.6, 0.0, 1.0));
		Fae = bUnderground ? 0.f : static_cast<float>(ZW.Fae);
		// Wyvern Peak: it always snows there, from the foothills up.
		Peak = bUnderground ? 0.f : static_cast<float>(FMath::Clamp((ZW.Peak - 0.3) / 0.3, 0.0, 1.0));
	}
	// The desert's secret lair is underground too, but it isn't the hellish cavern.
	const bool bHell = bUnderground && Desert < 0.5f;
	// It almost never rains or snows over the dunes.
	const float Dry = 1.f - Desert;
	// The city is the rain city: it always rains there. High in the mountains
	// it always snows a little.
	// Around Wyvern Peak any rain falls as snow, and some snow always falls.
	const float SnowHere = FMath::Max(SnowFrac, Peak);
	// Rainy days: steady rain over the city. Storm days: a downpour.
	const bool bCityStorm = IsCityStormDay();
	const float CityRain = (bCityStorm ? 1.f : 0.65f) * City;
	const float RainAmt = FMath::Max(L.Rain, CityRain) * (1.f - SnowHere) * Open * Dry;
	// Underground the snow flakes become drifting ash and embers.
	const float SnowAmt = bHell ? 0.7f : FMath::Max3(L.Rain * SnowHere, 0.55f * HighUp, 0.65f * Peak) * Open * Dry;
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
	// (Branden: lightning only in the city. Storms elsewhere are heavy rain
	// without flashes; the city's strikes come from UpdateCityStorm.)
	if (Current == ESnowmanWeather::Storm && BlendT > 0.5f && City > 0.5f)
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
	if (!bUnderground)
	{
		UpdateCityStorm(DeltaSeconds, Cam, NightAmount, Flash);
	}
	else if (StrikeLight)
	{
		StrikeLight->SetIntensity(0.f);
		Bolt->SetVisibility(false);
	}
	const float WeatherClouds = FMath::Clamp(1.f - L.Sun / 4.5f, 0.f, 1.f); // 0 clear .. ~1 storm
	// The rain city sits under its own cloud deck: grey by day, no stars at night.
	const float Clouds = FMath::Max(WeatherClouds, City * (bCityStorm ? 1.f : 0.85f));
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
			Intensity = L.Sun * Day * (1.f - 0.5f * Haunted) * (1.f - (bCityStorm ? 0.75f : 0.55f) * City) * (1.f + 0.2f * Bright) * (1.f + 0.3f * Desert);
			Color = FMath::Lerp(SunColor, FLinearColor(1.f, 0.94f, 0.86f), SunUp);
		}
		else
		{
			LightFrom = SkyDir(FMath::Max(BigElev, 2.f), BigAz);
			Intensity = 1.1f * Night * FMath::Max(FMath::SmoothStep(0.f, 10.f, BigElev), 0.6f) * (1.f - 0.4f * Clouds);
			Color = FLinearColor(0.62f, 0.68f, 1.f); // cool moonlight
		}
		Sun->SetActorRotation((-LightFrom).Rotation());
		if (UDirectionalLightComponent* SoftDir = Cast<UDirectionalLightComponent>(Light))
		{
			// Moonlight through haze casts soft shadows, not hard sun-like ones.
			const float Angle = SunElev > -3.f ? 0.5357f : 3.f;
			if (!FMath::IsNearlyEqual(SoftDir->LightSourceAngle, Angle))
			{
				SoftDir->SetLightSourceAngle(Angle);
			}
		}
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
		// Each area has its own night light: lilac-pink magic in the Fairy Glade,
		// warm lamplit amber in the city, pale cold green-grey in the Haunted
		// Forest, gold-tinted in Sunmeadow, clear blue over the desert.
		FLinearColor NightTint(0.58f, 0.62f, 0.9f);
		NightTint = FMath::Lerp(NightTint, FLinearColor(0.85f, 0.6f, 1.f), Fae);
		NightTint = FMath::Lerp(NightTint, FLinearColor(1.f, 0.78f, 0.55f), City);
		NightTint = FMath::Lerp(NightTint, FLinearColor(0.55f, 0.7f, 0.68f), Haunted);
		NightTint = FMath::Lerp(NightTint, FLinearColor(0.9f, 0.82f, 0.6f), Bright);
		NightTint = FMath::Lerp(NightTint, FLinearColor(0.6f, 0.7f, 1.f), Desert);
		Sky->GetLightComponent()->SetLightColor(FMath::Lerp(FLinearColor(0.7f, 0.78f, 1.f), NightTint, Night));
		// With the fixed cubemap the night fill is a set level, not the black sky.
		// The ambient cubemap is far brighter than the live-captured sky was, so
		// by day it is scaled way down (it washed noon out to white).
		const float NightFill = bFixedAmbient ? 1.4f : 1.1f;
		// Under cloud and rain the light is mostly diffuse sky light, so bad
		// weather must not take the ambient away (rainy dusk went pitch black).
		const float SkyWeather = FMath::Max(L.Sky, 0.55f);
		// The glade and the city sit under mist and cloud, so they get extra fill
		// at night (they read as glowing, not black).
		const float ZoneNightLift = 1.f + Night * (0.4f * City + 0.2f * Bright - 0.25f * Fae);
		const float DayFill = bFixedAmbient ? DayAmbient : 1.f;
		Sky->GetLightComponent()->SetIntensity((SkyWeather * FMath::Lerp(NightFill, DayFill, Day) * (1.f - 0.1f * Haunted) * (1.f + 0.15f * Bright) * ZoneNightLift + Flash * 2.f) * (bUnderground ? 0.f : 1.f) + (bUnderground ? 0.3f : 0.f));
		if (bUnderground)
		{
			// Underground the "sky" light is the glow of the lava sea: warm and low.
			Sky->GetLightComponent()->SetLightColor(bHell ? FLinearColor(1.f, 0.42f, 0.2f) : FLinearColor(0.9f, 0.7f, 0.5f));
		}
	}

	// Eyes adjust: open the exposure up at night and underground. Eased so a
	// walk into a cave doesn't snap.
	if (Exposure)
	{
		// Underground: the hellish cavern is lit by lava and fire, so it needs
		// less help than the sealed desert lair (and lava mustn't blow out).
		const float Below = bUnderground ? (bHell ? 1.2f : 1.5f) : 0.f;
		// Eyes adjust from dusk on (NightAmount starts while the sun is still up),
		// and open up a stop under heavy cloud, like a camera on an overcast day.
		const float Dusk = FMath::Max(Night, 0.85f * NightAmount);
		const float CloudLift = 0.6f * FMath::SmoothStep(0.4f, 1.f, Clouds) * (1.f - Night);
		const float Target = (bUnderground ? DayExposure : FMath::Lerp(DayExposure, NightExposure * (1.f - 0.08f * Haunted), Dusk) + CloudLift) + Below;
		ExposureNow = FMath::FInterpTo(ExposureNow, Target, DeltaSeconds, 1.5f);
		Exposure->Settings.AutoExposureBias = ExposureNow;
		// Night vision is less colorful: desaturate and cool the night so it
		// reads as moonlit instead of a dim, bright-green day.
		const float NightLook = bUnderground ? 0.f : Night;
		const float Sat = FMath::Lerp(1.05f, FMath::Lerp(0.72f, 1.1f, Fae), NightLook);
		Exposure->Settings.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
		Exposure->Settings.bOverride_WhiteTemp = true;
		Exposure->Settings.WhiteTemp = FMath::Lerp(6500.f, 7600.f, NightLook * (1.f - 0.8f * Fae)); // the glade keeps its violet
	}
	if (PlayerFill)
	{
		const APawn* Pawn = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
		const float Dark = bUnderground ? 1.f : FMath::Clamp(FMath::Max(NightAmount, 0.6f * Clouds), 0.f, 1.f);
		if (Pawn && Dark > 0.02f)
		{
			const FVector At = Pawn->GetActorLocation();
			// Night: above and toward the camera. Underground: below, like lava light.
			const FVector ToCam = (Cam - At).GetSafeNormal2D();
			PlayerFill->SetWorldLocation(bUnderground ? At + ToCam * 150.f - FVector(0.f, 0.f, 120.f) : At + ToCam * 250.f + FVector(0.f, 0.f, 220.f));
			PlayerFill->SetLightColor(bUnderground ? FLinearColor(1.f, 0.5f, 0.22f) : FLinearColor(0.7f, 0.78f, 1.f));
			PlayerFill->SetIntensity((bUnderground ? 40.f : 20.f) * Dark);
		}
		else
		{
			PlayerFill->SetIntensity(0.f);
		}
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
	if (NebulaVioletMat) { NebulaVioletMat->SetScalarParameterValue(TEXT("Opacity"), 0.06f * SkyClear); }
	if (NebulaPinkMat) { NebulaPinkMat->SetScalarParameterValue(TEXT("Opacity"), 0.08f * SkyClear); }
	// The dome is the night backdrop, and by day under heavy cloud it becomes a
	// grey overcast sky (rain city, rain, storms).
	const float DomeOpacity = FMath::Max(Night, 0.92f * FMath::SmoothStep(0.25f, 0.8f, Clouds));
	if (SkyDomeMat)
	{
		const float Grey = FMath::SmoothStep(0.25f, 0.8f, Clouds);
		const FLinearColor NightZenith = FMath::Lerp(FLinearColor(0.010f, 0.009f, 0.035f), FLinearColor(0.008f, 0.009f, 0.012f), Grey);
		const FLinearColor NightHorizon = FMath::Lerp(FLinearColor(0.035f, 0.04f, 0.085f), FLinearColor(0.016f, 0.017f, 0.022f), Grey);
		const float Dim = bCityStorm ? 0.6f : 1.f;
		const FLinearColor DayZenith = FLinearColor(0.40f, 0.42f, 0.46f) * Dim;
		const FLinearColor DayHorizon = FLinearColor(0.55f, 0.57f, 0.60f) * Dim;
		SkyDomeMat->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(NightZenith, DayZenith, Day));
		SkyDomeMat->SetVectorParameterValue(TEXT("Color2"), FMath::Lerp(NightHorizon, DayHorizon, Day));
		SkyDomeMat->SetScalarParameterValue(TEXT("Opacity"), DomeOpacity);
	}
	SkyDome->SetVisibility(DomeOpacity > 0.01f && !bUnderground);
	SkyDome->SetWorldLocation(Cam);
	for (UInstancedStaticMeshComponent* SkyPart : { Stars.Get(), BrightStars.Get(), NebulaViolet.Get(), NebulaPink.Get() })
	{
		SkyPart->SetVisibility(SkyClear > 0.01f && !bUnderground);
		SkyPart->SetWorldLocation(Cam);
	}
	const float MoonShow = Night * (1.f - 0.85f * Clouds);
	const FVector BigAt = Cam + SkyDir(BigElev, BigAz) * MoonDistance;
	const FVector SmallAt = Cam + SkyDir(SmallElev, SmallAz) * MoonDistance;
	BigMoon->SetWorldLocation(BigAt);
	SmallMoon->SetWorldLocation(SmallAt);
	BigHalo->SetWorldLocation(BigAt);
	SmallHalo->SetWorldLocation(SmallAt);
	if (BigMoonMat) { BigMoonMat->SetScalarParameterValue(TEXT("Opacity"), MoonShow); }
	if (SmallMoonMat) { SmallMoonMat->SetScalarParameterValue(TEXT("Opacity"), MoonShow); }
	if (BigHaloMat) { BigHaloMat->SetScalarParameterValue(TEXT("Opacity"), 0.5f * MoonShow); }
	if (SmallHaloMat) { SmallHaloMat->SetScalarParameterValue(TEXT("Opacity"), 0.5f * MoonShow); }
	const bool bBigUp = MoonShow > 0.01f && BigElev > -5.f && !bUnderground;
	const bool bSmallUp = MoonShow > 0.01f && SmallElev > -5.f && !bUnderground;
	BigMoon->SetVisibility(bBigUp);
	SmallMoon->SetVisibility(bSmallUp);
	BigHalo->SetVisibility(bBigUp);
	SmallHalo->SetVisibility(bSmallUp);

	if (AExponentialHeightFog* FogA = FogActor.Get())
	{
		UExponentialHeightFogComponent* Fog = FogA->GetComponent();
		// Low mist thickens at night.
		// Volumetric fog: lamps and campfires glow through the mist at night.
		// By day it only made a milky veil right in front of the camera, so it's
		// on at night, underground and in the Haunted Forest.
		// (Kept on all the time and thinned by day instead of toggling it, so the
		// renderer never rebuilds the volumetric fog state mid-game.)
		const float VolAmt = FMath::Max3(bUnderground ? 1.f : 0.f, Night, Haunted);
		if (!Fog->bEnableVolumetricFog)
		{
			Fog->SetVolumetricFog(true);
		}
		Fog->SetVolumetricFogScatteringDistribution(0.4f);
		Fog->SetVolumetricFogExtinctionScale(bUnderground ? 1.f : FMath::Lerp(0.01f, 0.6f, VolAmt) + 1.0f * Haunted);
		// Height fog is measured from the fog actor near the surface, so 1.4 km
		// down it became a white-pink wall. Underground it's made flat (no height
		// falloff) and thin enough that things 3 km away still show as silhouettes.
		// Haunted Forest: a heavy fog bank that hugs the ground (thick at head height, thinner above the trees).
		Fog->SetFogHeightFalloff(bUnderground ? 0.001f : FMath::Lerp(FogFalloff, 0.6f, Haunted));
		if (Terrain.IsValid() && !bUnderground)
		{
			// Height fog thins with height above the fog actor, so in the forest the
			// fog's base is moved down to the ground under the camera.
			const float BaseZ = FMath::Lerp(FogBaseZ, Terrain->GroundZ(Cam.X, Cam.Y) + 300.f, Haunted);
			if (FMath::Abs(FogA->GetActorLocation().Z - BaseZ) > 50.f)
			{
				FogA->SetActorLocation(FVector(FogA->GetActorLocation().X, FogA->GetActorLocation().Y, BaseZ));
			}
		}
		Fog->SetFogMaxOpacity(bUnderground ? 0.92f : FMath::Lerp(0.85f, 0.97f, Haunted));
		if (bUnderground && !bHell)
		{
			// Dusty, still air in the sealed lair.
			Fog->SetStartDistance(500.f);
			Fog->SetFogDensity(0.004f);
			Fog->SetFogInscatteringColor(FLinearColor(0.025f, 0.018f, 0.010f));
		}
		else if (bUnderground)
		{
			// Dark smoky red haze, a little thicker low over the lava.
			Fog->SetStartDistance(2000.f);
			Fog->SetFogDensity(0.0035f);
			Fog->SetFogInscatteringColor(FLinearColor(0.030f, 0.008f, 0.003f));
		}
		else
		{
			// Haunted forest: thick grey-violet fog. Bright meadows: thin golden haze.
			// Clear up close everywhere except the Haunted Forest, where fog hugs you.
			Fog->SetStartDistance(FMath::Lerp(40000.f, 700.f, Haunted));
			Fog->SetFogDensity(FogScale * L.Fog * FMath::Lerp(1.f, 1.2f, Night) * (1.f + 5.f * Haunted) * (1.f - 0.5f * Bright) * (1.f + 0.6f * Desert) * (1.f - 0.6f * Fae));
			// Night: a luminous blue-violet starlit haze, so the land stays readable.
			FLinearColor FogC = FMath::Lerp(L.FogColor, FLinearColor(0.07f, 0.065f, 0.17f), Night);
			// Pale grey-green murk you can see, by day and at night (fog, not darkness).
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.20f, 0.22f, 0.21f), FLinearColor(0.07f, 0.085f, 0.09f), Night), Haunted);
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.30f, 0.26f, 0.16f), FLinearColor(0.05f, 0.07f, 0.12f), Night), Bright);
			// Rain city: grey drizzle haze.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.10f, 0.11f, 0.13f), FLinearColor(0.04f, 0.05f, 0.08f), Night), City * 0.7f);
			// Fairy Glade: lilac mist.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.22f, 0.17f, 0.30f), FLinearColor(0.05f, 0.025f, 0.09f), Night), Fae * 0.8f);
			// Desert: warm dust haze by day, cold blue at night.
			FogC = FMath::Lerp(FogC, FMath::Lerp(FLinearColor(0.34f, 0.25f, 0.14f), FLinearColor(0.04f, 0.05f, 0.09f), Night), Desert);
			Fog->SetFogInscatteringColor(FogC);
		}
	}
}

bool ASnowmanWeather::IsCityStormDay() const
{
	return ForcedCityDay >= 0 ? ForcedCityDay == 1 : (DayCount % 2) == 1;
}

void ASnowmanWeather::BuildBolt(const FVector& Top, const FVector& Hit)
{
	// A jagged main channel from the cloud base down to the strike point, with
	// two or three forks that die out partway down.
	Bolt->ClearInstances();
	TArray<FTransform> Xf;
	auto Segment = [&Xf](const FVector& A, const FVector& B, float Thick)
	{
		const FVector D = B - A;
		const float Len = D.Size();
		if (Len < 1.f) return;
		Xf.Add(FTransform(D.Rotation(), (A + B) * 0.5f, FVector(Len / 100.f, Thick, Thick)));
	};
	const int32 Steps = 16;
	TArray<FVector> Path;
	for (int32 I = 0; I <= Steps; ++I)
	{
		const float T = static_cast<float>(I) / Steps;
		FVector P = FMath::Lerp(Top, Hit, T);
		if (I > 0 && I < Steps)
		{
			const float Wander = 2500.f * FMath::Sin(T * PI);
			P += FVector(FMath::FRandRange(-Wander, Wander), FMath::FRandRange(-Wander, Wander), FMath::FRandRange(-1500.f, 1500.f));
		}
		Path.Add(P);
	}
	for (int32 I = 0; I < Steps; ++I)
	{
		Segment(Path[I], Path[I + 1], 1.4f);
	}
	const int32 Forks = FMath::RandRange(2, 3);
	for (int32 F = 0; F < Forks; ++F)
	{
		FVector ForkFrom = Path[FMath::RandRange(2, Steps / 2)];
		FVector Dir = (Hit - Top).GetSafeNormal() + FVector(FMath::FRandRange(-0.9f, 0.9f), FMath::FRandRange(-0.9f, 0.9f), 0.f);
		Dir.Normalize();
		float Thick = 0.8f;
		for (int32 I = 0; I < 6; ++I)
		{
			const FVector ForkTo = ForkFrom + Dir * FMath::FRandRange(2500.f, 5000.f) + FVector(FMath::FRandRange(-1200.f, 1200.f), FMath::FRandRange(-1200.f, 1200.f), 0.f);
			Segment(ForkFrom, ForkTo, Thick);
			ForkFrom = ForkTo;
			Thick *= 0.75f;
		}
	}
	Bolt->SetWorldLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	Bolt->AddInstances(Xf, false, true);
}

void ASnowmanWeather::UpdateCityStorm(float DeltaSeconds, const FVector& Cam, float Night, float& InOutFlash)
{
	if (!Terrain.IsValid() || !Bolt || !StrikeLight)
	{
		return;
	}
	using L = terrain::ZoneLayout;
	const FVector Origin = Terrain->GetActorLocation();
	const FVector2D Center(Origin.X + L::CityX * 100.0, Origin.Y + L::CityY * 100.0);
	const float CityR = static_cast<float>(L::CityR) * 100.f;
	const float CamDist = FVector2D::Distance(FVector2D(Cam.X, Cam.Y), Center);
	// Strikes on storm-day nights (and the late dusk before). Seen and lit from up to 4 km out.
	const bool bActive = IsCityStormDay() && Night > 0.5f && CamDist < CityR + 30000.f; // only in the city itself (Branden: no lightning anywhere else, e.g. the nearby Fairy Glade)

	if (bActive && StrikeTime < 0.f)
	{
		UntilStrike -= DeltaSeconds;
		if (UntilStrike <= 0.f)
		{
			UntilStrike = FMath::FRandRange(4.f, 10.f);
			// Pick a spot in the city. Tracing straight down from above means the
			// bolt hits whatever is tallest there: towers, spires, roofs.
			const float Ang = FMath::FRandRange(0.f, 2.f * PI);
			const float Rad = CityR * FMath::Sqrt(FMath::FRand()) * 0.95f;
			const float X = Center.X + FMath::Cos(Ang) * Rad, Y = Center.Y + FMath::Sin(Ang) * Rad;
			const float Ground = Terrain->GroundZ(X, Y);
			FVector Hit(X, Y, Ground);
			FHitResult HitResult;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SnowmanLightning), false, this);
			if (GetWorld()->LineTraceSingleByChannel(HitResult, FVector(X, Y, Ground + 40000.f), FVector(X, Y, Ground - 1000.f), ECC_Visibility, Params))
			{
				Hit = HitResult.ImpactPoint;
			}
			const FVector Top(X + FMath::FRandRange(-6000.f, 6000.f), Y + FMath::FRandRange(-6000.f, 6000.f), Ground + 120000.f);
			BuildBolt(Top, Hit);
			StrikeLight->SetWorldLocation(Hit + FVector(0.f, 0.f, 3000.f));
			StrikeTime = 0.f;
			UE_LOG(LogSnowmanWorld, Log, TEXT("Lightning strike at (%.0f, %.0f, %.0f) m, %d segments"), Hit.X / 100.f, Hit.Y / 100.f, Hit.Z / 100.f, Bolt->GetInstanceCount());
		}
	}
	if (StrikeTime < 0.f)
	{
		Bolt->SetVisibility(false);
		StrikeLight->SetIntensity(0.f);
		return;
	}
	// Return-stroke flicker: bright, dim, bright again, then a fading afterglow.
	StrikeTime += DeltaSeconds;
	const float T = StrikeTime;
	float Glow = 0.f;
	if (T < 0.06f) Glow = 1.f;
	else if (T < 0.11f) Glow = 0.25f;
	else if (T < 0.2f) Glow = 0.9f;
	else if (T < 0.7f) Glow = 0.9f * (1.f - (T - 0.2f) / 0.5f);
	if (T >= 0.7f)
	{
		StrikeTime = -1.f;
		Glow = 0.f;
	}
	Bolt->SetVisibility(Glow > 0.f);
	if (BoltMat) { BoltMat->SetScalarParameterValue(TEXT("Opacity"), Glow); }
	StrikeLight->SetIntensity(Glow * 4000000.f);
	// The sky flashes too, strongest when you're in the city.
	const float Near = 1.f - FMath::Clamp((CamDist - CityR) / 30000.f, 0.f, 1.f);
	InOutFlash = FMath::Max(InOutFlash, Glow * Near * 0.6f);
}
