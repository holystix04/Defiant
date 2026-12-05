/*=============================================================================
	AInternetLink.h: Class functions residing in the AInternetLink class.
=============================================================================*/

	// Constructors.
	AInternetLink();

	// UObject interface.
	void Destroy();

	// AActor interface.
	UBOOL Tick( FLOAT DeltaTime, enum ELevelTick TickType );

	// AInternetLink interface. Script stores both as plain integers.
	SOCKET& GetSocket()
	{
		return *(SOCKET*)&Socket;
	}
	FResolveInfo*& GetResolveInfo()
	{
		return *(FResolveInfo**)&PrivateResolveInfo;
	}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
