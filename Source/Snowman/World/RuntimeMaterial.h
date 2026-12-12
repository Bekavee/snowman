#pragma once

// Helpers for building materials in code at runtime (editor builds only, which
// is how the prototype runs). A packaged game will need these as real assets.
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"

namespace snowman_world
{
template <class T>
T* NewExpr(UMaterial* Mat)
{
	T* Expr = NewObject<T>(Mat);
	Expr->Material = Mat;
	Mat->GetExpressionCollection().AddExpression(Expr);
	return Expr;
}
} // namespace snowman_world
#endif
