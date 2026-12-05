/*=============================================================================
	MilesApi.h: the part of RAD's Miles Sound System that UnMiles.cpp calls.

	The original imported these from mss32.dll. Our own shim implements them
	over miniaudio (MilesShim.cpp, PLAN.md M15): the same names, arguments
	and units, so UnMiles.cpp calls them as it called Miles. Handles are
	opaque, except that UnMiles.cpp reaches the 2D sample inside a quick-API
	sound.
=============================================================================*/

#ifndef _INC_MILESAPI
#define _INC_MILESAPI

/*-----------------------------------------------------------------------------
	Handles.
-----------------------------------------------------------------------------*/

struct MSSSAMPLETAG;	typedef MSSSAMPLETAG*	MSSSAMPLE;		// A 2D sample: one playing sound.
struct h3DPOBJECT;		typedef h3DPOBJECT*		MSS3DSAMPLE;	// A 3D sample (positional object).
struct MSSDRIVERTAG;	typedef MSSDRIVERTAG*	MSSDRIVER;		// The digital output driver.
struct MSSSTREAMTAG;	typedef MSSSTREAMTAG*	MSSSTREAM;		// A sound streamed from a file.
struct MSSFILTERTAG;	typedef MSSFILTERTAG*	MSSFILTERSTATE;	// A filter opened on a driver.

// A sound loaded by the "quick" API, and the 2D sample that plays it.
struct MSSQUICKTAG
{
	MSSSAMPLE	Sample;
};
typedef MSSQUICKTAG*	MSSQUICK;
typedef DWORD			MSSPROVIDER;							// A 3D provider or filter.
typedef DWORD			MSSENUM;								// Enumeration cursor (start with 0).

// A wave file in memory, as AIL_WAV_info describes it.
struct MSSSOUNDINFO
{
	INT		Format;			// The format tag (WAVE_FORMAT_PCM, ...).
	void*	Data;			// The data chunk's contents,
	DWORD	Size;			// and their size in bytes.
	DWORD	Rate;
	INT		Bits;
	INT		Channels;
	DWORD	NumSamples;		// Sample frames.
	DWORD	BlockSize;		// Bytes per block (ADPCM) or per frame.
	void*	Start;			// The file.
};

// Status values of samples and streams, and of quick-API sounds.
#define SMP_DONE		2
#define SMP_PLAYING		4
#define SMP_STOPPED		8
#define QSTAT_DONE		1
#define QSTAT_LOADED	2
#define QSTAT_PLAYING	3

// File types AIL_file_type tells apart.
#define AILFILETYPE_UNKNOWN			0
#define AILFILETYPE_PCM_WAV			1
#define AILFILETYPE_ADPCM_WAV		2
#define AILFILETYPE_MPEG_L3_AUDIO	13

// The processing stage of a 2D sample a filter is set for.
#define DP_FILTER		1

// Decompression progress callback.
typedef INT (*MSSPROGRESS)( DWORD State, DWORD User );

/*-----------------------------------------------------------------------------
	Functions.
-----------------------------------------------------------------------------*/

// Start-up and shut-down.
char*			AIL_set_redist_directory( const char* Dir );
INT				AIL_quick_startup( INT UseDigital, INT UseMidi, DWORD Rate, INT Bits, INT Channels );
void			AIL_quick_handles( MSSDRIVER* Digital, void** Midi, void** Dls );
void			AIL_quick_shutdown();
char*			AIL_last_error();
void			AIL_set_digital_master_volume( MSSDRIVER Driver, INT Volume );

// Memory and sound data.
void*			AIL_mem_alloc_lock( DWORD Size );
void			AIL_mem_free_lock( void* Ptr );
INT				AIL_file_type( void* Data, DWORD Size );
INT				AIL_WAV_info( void* Data, MSSSOUNDINFO* Info );
INT				AIL_compress_ADPCM( MSSSOUNDINFO* Info, void** OutData, DWORD* OutSize );
INT				AIL_decompress_ADPCM( MSSSOUNDINFO* Info, void** OutData, DWORD* OutSize );
INT				AIL_decompress_ASI( void* Data, DWORD Size, const char* FileName, void** OutData, DWORD* OutSize, MSSPROGRESS Callback );

// Quick-API sounds.
MSSQUICK		AIL_quick_load_mem( void* Data, DWORD Size );
void			AIL_quick_unload( MSSQUICK Sound );
INT				AIL_quick_play( MSSQUICK Sound, DWORD LoopCount );
void			AIL_quick_halt( MSSQUICK Sound );
INT				AIL_quick_status( MSSQUICK Sound );
void			AIL_quick_set_volume( MSSQUICK Sound, INT Volume, INT Pan );
void			AIL_quick_set_speed( MSSQUICK Sound, INT Speed );
void			AIL_quick_set_ms_position( MSSQUICK Sound, INT Position );

// 2D samples and filters.
void			AIL_stop_sample( MSSSAMPLE Sample );
void			AIL_resume_sample( MSSSAMPLE Sample );
MSSPROVIDER		AIL_set_sample_processor( MSSSAMPLE Sample, INT Stage, MSSPROVIDER Provider );
void			AIL_set_filter_sample_preference( MSSSAMPLE Sample, const char* Name, const void* Value );
INT				AIL_enumerate_filters( MSSENUM* Next, MSSPROVIDER* Provider, char** Name );
MSSFILTERSTATE	AIL_open_filter( MSSPROVIDER Provider, MSSDRIVER Driver );

// Streams.
MSSSTREAM		AIL_open_stream( MSSDRIVER Driver, const char* FileName, INT StreamMem );
void			AIL_close_stream( MSSSTREAM Stream );
INT				AIL_stream_status( MSSSTREAM Stream );
INT				AIL_stream_playback_rate( MSSSTREAM Stream );
void			AIL_pause_stream( MSSSTREAM Stream, INT OnOff );
void			AIL_set_stream_loop_count( MSSSTREAM Stream, INT Count );
void			AIL_set_stream_ms_position( MSSSTREAM Stream, INT Position );
void			AIL_set_stream_volume( MSSSTREAM Stream, INT Volume );
void			AIL_set_stream_pan( MSSSTREAM Stream, INT Pan );

// 3D providers.
INT				AIL_enumerate_3D_providers( MSSENUM* Next, MSSPROVIDER* Provider, char** Name );
INT				AIL_open_3D_provider( MSSPROVIDER Provider );
void			AIL_close_3D_provider( MSSPROVIDER Provider );
INT				AIL_3D_room_type( MSSPROVIDER Provider );
void			AIL_set_3D_room_type( MSSPROVIDER Provider, INT RoomType );
void			AIL_set_3D_speaker_type( MSSPROVIDER Provider, INT SpeakerType );

// 3D samples.
MSS3DSAMPLE		AIL_allocate_3D_sample_handle( MSSPROVIDER Provider );
void			AIL_release_3D_sample_handle( MSS3DSAMPLE Sample );
DWORD			AIL_set_3D_sample_file( MSS3DSAMPLE Sample, void* Data );
void			AIL_set_3D_sample_loop_count( MSS3DSAMPLE Sample, DWORD Count );
void			AIL_set_3D_sample_loop_block( MSS3DSAMPLE Sample, INT Start, INT End );
void			AIL_set_3D_sample_offset( MSS3DSAMPLE Sample, DWORD Offset );
DWORD			AIL_3D_sample_length( MSS3DSAMPLE Sample );
DWORD			AIL_3D_sample_status( MSS3DSAMPLE Sample );
INT				AIL_3D_sample_playback_rate( MSS3DSAMPLE Sample );
void			AIL_set_3D_sample_playback_rate( MSS3DSAMPLE Sample, INT Rate );
void			AIL_set_3D_sample_volume( MSS3DSAMPLE Sample, INT Volume );
void			AIL_set_3D_sample_distances( MSS3DSAMPLE Sample, FLOAT Max, FLOAT Min );
void			AIL_set_3D_sample_effects_level( MSS3DSAMPLE Sample, FLOAT Level );
void			AIL_set_3D_sample_obstruction( MSS3DSAMPLE Sample, FLOAT Obstruction );
void			AIL_set_3D_position( MSS3DSAMPLE Object, FLOAT X, FLOAT Y, FLOAT Z );
void			AIL_set_3D_velocity_vector( MSS3DSAMPLE Object, FLOAT X, FLOAT Y, FLOAT Z );
void			AIL_resume_3D_sample( MSS3DSAMPLE Sample );
void			AIL_stop_3D_sample( MSS3DSAMPLE Sample );
void			AIL_end_3D_sample( MSS3DSAMPLE Sample );

#endif
