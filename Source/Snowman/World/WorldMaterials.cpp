#include "WorldMaterials.h"

#include "Materials/Material.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#endif
#include "Engine/Texture.h"

namespace snowman_world
{
UMaterialInterface* BeamMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanBeam"));
	// Glows are drawn on instanced meshes too (city lanterns and windows, elf village
	// lanterns); without this usage flag those fall back to the grey default material.
	Mat->bUsedWithInstancedStaticMeshes = true;
	Mat->BlendMode = BLEND_Additive;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(1.5f, 0.6f, 0.1f);
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

UMaterialInterface* BuildingMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanBuilding"));
	Mat->bUsedWithInstancedStaticMeshes = true;
	UMaterialExpressionTextureObjectParameter* Tex = NewExpr<UMaterialExpressionTextureObjectParameter>(Mat);
	Tex->ParameterName = TEXT("Tex");
	Tex->Texture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	Tex->SamplerType = SAMPLERTYPE_Color;
	UMaterialExpressionVectorParameter* Tint = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Tint->ParameterName = TEXT("Tint");
	Tint->DefaultValue = FLinearColor(0.5f, 0.5f, 0.5f);
	UMaterialExpressionScalarParameter* Tile = NewExpr<UMaterialExpressionScalarParameter>(Mat);
	Tile->ParameterName = TEXT("Tile");
	Tile->DefaultValue = 300.f;
	UMaterialExpressionScalarParameter* HasTex = NewExpr<UMaterialExpressionScalarParameter>(Mat);
	HasTex->ParameterName = TEXT("HasTex");
	HasTex->DefaultValue = 0.f;
	UMaterialExpressionWorldPosition* WP = NewExpr<UMaterialExpressionWorldPosition>(Mat);
	UMaterialExpressionVertexNormalWS* N = NewExpr<UMaterialExpressionVertexNormalWS>(Mat);
	UMaterialExpressionCustom* Tri = NewExpr<UMaterialExpressionCustom>(Mat);
	Tri->OutputType = CMOT_Float3;
	Tri->Description = TEXT("Triplanar");
	Tri->Code = TEXT(R"HLSL(
float3 an = abs(normalize(Nrm));
float3 w = pow(an, 4.0); w /= (w.x + w.y + w.z);
float3 cx = Texture2DSample(Tex, TexSampler, Pos.yz / Tile).rgb;
float3 cy = Texture2DSample(Tex, TexSampler, Pos.xz / Tile).rgb;
float3 cz = Texture2DSample(Tex, TexSampler, Pos.xy / Tile).rgb;
float3 t = cx * w.x + cy * w.y + cz * w.z;
return HasTex > 0.5 ? t * Tint * 2.0 : Tint;
)HLSL");
	Tri->Inputs.Reset();
	auto AddIn = [Tri](const TCHAR* Name, UMaterialExpression* From)
	{
		FCustomInput In;
		In.InputName = Name;
		In.Input.Connect(0, From);
		Tri->Inputs.Add(In);
	};
	AddIn(TEXT("Nrm"), N);
	AddIn(TEXT("Pos"), WP);
	AddIn(TEXT("Tex"), Tex);
	AddIn(TEXT("Tile"), Tile);
	AddIn(TEXT("Tint"), Tint);
	AddIn(TEXT("HasTex"), HasTex);
	Mat->GetEditorOnlyData()->BaseColor.Connect(0, Tri);
	Mat->GetEditorOnlyData()->Roughness.Constant = 0.88f;
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

UMaterialInterface* PoolMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanPool"));
	Mat->bUsedWithInstancedStaticMeshes = true;
	Mat->BlendMode = BLEND_Additive;
	Mat->SetShadingModel(MSM_Unlit);
	UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(0.3f, 0.13f, 0.03f);
	UMaterialExpressionTextureCoordinate* UV = NewExpr<UMaterialExpressionTextureCoordinate>(Mat);
	UMaterialExpressionCustom* Falloff = NewExpr<UMaterialExpressionCustom>(Mat);
	Falloff->OutputType = CMOT_Float3;
	Falloff->Description = TEXT("SoftPool");
	// On the engine sphere V runs pole to pole, so sin(V * pi) is the distance from
	// the middle of a flattened sphere as a fraction of its radius (0 middle, 1 rim).
	Falloff->Code = TEXT(R"HLSL(
float r = sin(saturate(Coord.y) * 3.14159265);
float f = saturate(1.0 - r);
return Tint * (f * f);
)HLSL");
	Falloff->Inputs.Reset();
	FCustomInput InCoord;
	InCoord.InputName = TEXT("Coord");
	InCoord.Input.Connect(0, UV);
	Falloff->Inputs.Add(InCoord);
	FCustomInput InTint;
	InTint.InputName = TEXT("Tint");
	InTint.Input.Connect(0, Color);
	Falloff->Inputs.Add(InTint);
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Falloff);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}
} // namespace snowman_world
