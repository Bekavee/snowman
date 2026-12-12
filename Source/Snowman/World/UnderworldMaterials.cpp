#include "UnderworldMaterials.h"

#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#endif

namespace snowman_underworld
{
namespace
{
// Builds a material once and keeps it alive for the session.
template <class FBuild>
UMaterialInterface* Cached(TStrongObjectPtr<UMaterialInterface>& Slot, bool& bTried, FBuild&& Build)
{
	if (Slot.IsValid() || bTried)
	{
		return Slot.Get();
	}
	bTried = true;
#if WITH_EDITOR
	if (UMaterial* Mat = Build())
	{
		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		Slot.Reset(Mat);
	}
#endif
	return Slot.Get();
}
} // namespace

UMaterialInterface* CaveMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Slot;
	static bool bTried = false;
	return Cached(Slot, bTried, []() -> UMaterial*
	{
#if WITH_EDITOR
		using snowman_world::NewExpr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanCave"));
		Mat->TwoSided = true; // the cave mouth and castle are seen from both sides
		UMaterialExpressionVertexColor* VC = NewExpr<UMaterialExpressionVertexColor>(Mat);
		UMaterialExpressionPower* Linear = NewExpr<UMaterialExpressionPower>(Mat);
		Linear->Base.Connect(0, VC);
		Linear->ConstExponent = 2.2f;
		UMaterialExpressionMultiply* Glow = NewExpr<UMaterialExpressionMultiply>(Mat);
		Glow->A.Connect(0, Linear);
		Glow->B.Connect(4, VC); // alpha
		UMaterialExpressionMultiply* GlowStrong = NewExpr<UMaterialExpressionMultiply>(Mat);
		GlowStrong->A.Connect(0, Glow);
		GlowStrong->ConstB = 3.f; // x6 blew out under the underground exposure
		Mat->GetEditorOnlyData()->BaseColor.Connect(0, Linear);
		Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, GlowStrong);
		Mat->GetEditorOnlyData()->Roughness.Constant = 0.8f;
		return Mat;
#else
		return nullptr;
#endif
	});
}

UMaterialInterface* GlowSolidMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Slot;
	static bool bTried = false;
	return Cached(Slot, bTried, []() -> UMaterial*
	{
#if WITH_EDITOR
		using snowman_world::NewExpr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanUnderGlow"));
		Mat->SetShadingModel(MSM_Unlit);
		Mat->bUsedWithInstancedStaticMeshes = true;
		UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(3.f, 0.7f, 0.08f);
		Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
		return Mat;
#else
		return nullptr;
#endif
	});
}

UMaterialInterface* LavaMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Slot;
	static bool bTried = false;
	return Cached(Slot, bTried, []() -> UMaterial*
	{
#if WITH_EDITOR
		using snowman_world::NewExpr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanLava"));
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		Mat->bUsedWithInstancedStaticMeshes = true;
		UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(3.f, 0.6f, 0.06f);
		// Brightness = 0.75 + 0.25 * sin(time + position): slow molten ripples.
		UMaterialExpressionWorldPosition* WP = NewExpr<UMaterialExpressionWorldPosition>(Mat);
		UMaterialExpressionComponentMask* WX = NewExpr<UMaterialExpressionComponentMask>(Mat);
		WX->Input.Connect(0, WP);
		WX->R = 1; WX->G = 0; WX->B = 0; WX->A = 0;
		UMaterialExpressionComponentMask* WY = NewExpr<UMaterialExpressionComponentMask>(Mat);
		WY->Input.Connect(0, WP);
		WY->R = 0; WY->G = 1; WY->B = 0; WY->A = 0;
		UMaterialExpressionMultiply* SX = NewExpr<UMaterialExpressionMultiply>(Mat);
		SX->A.Connect(0, WX);
		SX->ConstB = 0.00011f;
		UMaterialExpressionMultiply* SY = NewExpr<UMaterialExpressionMultiply>(Mat);
		SY->A.Connect(0, WY);
		SY->ConstB = 0.00017f;
		UMaterialExpressionTime* Time = NewExpr<UMaterialExpressionTime>(Mat);
		UMaterialExpressionMultiply* ST = NewExpr<UMaterialExpressionMultiply>(Mat);
		ST->A.Connect(0, Time);
		ST->ConstB = 0.25f;
		UMaterialExpressionAdd* Sum1 = NewExpr<UMaterialExpressionAdd>(Mat);
		Sum1->A.Connect(0, SX);
		Sum1->B.Connect(0, SY);
		UMaterialExpressionAdd* Sum2 = NewExpr<UMaterialExpressionAdd>(Mat);
		Sum2->A.Connect(0, Sum1);
		Sum2->B.Connect(0, ST);
		UMaterialExpressionSine* Wave = NewExpr<UMaterialExpressionSine>(Mat);
		Wave->Input.Connect(0, Sum2);
		Wave->Period = 1.f;
		UMaterialExpressionMultiply* Amp = NewExpr<UMaterialExpressionMultiply>(Mat);
		Amp->A.Connect(0, Wave);
		Amp->ConstB = 0.25f;
		UMaterialExpressionAdd* Bright = NewExpr<UMaterialExpressionAdd>(Mat);
		Bright->A.Connect(0, Amp);
		Bright->ConstB = 0.75f;
		UMaterialExpressionMultiply* Out = NewExpr<UMaterialExpressionMultiply>(Mat);
		Out->A.Connect(0, Color);
		Out->B.Connect(0, Bright);
		Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Out);
		return Mat;
#else
		return nullptr;
#endif
	});
}

UMaterialInterface* RockMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Slot;
	static bool bTried = false;
	return Cached(Slot, bTried, []() -> UMaterial*
	{
#if WITH_EDITOR
		using snowman_world::NewExpr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanUnderRock"));
		Mat->bUsedWithInstancedStaticMeshes = true;
		UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(0.02f, 0.015f, 0.013f);
		Mat->GetEditorOnlyData()->BaseColor.Connect(0, Color);
		Mat->GetEditorOnlyData()->Roughness.Constant = 0.85f;
		return Mat;
#else
		return nullptr;
#endif
	});
}
} // namespace snowman_underworld
