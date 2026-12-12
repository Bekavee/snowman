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

	void SetWeapon(SnowmanVisuals::EWeapon NewWeapon);
	SnowmanVisuals::EWeapon GetWeapon() const { return Weapon; }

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
};
