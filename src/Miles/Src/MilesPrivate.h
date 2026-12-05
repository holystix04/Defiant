/*=============================================================================
	MilesPrivate.h: Miles Sound System audio subsystem declarations.
	Copyright 1999 Epic Games, Inc. All Rights Reserved.

	The Collective built UMilesAudioSubsystem on Epic's generic audio
	subsystem (UT 432's AudioSubsystem.h), with RAD's Miles Sound System
	underneath. The layouts here come from Miles.dll: its constructors, its
	compiler-generated copy constructor and operator=, and the code that uses
	each member.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Dependencies.
-----------------------------------------------------------------------------*/

#include <ctype.h>
#include <math.h>

#include "Engine.h"
#include "UnRender.h"
#include "MilesApi.h"

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

// Constants.
#define MAX_EFFECTS_CHANNELS	16		// Voices and playing-sound slots.
#define MAX_3D_PROVIDERS		32		// 3D providers listed at start-up (0 is "none").

// Output mode flags (OutputMode, AudioInit's Flags).
#define AUDIO_16BIT		1
#define AUDIO_COSINE	2
#define AUDIO_STEREO	4
#define AUDIO_2DAUDIO	8

// Utility macros (from UT's audio subsystem).
#define safecall(f) \
{ \
	guard(f); \
	INT Error=f; \
	if( Error==0 ) \
		debugf( NAME_Warning, TEXT("%s failed: %i"), TEXT(#f), Error ); \
	unguard; \
}
#define silentcall(f) \
{ \
	guard(f); \
	f; \
	unguard; \
}

class UMilesAudioSubsystem;

/*-----------------------------------------------------------------------------
	Voice.
-----------------------------------------------------------------------------*/

//
// One output channel: the Miles handles a playing sound uses.
//
class Voice
{
public:
	MSSQUICK		Quick;			// The sound as a quick-API (2D) sound.
	MSS3DSAMPLE		Sample3D;		// The 3D sample handle allocated for this channel.
	MSSSTREAM		Stream;			// Music streamed from a file.
	INT				Pan;			// The pan it was last updated with.
	BYTE			Free;			// Not in use by a playing sound.
	BYTE			IsStream;		// Plays Stream rather than a sample.

	Voice()
	:	Quick		(NULL)
	,	Sample3D	(NULL)
	,	Stream		(NULL)
	,	Free		(1)
	,	IsStream	(0)
	{}
};

/*-----------------------------------------------------------------------------
	Sample.
-----------------------------------------------------------------------------*/

//
// A sound loaded for Miles; USound::Handle points at it and the subsystem's
// Handles list holds it.
//
class Sample
{
public:
	UMilesAudioSubsystem*	Owner;
	USound*			Sound;
	void*			PlayData;		// What Miles plays: PCM wave data, or an MP3 file name for streams.
	DWORD			PlaySize;
	void*			Data;			// Miles' copy of the sound's data (ADPCM-compressed with UseADPCM).
	DWORD			DataSize;
	BYTE			IsStream;		// PlayData names an MP3 file to stream.
	BYTE			IsDecoded;		// PlayData was decoded from MP3 data.
	INT				Rate;			// Samples per second.
	INT				RefCount;		// Channels playing it.
	DOUBLE			LastPlayed;		// When it last stopped (MilesTime).
	BYTE			IsMusic;		// "MUSIC" in its name.
	BYTE			IsDialog;		// "DIALOG" in its name.
	BYTE			Looping;
	INT				LoopStart;
	INT				LoopEnd;

	// Constructor and destructor (UnMiles.cpp): they add the sample to its
	// owner's Handles and remove it again.
	Sample( UMilesAudioSubsystem* InOwner );
	~Sample();
};

/*-----------------------------------------------------------------------------
	FPlayingSound.
-----------------------------------------------------------------------------*/

//
// What a playing-sound slot knows about its sound.
//
class FPlayingSound
{
public:
	Voice*		Channel;
	AActor*		Actor;
	INT			Id;
	UBOOL		Is3D;
	UBOOL		Obstructed;		// Level geometry between it and the listener.
	USound*		Sound;
	FVector		Location;
	FVector		Velocity;
	FLOAT		Volume;
	FLOAT		Radius;
	FLOAT		Pitch;
	FLOAT		Priority;
	FLOAT		Rate;			// The sample's rate.
	FLOAT		StartTime;		// When it started, in seconds.
	FLOAT		Unknown48;		// Set to StartTime too.
	FLOAT		Fade;			// Music fade level, 0 to 1.
	FLOAT		FadeRate;		// Change of Fade per second (negative: fading out).
	FLOAT		FadeTime;		// Seconds a full fade takes.
	FLOAT		LowPass;		// Filter cutoffs, from the actor.
	FLOAT		HighPass;

	FPlayingSound()
	:	Channel		(NULL)
	,	Actor		(NULL)
	,	Id			(0)
	,	Is3D		(0)
	,	Obstructed	(0)
	,	Sound		(NULL)
	,	Volume		(0)
	,	Radius		(0)
	,	Pitch		(0)
	,	Priority	(0)
	,	StartTime	(0)
	,	Unknown48	(0)
	,	Fade		(0)
	,	FadeRate	(0)
	,	LowPass		(0)
	{}
	FPlayingSound( AActor* InActor, INT InId, USound* InSound, FVector InLocation, FLOAT InVolume, FLOAT InRadius, FLOAT InPitch, FLOAT InPriority, FLOAT InStartTime, FLOAT InFade, FLOAT InFadeRate, FLOAT InLowPass, FLOAT InHighPass )
	:	Channel		(NULL)
	,	Actor		(InActor)
	,	Id			(InId)
	,	Is3D		(0)
	,	Obstructed	(0)
	,	Sound		(InSound)
	,	Location	(InLocation)
	,	Volume		(InVolume)
	,	Radius		(InRadius)
	,	Pitch		(InPitch)
	,	Priority	(InPriority)
	,	StartTime	(InStartTime)
	,	Unknown48	(InStartTime)
	,	Fade		(InFade)
	,	FadeRate	(InFadeRate)
	,	FadeTime	(3.f)
	,	LowPass		(InLowPass)
	,	HighPass	(InHighPass)
	{}
};

/*-----------------------------------------------------------------------------
	UMilesAudioSubsystem.
-----------------------------------------------------------------------------*/

// A 3D provider found at start-up.
struct FProviderInfo
{
	char*			Name;
	MSSPROVIDER		Provider;
};

//
// The Miles Sound System implementation of UAudioSubsystem.
//
class DLL_EXPORT UMilesAudioSubsystem : public UAudioSubsystem
{
	DECLARE_CLASS(UMilesAudioSubsystem,UAudioSubsystem,CLASS_Config,Miles)

	// Miles handles.
	MSSDRIVER		DigitalDriver GCC_BASE(UAudioSubsystem);
	MSSPROVIDER		Provider3D;			// The open 3D provider, if any.
	MSSPROVIDER		LowPassFilter;		// Filter providers, 0 when missing.
	MSSPROVIDER		HighPassFilter;
	Voice			Voices[MAX_EFFECTS_CHANNELS];

	// Configuration and state.
	INT			RoomType;			// The room type effects are applied for, or 0.
	INT				NumSamples;			// Samples loaded.
	FLOAT			RoomLevel;			// Effects level of the room type.
	UBOOL			LowSoundQuality;
	UBOOL			UseReverb;
	UBOOL			HasRoomTypes;		// Whether the 3D provider supports room types.
	UBOOL			UseADPCM;
	UBOOL			UseFilter;
	UBOOL			UseSurround;
	UBOOL			UseStereo;
	UBOOL			ReverseStereo;
	UBOOL			Initialized;
	UBOOL			Use3DHardware;
	FLOAT			AmbientFactor;
	FLOAT			DopplerSpeed;
	INT				Latency;
	INT				Channels;
	BYTE			OutputRate;
	BYTE			MasterVolume;
	BYTE			MusicVolume;
	BYTE			SFXVolume;
	BYTE			SpeechVolume;
	UBOOL			AudioStats;
	UBOOL			DetailStats;
	INT				OutputMode;			// AUDIO_ flags.
	BYTE			ConfigProvider;		// The provider AudioProvider names.
	FProviderInfo	Providers[MAX_3D_PROVIDERS];
	INT				NumProviders;
	INT				CurrentProvider;	// Index into Providers.
	UEnum*			ThreeDAudioProviders;
	INT				VolumeSum;			// Of the four volumes, as last set.

	// Variables.
	UViewport*		Viewport;
	FPlayingSound	PlayingSounds[MAX_EFFECTS_CHANNELS];
	FTime			LastTime;
	INT				FreeSlot;			// Counts down: ids of sounds played without a slot.
	UBOOL			Paused;				// Output paused while the game is.

	// Constructor.
	UMilesAudioSubsystem();
	void StaticConstructor();

	// UObject interface.
	void Destroy();
	void PostEditChange();
	void ShutdownAfterError();

	// UAudioSubsystem interface.
	UBOOL Init();
	void SetViewport( UViewport* Viewport );
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	void Update( FPointRegion Region, FCoords& Coords );
	void UnregisterSound( USound* Sound );
	UBOOL PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch, FLOAT StartTime );
	void NoteDestroy( AActor* Actor );
	void RegisterSound( USound* Sound );
	UBOOL GetLowQualitySetting() {return LowSoundQuality;}
	void RegisterMusic( UMusic* Music ) {};
	void UnregisterMusic( UMusic* Music ) {};
	UViewport* GetViewport();
	void RenderAudioGeometry( FSceneNode* Frame );
	void PostRender( FSceneNode* Frame );

	// Inlines.
	Sample* GetSound( USound* Sound )
	{
		if( Sound && Sound!=(USound*)-1 )
		{
			if( !Sound->Handle )
				RegisterSound( Sound );
			return (Sample*)Sound->Handle;
		}
		return NULL;
	}
	FVector ListenerLocation( USound* Sound )
	{
		// Heard from the player rather than from the camera.
		if
		(	GIsEditor
		||	(MaxSoundMem && !Viewport->Actor->ViewTarget)
		||	(GetSound(Sound) && GetSound(Sound)->IsMusic) )
			return Viewport->Actor->Location;
		return Cast<ACTVE_PlayerPawn>(Viewport->Actor)->Camera->Location;
	}
	FLOAT SoundPriority( UViewport* Viewport, FVector Location, FLOAT Volume, FLOAT Radius, USound* Sound )
	{
		return Volume * Max( 0.0001f, 1.f - (Location - ListenerLocation(Sound)).Size()/Radius );
	}
	// The real time, in seconds: when samples were played, for the cache.
	// (Windows' timeGetTime before; never the test runs' virtual clock.)
	DOUBLE MilesTime()
	{
		return appRealSeconds();
	}
	FVector UnrealToMiles( FVector V )
	{
		return FVector( V.X * 0.01905f, V.Y * 0.01905f, V.Z * 0.01905f );
	}
	FLOAT UnrealToMiles( FLOAT F )
	{
		return F * 0.01905f;
	}

	// Miles.
	void LastMilesError();
	void InitProviderConfig();
	void StopCDAudio();
	void StartCDAudio( INT Track );
	UBOOL SetCDAudioVolume( INT Volume );
	void SetVolumes();
	UBOOL SetMasterVolume( FLOAT Volume );
	UBOOL AudioPauseOutput();
	UBOOL AudioResumeOutput();
	void AudioStopOutput();
	void StopSound( INT Index );
	void SetupLowPass();
	UBOOL AudioInit( INT Rate, INT Flags, INT Unused );
	UBOOL AudioShutdown();
	UBOOL Init3DProvider( DWORD Provider );
	void Release3DProvider();
	void Change3DProvider( INT Index );
	UBOOL Init3DChannels();
	UBOOL Release3DChannels();
	void SetRoomType( INT RoomType );
	void SetSpeakerType( INT SpeakerType );
	void SetItVolume( Voice* Channel, FPlayingSound* Playing, FLOAT Volume, INT Pan, FVector Location, FVector Velocity, FLOAT Pitch );
	Voice* StartSample( INT Index, Sample* Sample, FLOAT Volume, INT Pan, FPlayingSound* Playing, FVector Location, FVector Velocity, FLOAT Pitch, FLOAT LowPass, FLOAT HighPass );
	void UpdateSample( Voice* Channel, FLOAT Volume, INT Pan, FPlayingSound* Playing, FVector Location, FVector Velocity, FLOAT Pitch );
	void ApplyRoomType( h3DPOBJECT* Object, INT RoomType, FLOAT Level );
	UBOOL SampleFinished( Voice* Channel, FPlayingSound* Playing );
	void StopSample( Voice* Channel, FPlayingSound* Playing );
	void PauseSample( Voice* Channel );
	void ResumeSample( Voice* Channel );
	void Mp3Name( char* Name, char* Result, const char* Unused );
	Sample* LoadSample( USound* Sound );
	UBOOL UnloadSample( Sample* Sample );
	void DecompressSample( Sample* Sample );
	void UnCacheSample( Sample* Sample );
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
