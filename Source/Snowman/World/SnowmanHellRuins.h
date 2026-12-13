#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanHellRuins.generated.h"

class UProceduralMeshComponent;
namespace terrain { class CaveLayout; class Generator; }

// Ruins of whatever stood in the underworld before the castle: ruined stone
// bridges over the gaps the lava broke in the causeway, broken colonnades,
// crumbling walls, collapsed gateways and rune obelisks across the cavern,
// half-fallen bridges over lava rivers, and hidden chests among them.
UCLASS()
class ASnowmanHellRuins : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanHellRuins();

	void Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;
};
