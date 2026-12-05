/*=============================================================================
	InternetLink.cpp: The base class of script's Internet connections.
=============================================================================*/

#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	GameSpy validation.

	A master server sends each game a challenge. The answer is the challenge
	enciphered with the game's secret key, in base 64.
-----------------------------------------------------------------------------*/

#define GAMESPY_STATE_SIZE 256

//
// The cipher's state: a permutation of all byte values, and two positions in it.
//
struct FGameSpyCipher
{
	BYTE State[GAMESPY_STATE_SIZE];
	BYTE X;
	BYTE Y;
};

//
// The secret key of a game. There is only this one.
//
void GetGameSpyKey( ANSICHAR* Key, const TCHAR* GameName )
{
	*Key++ = 'E';
	*Key++ = 'B';
	*Key++ = 'o';
	*Key++ = 'd';
	*Key++ = 'S';
	*Key++ = 'L';
	*Key   = 0;
}

//
// Exchange two bytes.
//
static void SwapBytes( BYTE* A, BYTE* B )
{
	BYTE Temp = *A;
	*A = *B;
	*B = Temp;
}

//
// Shuffle the cipher's state according to a key.
//
static void PrepareCipher( BYTE* Key, INT KeyLen, FGameSpyCipher* Cipher )
{
	BYTE* State = Cipher->State;
	SWORD i;
	for( i=0; i<GAMESPY_STATE_SIZE; i++ )
		State[i] = i;
	Cipher->X = 0;
	Cipher->Y = 0;
	BYTE KeyIndex = 0;
	BYTE StateIndex = 0;
	for( i=0; i<GAMESPY_STATE_SIZE; i++ )
	{
		StateIndex = (Key[KeyIndex] + State[i] + StateIndex) % GAMESPY_STATE_SIZE;
		SwapBytes( &State[i], &State[StateIndex] );
		KeyIndex = (KeyIndex + 1) % KeyLen;
	}
}

//
// Encipher a buffer in place, advancing the cipher's state.
//
void CipherBuffer( BYTE* Buffer, INT Len, FGameSpyCipher* Cipher )
{
	BYTE X = Cipher->X;
	BYTE Y = Cipher->Y;
	BYTE* State = Cipher->State;
	for( SWORD i=0; i<Len; i++ )
	{
		X = (X + Buffer[i] + 1) % GAMESPY_STATE_SIZE;
		Y = (State[X] + Y) % GAMESPY_STATE_SIZE;
		SwapBytes( &State[X], &State[Y] );
		BYTE XorIndex = (State[X] + State[Y]) % GAMESPY_STATE_SIZE;
		Buffer[i] ^= State[XorIndex];
	}
	Cipher->X = X;
	Cipher->Y = Y;
}

//
// Encipher a buffer in place with a key.
//
void EncryptBuffer( BYTE* Buffer, INT Len, BYTE* Key )
{
	FGameSpyCipher Cipher;
	INT KeyLen = 0;
	BYTE* Ptr = Key;
	while( *Ptr++ )
		KeyLen++;
	PrepareCipher( Key, KeyLen, &Cipher );
	CipherBuffer( Buffer, Len, &Cipher );
}

//
// The base 64 digit for a value from 0 to 63.
//
static BYTE EncodeDigit( BYTE Value )
{
	switch( Value )
	{
		case 0: return 'A';
		case 1: return 'B';
		case 2: return 'C';
		case 3: return 'D';
		case 4: return 'E';
		case 5: return 'F';
		case 6: return 'G';
		case 7: return 'H';
		case 8: return 'I';
		case 9: return 'J';
		case 10: return 'K';
		case 11: return 'L';
		case 12: return 'M';
		case 13: return 'N';
		case 14: return 'O';
		case 15: return 'P';
		case 16: return 'Q';
		case 17: return 'R';
		case 18: return 'S';
		case 19: return 'T';
		case 20: return 'U';
		case 21: return 'V';
		case 22: return 'W';
		case 23: return 'X';
		case 24: return 'Y';
		case 25: return 'Z';
		case 26: return 'a';
		case 27: return 'b';
		case 28: return 'c';
		case 29: return 'd';
		case 30: return 'e';
		case 31: return 'f';
		case 32: return 'g';
		case 33: return 'h';
		case 34: return 'i';
		case 35: return 'j';
		case 36: return 'k';
		case 37: return 'l';
		case 38: return 'm';
		case 39: return 'n';
		case 40: return 'o';
		case 41: return 'p';
		case 42: return 'q';
		case 43: return 'r';
		case 44: return 's';
		case 45: return 't';
		case 46: return 'u';
		case 47: return 'v';
		case 48: return 'w';
		case 49: return 'x';
		case 50: return 'y';
		case 51: return 'z';
		case 52: return '0';
		case 53: return '1';
		case 54: return '2';
		case 55: return '3';
		case 56: return '4';
		case 57: return '5';
		case 58: return '6';
		case 59: return '7';
		case 60: return '8';
		case 61: return '9';
		case 62: return '+';
		case 63: return '/';
		default: return 0;
	}
}

//
// Split three bytes into four six bit values.
//
static void TripleToQuad( BYTE* Triple, BYTE* Quad )
{
	Quad[0] = Triple[0] >> 2;
	Quad[1] = ((Triple[0] & 3) << 4) + (Triple[1] >> 4);
	Quad[2] = ((Triple[1] & 15) << 2) + (Triple[2] >> 6);
	Quad[3] = Triple[2] & 63;
}

//
// The value of a base 64 digit.
//
static BYTE DecodeDigit( BYTE Digit )
{
	switch( Digit )
	{
		case 'A': return 0;
		case 'B': return 1;
		case 'C': return 2;
		case 'D': return 3;
		case 'E': return 4;
		case 'F': return 5;
		case 'G': return 6;
		case 'H': return 7;
		case 'I': return 8;
		case 'J': return 9;
		case 'K': return 10;
		case 'L': return 11;
		case 'M': return 12;
		case 'N': return 13;
		case 'O': return 14;
		case 'P': return 15;
		case 'Q': return 16;
		case 'R': return 17;
		case 'S': return 18;
		case 'T': return 19;
		case 'U': return 20;
		case 'V': return 21;
		case 'W': return 22;
		case 'X': return 23;
		case 'Y': return 24;
		case 'Z': return 25;
		case 'a': return 26;
		case 'b': return 27;
		case 'c': return 28;
		case 'd': return 29;
		case 'e': return 30;
		case 'f': return 31;
		case 'g': return 32;
		case 'h': return 33;
		case 'i': return 34;
		case 'j': return 35;
		case 'k': return 36;
		case 'l': return 37;
		case 'm': return 38;
		case 'n': return 39;
		case 'o': return 40;
		case 'p': return 41;
		case 'q': return 42;
		case 'r': return 43;
		case 's': return 44;
		case 't': return 45;
		case 'u': return 46;
		case 'v': return 47;
		case 'w': return 48;
		case 'x': return 49;
		case 'y': return 50;
		case 'z': return 51;
		case '0': return 52;
		case '1': return 53;
		case '2': return 54;
		case '3': return 55;
		case '4': return 56;
		case '5': return 57;
		case '6': return 58;
		case '7': return 59;
		case '8': return 60;
		case '9': return 61;
		case '+': return 62;
		case '/': return 63;
		default: return 0;
	}
}

//
// Join four six bit values into three bytes.
//
static void QuadToTriple( BYTE* Quad, BYTE* Triple )
{
	Triple[0] = (Quad[0] << 2) + (Quad[1] >> 4);
	Triple[1] = (Quad[1] << 4) + (Quad[2] >> 2);
	Triple[2] = (Quad[2] << 6) + Quad[3];
}

//
// Encode a buffer as a base 64 string.
//
void EncodeBuffer( BYTE* Buffer, INT Len, BYTE* Out )
{
	BYTE Triple[3];
	BYTE Quad[4];
	INT i, Pos=0;
	while( Pos<Len )
	{
		for( i=0; i<=2; i++,Pos++ )
		{
			if( Pos<Len )
				Triple[i] = *Buffer++;
			else
				Triple[i] = 0;
		}
		TripleToQuad( Triple, Quad );
		for( i=0; i<=3; i++ )
			*Out++ = EncodeDigit( Quad[i] );
	}
	*Out = 0;
}

//
// Decode a base 64 string.
//
void DecodeBuffer( BYTE* Buffer, BYTE* Out )
{
	BYTE Triple[3];
	BYTE Quad[4];
	INT i;
	while( *Buffer )
	{
		for( i=0; i<=3; i++ )
			Quad[i] = DecodeDigit( *Buffer++ );
		QuadToTriple( Quad, Triple );
		memcpy( Out, Triple, 3 );
		Out += 3;
	}
}

/*-----------------------------------------------------------------------------
	AInternetLink implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(AInternetLink);
// The sockets and the resolver's state, which script keeps as ints.
IMPLEMENT_SCRIPT_SLOT(InternetLink,Socket,sizeof(SOCKET),alignof(SOCKET))
IMPLEMENT_SCRIPT_SLOT(InternetLink,RemoteSocket,sizeof(SOCKET),alignof(SOCKET))
IMPLEMENT_SCRIPT_SLOT(InternetLink,PrivateResolveInfo,sizeof(void*),alignof(void*))

//
// Constructor.
//
AInternetLink::AInternetLink()
{
	guard(AInternetLink::AInternetLink);
	FString Error;
	InitSockets( Error );
	LinkMode     = MODE_Text;
	ReceiveMode  = RMODE_Event;
	DataPending  = 0;
	Port         = 0;
	Socket       = INVALID_SOCKET;
	RemoteSocket = INVALID_SOCKET;
	unguard;
}

//
// Destroy.
//
void AInternetLink::Destroy()
{
	guard(AInternetLink::Destroy);
	Super::Destroy();
	unguard;
}

//
// Tick: See whether a host name has been resolved.
//
UBOOL AInternetLink::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	guard(AInternetLink::Tick);
	UBOOL Result = Super::Tick( DeltaTime, TickType );
	if( GetResolveInfo() && GetResolveInfo()->Resolved() )
	{
		if( GetResolveInfo()->GetError() )
		{
			debugf( NAME_Log, TEXT("AInternetLink Resolve failed: %s"), GetResolveInfo()->GetError() );
			eventResolveFailed();
		}
		else
		{
			debugf( TEXT("Resolved %s (%s)"), GetResolveInfo()->GetHostName(), *IpString(GetResolveInfo()->GetAddr()) );
			FIpAddr Result;
			AddressToInt( GetResolveInfo()->GetAddr(), (DWORD&)Result.Addr );
			Result.Addr = htonl( Result.Addr );
			Result.Port = 0;
			eventResolved( Result );
		}
		delete GetResolveInfo();
		GetResolveInfo() = NULL;
	}
	return Result;
	unguard;
}

//
// Whether data is waiting on the socket.
//
void AInternetLink::execIsDataPending( FFrame& Stack, RESULT_DECL )
{
	guard(AInternetLink::execIsDataPending);
	P_FINISH;
	if( DataPending )
		*(UBOOL*)Result = 1;
	else
		*(UBOOL*)Result = 0;
	unguardexec;
}

//
// Split a URL into its parts.
//
void AInternetLink::execParseURL( FFrame& Stack, RESULT_DECL )
{
	guard(AInternetLink::execParseURL);
	P_GET_STR(URL);
	P_GET_STR_REF(Addr);
	P_GET_INT_REF(Port);
	P_GET_STR_REF(LevelName);
	P_GET_STR_REF(EntryName);
	P_FINISH;
	FURL U( NULL, *URL, TRAVEL_Absolute );
	*Addr      = U.Host;
	*Port      = U.Port;
	*LevelName = U.Map;
	*EntryName = U.Portal;
	*(UBOOL*)Result = 1;
	unguardexec;
}

//
// Resolve a host name or a dotted address.
//
void AInternetLink::execResolve( FFrame& Stack, RESULT_DECL )
{
	guard(AInternetLink::execResolve);
	P_GET_STR(Domain);
	P_FINISH;
	DWORD Addr = inet_addr( appToAnsi(*Domain) );
	if( Addr==INADDR_NONE )
	{
		if( appStricmp(*Domain,TEXT("255.255.255.255")) )
			GetResolveInfo() = new(TEXT("InternetLinkResolve"))FResolveInfo( *Domain );
		else
			eventResolveFailed();
	}
	else
	{
		FIpAddr Result;
		Result.Addr = htonl( Addr );
		Result.Port = 0;
		eventResolved( Result );
	}
	unguardexec;
}

//
// Convert an address to a string.
//
void AInternetLink::execIpAddrToString( FFrame& Stack, RESULT_DECL )
{
	guard(AInternetLink::execIpAddrToString);
	P_GET_STRUCT(FIpAddr,Arg);
	P_FINISH;
	*(FString*)Result = FString::Printf( TEXT("%i.%i.%i.%i:%i"), (BYTE)((DWORD)Arg.Addr>>24), (BYTE)((DWORD)Arg.Addr>>16), (BYTE)((DWORD)Arg.Addr>>8), (BYTE)Arg.Addr, Arg.Port );
	unguardexec;
}

//
// The last WinSock error.
//
void AInternetLink::execGetLastError( FFrame& Stack, RESULT_DECL )
{
	guard(AInternetLink::execGetLastError);
	P_FINISH;
	*(INT*)Result = WSAGetLastError();
	unguardexec;
}

//
// Answer a master server's challenge.
//
void AInternetLink::execValidate( FFrame& Stack, RESULT_DECL )
{
	guard(AAInternetLink::execValidate);
	P_GET_STR(ValidationString);
	P_GET_STR(GameName);
	P_FINISH;

	// Encipher the challenge, which must be six characters long: nothing checks
	// that it fits the buffer. The length taken here goes unused; the inline
	// expansions below show that the original spent something like it too.
	INT ValidationLen = ValidationString.Len();
	ANSICHAR Key[7], Buffer[6], Encoded[9];
	GetGameSpyKey( Key, *GameName );
	ANSICHAR* Dest = Buffer;
	const TCHAR* Src = *ValidationString;
	while( *Src )
		*Dest++ = *Src++;
	EncryptBuffer( (BYTE*)Buffer, 6, (BYTE*)Key );
	EncodeBuffer( (BYTE*)Buffer, 6, (BYTE*)Encoded );
	*(FString*)Result = appFromAnsi( Encoded );
	unguardexec;
}

//
// This machine's address.
//
void AInternetLink::execGetLocalIP( FFrame& Stack, RESULT_DECL )
{
	guard(execGetLocalIP::execValidate);
	P_GET_STRUCT_REF(FIpAddr,Arg);
	P_FINISH;
	in_addr LocalAddr;
	getlocalhostaddr( Stack, LocalAddr );
	AddressToInt( LocalAddr, (DWORD&)Arg->Addr );
	Arg->Addr = htonl( Arg->Addr );
	Arg->Port = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
