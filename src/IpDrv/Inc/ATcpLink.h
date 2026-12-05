/*=============================================================================
	ATcpLink.h: Class functions residing in the ATcpLink class.
=============================================================================*/

	// Constructors.
	ATcpLink();

	// UObject interface.
	void Destroy();

	// AActor interface.
	UBOOL Tick( FLOAT DeltaTime, enum ELevelTick TickType );

	// ATcpLink interface.
	void CheckConnectionAttempt();
	void CheckConnectionQueue();
	void PollConnections();
	UBOOL FlushSendBuffer();
	void ShutdownConnection();

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
