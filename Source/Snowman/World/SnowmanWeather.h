#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanWeather.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class ASnowmanTerrain;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

UENUM()
enum class ESnowmanWeather : uint8
{
	Clear,
	Overcast,
	Rain,
	Storm,    // heavy rain with lightning
	Snowfall, // snow everywhere, settling on the ground
};

// Changing weather for the open world. Rain and snow are thousands of small
// instanced streaks/flakes in a box around the camera that fall in the material
// (no particle assets needed). Rain turns to snow up in the mountains. Also
// drives sun, sky light, fog, wet ground, settling snow and storm lightning.
// The weather changes by itself every few minutes; N skips to the next one, and
// -Weather=Clear|Overcast|Rain|Storm|Snowfall forces one at launch.
// Also runs the day and night cycle (a full day takes DayMinutes, 20 by default):
// at night two moons rise, stars come out and mist thickens. T jumps 3 hours;
// -Time=<hour 0-24> sets the starting hour (default 20, dusk), -DayMinutes=<n>.
UCLASS()
class ASnowmanWeather : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanWeather();

	void Init(ASnowmanTerrain* InTerrain);
	void SetWeather(ESnowmanWeather Next, bool bInstant = false);
	void NextWeather();
	ESnowmanWeather GetWeather() const { return Current; }
	// 0 in daylight, 1 at full night (lamps and campfires use it).
	float GetNightAmount() const { return NightAmount; }

	virtual void Tick(float DeltaSeconds) override;

private:
	struct FLook
	{
		float Rain = 0.f;     // 0..1 precipitation amount
		float SnowOnly = 0.f; // 1 = snow at every height
		float Sun = 4.5f;
		float Sky = 0.55f;
		float Fog = 0.02f;
		float Wet = 0.f;
		float SnowCover = 0.f;
		float SnowLine = 1000000.f; // cm
		FLinearColor FogColor = FLinearColor(0.10f, 0.13f, 0.19f);
	};
	static FLook LookFor(ESnowmanWeather W);
	static FLook Blend(const FLook& A, const FLook& B, float T);
	void Apply(const FLook& L, float DeltaSeconds);
	void FillBox(UInstancedStaticMeshComponent* Comp, int32 Count, float HalfSize, float Height);

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;
	// Unbound post process: fixed exposure that opens up at night and underground,
	// like eyes adjusting, so nights are dark in mood but still easy to read.
	UPROPERTY()
	TObjectPtr<class UPostProcessComponent> Exposure;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> RainStreaks;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> SnowFlakes;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Wisps;     // haunted forest
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Fireflies; // bright meadows
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> WispMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> FireflyMat;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Stars;
	// Bright stars, and a violet-pink star cloud band across the night sky.
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> BrightStars;
	// Deep blue-violet backdrop behind the stars at night (the atmosphere is black).
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> SkyDome;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SkyDomeMat;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> NebulaViolet;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> NebulaPink;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BrightStarMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> NebulaVioletMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> NebulaPinkMat;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> BigMoon;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> SmallMoon;
	// Soft glow around each moon (moonlight scattering in the air).
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> BigHalo;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> SmallHalo;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BigHaloMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SmallHaloMat;
	// Second, shadowless light: the red moon's warm fill from the other side of the sky.
	UPROPERTY()
	TObjectPtr<class UDirectionalLightComponent> RedMoonLight;
	// City lightning: a jagged bolt of glowing segments and a flash of light where it hits.
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Bolt;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BoltMat;
	UPROPERTY()
	TObjectPtr<class UPointLightComponent> StrikeLight;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> StarMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BigMoonMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SmallMoonMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> RainMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> SnowMat;

	TWeakObjectPtr<ASnowmanTerrain> Terrain;
	TWeakObjectPtr<ADirectionalLight> SunActor;
	TWeakObjectPtr<ASkyLight> SkyActor;
	TWeakObjectPtr<AExponentialHeightFog> FogActor;

	ESnowmanWeather Current = ESnowmanWeather::Clear;
	FLook From, To, Now;
	float BlendT = 1.f;
	float BlendSeconds = 25.f;
	float UntilChange = 180.f;
	float SnowCoverNow = 0.f;
	float UntilLightning = 8.f;
	float FlashTime = -1.f;
	FLinearColor SunColor = FLinearColor(1.f, 0.66f, 0.42f);

	bool bEmbers = false;
	float NightAmount = 0.f;
	float NightExposure = 2.0f;   // extra stops at full night (-NightExposure=)
	float ExposureNow = 0.f;
	float FogScale = 0.25f;       // overall fog thickness (-Fog=)
	bool bFixedAmbient = false;  // sky light uses a fixed ambient cubemap
	float DayAmbient = 0.3f;     // sky light scale by day with the fixed cubemap (-DayAmbient=)
	float DayExposure = 0.f;   // exposure bias at noon (-DayExposure=)
	float FogFalloff = 0.2f;   // the fog actor's own height falloff, restored above ground
	bool bCloudsShown = true;
	float LastFaeTint = -1.f;
	TArray<TWeakObjectPtr<AActor>> CloudActors; // the template's volumetric cloud layer
	void UpdateCityStorm(float DeltaSeconds, const FVector& Cam, float Night, float& InOutFlash);
	void BuildBolt(const FVector& Top, const FVector& Hit);
	// The rain city's weather runs on its own day-by-day cycle: rainy days and
	// thunderstorm days take turns (-CityDay=Rain|Storm forces one).
	bool IsCityStormDay() const;
	int32 DayCount = 0;
	int32 ForcedCityDay = -1; // -1 alternate, 0 rain, 1 storm
	float UntilStrike = 5.f;
	float StrikeTime = -1.f;
	float Hour = 20.f;
	float DayMinutes = 20.f; // Branden: 20 minute days
};
