#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SnowmanVisuals.h"
#include "SnowmanCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

// Third person explorer. Body: the Unreal mannequin, shaped by the chosen cosmetic race.
// Input actions are built in code, so the prototype needs no input assets.
UCLASS()
class ASnowmanCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASnowmanCharacter();

	void SetRace(SnowmanVisuals::ERace NewRace);
	SnowmanVisuals::ERace GetRace() const { return Race; }

	// Tier only: equips that tier's wand.
	void SetWeapon(SnowmanVisuals::EWeapon NewWeapon);
	// Any weapon from SnowmanWeapons::All(), by id.
	void SetWeaponId(const FString& Id);
	// The equipped weapon's tier (spell FX use it) and id.
	SnowmanVisuals::EWeapon GetWeapon() const { return Weapon; }
	const FString& GetWeaponId() const { return WeaponId; }

protected:
	virtual void BeginPlay() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;

private:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void BuildInput();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpAction;

	SnowmanVisuals::ERace Race = SnowmanVisuals::ERace::Human;
	SnowmanVisuals::EWeapon Weapon = SnowmanVisuals::EWeapon::Common;
	FString WeaponId;
};
