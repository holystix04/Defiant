/*=============================================================================
	UnTest.cpp: small pieces of code whose compilation was being looked at.
=============================================================================*/

#include "Render.h"

INT GTestInt;
FVector GTestVector( 2, 3, 4 );

class DLL_EXPORT myclass
{
public:
	virtual void STDCALL xyzzy( const FString& Text, INT Value )
	{
		GTestInt = Value;
	}
	virtual void timtim()
	{
		xyzzy( TEXT("abc"), 456 );
	}
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
