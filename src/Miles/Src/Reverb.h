/*=============================================================================
	Reverb.h: the room reverb of the Miles shim's second 3D provider
	(PLAN.md M84).

	The game names a room type for the zone the player is in: one of EAX
	2.0's 26 environments. Every 3D sample of the reverb provider sends
	part of itself (its zone's ZoneRoomFactor) here, and what comes out is
	mixed with the direct sound:
	  - early reflections, from taps on a delay line;
	  - a late tail, from a feedback delay network of 8 lines, its input
	    diffused by all-pass filters first, and a shelving filter in each
	    line's loop so that high frequencies die away sooner (or later).
	Changing the environment crossfades from the old reverb to the new one
	over about 50 ms, so that it doesn't click.

	This file has nothing of the engine's or miniaudio's: the shim wraps it
	in a node of miniaudio's graph, and a test can run it on its own.
=============================================================================*/

#ifndef _INC_DEFIANT_REVERB
#define _INC_DEFIANT_REVERB

#include <atomic>

//
// An environment's reverb, as EAX 2.0's listener properties describe it
// (Creative's EAX 2.0 guide, 1999). Levels are in millibels (hundredths of
// a decibel), times in seconds.
//
struct FReverbEnvironment
{
	const char*	Name;
	float		Size;				// The room's size, in meters.
	float		Diffusion;			// How dense the late echoes are, 0 to 1.
	int			Room;				// The level of all the reverb, reflections and tail.
	int			RoomHF;				// How much less of it there is at 5 kHz.
	float		DecayTime;			// The time the tail takes to fall by 60 dB.
	float		DecayHFRatio;		// That time at 5 kHz, as a part of DecayTime.
	int			Reflections;		// The early reflections' level, on top of Room.
	float		ReflectionsDelay;	// From the direct sound to the first reflection.
	int			Reverb;				// The tail's level, on top of Room.
	float		ReverbDelay;		// From the first reflection to the tail.
};

//
// An environment as Creative's EAX 1.0 guide lists it (Volume, Decay Time
// and Damping), and the size of room we give it (ReverbEnvironments.cpp).
//
struct FEaxPreset
{
	const char*	Name;
	float		Volume;		// The reverb's level, 0 to 1: 0.5 is Generic's.
	float		DecayTime;	// Seconds.
	float		Damping;	// The high frequencies' decay time over the rest's, 0 to 2.
	float		Size;		// Ours, in meters.
};

// The 26 environments, by EAX's numbers for them (the game's ZoneRoomType:
// 0 is Generic, 22 Underwater).
enum { REVERB_ENVIRONMENTS = 26 };
extern const FEaxPreset GEaxPresets[REVERB_ENVIRONMENTS];

// An environment's reverb, from its preset and EAX's defaults.
FReverbEnvironment MakeReverbEnvironment( int Index );

//
// One environment's reverb, running.
//
class FReverbCore
{
public:
	enum { LINES=8, DIFFUSERS=4, TAPS=8 };

	FReverbCore();
	~FReverbCore();

	// Makes the delay lines for a rate; returns 0 if there's no memory.
	bool Init( unsigned Rate );

	// Takes an environment's settings, and empties every line.
	void Configure( const FReverbEnvironment& Env );

	// Adds the reverb of Frames frames of mono input to stereo output.
	void Process( const float* In, float* OutLeft, float* OutRight, unsigned Frames, float Fade0, float FadeStep );

private:
	unsigned	SampleRate;

	// The input, delayed for the reflections and the tail, after the room's
	// high-frequency cut.
	float*		Input;
	unsigned	InputSize, InputPos;
	float		InputCut, InputCutState;

	// The early reflections: taps of Input.
	unsigned	TapDelay[TAPS];
	float		TapGainL[TAPS], TapGainR[TAPS];

	// The tail: diffusers, then the lines.
	unsigned	LateDelay;
	float*		Diffuser[DIFFUSERS];
	unsigned	DiffuserSize[DIFFUSERS], DiffuserPos[DIFFUSERS];
	float		DiffuserGain[DIFFUSERS];
	float*		Line[LINES];
	unsigned	LineSize[LINES], LinePos[LINES], LineMax;
	float		LineGain[LINES];	// Each pass's loss, for the decay time.
	float		LineShelf[LINES];	// Each loop's high-shelf: the level of the high frequencies, for their own decay time.
	float		LineCut;			// The low-pass the shelves are made with.
	float		LineCutState[LINES][2];	// Two shelves in a row, for a steeper loss.
	float		LateGain;

	void Free();
};

//
// The reverb the shim's node runs: the current environment, and the one it
// is fading from.
//
class FRoomReverb
{
public:
	FRoomReverb();

	bool Init( unsigned Rate );

	// Picks an environment from any thread; the audio thread fades to it.
	void SetEnvironment( int Index );
	int Environment() const { return Wanted.load(); }

	// Stereo (or mono, Channels 1) in, the reverb out, Frames at a time.
	void Process( const float* In, float* Out, unsigned Frames, unsigned Channels );

private:
	enum { MAX_BLOCK=512 };
	FReverbCore			Cores[2];
	int					Current;		// The core of the environment playing.
	int					CurrentEnv;		// Its environment, or -1 before the first.
	float				Fade;			// From the other core to Current, 0 to 1.
	float				FadeStep;
	std::atomic<int>	Wanted;
	float				Mono[MAX_BLOCK], Left[MAX_BLOCK], Right[MAX_BLOCK];
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
