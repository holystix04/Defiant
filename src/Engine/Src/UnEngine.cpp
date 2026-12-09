/*=============================================================================
	UnEngine.cpp: The engine base class, the package's names and natives, and
	the dedicated server.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

/*-----------------------------------------------------------------------------
	Classes.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UEngine);
IMPLEMENT_CLASS(URenderBase);
IMPLEMENT_CLASS(URenderDevice);
IMPLEMENT_CLASS(URenderIterator);

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

UEngine::UEngine()
{
	guard(UEngine::UEngine);
	unguard;
}

//
// Register the configurable properties.
//
void UEngine::StaticConstructor()
{
	guard(UEngine::StaticConstructor);

	new(GetClass(),TEXT("CacheSizeMegs"),      RF_Public)UIntProperty (CPP_PROPERTY(CacheSizeMegs      ), TEXT("Settings"), CPF_Config );
	new(GetClass(),TEXT("UseSound"),           RF_Public)UBoolProperty(CPP_PROPERTY(UseSound           ), TEXT("Settings"), CPF_Config );
	new(GetClass(),TEXT("PerformanceAlarms"),  RF_Public)UBoolProperty(CPP_PROPERTY(PerformanceAlarms  ), TEXT("Settings"), CPF_Config );
	CurrentTickRate = 0.f;
	bFastForward    = 0;

	unguard;
}

// Register the names and the natives of the game's classes.
#define NAMES_ONLY
#define VERIFY_CLASS_LAYOUTS
#define AUTOGENERATE_NAME(name) ENGINE_API FName ENGINE_##name;
#define AUTOGENERATE_FUNCTION(cls,idx,name) IMPLEMENT_FUNCTION(cls,idx,name)
#include "EngineClasses.h"
#undef AUTOGENERATE_FUNCTION
#undef AUTOGENERATE_NAME
#undef VERIFY_CLASS_LAYOUTS
#undef NAMES_ONLY

//
// Start the audio.
//
void UEngine::InitAudio()
{
	guard(UEngine::InitAudio);
	if
	(	UseSound
	&&	GIsClient
	&&	!ParseParam(appCmdLine(),TEXT("NOSOUND")) )
	{
		UClass* AudioClass = StaticLoadClass( UAudioSubsystem::StaticClass(), NULL, TEXT("ini:Engine.Engine.AudioDevice"), NULL, LOAD_NoFail, NULL );
		Audio = ConstructObject<UAudioSubsystem>( AudioClass );
		if( !Audio->Init() )
		{
			debugf( NAME_Log, TEXT("Audio initialization failed") );
			delete Audio;
			Audio = NULL;
		}
	}
	unguard;
}

//
// Start the engine.
//
static TCHAR YesKey=0, NoKey=0;
void UEngine::Init()
{
	guard(UEngine::Init);

	// Register the names.
	#define NAMES_ONLY
	#define AUTOGENERATE_NAME(name) ENGINE_##name = FName(TEXT(#name),FNAME_Intrinsic);
	#define AUTOGENERATE_FUNCTION(cls,idx,name)
	#include "EngineClasses.h"
	#undef AUTOGENERATE_FUNCTION
	#undef AUTOGENERATE_NAME
	#undef NAMES_ONLY

	// Subsystems.
	FURL::StaticInit();
	GEngineMem.Init( 65536 );
	INT Megs = Clamp(GIsClient ? CacheSizeMegs : 1,1,1024);
	GCache.Init( 1024 * 1024 * Megs, Megs>1 ? 4096 : 2048 );

	// The keys for yes and no in this language.
	YesKey = appToUpper( *Localize( "General", "Yes", TEXT("Core") ) );
	NoKey  = appToUpper( *Localize( "General", "No",  TEXT("Core") ) );

	Cylinder = new UPrimitive;
	AddToRoot();
	PerformanceAlarms = 0;

	debugf( NAME_Init, TEXT("Unreal engine initialized") );
	unguard;
}

//
// Stop the engine.
//
void UEngine::Destroy()
{
	guard(UEngine::Destroy);

	RemoveFromRoot();

	// Subsystems.
	Audio  = NULL;
	Render = NULL;
	Client = NULL;
	FURL::StaticExit();
	GEngineMem.Exit();
	GCache.Exit( 1 );

	Super::Destroy();
	unguard;
}

//
// Flush the caches.
//
void UEngine::Flush()
{
	guard(UEngine::Flush);

	GCache.Flush();
	if( Client )
		Client->Flush();

	unguard;
}

FLOAT UEngine::GetMaxTickRate()
{
	guard(UEngine::GetMaxTickRate);
	return 0;
	unguard;
}

void UEngine::SetProgress( const TCHAR* Str1, const TCHAR* Str2, FLOAT Seconds )
{
	guard(UEngine::SetProgress);
	unguard;
}

void UEngine::Serialize( FArchive& Ar )
{
	guard(UGameEngine::Serialize);

	Super::Serialize( Ar );
	Ar << Cylinder << Client << Render << Audio;

	unguardobj;
}

/*-----------------------------------------------------------------------------
	Input.
-----------------------------------------------------------------------------*/

//
// The last in the chain of command handlers.
//
UBOOL UEngine::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UEngine::Exec);

	// Offer it to the other subsystems.
	if( GSys    && GSys->Exec		(Cmd,Ar) ) return 1;
	if( UObject::StaticExec			(Cmd,Ar) ) return 1;
	if( GCache.Exec					(Cmd,Ar) ) return 1;
	if( GExec   && GExec->Exec      (Cmd,Ar) ) return 1;
	if( Client  && Client->Exec		(Cmd,Ar) ) return 1;
	if
	(	Client->Viewports.Num()
	&&	Client->Viewports(0)->Actor
	&&	Client->Viewports(0)->Actor->GetLevel()->Unknown2E4
	&&	Render
	&&	Render->Exec(Cmd,Ar) ) return 1;
	if( Audio   && Audio->Exec		(Cmd,Ar) ) return 1;

	// The engine's own.
	if( ParseCommand(&Cmd,TEXT("FLUSH")) )
	{
		Flush();
		Ar.Log( TEXT("Flushed engine caches") );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("CRACKURL")) )
	{
		FURL URL(NULL,Cmd,TRAVEL_Absolute);
		if( URL.Valid )
		{
			Ar.Logf( TEXT("     Protocol: %s"), *URL.Protocol );
			Ar.Logf( TEXT("         Host: %s"), *URL.Host );
			Ar.Logf( TEXT("         Port: %i"), URL.Port );
			Ar.Logf( TEXT("          Map: %s"), *URL.Map );
			Ar.Logf( TEXT("   NumOptions: %i"), URL.Op.Num() );
			for( INT i=0; i<URL.Op.Num(); i++ )
				Ar.Logf( TEXT("     Option %i: %s"), i, *URL.Op(i) );
			Ar.Logf( TEXT("       Portal: %s"), *URL.Portal );
			Ar.Logf( TEXT("       String: '%s'"), **URL.String() );
		}
		else Ar.Logf( TEXT("BAD URL") );
		return 1;
	}
	else return 0;
	unguard;
}

//
// A key was typed.
//
UBOOL UEngine::Key( UViewport* Viewport, EInputKey Key )
{
	guard(UEngine::Key);
	return Viewport->Console && Viewport->Console->eventKeyType( Key );
	unguard;
}

//
// A key or axis changed.
//
UBOOL UEngine::InputEvent( UViewport* Viewport, EInputKey iKey, EInputAction State, FLOAT Delta )
{
	guard(UEngine::InputEvent);

	// The settings overlay, while open, takes everything before the
	// console. The input system must still see a key go up.
	if( GSettingsOverlay.InputEvent( Viewport, iKey, State, Delta ) )
	{
		if( State == IST_Release )
			Viewport->Input->PreProcess( iKey, State, Delta );
		return 1;
	}

	// A key bound to it (F7 and the gamepad's Back, as the launcher binds
	// them) opens it in the menus too, where the console would take the key.
	if
	(	State == IST_Press
	&&	!GHarness.Active
	&&	Viewport->Input
	&&	(DWORD)iKey<IK_MAX
	&&	appStricmp( *Viewport->Input->Bindings[iKey], TEXT("Settings") )==0 )
	{
		GSettingsOverlay.Open( Viewport );
		return 1;
	}

	// In the old menus, take the keys for yes and no as Y and N.
	if
	(	Viewport->Console
	&&	Viewport->Actor
	&&	Viewport->Actor->myHUD
	&&	Viewport->Actor->myHUD->MainMenu )
	{
		UClass* C;
		for( C=Viewport->Actor->myHUD->MainMenu->GetClass(); C; C=C->GetSuperClass() )
			if( appStricmp(C->GetName(),TEXT("UnrealQuitMenu"))==0 || appStricmp(C->GetName(),TEXT("UnrealYesNoMenu"))==0 )
				break;
		if( C && appToUpper(iKey)==YesKey )
			iKey=IK_Y;
		else if( C && appToUpper(iKey)==NoKey )
			iKey=IK_N;
	}

	if( Viewport->Console && Viewport->Console->eventKeyEvent( iKey, State, Delta ) )
	{
		// The console took it. The input system must still see a key go up.
		if( State == IST_Release )
			Viewport->Input->PreProcess( iKey, State, Delta );
		return 1;
	}
	else if
	(	Viewport->Input->PreProcess( iKey, State, Delta )
	&&	Viewport->Input->Process( Viewport->Console ? (FOutputDevice&)*Viewport->Console : *GLog, iKey, State, Delta ) )
	{
		// A binding took it.
		return 1;
	}
	else
	{
		return 0;
	}
	unguard;
}

INT UEngine::ChallengeResponse( INT Challenge )
{
	guard(UEngine::ChallengeResponse);
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	UServerCommandlet.
-----------------------------------------------------------------------------*/

inline void UServerCommandlet::StaticConstructor()
{
	guard(UServerCommandlet::StaticConstructor);

	LogToStdout = 1;
	IsClient    = 0;
	IsEditor    = 0;
	IsServer    = 1;
	LazyLoad    = 1;

	unguard;
}

//
// Run a server without a window.
//
inline INT UServerCommandlet::Main( const TCHAR* Parms )
{
	guard(UServerCommandlet::Main);

	// Create the engine.
	UClass* EngineClass = UObject::StaticLoadClass( UEngine::StaticClass(), NULL, TEXT("ini:Engine.Engine.GameEngine"), NULL, LOAD_NoFail | LOAD_DisallowFiles, NULL );
	UEngine* Engine = ConstructObject<UEngine>( EngineClass );
	Engine->Init();

	// Main loop.
	GIsRunning = 1;
	FTime OldTime = appSeconds();
	FTime SecondStartTime = OldTime;
	INT TickCount = 0;
	while( GIsRunning && !GIsRequestingExit )
	{
		// Tick, and count the ticks in a second.
		guard(UpdateWorld);
		FTime NewTime = appSeconds();
		Engine->Tick( NewTime - OldTime );
		OldTime = NewTime;
		TickCount++;
		if( OldTime > SecondStartTime + 1 )
		{
			Engine->CurrentTickRate = (FLOAT)TickCount / (OldTime - SecondStartTime);
			SecondStartTime = OldTime;
			TickCount = 0;
		}
		unguard;

		// Sleep if that was fast enough.
		guard(EnforceTickRate);
		FLOAT MaxTickRate = Engine->GetMaxTickRate();
		if( MaxTickRate>0.0 )
		{
			FLOAT Delta = (1.0/MaxTickRate) - (appSeconds()-OldTime);
			appSleep( Max(0.f,Delta) );
		}
		unguard;
	}
	GIsRunning = 0;
	return 0;
	unguard;
}

IMPLEMENT_CLASS(UServerCommandlet);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
