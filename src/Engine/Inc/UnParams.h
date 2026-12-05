/*=============================================================================
	UnParams.h: reading vectors, rotations and the like from command lines
	(UnParams.cpp).
=============================================================================*/

ENGINE_API UBOOL GetFVECTOR( const TCHAR* Stream, FVector& Value );
ENGINE_API UBOOL GetFVECTOR( const TCHAR* Stream, const TCHAR* Match, FVector& Value );
ENGINE_API UBOOL GetFROTATOR( const TCHAR* Stream, FRotator& Rotation, INT ScaleFactor );
ENGINE_API UBOOL GetFROTATOR( const TCHAR* Stream, const TCHAR* Match, FRotator& Value, INT ScaleFactor );
ENGINE_API UBOOL GetSUBSTRING( const TCHAR* Stream, const TCHAR* Match, TCHAR* Value, INT MaxLen );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
