/*=============================================================================
	Movie.cpp: the intro movie player (PLAN.md M33), in place of Video for
	Windows' MCIWnd.

	It plays an AVI file of Cinepak video (Cinepak.h) and PCM audio: the
	picture through an SDL renderer, Vulkan's if it can, scaled to the
	window and letterboxed; the sound through miniaudio. A key, a mouse
	button or closing the window ends it early.
=============================================================================*/

#include <atomic>
#include <SDL3/SDL.h>
#include "AudioLib.h"
#include "Cinepak.h"
#include "Core.h"
#include "Monitors.h"
#include "Platform.h"

/*-----------------------------------------------------------------------------
	Reading the AVI file.
-----------------------------------------------------------------------------*/

//
// What the player needs from an AVI file: the video's size, rate and
// frames, and the audio as one run of samples.
//
struct FMovieFile
{
	INT VideoStream, AudioStream;	// The streams' numbers, or -1.
	DWORD Codec;					// The video's FOURCC.
	INT Width, Height;
	DOUBLE FramesPerSecond;
	TArray<INT> FrameOffsets, FrameSizes;	// Each frame's data in the file; a frame of size 0 repeats the last.
	INT Channels, SampleRate, SampleBits, AudioFormat;
	TArray<BYTE> Audio;

	FMovieFile()
	:	VideoStream( -1 ), AudioStream( -1 ), Codec( 0 ), Width( 0 ), Height( 0 ), FramesPerSecond( 0 )
	,	Channels( 0 ), SampleRate( 0 ), SampleBits( 0 ), AudioFormat( 0 )
	{}
};

static DWORD Read32( const BYTE* P ) { return P[0] | (P[1]<<8) | (P[2]<<16) | ((DWORD)P[3]<<24); }
static _WORD Read16( const BYTE* P ) { return P[0] | (P[1]<<8); }
static DWORD Tag( const char* T ) { return Read32( (const BYTE*)T ); }

//
// Reads the chunks in [Pos,End): RIFF files nest lists of chunks, each an
// ID, a little-endian 32-bit size and its data, padded to an even size.
// The stream headers come in order, so a stream's number is its count.
//
static void ReadChunks( const TArray<BYTE>& Data, INT Pos, INT End, FMovieFile& Movie, INT& Stream, DWORD& StreamType )
{
	while( Pos+8 <= End )
	{
		const BYTE* P = &Data(Pos);
		DWORD Id   = Read32( P );
		INT   Size = (INT)Read32( P+4 );
		if( Size<0 || Size>End-Pos-8 )
			return;
		const BYTE* Body = P + 8;
		if( Id==Tag("RIFF") || Id==Tag("LIST") )
		{
			if( Size>=4 && Read32(Body)==Tag("strl") )
				Stream++;
			if( Size>=4 )
				ReadChunks( Data, Pos+12, Pos+8+Size, Movie, Stream, StreamType );
		}
		else if( Id==Tag("strh") && Size>=32 )
		{
			StreamType = Read32( Body );
			DWORD Scale = Read32( Body+20 ), Rate = Read32( Body+24 );
			if( StreamType==Tag("vids") && Movie.VideoStream<0 && Scale && Rate )
			{
				Movie.VideoStream     = Stream;
				Movie.FramesPerSecond = (DOUBLE)Rate / Scale;
			}
			else if( StreamType==Tag("auds") && Movie.AudioStream<0 )
				Movie.AudioStream = Stream;
		}
		else if( Id==Tag("strf") )
		{
			if( StreamType==Tag("vids") && Stream==Movie.VideoStream && Size>=20 )
			{
				// A BITMAPINFOHEADER.
				Movie.Width  = (INT)Read32( Body+4 );
				Movie.Height = Abs( (INT)Read32( Body+8 ) );
				Movie.Codec  = Read32( Body+16 );
			}
			else if( StreamType==Tag("auds") && Stream==Movie.AudioStream && Size>=16 )
			{
				// A WAVEFORMATEX.
				Movie.AudioFormat = Read16( Body );
				Movie.Channels    = Read16( Body+2 );
				Movie.SampleRate  = (INT)Read32( Body+4 );
				Movie.SampleBits  = Read16( Body+14 );
			}
		}
		else if( P[0]>='0' && P[0]<='9' && P[1]>='0' && P[1]<='9' )
		{
			// The streams' data, named by the stream's number: "00dc" is
			// stream 0's compressed video, "01wb" stream 1's audio.
			INT Number = (P[0]-'0')*10 + (P[1]-'0');
			if( Number==Movie.VideoStream && P[2]=='d' && (P[3]=='c' || P[3]=='b') )
			{
				Movie.FrameOffsets.AddItem( Pos+8 );
				Movie.FrameSizes.AddItem( Size );
			}
			else if( Number==Movie.AudioStream && P[2]=='w' && P[3]=='b' && Size )
			{
				INT Start = Movie.Audio.Add( Size );
				appMemcpy( &Movie.Audio(Start), Body, Size );
			}
		}
		Pos += 8 + Size + (Size&1);
	}
}

/*-----------------------------------------------------------------------------
	The sound.
-----------------------------------------------------------------------------*/

//
// The movie's audio, which miniaudio's thread plays from, and how far it
// has got. Its position is the movie's clock.
//
struct FMovieSound
{
	const BYTE* Samples;
	INT FrameBytes, NumFrames;
	std::atomic<INT> Played;
};

static void PlaySound( ma_device* Device, void* Output, const void* Input, ma_uint32 Count )
{
	FMovieSound* Sound = (FMovieSound*)Device->pUserData;
	INT Played = Sound->Played.load();
	INT Copy   = Min<INT>( Count, Sound->NumFrames-Played );
	if( Copy>0 )
		appMemcpy( Output, Sound->Samples + Played*Sound->FrameBytes, Copy*Sound->FrameBytes );
	Sound->Played.store( Played + Max(Copy,0) );
}

/*-----------------------------------------------------------------------------
	Playing.
-----------------------------------------------------------------------------*/

UBOOL appPlayMovie( const TCHAR* Filename )
{
	// The file.
	TArray<BYTE> Data;
	if( !appLoadFileToArray( Data, Filename ) || Data.Num()<12 || Read32(&Data(0))!=Tag("RIFF") || Read32(&Data(8))!=Tag("AVI ") )
	{
		debugf( NAME_Warning, TEXT("Movie %s: not an AVI file"), Filename );
		return 0;
	}
	FMovieFile Movie;
	INT Stream = -1;
	DWORD StreamType = 0;
	ReadChunks( Data, 12, Data.Num(), Movie, Stream, StreamType );
	if( Movie.VideoStream<0 || Movie.Codec!=Tag("cvid") || Movie.Width<=0 || Movie.Height<=0 || !Movie.FrameOffsets.Num() )
	{
		debugf( NAME_Warning, TEXT("Movie %s: no Cinepak video"), Filename );
		return 0;
	}
	UBOOL HasSound = Movie.AudioStream>=0 && Movie.AudioFormat==1 && Movie.SampleBits==16 && Movie.Channels>0 && Movie.SampleRate>0 && Movie.Audio.Num();
	debugf( NAME_Init, TEXT("Movie %s: %ix%i Cinepak, %i frames at %.2f a second%s"), Filename, Movie.Width, Movie.Height, Movie.FrameOffsets.Num(), Movie.FramesPerSecond, HasSound ? TEXT(", with sound") : TEXT("") );

	// A window: the whole screen if the game starts in one, else one of the
	// movie's size, on the display the game opens on.
	if( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		debugf( NAME_Warning, TEXT("Movie: SDL could not start its video: %s"), SDL_GetError() );
		return 0;
	}
	UBOOL Fullscreen = 0;
	INT Monitor = 0;
	GConfig->GetBool( TEXT("WinDrv.WindowsClient"), TEXT("StartupFullscreen"), Fullscreen );
	GConfig->GetInt( TEXT("WinDrv.WindowsClient"), TEXT("Monitor"), Monitor );
	SDL_DisplayID Display = DisplayOfMonitor( Monitor );

	// Placed in the middle of that display, as the original's was in the
	// middle of the screen. On Wayland, where a window can't place itself,
	// full screen still goes to that display; a window goes where the
	// desktop puts it.
	SDL_PropertiesID Props = SDL_CreateProperties();
	SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(Display) );
	SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(Display) );
	SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, Movie.Width );
	SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, Movie.Height );
	SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, Fullscreen!=0 );
	SDL_Window* Window = SDL_CreateWindowWithProperties( Props );
	SDL_DestroyProperties( Props );
	SDL_Renderer* Renderer = NULL;
	if( Window )
	{
		Renderer = SDL_CreateRenderer( Window, "vulkan" );
		if( !Renderer )
			Renderer = SDL_CreateRenderer( Window, NULL );
	}
	SDL_Texture* Texture = Renderer ? SDL_CreateTexture( Renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, Movie.Width, Movie.Height ) : NULL;
	if( !Texture )
	{
		debugf( NAME_Warning, TEXT("Movie: no window to play it in: %s"), SDL_GetError() );
		if( Renderer )
			SDL_DestroyRenderer( Renderer );
		if( Window )
			SDL_DestroyWindow( Window );
		SDL_QuitSubSystem( SDL_INIT_VIDEO );
		return 0;
	}
	TCHAR DisplayName[256];
	appFromUtf8( SDL_GetDisplayName(Display) ? SDL_GetDisplayName(Display) : "", DisplayName, ARRAY_COUNT(DisplayName) );
	debugf( NAME_Init, TEXT("Movie: drawn by SDL's %s renderer, on %s (Monitor=%i)"), SDL_GetRendererName(Renderer), DisplayName, Monitor );
	SDL_SetRenderLogicalPresentation( Renderer, Movie.Width, Movie.Height, SDL_LOGICAL_PRESENTATION_LETTERBOX );
	SDL_SetRenderVSync( Renderer, 1 );
	if( Fullscreen )
		SDL_HideCursor();

	// The sound, which keeps the time if there is any.
	FMovieSound Sound;
	Sound.Samples    = HasSound ? &Movie.Audio(0) : NULL;
	Sound.FrameBytes = Movie.Channels * 2;
	Sound.NumFrames  = HasSound ? Movie.Audio.Num() / Sound.FrameBytes : 0;
	Sound.Played.store( 0 );
	ma_device Device;
	UBOOL Playing = 0;
	if( HasSound && !ParseParam(appCmdLine(),TEXT("NOSOUND")) )
	{
		ma_device_config Config = ma_device_config_init( ma_device_type_playback );
		Config.playback.format   = ma_format_s16;
		Config.playback.channels = Movie.Channels;
		Config.sampleRate        = Movie.SampleRate;
		Config.dataCallback      = PlaySound;
		Config.pUserData         = &Sound;
		if( ma_device_init( NULL, &Config, &Device )==MA_SUCCESS )
		{
			if( ma_device_start( &Device )==MA_SUCCESS )
				Playing = 1;
			else
				ma_device_uninit( &Device );
		}
		if( !Playing )
			debugf( NAME_Warning, TEXT("Movie: no sound device; it plays without") );
	}

	// The pictures, each when its time comes, until the last has been shown
	// for its frame's time.
	FCinepakDecoder Decoder( Movie.Width, Movie.Height );
	const INT NumFrames = Movie.FrameOffsets.Num();
	const Uint64 Start  = SDL_GetTicksNS();
	INT Shown = -1;
	UBOOL Skipped = 0;
	while( !Skipped )
	{
		SDL_Event Event;
		while( SDL_PollEvent( &Event ) )
		{
			if
			(	Event.type==SDL_EVENT_QUIT
			||	Event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED
			||	(Event.type==SDL_EVENT_KEY_DOWN && !Event.key.repeat)
			||	Event.type==SDL_EVENT_MOUSE_BUTTON_DOWN )
				Skipped = 1;
		}

		// The time: the sound's while it plays, else the clock's.
		INT    Played = Sound.Played.load();
		DOUBLE Time   = (SDL_GetTicksNS() - Start) / 1e9;
		if( Playing && Played<Sound.NumFrames )
			Time = (DOUBLE)Played / Movie.SampleRate;
		INT Frame = (INT)(Time * Movie.FramesPerSecond);
		if( Frame>=NumFrames )
			break;

		// Each frame builds on the one before, so none is passed over.
		if( Frame>Shown )
		{
			while( Shown<Frame )
			{
				Shown++;
				if( Movie.FrameSizes(Shown) )
					Decoder.DecodeFrame( &Data(Movie.FrameOffsets(Shown)), Movie.FrameSizes(Shown) );
			}
			SDL_UpdateTexture( Texture, NULL, Decoder.GetPixels(), Movie.Width*4 );
		}
		else
			SDL_Delay( 1 );
		SDL_SetRenderDrawColor( Renderer, 0, 0, 0, 255 );
		SDL_RenderClear( Renderer );
		SDL_RenderTexture( Renderer, Texture, NULL, NULL );
		SDL_RenderPresent( Renderer );
	}
	if( Skipped )
		debugf( NAME_Init, TEXT("Movie: skipped at frame %i of %i"), Shown+1, NumFrames );

	if( Playing )
		ma_device_uninit( &Device );
	SDL_ShowCursor();
	SDL_DestroyTexture( Texture );
	SDL_DestroyRenderer( Renderer );
	SDL_DestroyWindow( Window );
	SDL_QuitSubSystem( SDL_INIT_VIDEO );
	return 1;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
