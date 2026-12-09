/*=============================================================================
	UnCamMgr.cpp: The viewport manager.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

/*-----------------------------------------------------------------------------
	Set-up.
-----------------------------------------------------------------------------*/

UClient::UClient()
{
	guard(UClient::UClient);
	UBitmap::__Client = this;
	unguard;
}

// Keeps the display settings within their limits.
void UClient::PostEditChange()
{
	guard(UClient::PostEditChange);
	Super::PostEditChange();
	Brightness = Clamp(Brightness,0.f,1.f);
	MipFactor  = Clamp(MipFactor,-3.f,3.f);
	MaxFrameRate = MaxFrameRate>0.f ? Max(MaxFrameRate,10.f) : 0.f;
	Metrics    = Min<BYTE>( Metrics, METRICS_MAX-1 );
	unguard;
}

void UClient::StaticConstructor()
{
	guard(UClient::StaticConstructor);

	UEnum* Details = new(GetClass(),TEXT("Details"))UEnum( NULL );
	new(Details->Names)FName( TEXT("High") );
	new(Details->Names)FName( TEXT("Medium") );
	new(Details->Names)FName( TEXT("Low") );
	new(Details->Names)FName( TEXT("Ultra Low") );

	new(GetClass(),TEXT("WindowedViewportX"),   RF_Public)UIntProperty  (CPP_PROPERTY(WindowedViewportX),   TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("WindowedViewportY"),   RF_Public)UIntProperty  (CPP_PROPERTY(WindowedViewportY),   TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("WindowedColorBits"),   RF_Public)UIntProperty  (CPP_PROPERTY(WindowedColorBits),   TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("FullscreenViewportX"), RF_Public)UIntProperty  (CPP_PROPERTY(FullscreenViewportX), TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("FullscreenViewportY"), RF_Public)UIntProperty  (CPP_PROPERTY(FullscreenViewportY), TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("FullscreenColorBits"), RF_Public)UIntProperty  (CPP_PROPERTY(FullscreenColorBits), TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("MipFactor"),           RF_Public)UFloatProperty(CPP_PROPERTY(MipFactor),           TEXT("Client"),  CPF_Config );
	new(GetClass(),TEXT("Brightness"),          RF_Public)UFloatProperty(CPP_PROPERTY(Brightness),          TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("CaptureMouse"),        RF_Public)UBoolProperty (CPP_PROPERTY(CaptureMouse),        TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("CurvedSurfaces"),      RF_Public)UBoolProperty (CPP_PROPERTY(CurvedSurfaces),      TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("TextureDetail"),       RF_Public)UByteProperty (CPP_PROPERTY(TextureLODSet[1]),    TEXT("Display"), CPF_Config, Details );
	new(GetClass(),TEXT("SkinDetail"),          RF_Public)UByteProperty (CPP_PROPERTY(TextureLODSet[2]),    TEXT("Display"), CPF_Config, Details );
	new(GetClass(),TEXT("ScreenFlashes"),       RF_Public)UBoolProperty (CPP_PROPERTY(ScreenFlashes),       TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("NoLighting"),          RF_Public)UBoolProperty (CPP_PROPERTY(NoLighting),          TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("MinDesiredFrameRate"), RF_Public)UFloatProperty(CPP_PROPERTY(MinDesiredFrameRate), TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("Decals"),              RF_Public)UBoolProperty (CPP_PROPERTY(Decals),              TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("ProjectedShadows"),    RF_Public)UBoolProperty (CPP_PROPERTY(ProjectedShadows),    TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("GameDetail"),          RF_Public)UBoolProperty (CPP_PROPERTY(GameDetail),          TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("ForceTextureReduce"),  RF_Public)UBoolProperty (CPP_PROPERTY(ForceTextureReduce),  TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("DistanceFogging"),     RF_Public)UBoolProperty (CPP_PROPERTY(DistanceFogging),     TEXT("Display"), CPF_Config );
	new(GetClass(),TEXT("HorPlusFOV"),          RF_Public)UBoolProperty (CPP_PROPERTY(HorPlusFOV),          TEXT("Display"), CPF_Config );
	HorPlusFOV = 1;
	new(GetClass(),TEXT("MenusAt4By3"),         RF_Public)UBoolProperty (CPP_PROPERTY(MenusAt4By3),         TEXT("Display"), CPF_Config );
	MenusAt4By3 = 1;
	new(GetClass(),TEXT("MaxFrameRate"),        RF_Public)UFloatProperty(CPP_PROPERTY(MaxFrameRate),        TEXT("Display"), CPF_Config );
	MaxFrameRate = 0.f;
	new(GetClass(),TEXT("OptionsScale"),        RF_Public)UIntProperty  (CPP_PROPERTY(OptionsScale),        TEXT("Display"), CPF_Config );
	OptionsScale = 0;
	UEnum* MetricsLevels = new(GetClass(),TEXT("MetricsLevels"))UEnum( NULL );
	new(MetricsLevels->Names)FName( TEXT("Off") );
	new(MetricsLevels->Names)FName( TEXT("Normal") );
	new(MetricsLevels->Names)FName( TEXT("High") );
	new(GetClass(),TEXT("Metrics"),             RF_Public)UByteProperty (CPP_PROPERTY(Metrics),             TEXT("Display"), CPF_Config, MetricsLevels );
	Metrics = METRICS_Off;

	unguard;
}

void UClient::Destroy()
{
	guard(UClient::Destroy);
	UBitmap::__Client = NULL;
	Super::Destroy();
	unguard;
}

/*-----------------------------------------------------------------------------
	Commands.
-----------------------------------------------------------------------------*/

UBOOL UClient::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UClient::Exec);
	if( ParseCommand(&Cmd,TEXT("BRIGHTNESS")) )
	{
		// Step it up, and round to none from full.
		if( (Brightness+=0.1) >= 0.999 )
			Brightness = 0;
		Engine->Flush();
		SaveConfig();
		if( Viewports.Num() && Viewports(0)->Actor )
			Viewports(0)->Actor->eventClientMessage( *FString::Printf(TEXT("Brightness level %i/10"), (INT)(Brightness*10.f+1.f)), NAME_None, 0 );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("METRICS")) )
	{
		// METRICS alone steps through the levels; METRICS ON is Normal.
		static const TCHAR* Names[METRICS_MAX] = { TEXT("Off"), TEXT("Normal"), TEXT("High") };
		INT Level = INDEX_NONE;
		if( *Cmd==0 )
			Level = (Min<INT>(Metrics,METRICS_MAX-1)+1) % METRICS_MAX;
		else if( ParseCommand(&Cmd,TEXT("ON")) )
			Level = METRICS_Normal;
		for( INT i=0; i<METRICS_MAX && Level==INDEX_NONE; i++ )
			if( ParseCommand(&Cmd,Names[i]) )
				Level = i;
		if( Level==INDEX_NONE )
		{
			Ar.Logf( TEXT("Metrics: %s. METRICS [Off|Normal|High] sets them, METRICS alone steps through them"), Names[Min<INT>(Metrics,METRICS_MAX-1)] );
			return 1;
		}
		Metrics = Level;
		SaveConfig();
		Ar.Logf( TEXT("Metrics: %s"), Names[Level] );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SETTINGS")) )
	{
		// The settings overlay opens or closes; SETTINGS PAGE opens it on
		// a page. The harness never opens it.
		if( GSettingsOverlay.IsOpen() )
			GSettingsOverlay.Close();
		else if( Viewports.Num() && !GHarness.Active )
			GSettingsOverlay.Open( Viewports(0), Cmd );
		return 1;
	}
	else return 0;
	unguard;
}

void UClient::Init( UEngine* InEngine )
{
	guard(UClient::Init);
	Engine = InEngine;
	unguard;
}

void UClient::Flush()
{
	guard(UClient::Flush);
	for( INT i=0; i<Viewports.Num(); i++ )
		if( Viewports(i)->RenDev )
			Viewports(i)->RenDev->Flush();
	unguard;
}

// Only object references: a client is never loaded or saved.
void UClient::Serialize( FArchive& Ar )
{
	guard(UClient::Serialize);
	Super::Serialize( Ar );
	Ar << Viewports;
	unguard;
}

IMPLEMENT_CLASS(UClient);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
