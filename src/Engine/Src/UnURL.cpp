/*=============================================================================
	UnURL.cpp: The locations Unreal can travel to, as text and in parts.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	Defaults, from the [URL] section of the configuration.
-----------------------------------------------------------------------------*/

FString FURL::DefaultProtocol;
FString FURL::DefaultProtocolDescription;
FString FURL::DefaultName;
FString FURL::DefaultMap;
FString FURL::DefaultLocalMap;
FString FURL::DefaultHost;
FString FURL::DefaultPortal;
FString FURL::DefaultMapExt;
FString FURL::DefaultSaveExt;
INT FURL::DefaultPort=0;

void FURL::StaticInit()
{
	guard(FURL::StaticInit);
	DefaultProtocol            = GConfig->GetStr( TEXT("URL"), TEXT("Protocol") );
	DefaultProtocolDescription = GConfig->GetStr( TEXT("URL"), TEXT("ProtocolDescription") );
	DefaultName                = GConfig->GetStr( TEXT("URL"), TEXT("Name") );
	DefaultMap                 = GConfig->GetStr( TEXT("URL"), TEXT("Map") );
	DefaultLocalMap            = GConfig->GetStr( TEXT("URL"), TEXT("LocalMap") );
	DefaultHost                = GConfig->GetStr( TEXT("URL"), TEXT("Host") );
	DefaultPortal              = GConfig->GetStr( TEXT("URL"), TEXT("Portal") );
	DefaultMapExt              = GConfig->GetStr( TEXT("URL"), TEXT("MapExt") );
	DefaultSaveExt             = GConfig->GetStr( TEXT("URL"), TEXT("SaveExt") );
	DefaultPort                = appAtoi( GConfig->GetStr( TEXT("URL"), TEXT("Port") ) );
	unguard;
}

void FURL::StaticExit()
{
	guard(FURL::StaticExit);
	DefaultProtocol            = TEXT("");
	DefaultProtocolDescription = TEXT("");
	DefaultName                = TEXT("");
	DefaultMap                 = TEXT("");
	DefaultLocalMap            = TEXT("");
	DefaultHost                = TEXT("");
	DefaultPortal              = TEXT("");
	DefaultMapExt              = TEXT("");
	DefaultSaveExt             = TEXT("");
	unguard;
}

ENGINE_API FArchive& operator<<( FArchive& Ar, FURL& U )
{
	guard(FURL<<);
	Ar << U.Protocol << U.Host << U.Map << U.Portal << U.Op << U.Port << U.Valid;
	return Ar;
	unguard;
}

/*-----------------------------------------------------------------------------
	Parsing.
-----------------------------------------------------------------------------*/

// The default URL, for a map file if one is named.
FURL::FURL( const TCHAR* LocalFilename )
:	Protocol	( DefaultProtocol )
,	Host		( DefaultHost )
,	Port		( DefaultPort )
,	Map			( LocalFilename ? FString(LocalFilename) : DefaultMap )
,	Op			()
,	Portal		( DefaultPortal )
,	Valid		( 1 )
{}

// Whether a piece of a URL is free of blanks.
static UBOOL ValidNetChar( const TCHAR* c )
{
	if( appStrchr(c,' ') )
		return 0;
	else
		return 1;
}

// Finds whichever of two characters comes first.
TCHAR* appStrchr( TCHAR* Src, TCHAR A, TCHAR B )
{
	TCHAR* AA = appStrchr( Src, A );
	TCHAR* BB = appStrchr( Src, B );
	return (AA && (!BB || AA<BB)) ? AA : BB;
}

// Parses a URL; what it leaves out comes from Base, depending on Type.
FURL::FURL( FURL* Base, const TCHAR* TextURL, ETravelType Type )
:	Protocol	( DefaultProtocol )
,	Host		( DefaultHost )
,	Port		( DefaultPort )
,	Map			( DefaultMap )
,	Op			()
,	Portal		( DefaultPortal )
,	Valid		( 1 )
{
	guard(FURL::FURL);
	check(TextURL);

	// The text is cut up where it is parsed.
	TCHAR Temp[1024], *URL=Temp;
	appStrncpy( Temp, TextURL, ARRAY_COUNT(Temp) );

	// Start from the base.
	if( Type==TRAVEL_Relative )
	{
		check(Base);
		Protocol = Base->Protocol;
		Host     = Base->Host;
		Map      = Base->Map;
		Portal   = Base->Portal;
		Port     = Base->Port;
	}
	if( Type==TRAVEL_Relative || Type==TRAVEL_Partial )
	{
		check(Base);
		for( INT i=0; i<Base->Op.Num(); i++ )
		{
			if
			(	appStricmp(*Base->Op(i),TEXT("PUSH"))!=0
			&&	appStricmp(*Base->Op(i),TEXT("POP" ))!=0
			&&	appStricmp(*Base->Op(i),TEXT("PEER"))!=0
			&&	appStricmp(*Base->Op(i),TEXT("LOAD"))!=0 )
				new(Op)FString(Base->Op(i));
		}
	}

	// Leading blanks.
	while( *URL == ' ' )
		URL++;

	// Options and portal.
	TCHAR* s = appStrchr(URL,'?','#');
	if( s )
	{
		TCHAR OptionChar=*s, NextOptionChar=0;
		*s++ = 0;
		do
		{
			TCHAR* t = appStrchr(s,'?','#');
			if( t )
			{
				NextOptionChar = *t;
				*t++ = 0;
			}
			if( !ValidNetChar( s ) )
			{
				*this = FURL();
				Valid = 0;
				return;
			}
			if( OptionChar=='?' )
				AddOption( s );
			else
				Portal = s;
			s = t;
			OptionChar = NextOptionChar;
		} while( s );
	}

	UBOOL FarHost=0;
	UBOOL FarMap=0;
	if( appStrlen(URL)>2 && URL[1]==':' )
	{
		// A file name with a drive letter.
		Protocol = DefaultProtocol;
		Host = DefaultHost;
		Map = URL;
		Portal = DefaultPortal;
		URL = NULL;
		FarHost = 1;
		FarMap = 1;
		Host = TEXT("");
	}
	else
	{
		// Protocol.
		if
		(	(appStrchr(URL,':')!=NULL)
		&&	(appStrchr(URL,':')>URL+1)
		&&	(appStrchr(URL,'.')==NULL || appStrchr(URL,':')<appStrchr(URL,'.')) )
		{
			TCHAR* s = URL;
			URL      = appStrchr(URL,':');
			*URL++   = 0;
			Protocol = s;
		}

		// Slashes: none or two.
		if( *URL=='/' )
		{
			URL++;
			if( *URL++ != '/' )
			{
				*this = FURL();
				Valid = 0;
				return;
			}
			FarHost = 1;
			Host = TEXT("");
		}

		// Host and port, told from a map by the dot.
		const TCHAR* Dot = appStrchr(URL,'.');
		if
		(	(Dot)
		&&	(Dot-URL>0)
		&&	(appStrnicmp( Dot+1,*DefaultMapExt,  DefaultMapExt .Len() )!=0 || appIsAlnum(Dot[DefaultMapExt .Len()+1]) )
		&&	(appStrnicmp( Dot+1,*DefaultSaveExt, DefaultSaveExt.Len() )!=0 || appIsAlnum(Dot[DefaultSaveExt.Len()+1]) ) )
		{
			TCHAR* s = URL;
			URL     = appStrchr(URL,'/');
			if( URL )
				*URL++ = 0;
			TCHAR* t = appStrchr(s,':');
			if( t )
			{
				*t++ = 0;
				Port = appAtoi( t );
			}
			Host = s;
			if( appStricmp(*Protocol,*DefaultProtocol)==0 )
				Map = DefaultMap;
			else
				Map = TEXT("");
			FarHost = 1;
		}
	}

	// An absolute URL keeps the player's own options.
	if( Type==TRAVEL_Absolute && Base && IsInternal() )
	{
		for( INT i=0; i<Base->Op.Num(); i++ )
		{
			if
			(	appStrnicmp(*Base->Op(i),TEXT("Name="),5)==0
			||	appStrnicmp(*Base->Op(i),TEXT("Team="),5)==0
			||	appStrnicmp(*Base->Op(i),TEXT("Class="),6)==0
			||	appStrnicmp(*Base->Op(i),TEXT("Skin="),5)==0
			||	appStrnicmp(*Base->Op(i),TEXT("Face="),5)==0
			||	appStrnicmp(*Base->Op(i),TEXT("Voice="),6)==0
			||	appStrnicmp(*Base->Op(i),TEXT("OverrideClass="),14)==0 )
			{
				TCHAR OptName[32];
				TCHAR* Pos = appStrchr( *Base->Op(i), '=' );
				if( Pos )
					appStrncpy( OptName, *Base->Op(i), Pos - *Base->Op(i) + 1 );
				else
					appStrcpy( OptName, *Base->Op(i) );
				if( !appStrcmp( GetOption( OptName, TEXT("") ), TEXT("") ) )
				{
					debugf( TEXT("URL: Adding default option %s"), *Base->Op(i) );
					new(Op)FString( Base->Op(i) );
				}
			}
		}
	}

	// Map and portal.
	if( URL && *URL )
	{
		if( IsInternal() )
		{
			FarMap = 1;
			TCHAR* t = appStrchr(URL,'/');
			if( t )
			{
				*t++ = 0;
				TCHAR* u = appStrchr(t,'/');
				if( u )
				{
					*u++ = 0;
					if( *u != 0 )
					{
						*this = FURL();
						Valid = 0;
						return;
					}
				}
				Portal = t;
			}
		}
		Map = URL;
	}

	// The result must name something, without blanks.
	if
	(	!ValidNetChar(*Protocol)
	||	!ValidNetChar(*Host)
	||	!ValidNetChar(*Portal)
	||	(!FarHost && !FarMap && !Op.Num()) )
	{
		*this = FURL();
		Valid = 0;
		return;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Text.
-----------------------------------------------------------------------------*/

FString FURL::String( UBOOL FullyQualified ) const
{
	guard(FURL::String);
	FString Result;

	// Protocol.
	if( Protocol!=DefaultProtocol || FullyQualified )
	{
		Result += Protocol;
		Result += TEXT(":");
		if( Host!=DefaultHost )
			Result += TEXT("//");
	}

	// Host and port.
	if( Host!=DefaultHost || Port!=DefaultPort )
	{
		Result += Host;
		if( Port!=DefaultPort )
		{
			Result += TEXT(":");
			Result += FString::Printf( TEXT("%i"), Port );
		}
		Result += TEXT("/");
	}

	// Map.
	if( Map )
		Result += Map;

	// Options.
	for( INT i=0; i<Op.Num(); i++ )
	{
		Result += TEXT("?");
		Result += Op(i);
	}

	// Portal.
	if( Portal )
	{
		Result += TEXT("#");
		Result += Portal;
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Questions.
-----------------------------------------------------------------------------*/

// Whether the protocol is the game's own.
UBOOL FURL::IsInternal() const
{
	guard(FURL::IsInternal);
	return Protocol==DefaultProtocol;
	unguard;
}

// Whether the URL is the game's own and names no other machine.
UBOOL FURL::IsLocalInternal() const
{
	guard(FURL::IsLocalInternal);
	return IsInternal() && Host.Len()==0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Options.
-----------------------------------------------------------------------------*/

// Adds an option, in place of one with the same name.
void FURL::AddOption( const TCHAR* Str )
{
	guard(FURL::AddOption);
	INT Match = appStrchr(Str,'=') ? appStrchr(Str,'=')+1-Str : appStrlen(Str)+1;
	INT i;
	for( i=0; i<Op.Num(); i++ )
		if( appStrnicmp( *Op(i), Str, Match )==0 )
			break;
	if( i==Op.Num() )
		new(Op)FString(Str);
	else
		Op(i) = Str;
	unguard;
}

// Adds the options a configuration section holds.
void FURL::LoadURLConfig( const TCHAR* Section, const TCHAR* Filename )
{
	guard(FURL::LoadURLConfig);
	TCHAR Text[32767], *Ptr=Text;
	GConfig->GetSection( Section, Text, ARRAY_COUNT(Text), Filename );
	while( *Ptr )
	{
		AddOption( Ptr );
		Ptr += appStrlen(Ptr)+1;
	}
	unguard;
}

// Writes one option to a configuration section.
void FURL::SaveURLConfig( const TCHAR* Section, const TCHAR* Item, const TCHAR* Filename ) const
{
	guard(FURL::SaveURLConfig);
	for( INT i=0; i<Op.Num(); i++ )
	{
		TCHAR Temp[1024];
		appStrcpy( Temp, *Op(i) );
		TCHAR* Value = appStrchr(Temp,'=');
		if( Value )
		{
			*Value++ = 0;
			if( appStricmp(Temp,Item)==0 )
				GConfig->SetString( Section, Temp, Value, Filename );
		}
	}
	unguard;
}

UBOOL FURL::HasOption( const TCHAR* Test ) const
{
	guard(FURL::HasOption);
	for( INT i=0; i<Op.Num(); i++ )
		if( appStricmp( *Op(i), Test )==0 )
			return 1;
	return 0;
	unguard;
}

// What follows Match in the option that starts with it.
const TCHAR* FURL::GetOption( const TCHAR* Match, const TCHAR* Default ) const
{
	guard(FURL::GetOption);
	for( INT i=0; i<Op.Num(); i++ )
		if( appStrnicmp( *Op(i), Match, appStrlen(Match) )==0 )
			return *Op(i) + appStrlen(Match);
	return Default;
	unguard;
}

/*-----------------------------------------------------------------------------
	Comparison.
-----------------------------------------------------------------------------*/

UBOOL FURL::operator==( const FURL& Other ) const
{
	guard(FURL::operator==);
	if
	(	Protocol	!= Other.Protocol
	||	Host		!= Other.Host
	||	Map			!= Other.Map
	||	Port		!= Other.Port
	||	Op.Num()	!= Other.Op.Num() )
		return 0;
	for( INT i=0; i<Op.Num(); i++ )
		if( Op(i)!=Other.Op(i) )
			return 0;
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
