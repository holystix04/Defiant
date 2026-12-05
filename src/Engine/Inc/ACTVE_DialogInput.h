/*=============================================================================
	ACTVE_DialogInput.h: Class functions residing in the ACTVE_DialogInput class.
=============================================================================*/

	// Constructors.
	ACTVE_DialogInput() {}

	// ACTVE_DialogInput interface: lines for what happens to a pawn.
	bool PawnHurt( class ACTVE_Pawn* Pawn );
	bool PawnDied( class ACTVE_Pawn* Pawn );
	bool PawnAmbient( class ACTVE_Pawn* Pawn );
	bool PawnFirstSeeEnemy( class ACTVE_Pawn* Pawn );
	bool PawnFirstHearEnemy( class ACTVE_Pawn* Pawn );
	bool PawnBattleCry( class ACTVE_Pawn* Pawn );
	bool PawnLoseEnemy( class ACTVE_Pawn* Pawn );
	bool PawnLeadPlayer( class ACTVE_Pawn* Pawn );
	bool PawnSurrenderOrPray( class ACTVE_Pawn* Pawn );
	bool PawnTalkToPlayer( class ACTVE_Pawn* Pawn );
	bool PawnGivePlayerItem( class ACTVE_Pawn* Pawn );
	bool PawnKilledPlayer( class ACTVE_Pawn* Pawn );
	bool PawnInterrogate( class ACTVE_Pawn* Pawn );
	bool PawnSeesPlayer( class ACTVE_Pawn* Pawn );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
