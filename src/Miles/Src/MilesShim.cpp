/*=============================================================================
	MilesShim.cpp: the Miles Sound System functions UnMiles.cpp calls,
	implemented over miniaudio (PLAN.md M15, M40).

	The game used three kinds of Miles sound:
	- "quick" 2D sounds, with optional low-pass and high-pass filters: the
	  sounds that play without a 3D provider, or with a filter;
	- 3D samples of a 3D provider. The retail configuration names "Miles
	  Fast 2D Positional Audio", which pans by position and has no room
	  effects (AIL_3D_room_type -1). The game works out the attenuation by
	  distance itself, and gives positions relative to the listener, so the
	  shim only pans them. The shim's first provider is that one; its
	  second has room effects as EAX's did (PLAN.md M84): a reverb of the
	  room type the game sets (Reverb.h), which each 3D sample feeds at its
	  effects level, and obstruction, which muffles a sample's direct
	  sound;
	- streams: music read from MP3 files.

	Each becomes a miniaudio sound playing from decoded 16-bit PCM, or, for
	a stream, from the file. Volumes are Miles' 0-127, pans 0-127 with 64 in
	the middle, rates in samples per second, offsets in bytes of the
	sample's 16-bit data and positions in Miles' left-handed coordinates.
=============================================================================*/

#include "AudioLib.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "Reverb.h"		// Before Core.h, whose clock macro the standard headers it takes would trip on.
#include "Core.h"
#include "MilesApi.h"

/*-----------------------------------------------------------------------------
	State.
-----------------------------------------------------------------------------*/

// The output: miniaudio's engine, its mixer and the device it plays on.
static ma_engine	GAudio;
static UBOOL		GAudioStarted = 0;

// What went wrong last, for AIL_last_error.
static char GLastError[256] = "";

static void SetError( const char* Fmt, ... )
{
	va_list Args;
	va_start( Args, Fmt );
	vsnprintf( GLastError, sizeof(GLastError), Fmt, Args );
	va_end( Args );
}

// The 3D providers, without and with room effects, and the two filters.
// The first is the one the game opens when its ini names none of them.
enum
{
	PROVIDER_Positional	= 1,
	PROVIDER_Reverb		= 2,
	FILTER_LowPass		= 1,
	FILTER_HighPass		= 2,
};
static char GProviderName[]       = "Defiant Positional Audio";
static char GReverbProviderName[] = "Defiant Positional Audio with Reverb";

// The reverb provider's room: a node every 3D sample of it sends to, open
// while the provider is.
static ma_node_base	GReverbNode;
static FRoomReverb*	GRoomReverb = NULL;
static INT			GRoomType = 0;

// Obstruction (AIL_set_3D_sample_obstruction), as EAX's: what a factor of
// 1 does to a sample's direct sound. Its level drops by this part, and its
// high frequencies are cut above this many hertz (less for smaller
// factors). What it sends to the reverb stays as it is.
static const float ObstructedLevel	= 0.5f;
static const float ObstructedCutoff	= 1000.f;
static const float OpenCutoff		= 20000.f;static char GLowPassName[]  = "LowPass Filter";
static char GHighPassName[] = "HighPass Filter";

// Miles' volume and pan scales.
static float MilesVolume( INT Volume )
{
	return Clamp( Volume, 0, 127 ) / 127.f;
}
static float MilesPan( INT Pan )
{
	// The surround flag (128) only marks "behind": the pan is the rest.
	return Clamp( ((Pan & 127) - 64) / 63.f, -1.f, 1.f );
}

/*-----------------------------------------------------------------------------
	Wave files.
-----------------------------------------------------------------------------*/

static inline DWORD Read32( const BYTE* P ) { return P[0] | (P[1]<<8) | (P[2]<<16) | ((DWORD)P[3]<<24); }
static inline _WORD Read16( const BYTE* P ) { return (_WORD)(P[0] | (P[1]<<8)); }
static inline void Write32( BYTE* P, DWORD V ) { P[0]=(BYTE)V; P[1]=(BYTE)(V>>8); P[2]=(BYTE)(V>>16); P[3]=(BYTE)(V>>24); }
static inline void Write16( BYTE* P, _WORD V ) { P[0]=(BYTE)V; P[1]=(BYTE)(V>>8); }

// The chunks of a wave file that matter here.
struct FWave
{
	const BYTE*	File;
	DWORD		FileSize;
	_WORD		Format, Channels, BlockAlign, Bits;
	DWORD		Rate;
	const BYTE*	Data;
	DWORD		DataSize;
	DWORD		FactSamples;	// 0 without a fact chunk.
};

// The size of a wave file from its RIFF header, where no size is given.
static DWORD WaveFileSize( const void* File )
{
	const BYTE* P = (const BYTE*)File;
	if( memcmp( P, "RIFF", 4 )!=0 || memcmp( P+8, "WAVE", 4 )!=0 )
		return 0;
	return Read32( P+4 ) + 8;
}

// Reads a wave file's format and finds its data. Size 0 means the RIFF
// header's.
static UBOOL ParseWave( const void* File, DWORD Size, FWave& Wave )
{
	memset( &Wave, 0, sizeof(Wave) );
	const BYTE* P = (const BYTE*)File;
	if( !P )
		return 0;
	DWORD RiffSize = WaveFileSize( P );
	if( !RiffSize )
		return 0;
	if( !Size || Size>RiffSize )
		Size = RiffSize;
	Wave.File     = P;
	Wave.FileSize = Size;
	UBOOL HasFormat = 0;
	for( DWORD Pos=12; Pos+8<=Size; )
	{
		const BYTE* Chunk = P + Pos;
		DWORD Len = Read32( Chunk+4 );
		if( Len > Size-Pos-8 )
			Len = Size-Pos-8;
		if( memcmp( Chunk, "fmt ", 4 )==0 && Len>=16 )
		{
			Wave.Format     = Read16( Chunk+8 );
			Wave.Channels   = Read16( Chunk+10 );
			Wave.Rate       = Read32( Chunk+12 );
			Wave.BlockAlign = Read16( Chunk+20 );
			Wave.Bits       = Read16( Chunk+22 );
			HasFormat       = 1;
		}
		else if( memcmp( Chunk, "fact", 4 )==0 && Len>=4 )
			Wave.FactSamples = Read32( Chunk+8 );
		else if( memcmp( Chunk, "data", 4 )==0 && !Wave.Data )
		{
			Wave.Data     = Chunk + 8;
			Wave.DataSize = Len;
		}
		Pos += 8 + Len + (Len & 1);
	}
	return HasFormat && Wave.Data && Wave.Channels && Wave.Rate;
}

// A 16-bit PCM wave file in memory (AIL_mem_alloc_lock's).
static void* MakeWave( const SWORD* Samples, ma_uint64 Frames, ma_uint32 Channels, ma_uint32 Rate, DWORD* OutSize )
{
	DWORD DataSize = (DWORD)(Frames * Channels * 2);
	BYTE* P = (BYTE*)malloc( 44 + DataSize );
	if( !P )
		return NULL;
	memcpy( P, "RIFF", 4 );			Write32( P+4, 36 + DataSize );
	memcpy( P+8, "WAVEfmt ", 8 );	Write32( P+16, 16 );
	Write16( P+20, 1 );				Write16( P+22, (_WORD)Channels );
	Write32( P+24, Rate );			Write32( P+28, Rate * Channels * 2 );
	Write16( P+32, (_WORD)(Channels * 2) );
	Write16( P+34, 16 );
	memcpy( P+36, "data", 4 );		Write32( P+40, DataSize );
	memcpy( P+44, Samples, DataSize );
	*OutSize = 44 + DataSize;
	return P;
}

// Decodes a whole sound (wave, IMA ADPCM or MP3) to 16-bit PCM in its own
// channel count and rate. The samples are malloc's.
static UBOOL DecodeAll( const void* Data, size_t Size, SWORD*& Samples, ma_uint64& Frames, ma_uint32& Channels, ma_uint32& Rate )
{
	Samples = NULL;
	Frames  = 0;
	ma_decoder_config Config = ma_decoder_config_init( ma_format_s16, 0, 0 );
	ma_decoder Decoder;
	if( ma_decoder_init_memory( Data, Size, &Config, &Decoder )!=MA_SUCCESS )
	{
		SetError( "Can't decode the sound" );
		return 0;
	}
	ma_format Format;
	ma_decoder_get_data_format( &Decoder, &Format, &Channels, &Rate, NULL, 0 );

	// Read until it ends: an MP3's length is only known by decoding it.
	ma_uint64 Capacity = 0;
	for( ;; )
	{
		if( Frames==Capacity )
		{
			ma_uint64 NewCapacity = Capacity ? Capacity*2 : 65536;
			SWORD* NewSamples = (SWORD*)realloc( Samples, (size_t)(NewCapacity * Channels * sizeof(SWORD)) );
			if( !NewSamples )
			{
				free( Samples );
				Samples = NULL;
				ma_decoder_uninit( &Decoder );
				SetError( "Out of memory decoding a sound" );
				return 0;
			}
			Samples  = NewSamples;
			Capacity = NewCapacity;
		}
		ma_uint64 Read = 0;
		ma_decoder_read_pcm_frames( &Decoder, Samples + Frames*Channels, Capacity-Frames, &Read );
		Frames += Read;
		if( Read==0 || Frames<Capacity )
			break;
	}
	ma_decoder_uninit( &Decoder );

	// An ADPCM file's last block is padded to its full size; the fact chunk
	// says how many of its samples are real.
	FWave Wave;
	if( ParseWave( Data, (DWORD)Size, Wave ) && Wave.Format==0x11 && Wave.FactSamples && Wave.FactSamples<Frames )
		Frames = Wave.FactSamples;

	if( !Frames )
	{
		free( Samples );
		Samples = NULL;
		SetError( "The sound is empty" );
		return 0;
	}
	return 1;
}

/*-----------------------------------------------------------------------------
	IMA ADPCM compression.
-----------------------------------------------------------------------------*/

static const INT GAdpcmSteps[89] =
{
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
	253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
	3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
	11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767
};
static const INT GAdpcmIndexSteps[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

// One channel's encoder state.
struct FAdpcmState
{
	INT Predicted;
	INT Index;

	// The 4-bit code nearest the step from Predicted to Sample, applied as
	// the decoder will apply it.
	BYTE Encode( INT Sample )
	{
		INT Step = GAdpcmSteps[Index];
		INT Diff = Sample - Predicted;
		BYTE Code = 0;
		if( Diff<0 )
		{
			Code = 8;
			Diff = -Diff;
		}
		INT Delta = Step >> 3;
		if( Diff>=Step )		{ Code |= 4; Diff -= Step; Delta += Step; }
		Step >>= 1;
		if( Diff>=Step )		{ Code |= 2; Diff -= Step; Delta += Step; }
		Step >>= 1;
		if( Diff>=Step )		{ Code |= 1; Delta += Step; }
		Predicted = Clamp( (Code & 8) ? Predicted-Delta : Predicted+Delta, -32768, 32767 );
		Index     = Clamp( Index + GAdpcmIndexSteps[Code], 0, 88 );
		return Code;
	}
};

// Compresses 16-bit samples into an IMA ADPCM wave file, in blocks of the
// usual size for the rate (256 bytes per channel at 11 kHz, more above).
static void* CompressAdpcm( const SWORD* Samples, DWORD Frames, INT Channels, DWORD Rate, DWORD* OutSize )
{
	DWORD BlockAlign      = 256 * Channels * Max<DWORD>( 1, Rate/11025 );
	DWORD SamplesPerBlock = (BlockAlign - 4*Channels) * 8 / (4*Channels) + 1;
	DWORD NumBlocks       = (Frames + SamplesPerBlock - 1) / SamplesPerBlock;
	DWORD DataSize        = NumBlocks * BlockAlign;
	DWORD HeaderSize      = 12 + (8+20) + (8+4) + 8;
	BYTE* File = (BYTE*)malloc( HeaderSize + DataSize );
	if( !File )
		return NULL;

	BYTE* P = File;
	memcpy( P, "RIFF", 4 );		Write32( P+4, HeaderSize - 8 + DataSize );	memcpy( P+8, "WAVE", 4 );	P += 12;
	memcpy( P, "fmt ", 4 );		Write32( P+4, 20 );
	Write16( P+8, 0x11 );		Write16( P+10, (_WORD)Channels );
	Write32( P+12, Rate );		Write32( P+16, Rate * BlockAlign / SamplesPerBlock );
	Write16( P+20, (_WORD)BlockAlign );
	Write16( P+22, 4 );			Write16( P+24, 2 );		Write16( P+26, (_WORD)SamplesPerBlock );
	P += 28;
	memcpy( P, "fact", 4 );		Write32( P+4, 4 );		Write32( P+8, Frames );	P += 12;
	memcpy( P, "data", 4 );		Write32( P+4, DataSize );	P += 8;

	// The input, past its end, is silence.
	auto In = [&]( DWORD Frame, INT Channel ) -> INT
	{
		return Frame<Frames ? Samples[Frame*Channels + Channel] : 0;
	};

	FAdpcmState State[2] = { {0,0}, {0,0} };
	for( DWORD Block=0; Block<NumBlocks; Block++ )
	{
		DWORD First = Block * SamplesPerBlock;

		// Each channel's header: its first sample, as is, and the step index.
		for( INT c=0; c<Channels; c++ )
		{
			State[c].Predicted = In( First, c );
			Write16( P, (_WORD)(SWORD)State[c].Predicted );
			P[2] = (BYTE)State[c].Index;
			P[3] = 0;
			P += 4;
		}

		// The rest in groups of eight samples per channel, four bytes each,
		// the earlier sample of each pair in the low nibble.
		for( DWORD Group=0; Group<(SamplesPerBlock-1)/8; Group++ )
			for( INT c=0; c<Channels; c++ )
				for( INT i=0; i<8; i+=2 )
				{
					DWORD Frame = First + 1 + Group*8 + i;
					BYTE Low  = State[c].Encode( In(Frame,  c) );
					BYTE High = State[c].Encode( In(Frame+1,c) );
					*P++ = (BYTE)(Low | (High<<4));
				}
	}
	*OutSize = HeaderSize + DataSize;
	return File;
}

/*-----------------------------------------------------------------------------
	Samples.
-----------------------------------------------------------------------------*/

//
// A 2D or 3D sample: a sound decoded to 16-bit PCM and a miniaudio sound
// playing it, with the low-pass or high-pass filter a 2D sample may have
// between it and the output.
//
struct MSSSAMPLETAG
{
	ma_sound		Sound;
	ma_audio_buffer	Buffer;
	SWORD*			Samples;		// NULL until a sound is loaded.
	ma_uint64		Frames;
	ma_uint32		Channels;
	ma_uint32		Rate;			// The sound's own.
	INT				PlaybackRate;	// As set; the pitch is its ratio to Rate.
	UBOOL			Started;		// Played since it was loaded.
	UBOOL			Paused;			// Stopped part way, to be resumed.
	MSSPROVIDER		Filter;
	ma_lpf_node		LowPass;
	ma_hpf_node		HighPass;

	MSSSAMPLETAG()
	:	Samples( NULL ), Frames( 0 ), Channels( 0 ), Rate( 0 ), PlaybackRate( 0 )
	,	Started( 0 ), Paused( 0 ), Filter( 0 )
	{}
	~MSSSAMPLETAG()
	{
		Unload();
	}

	// Takes a sound from a wave file (or anything miniaudio decodes).
	UBOOL Load( const void* Data, DWORD Size )
	{
		Unload();
		if( !DecodeAll( Data, Size, Samples, Frames, Channels, Rate ) )
			return 0;
		ma_audio_buffer_config Config = ma_audio_buffer_config_init( ma_format_s16, Channels, Frames, Samples, NULL );
		Config.sampleRate = Rate;
		if( ma_audio_buffer_init( &Config, &Buffer )!=MA_SUCCESS )
		{
			free( Samples );
			Samples = NULL;
			SetError( "Can't make an audio buffer" );
			return 0;
		}

		// No sample goes through miniaudio's spatializer. A 3D sample's
		// volume is the game's to work out, so the spatializer would have to
		// leave the distance alone (ma_attenuation_model_none); and then it
		// passes the sound through as it is, without its volume or a pan.
		// A 3D sample is panned by its position instead (AIL_set_3D_position).
		if( ma_sound_init_from_data_source( &GAudio, &Buffer, MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, &Sound )!=MA_SUCCESS )
		{
			ma_audio_buffer_uninit( &Buffer );
			free( Samples );
			Samples = NULL;
			SetError( "Can't make a sound" );
			return 0;
		}
		PlaybackRate = Rate;
		Started      = 0;
		Paused       = 0;
		return 1;
	}
	void Unload()
	{
		if( Samples )
		{
			SetFilter( 0 );
			ma_sound_uninit( &Sound );
			ma_audio_buffer_uninit( &Buffer );
			free( Samples );
			Samples = NULL;
		}
	}

	// Playing.
	void Start()
	{
		if( Samples )
		{
			ma_sound_start( &Sound );
			Started = 1;
			Paused  = 0;
		}
	}
	void Pause()
	{
		if( Samples && ma_sound_is_playing( &Sound ) )
		{
			ma_sound_stop( &Sound );
			Paused = 1;
		}
	}
	void End()
	{
		if( Samples )
		{
			ma_sound_stop( &Sound );
			ma_sound_seek_to_pcm_frame( &Sound, 0 );
			Paused = 0;
		}
	}
	UBOOL Playing()
	{
		return Samples && ma_sound_is_playing( &Sound );
	}
	UBOOL Done()
	{
		return !Samples || (!Paused && !Playing());
	}

	// Looping: Count 0 loops for ever, as in Miles; Start and End are byte
	// offsets of the 16-bit data, End -1 (or anything not past Start) for
	// the end of the sound.
	void SetLoopCount( DWORD Count )
	{
		if( Samples )
			ma_sound_set_looping( &Sound, Count==0 );
	}
	void SetLoopBlock( INT Start, INT End )
	{
		if( !Samples )
			return;
		ma_uint64 BytesPerFrame = 2 * Channels;
		ma_uint64 First = Start>0 ? Min<ma_uint64>( Start/BytesPerFrame, Frames ) : 0;
		ma_uint64 Last  = End>Start ? Min<ma_uint64>( End/BytesPerFrame, Frames ) : ~(ma_uint64)0;
		ma_data_source_set_loop_point_in_pcm_frames( &Buffer, First, Last );
	}

	// Position in bytes of the 16-bit data, or milliseconds.
	void SeekBytes( DWORD Offset )
	{
		if( Samples )
			ma_sound_seek_to_pcm_frame( &Sound, Min<ma_uint64>( Offset / (2*Channels), Frames ) );
	}
	void SeekMs( INT Ms )
	{
		if( Samples )
			ma_sound_seek_to_pcm_frame( &Sound, Min<ma_uint64>( (ma_uint64)Max( Ms, 0 ) * Rate / 1000, Frames ) );
	}

	void SetPlaybackRate( INT InRate )
	{
		if( Samples && InRate>0 )
		{
			PlaybackRate = InRate;
			ma_sound_set_pitch( &Sound, (float)InRate / Rate );
		}
	}

	// The filter: none (0), the low-pass or the high-pass. A filter is a
	// node between the sound and the output.
	MSSPROVIDER SetFilter( MSSPROVIDER NewFilter )
	{
		MSSPROVIDER Old = Filter;
		if( NewFilter==Filter )
			return Old;
		if( Filter==FILTER_LowPass )
			ma_lpf_node_uninit( &LowPass, NULL );
		else if( Filter==FILTER_HighPass )
			ma_hpf_node_uninit( &HighPass, NULL );
		Filter = 0;
		if( !Samples )
			return Old;
		ma_node* Output = ma_engine_get_endpoint( &GAudio );
		ma_uint32 OutChannels = ma_engine_get_channels( &GAudio );
		ma_uint32 OutRate     = ma_engine_get_sample_rate( &GAudio );
		ma_node* FilterNode = NULL;
		if( NewFilter==FILTER_LowPass )
		{
			ma_lpf_node_config Config = ma_lpf_node_config_init( OutChannels, OutRate, OutRate*0.45, 2 );
			if( ma_lpf_node_init( ma_engine_get_node_graph(&GAudio), &Config, NULL, &LowPass )==MA_SUCCESS )
				FilterNode = &LowPass;
		}
		else if( NewFilter==FILTER_HighPass )
		{
			ma_hpf_node_config Config = ma_hpf_node_config_init( OutChannels, OutRate, 10.0, 2 );
			if( ma_hpf_node_init( ma_engine_get_node_graph(&GAudio), &Config, NULL, &HighPass )==MA_SUCCESS )
				FilterNode = &HighPass;
		}
		if( FilterNode )
		{
			ma_node_attach_output_bus( FilterNode, 0, Output, 0 );
			ma_node_attach_output_bus( &Sound, 0, FilterNode, 0 );
			Filter = NewFilter;
		}
		else
			ma_node_attach_output_bus( &Sound, 0, Output, 0 );
		return Old;
	}
	void SetCutoff( FLOAT Cutoff )
	{
		ma_uint32 OutChannels = ma_engine_get_channels( &GAudio );
		ma_uint32 OutRate     = ma_engine_get_sample_rate( &GAudio );
		double Frequency = Clamp<double>( Cutoff, 10.0, OutRate*0.45 );
		if( Filter==FILTER_LowPass )
		{
			ma_lpf_config Config = ma_lpf_config_init( ma_format_f32, OutChannels, OutRate, Frequency, 2 );
			ma_lpf_node_reinit( &Config, &LowPass );
		}
		else if( Filter==FILTER_HighPass )
		{
			ma_hpf_config Config = ma_hpf_config_init( ma_format_f32, OutChannels, OutRate, Frequency, 2 );
			ma_hpf_node_reinit( &Config, &HighPass );
		}
	}
};

//
// A 3D sample is a sample placed in space, which pans it. The reverb
// provider's go through a splitter: its first output is the direct sound,
// through a low-pass while obstructed, and its second goes to the reverb,
// at the sample's effects level.
//
struct h3DPOBJECT : MSSSAMPLETAG
{
	UBOOL			Reverb;			// The reverb provider's.
	UBOOL			Routed;			// The splitter is made.
	ma_splitter_node Splitter;
	ma_lpf_node		Muffle;
	UBOOL			Muffled;		// The low-pass is between the splitter and the output.
	FLOAT			EffectsLevel;
	FLOAT			Obstruction;

	h3DPOBJECT( UBOOL InReverb )
	:	Reverb( InReverb ), Routed( 0 ), Muffled( 0 ), EffectsLevel( 0.f ), Obstruction( 0.f )
	{}
	~h3DPOBJECT()
	{
		Unload();
		if( Muffled )
			ma_lpf_node_uninit( &Muffle, NULL );
		if( Routed )
			ma_splitter_node_uninit( &Splitter, NULL );
	}

	// After a sound is loaded: the reverb provider's sound goes through the
	// splitter.
	void Route()
	{
		if( !Reverb || !Samples || !GRoomReverb )
			return;
		ma_node* Output = ma_engine_get_endpoint( &GAudio );
		if( !Routed )
		{
			ma_splitter_node_config Config = ma_splitter_node_config_init( ma_engine_get_channels(&GAudio) );
			if( ma_splitter_node_init( ma_engine_get_node_graph(&GAudio), &Config, NULL, &Splitter )!=MA_SUCCESS )
				return;
			Routed = 1;
			ma_node_attach_output_bus( &Splitter, 0, Muffled ? (ma_node*)&Muffle : Output, 0 );
			ma_node_attach_output_bus( &Splitter, 1, &GReverbNode, 0 );
		}
		ma_node_attach_output_bus( &Sound, 0, &Splitter, 0 );
		Apply();
	}

	// The levels and the low-pass, for the effects level and obstruction.
	void Apply()
	{
		if( !Routed )
			return;
		FLOAT Obstructed = Clamp( Obstruction, 0.f, 1.f );
		ma_node_set_output_bus_volume( &Splitter, 0, 1.f - ObstructedLevel * Obstructed );
		ma_node_set_output_bus_volume( &Splitter, 1, Clamp( EffectsLevel, 0.f, 1.f ) );
		ma_uint32 OutChannels = ma_engine_get_channels( &GAudio );
		ma_uint32 OutRate     = ma_engine_get_sample_rate( &GAudio );
		if( Obstructed>0.f )
		{
			// The cutoff falls from the open one by the same factor for each
			// step of obstruction, to ObstructedCutoff at 1.
			double Cutoff = Min<double>( OpenCutoff * pow( ObstructedCutoff / OpenCutoff, Obstructed ), OutRate * 0.45 );
			if( Muffled )
			{
				ma_lpf_config Config = ma_lpf_config_init( ma_format_f32, OutChannels, OutRate, Cutoff, 2 );
				ma_lpf_node_reinit( &Config, &Muffle );
			}
			else
			{
				ma_lpf_node_config Config = ma_lpf_node_config_init( OutChannels, OutRate, Cutoff, 2 );
				if( ma_lpf_node_init( ma_engine_get_node_graph(&GAudio), &Config, NULL, &Muffle )==MA_SUCCESS )
				{
					ma_node_attach_output_bus( &Muffle, 0, ma_engine_get_endpoint(&GAudio), 0 );
					ma_node_attach_output_bus( &Splitter, 0, &Muffle, 0 );
					Muffled = 1;
				}
			}
		}
		else if( Muffled )
		{
			ma_node_attach_output_bus( &Splitter, 0, ma_engine_get_endpoint(&GAudio), 0 );
			ma_lpf_node_uninit( &Muffle, NULL );
			Muffled = 0;
		}
	}
};

/*-----------------------------------------------------------------------------
	The reverb provider's room.
-----------------------------------------------------------------------------*/

static void ProcessReverb( ma_node* Node, const float** In, ma_uint32* FramesIn, float** Out, ma_uint32* FramesOut )
{
	if( GRoomReverb )
		GRoomReverb->Process( In[0], Out[0], *FramesOut, ma_engine_get_channels(&GAudio) );
	*FramesIn = *FramesOut;
}

// One input, one output, and it goes on while its tail rings, after the
// sounds that feed it have stopped.
static ma_node_vtable GReverbVtable = { ProcessReverb, NULL, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING };

static UBOOL OpenReverb()
{
	if( GRoomReverb )
		return 1;
	FRoomReverb* Reverb = new FRoomReverb;
	if( !Reverb->Init( ma_engine_get_sample_rate(&GAudio) ) )
	{
		delete Reverb;
		SetError( "Out of memory for the reverb" );
		return 0;
	}
	ma_uint32 Channels = ma_engine_get_channels( &GAudio );
	ma_node_config Config = ma_node_config_init();
	Config.vtable			= &GReverbVtable;
	Config.pInputChannels	= &Channels;
	Config.pOutputChannels	= &Channels;
	if( ma_node_init( ma_engine_get_node_graph(&GAudio), &Config, NULL, &GReverbNode )!=MA_SUCCESS )
	{
		delete Reverb;
		SetError( "Can't make the reverb" );
		return 0;
	}
	GRoomReverb = Reverb;
	GRoomType = 0;
	GRoomReverb->SetEnvironment( 0 );
	ma_node_attach_output_bus( &GReverbNode, 0, ma_engine_get_endpoint(&GAudio), 0 );
	return 1;
}

static void CloseReverb()
{
	if( GRoomReverb )
	{
		ma_node_uninit( &GReverbNode, NULL );
		delete GRoomReverb;
		GRoomReverb = NULL;
	}
}

/*-----------------------------------------------------------------------------
	Start-up and shut-down.
-----------------------------------------------------------------------------*/

char* AIL_set_redist_directory( const char* Dir )
{
	// Miles looked for its provider DLLs there; there are none.
	static char Empty[] = "";
	return Empty;
}

INT AIL_quick_startup( INT UseDigital, INT UseMidi, DWORD Rate, INT Bits, INT Channels )
{
	if( GAudioStarted )
		return 1;

	// The device's own rate: the sounds are resampled to it as they mix.
	ma_engine_config Config = ma_engine_config_init();
	Config.channels = Channels>=2 ? 2 : 1;
	ma_result Result = ma_engine_init( &Config, &GAudio );
	if( Result!=MA_SUCCESS )
	{
		SetError( "Can't open the audio device (%s)", ma_result_description( Result ) );
		return 0;
	}
	GAudioStarted = 1;

	// What it plays on, for the log.
	ma_device* Device = ma_engine_get_device( &GAudio );
	if( Device )
	{
		TCHAR Name[256];
		appFromUtf8( Device->playback.name, Name, ARRAY_COUNT(Name) );
		debugf( NAME_Init, TEXT("Audio: %s through %s, %i Hz, %i channels"),
			Name, ANSI_TO_TCHAR(ma_get_backend_name(Device->pContext->backend)), (INT)Device->sampleRate, (INT)Device->playback.channels );
	}
	return 1;
}

void AIL_quick_handles( MSSDRIVER* Digital, void** Midi, void** Dls )
{
	// The driver handle only has to be there.
	if( Digital )
		*Digital = GAudioStarted ? (MSSDRIVER)&GAudio : NULL;
	if( Midi )
		*Midi = NULL;
	if( Dls )
		*Dls = NULL;
}

void AIL_quick_shutdown()
{
	if( GAudioStarted )
	{
		CloseReverb();
		ma_engine_uninit( &GAudio );
		GAudioStarted = 0;
	}
}

char* AIL_last_error()
{
	return GLastError;
}

void AIL_set_digital_master_volume( MSSDRIVER Driver, INT Volume )
{
	if( GAudioStarted )
		ma_engine_set_volume( &GAudio, MilesVolume(Volume) );
}

/*-----------------------------------------------------------------------------
	Memory and sound data.
-----------------------------------------------------------------------------*/

void* AIL_mem_alloc_lock( DWORD Size )
{
	return malloc( Size );
}

void AIL_mem_free_lock( void* Ptr )
{
	free( Ptr );
}

INT AIL_file_type( void* Data, DWORD Size )
{
	FWave Wave;
	if( ParseWave( Data, Size, Wave ) )
	{
		if( Wave.Format==1 )
			return AILFILETYPE_PCM_WAV;
		if( Wave.Format==0x11 )
			return AILFILETYPE_ADPCM_WAV;
		return AILFILETYPE_UNKNOWN;
	}

	// MP3: an ID3 tag, or the sync word of a layer III frame.
	const BYTE* P = (const BYTE*)Data;
	if( Size>=3 && memcmp( P, "ID3", 3 )==0 )
		return AILFILETYPE_MPEG_L3_AUDIO;
	if( Size>=4 && P[0]==0xFF && (P[1] & 0xE0)==0xE0 && ((P[1]>>1) & 3)==1 )
		return AILFILETYPE_MPEG_L3_AUDIO;
	return AILFILETYPE_UNKNOWN;
}

INT AIL_WAV_info( void* Data, MSSSOUNDINFO* Info )
{
	memset( Info, 0, sizeof(*Info) );
	FWave Wave;
	if( !ParseWave( Data, 0, Wave ) )
	{
		SetError( "Not a wave file" );
		return 0;
	}
	Info->Format     = Wave.Format;
	Info->Data       = (void*)Wave.Data;
	Info->Size       = Wave.DataSize;
	Info->Rate       = Wave.Rate;
	Info->Bits       = Wave.Bits;
	Info->Channels   = Wave.Channels;
	Info->BlockSize  = Wave.BlockAlign;
	Info->Start      = Data;
	if( Wave.FactSamples )
		Info->NumSamples = Wave.FactSamples;
	else if( Wave.BlockAlign )
		Info->NumSamples = Wave.Format==1 ? Wave.DataSize / Wave.BlockAlign : 0;
	return 1;
}

INT AIL_compress_ADPCM( MSSSOUNDINFO* Info, void** OutData, DWORD* OutSize )
{
	*OutData = NULL;
	*OutSize = 0;
	if( Info->Format!=1 || (Info->Bits!=8 && Info->Bits!=16) || Info->Channels<1 || Info->Channels>2 )
	{
		SetError( "Only 8 and 16-bit PCM compresses to ADPCM" );
		return 0;
	}

	// Make the input 16-bit.
	INT   BytesPerSample = Info->Bits/8;
	DWORD Frames = Info->Size / (BytesPerSample * Info->Channels);
	SWORD* Samples = (SWORD*)malloc( Max<DWORD>( Frames * Info->Channels, 1 ) * sizeof(SWORD) );
	if( !Samples )
	{
		SetError( "Out of memory compressing a sound" );
		return 0;
	}
	const BYTE* In = (const BYTE*)Info->Data;
	for( DWORD i=0; i<Frames*Info->Channels; i++ )
		Samples[i] = BytesPerSample==1 ? (SWORD)((In[i] - 128) << 8) : (SWORD)Read16( In + 2*i );

	*OutData = CompressAdpcm( Samples, Frames, Info->Channels, Info->Rate, OutSize );
	free( Samples );
	if( !*OutData )
	{
		SetError( "Out of memory compressing a sound" );
		return 0;
	}
	return 1;
}

// Decodes a sound in memory into a 16-bit PCM wave file.
static INT DecompressToWave( const void* Data, size_t Size, void** OutData, DWORD* OutSize )
{
	*OutData = NULL;
	*OutSize = 0;
	SWORD* Samples;
	ma_uint64 Frames;
	ma_uint32 Channels, Rate;
	if( !DecodeAll( Data, Size, Samples, Frames, Channels, Rate ) )
		return 0;
	*OutData = MakeWave( Samples, Frames, Channels, Rate, OutSize );
	free( Samples );
	if( !*OutData )
	{
		SetError( "Out of memory decoding a sound" );
		return 0;
	}
	return 1;
}

INT AIL_decompress_ADPCM( MSSSOUNDINFO* Info, void** OutData, DWORD* OutSize )
{
	return DecompressToWave( Info->Start, WaveFileSize( Info->Start ), OutData, OutSize );
}

INT AIL_decompress_ASI( void* Data, DWORD Size, const char* FileName, void** OutData, DWORD* OutSize, MSSPROGRESS Callback )
{
	return DecompressToWave( Data, Size, OutData, OutSize );
}

/*-----------------------------------------------------------------------------
	Quick-API sounds.
-----------------------------------------------------------------------------*/

MSSQUICK AIL_quick_load_mem( void* Data, DWORD Size )
{
	if( !GAudioStarted )
	{
		SetError( "No audio device" );
		return NULL;
	}
	MSSSAMPLE Sample = new MSSSAMPLETAG;
	if( !Sample->Load( Data, Size ) )
	{
		delete Sample;
		return NULL;
	}
	MSSQUICK Quick = new MSSQUICKTAG;
	Quick->Sample = Sample;
	return Quick;
}

void AIL_quick_unload( MSSQUICK Sound )
{
	if( Sound )
	{
		delete Sound->Sample;
		delete Sound;
	}
}

INT AIL_quick_play( MSSQUICK Sound, DWORD LoopCount )
{
	if( !Sound )
		return 0;
	Sound->Sample->End();
	Sound->Sample->SetLoopCount( LoopCount );
	Sound->Sample->Start();
	return 1;
}

void AIL_quick_halt( MSSQUICK Sound )
{
	if( Sound )
		Sound->Sample->End();
}

INT AIL_quick_status( MSSQUICK Sound )
{
	if( !Sound || (Sound->Sample->Started && Sound->Sample->Done()) )
		return QSTAT_DONE;
	return Sound->Sample->Started ? QSTAT_PLAYING : QSTAT_LOADED;
}

void AIL_quick_set_volume( MSSQUICK Sound, INT Volume, INT Pan )
{
	if( Sound && Sound->Sample->Samples )
	{
		ma_sound_set_volume( &Sound->Sample->Sound, MilesVolume(Volume) );
		ma_sound_set_pan( &Sound->Sample->Sound, MilesPan(Pan) );
	}
}

void AIL_quick_set_speed( MSSQUICK Sound, INT Speed )
{
	if( Sound )
		Sound->Sample->SetPlaybackRate( Speed );
}

void AIL_quick_set_ms_position( MSSQUICK Sound, INT Position )
{
	if( Sound )
		Sound->Sample->SeekMs( Position );
}

/*-----------------------------------------------------------------------------
	2D samples and filters.
-----------------------------------------------------------------------------*/

void AIL_stop_sample( MSSSAMPLE Sample )
{
	if( Sample )
		Sample->Pause();
}

void AIL_resume_sample( MSSSAMPLE Sample )
{
	// Only a paused sample: one that has finished stays finished.
	if( Sample && Sample->Paused )
		Sample->Start();
}

MSSPROVIDER AIL_set_sample_processor( MSSSAMPLE Sample, INT Stage, MSSPROVIDER Provider )
{
	if( !Sample || Stage!=DP_FILTER )
		return 0;
	return Sample->SetFilter( Provider );
}

void AIL_set_filter_sample_preference( MSSSAMPLE Sample, const char* Name, const void* Value )
{
	// "Lowpass Cutoff" or "Highpass Cutoff", in Hz, for whichever filter
	// the sample has.
	if( Sample && Value && (strcmp( Name, "Lowpass Cutoff" )==0 || strcmp( Name, "Highpass Cutoff" )==0) )
	{
		FLOAT Cutoff;
		memcpy( &Cutoff, Value, sizeof(Cutoff) );
		Sample->SetCutoff( Cutoff );
	}
}

INT AIL_enumerate_filters( MSSENUM* Next, MSSPROVIDER* Provider, char** Name )
{
	switch( (*Next)++ )
	{
		case 0:		*Provider = FILTER_LowPass;		*Name = GLowPassName;	return 1;
		case 1:		*Provider = FILTER_HighPass;	*Name = GHighPassName;	return 1;
		default:	return 0;
	}
}

MSSFILTERSTATE AIL_open_filter( MSSPROVIDER Provider, MSSDRIVER Driver )
{
	// Filters are set up per sample; this only has to succeed.
	static INT Opened;
	return (Provider==FILTER_LowPass || Provider==FILTER_HighPass) && GAudioStarted ? (MSSFILTERSTATE)&Opened : NULL;
}

/*-----------------------------------------------------------------------------
	Streams.
-----------------------------------------------------------------------------*/

struct MSSSTREAMTAG
{
	ma_sound	Sound;
	ma_uint32	Rate;		// The file's. (The sound decodes it at the output's.)
	UBOOL		Started;
	UBOOL		Paused;
};

MSSSTREAM AIL_open_stream( MSSDRIVER Driver, const char* FileName, INT StreamMem )
{
	if( !GAudioStarted )
	{
		SetError( "No audio device" );
		return NULL;
	}
	// The game names the file as Windows let it ("..\MP3\x.mp3").
	char Path[1024];
	appSystemPath( FileName, Path, sizeof(Path) );
	MSSSTREAM Stream = new MSSSTREAMTAG;
	ma_result Result = ma_sound_init_from_file( &GAudio, Path, MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, NULL, &Stream->Sound );
	if( Result!=MA_SUCCESS )
	{
		SetError( "Can't open %s (%s)", FileName, ma_result_description( Result ) );
		delete Stream;
		return NULL;
	}
	// The file's own rate, which the sound doesn't report: it decodes at the
	// output's.
	Stream->Rate = 0;
	ma_decoder Decoder;
	if( ma_decoder_init_file( Path, NULL, &Decoder )==MA_SUCCESS )
	{
		ma_format Format;
		ma_uint32 Channels;
		ma_decoder_get_data_format( &Decoder, &Format, &Channels, &Stream->Rate, NULL, 0 );
		ma_decoder_uninit( &Decoder );
	}
	Stream->Started = 0;
	Stream->Paused  = 0;
	return Stream;
}

void AIL_close_stream( MSSSTREAM Stream )
{
	if( Stream )
	{
		ma_sound_uninit( &Stream->Sound );
		delete Stream;
	}
}

INT AIL_stream_status( MSSSTREAM Stream )
{
	if( !Stream )
		return SMP_DONE;
	if( ma_sound_is_playing( &Stream->Sound ) )
		return SMP_PLAYING;
	return (!Stream->Started || Stream->Paused) ? SMP_STOPPED : SMP_DONE;
}

INT AIL_stream_playback_rate( MSSSTREAM Stream )
{
	return Stream ? Stream->Rate : 0;
}

void AIL_pause_stream( MSSSTREAM Stream, INT OnOff )
{
	if( !Stream )
		return;
	if( OnOff )
	{
		if( ma_sound_is_playing( &Stream->Sound ) )
		{
			ma_sound_stop( &Stream->Sound );
			Stream->Paused = 1;
		}
	}
	else if( !Stream->Started || Stream->Paused )
	{
		ma_sound_start( &Stream->Sound );
		Stream->Started = 1;
		Stream->Paused  = 0;
	}
}

void AIL_set_stream_loop_count( MSSSTREAM Stream, INT Count )
{
	if( Stream )
		ma_sound_set_looping( &Stream->Sound, Count==0 );
}

void AIL_set_stream_ms_position( MSSSTREAM Stream, INT Position )
{
	if( !Stream )
		return;
	// Past the end, a looping stream wraps round; another ends.
	float Seconds = Max( Position, 0 ) / 1000.f;
	float Length  = 0.f;
	if( Seconds>0.f && ma_sound_get_length_in_seconds( &Stream->Sound, &Length )==MA_SUCCESS && Length>0.f && Seconds>=Length )
		Seconds = ma_sound_is_looping( &Stream->Sound ) ? fmodf( Seconds, Length ) : Length;
	ma_sound_seek_to_second( &Stream->Sound, Seconds );
}

void AIL_set_stream_volume( MSSSTREAM Stream, INT Volume )
{
	if( Stream )
		ma_sound_set_volume( &Stream->Sound, MilesVolume(Volume) );
}

void AIL_set_stream_pan( MSSSTREAM Stream, INT Pan )
{
	if( Stream )
		ma_sound_set_pan( &Stream->Sound, MilesPan(Pan) );
}

/*-----------------------------------------------------------------------------
	3D providers.
-----------------------------------------------------------------------------*/

INT AIL_enumerate_3D_providers( MSSENUM* Next, MSSPROVIDER* Provider, char** Name )
{
	switch( (*Next)++ )
	{
		case 0:		*Provider = PROVIDER_Positional;	*Name = GProviderName;			return 1;
		case 1:		*Provider = PROVIDER_Reverb;		*Name = GReverbProviderName;	return 1;
		default:	return 0;
	}
}

INT AIL_open_3D_provider( MSSPROVIDER Provider )
{
	// 0 for success, as Miles' M3D_NOERR.
	if( GAudioStarted && Provider==PROVIDER_Positional )
		return 0;
	if( GAudioStarted && Provider==PROVIDER_Reverb && OpenReverb() )
		return 0;
	if( GAudioStarted && Provider!=PROVIDER_Reverb )
		SetError( "No such 3D provider" );
	return 1;
}

void AIL_close_3D_provider( MSSPROVIDER Provider )
{
	if( Provider==PROVIDER_Reverb )
		CloseReverb();
}

INT AIL_3D_room_type( MSSPROVIDER Provider )
{
	// The first provider has no room effects, as the Fast 2D Positional
	// one had none.
	if( Provider==PROVIDER_Reverb && GRoomReverb )
		return GRoomType;
	return -1;
}

void AIL_set_3D_room_type( MSSPROVIDER Provider, INT RoomType )
{
	if( Provider==PROVIDER_Reverb && GRoomReverb && RoomType>=0 && RoomType<REVERB_ENVIRONMENTS )
	{
		GRoomType = RoomType;
		GRoomReverb->SetEnvironment( RoomType );
	}
}

void AIL_set_3D_speaker_type( MSSPROVIDER Provider, INT SpeakerType )
{
}

/*-----------------------------------------------------------------------------
	3D samples.
-----------------------------------------------------------------------------*/

MSS3DSAMPLE AIL_allocate_3D_sample_handle( MSSPROVIDER Provider )
{
	if( (Provider!=PROVIDER_Positional && (Provider!=PROVIDER_Reverb || !GRoomReverb)) || !GAudioStarted )
	{
		SetError( "No such 3D provider" );
		return NULL;
	}
	return new h3DPOBJECT( Provider==PROVIDER_Reverb );
}

void AIL_release_3D_sample_handle( MSS3DSAMPLE Sample )
{
	delete Sample;
}

DWORD AIL_set_3D_sample_file( MSS3DSAMPLE Sample, void* Data )
{
	DWORD Size = WaveFileSize( Data );
	if( !Sample || !Size )
	{
		SetError( "Not a wave file" );
		return 0;
	}
	if( !Sample->Load( Data, Size ) )
		return 0;
	Sample->Route();
	return 1;
}

void AIL_set_3D_sample_loop_count( MSS3DSAMPLE Sample, DWORD Count )
{
	if( Sample )
		Sample->SetLoopCount( Count );
}

void AIL_set_3D_sample_loop_block( MSS3DSAMPLE Sample, INT Start, INT End )
{
	if( Sample )
		Sample->SetLoopBlock( Start, End );
}

void AIL_set_3D_sample_offset( MSS3DSAMPLE Sample, DWORD Offset )
{
	if( Sample )
		Sample->SeekBytes( Offset );
}

DWORD AIL_3D_sample_length( MSS3DSAMPLE Sample )
{
	return Sample ? (DWORD)(Sample->Frames * 2 * Sample->Channels) : 0;
}

DWORD AIL_3D_sample_status( MSS3DSAMPLE Sample )
{
	if( !Sample || Sample->Done() )
		return SMP_DONE;
	return Sample->Paused ? SMP_STOPPED : SMP_PLAYING;
}

INT AIL_3D_sample_playback_rate( MSS3DSAMPLE Sample )
{
	return Sample ? Sample->PlaybackRate : 0;
}

void AIL_set_3D_sample_playback_rate( MSS3DSAMPLE Sample, INT Rate )
{
	if( Sample )
		Sample->SetPlaybackRate( Rate );
}

void AIL_set_3D_sample_volume( MSS3DSAMPLE Sample, INT Volume )
{
	if( Sample && Sample->Samples )
		ma_sound_set_volume( &Sample->Sound, MilesVolume(Volume) );
}

void AIL_set_3D_sample_distances( MSS3DSAMPLE Sample, FLOAT Max, FLOAT Min )
{
	// The game passes the same distance twice, beyond any sound it plays:
	// the provider never attenuates.
}

void AIL_set_3D_sample_effects_level( MSS3DSAMPLE Sample, FLOAT Level )
{
	// How much of the sample the reverb gets, with the reverb provider.
	if( Sample && Sample->Reverb && Sample->EffectsLevel!=Level )
	{
		Sample->EffectsLevel = Level;
		Sample->Apply();
	}
}

void AIL_set_3D_sample_obstruction( MSS3DSAMPLE Sample, FLOAT Obstruction )
{
	// Obstruction is a room effect: the first provider has none, as the
	// Fast 2D Positional provider had none.
	if( Sample && Sample->Reverb && Sample->Obstruction!=Obstruction )
	{
		Sample->Obstruction = Obstruction;
		Sample->Apply();
	}
}

void AIL_set_3D_position( MSS3DSAMPLE Object, FLOAT X, FLOAT Y, FLOAT Z )
{
	// The position is the listener's: +X to the right, +Z ahead. The pan
	// follows the angle to the right of ahead (or of behind) as the game
	// pans its 2D sounds, which go seven eighths of the way to each side.
	if( Object && Object->Samples )
	{
		FLOAT Angle = (X!=0.f || Z!=0.f) ? atan2f( X, fabsf(Z) ) : 0.f;
		ma_sound_set_pan( &Object->Sound, Clamp( Angle * (127.f*7.f/8.f) / (63.f*(FLOAT)PI), -1.f, 1.f ) );
	}
}

void AIL_set_3D_velocity_vector( MSS3DSAMPLE Object, FLOAT X, FLOAT Y, FLOAT Z )
{
	// No Doppler shift for 3D samples. Whether the Fast 2D provider made
	// one is for the listening checks at the phase's end (PLAN.md §11).
}

void AIL_resume_3D_sample( MSS3DSAMPLE Sample )
{
	// A new sound starts; a paused one goes on; a finished one stays
	// finished.
	if( Sample && (Sample->Paused || !Sample->Started) )
		Sample->Start();
}

void AIL_stop_3D_sample( MSS3DSAMPLE Sample )
{
	if( Sample )
		Sample->Pause();
}

void AIL_end_3D_sample( MSS3DSAMPLE Sample )
{
	if( Sample )
		Sample->End();
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
