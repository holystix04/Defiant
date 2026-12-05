/*=============================================================================
	UnParams.cpp: Reads vectors and rotations from command lines.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	Each returns 1 if what it looks for is there.
-----------------------------------------------------------------------------*/

// X=, Y= and Z=, or three numbers with commas between them.
UBOOL ENGINE_API GetFVECTOR( const TCHAR* Stream, FVector& Value )
{
	guard(GetFVECTOR);
	INT NumVects = 0;
	NumVects += Parse( Stream, TEXT("X="), Value.X );
	NumVects += Parse( Stream, TEXT("Y="), Value.Y );
	NumVects += Parse( Stream, TEXT("Z="), Value.Z );
	if( NumVects==0 )
	{
		Value.X = appAtof(Stream);
		Stream = appStrchr(Stream,',');
		if( !Stream )
			return 0;
		Value.Y = appAtof(++Stream);
		Stream = appStrchr(Stream,',');
		if( !Stream )
			return 0;
		Value.Z = appAtof(++Stream);
		NumVects=3;
	}
	return NumVects==3;
	unguard;
}

// The text in parentheses after Match.
UBOOL ENGINE_API GetSUBSTRING
(
	const TCHAR*	Stream,
	const TCHAR*	Match,
	TCHAR*			Value,
	INT				MaxLen
)
{
	guard(GetSUBSTRING);
	const TCHAR* Found = appStrfind(Stream,Match);
	const TCHAR* Start;
	if( Found == NULL )
		return 0;
	Start = Found + appStrlen(Match);
	if( *Start != '(' )
		return 0;
	appStrncpy( Value, Start+1, MaxLen );
	TCHAR* Temp = appStrchr( Value, ')' );
	if( Temp )
		*Temp = 0;
	return 1;
	unguard;
}

UBOOL ENGINE_API GetFVECTOR
(
	const TCHAR*	Stream,
	const TCHAR*	Match,
	FVector&		Value
)
{
	guard(GetFVECTOR);
	TCHAR Temp[80];
	if( !GetSUBSTRING(Stream,Match,Temp,80) )
		return 0;
	return GetFVECTOR(Temp,Value);
	unguard;
}

// PITCH=, YAW= and ROLL=, or three numbers with commas between them.
UBOOL ENGINE_API GetFROTATOR
(
	const TCHAR*	Stream,
	FRotator&		Rotation,
	INT				ScaleFactor
)
{
	guard(GetFROTATOR);
	FLOAT Temp=0.f;
	INT N = 0;
	if( Parse(Stream,TEXT("PITCH="),Temp) ) {Rotation.Pitch = (INT)(Temp * ScaleFactor); N++;}
	if( Parse(Stream,TEXT("YAW="),  Temp) ) {Rotation.Yaw   = (INT)(Temp * ScaleFactor); N++;}
	if( Parse(Stream,TEXT("ROLL="), Temp) ) {Rotation.Roll  = (INT)(Temp * ScaleFactor); N++;}
	if( N == 0 )
	{
		Rotation.Pitch = (INT)(appAtof(Stream) * ScaleFactor);
		Stream = appStrchr(Stream,',');
		if( !Stream )
			return 0;
		Rotation.Yaw = (INT)(appAtof(++Stream) * ScaleFactor);
		Stream = appStrchr(Stream,',');
		if( !Stream )
			return 0;
		Rotation.Roll = (INT)(appAtof(++Stream) * ScaleFactor);
		return 1;
	}
	return 0;
	unguard;
}

UBOOL ENGINE_API GetFROTATOR
(
	const TCHAR*	Stream,
	const TCHAR*	Match,
	FRotator&		Value,
	INT				ScaleFactor
)
{
	guard(GetFROTATOR);
	TCHAR Temp[80];
	if( !GetSUBSTRING(Stream,Match,Temp,80) )
		return 0;
	return GetFROTATOR(Temp,Value,ScaleFactor);
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
