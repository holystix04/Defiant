/*=============================================================================
	Reverb.cpp: the room reverb of the Miles shim's second 3D provider
	(Reverb.h, PLAN.md M84).
=============================================================================*/

#include "Reverb.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/*-----------------------------------------------------------------------------
	The shape of the reverb.
-----------------------------------------------------------------------------*/

// The rate the lengths below are given at.
static const float BaseRate = 44100.f;

// The size of room the lengths below are for: EAX's default.
static const float BaseSize = 7.5f;

// How far the room's size stretches or shrinks the lines and taps.
static const float MinScale = 0.25f, MaxScale = 3.f;

// The feedback lines' lengths, in samples: far enough from each other's
// multiples that their echoes don't line up.
static const unsigned BaseLines[FReverbCore::LINES] = { 1031, 1327, 1523, 1801, 2063, 2333, 2621, 2903 };

// The diffusers' lengths, in samples, and how much of their gain the
// environment's diffusion gives.
static const unsigned BaseDiffusers[FReverbCore::DIFFUSERS] = { 142, 107, 379, 277 };
static const float MaxDiffusion = 0.7f;

// The early reflections: when each comes after the first, in seconds for a
// room of BaseSize, and how strong it is, on each side.
static const float TapTimes[FReverbCore::TAPS] = { 0.f, 0.0029f, 0.0061f, 0.0097f, 0.0131f, 0.0173f, 0.0211f, 0.0257f };
static const float TapDecay = 0.82f;
static const float TapOtherSide = 0.55f;

// The longest delays an environment may ask for (EAX 2.0's maxima).
static const float MaxReflectionsDelay = 0.3f, MaxReverbDelay = 0.1f;

// High-frequency levels and decay are given at this frequency.
static const float ReferenceHF = 5000.f;

// The loops' shelves pass what is below this whole, and set the level of
// what is above it. As in EAX 2.0, the decay time is the low frequencies',
// which the shelves pass whole, and the high frequencies' decay time is
// for ReferenceHF.
static const float ShelfCorner = 3000.f;

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

static float FromMillibels( float Level )
{
	return powf( 10.f, Level / 2000.f );
}

static float ClampF( float V, float Lo, float Hi )
{
	return V<Lo ? Lo : V>Hi ? Hi : V;
}

//
// The coefficient of a one-pole low-pass filter, y = (1-a) x + a y', that
// passes low frequencies whole and Gain of ReferenceHF.
//
static float LowPassFor( float Gain, unsigned Rate )
{
	Gain = Gain<0.f ? 0.f : Gain;
	if( Gain>=1.f )
		return 0.f;
	Gain = ClampF( Gain, 0.001f, 1.f );
	float W = ClampF( 2.f * 3.14159265f * ReferenceHF / Rate, 0.01f, 0.9f * 3.14159265f );
	float C = cosf( W );

	// |H|^2 = (1-a)^2 / (1 - 2ac + a^2) = Gain^2, a quadratic in a whose
	// roots multiply to 1: the one below 1 is the filter.
	float G2 = Gain * Gain;
	float A  = G2 - 1.f;
	float B  = 2.f * (1.f - G2 * C);
	float D  = B*B - 4.f*A*A;
	if( D<0.f )
		return 0.f;
	float Root1 = (-B + sqrtf(D)) / (2.f*A);
	float Root2 = (-B - sqrtf(D)) / (2.f*A);
	float Result = (Root1>=0.f && Root1<1.f) ? Root1 : Root2;
	return ClampF( Result, 0.f, 0.999f );
}

//
// A high-shelf, S + (1-S) LP(z), made from a one-pole low-pass of
// coefficient Cut: low frequencies pass whole, and S sets what is left of
// the highs. ShelfLevel is its gain at a frequency; ShelfFor returns the S
// that makes its gain at ReferenceHF Gain.
//
static float ShelfLevel( float S, float Cut, float Frequency, unsigned Rate )
{
	// The low-pass, (1-a) / (1 - a e^-jw).
	float W  = ClampF( 2.f * 3.14159265f * Frequency / Rate, 0.001f, 0.9f * 3.14159265f );
	float Dr = 1.f - Cut * cosf( W ), Di = Cut * sinf( W );
	float Den = Dr*Dr + Di*Di;
	float Lr = (1.f - Cut) * Dr / Den, Li = -(1.f - Cut) * Di / Den;
	float R = S + (1.f - S) * Lr, I = (1.f - S) * Li;
	return sqrtf( R*R + I*I );
}

static float ShelfFor( float Gain, float Cut, unsigned Rate )
{
	// The gain rises with S, from the least it can be (a little below 0)
	// to above 1.
	auto Level = [&]( float S ) { return ShelfLevel( S, Cut, ReferenceHF, Rate ); };
	float Lo = -0.95f, Hi = 4.f;
	for( float S=-0.95f; S<1.f; S+=0.05f )
		if( Level(S)<Level(Lo) )
			Lo = S;
	if( Gain<=Level(Lo) )
		return Lo;
	if( Gain>=Level(Hi) )
		return Hi;
	for( int i=0; i<40; i++ )
	{
		float Mid = 0.5f * (Lo + Hi);
		if( Level(Mid)<Gain )
			Lo = Mid;
		else
			Hi = Mid;
	}
	return 0.5f * (Lo + Hi);
}

/*-----------------------------------------------------------------------------
	FReverbCore.
-----------------------------------------------------------------------------*/

FReverbCore::FReverbCore()
:	SampleRate( 0 ), Input( NULL ), InputSize( 0 ), InputPos( 0 ), InputCut( 0.f ), InputCutState( 0.f )
,	LateDelay( 0 ), LineMax( 0 ), LateGain( 0.f )
{
	for( int i=0; i<DIFFUSERS; i++ )
		Diffuser[i] = NULL, DiffuserSize[i] = DiffuserPos[i] = 0;
	for( int i=0; i<LINES; i++ )
		Line[i] = NULL, LineSize[i] = LinePos[i] = 0, LineGain[i] = LineShelf[i] = LineCutState[i][0] = LineCutState[i][1] = 0.f;
	LineCut = 0.f;
	for( int i=0; i<TAPS; i++ )
		TapDelay[i] = 0, TapGainL[i] = TapGainR[i] = 0.f;
}

FReverbCore::~FReverbCore()
{
	Free();
}

void FReverbCore::Free()
{
	free( Input );
	Input = NULL;
	for( int i=0; i<DIFFUSERS; i++ )
		free( Diffuser[i] ), Diffuser[i] = NULL;
	for( int i=0; i<LINES; i++ )
		free( Line[i] ), Line[i] = NULL;
}

bool FReverbCore::Init( unsigned Rate )
{
	Free();
	SampleRate = Rate;
	float RateScale = Rate / BaseRate;

	// The input keeps enough for the latest reflection and the tail's start.
	InputSize = (unsigned)((MaxReflectionsDelay + MaxReverbDelay + TapTimes[TAPS-1]*MaxScale) * Rate) + 2;
	Input = (float*)calloc( InputSize, sizeof(float) );
	bool Ok = Input!=NULL;
	for( int i=0; i<DIFFUSERS; i++ )
	{
		DiffuserSize[i] = (unsigned)(BaseDiffusers[i] * RateScale) + 1;
		Diffuser[i] = (float*)calloc( DiffuserSize[i], sizeof(float) );
		Ok = Ok && Diffuser[i];
	}
	LineMax = (unsigned)(BaseLines[LINES-1] * MaxScale * RateScale) + 1;
	for( int i=0; i<LINES; i++ )
	{
		Line[i] = (float*)calloc( LineMax, sizeof(float) );
		Ok = Ok && Line[i];
	}
	if( !Ok )
		Free();
	return Ok;
}

void FReverbCore::Configure( const FReverbEnvironment& Env )
{
	if( !Input )
		return;
	float Rate      = (float)SampleRate;
	float Scale     = ClampF( Env.Size / BaseSize, MinScale, MaxScale );
	float RateScale = Rate / BaseRate;
	float Decay     = ClampF( Env.DecayTime, 0.1f, 20.f );
	float DecayHF   = Decay * ClampF( Env.DecayHFRatio, 0.1f, 2.f );

	// Start empty.
	memset( Input, 0, InputSize * sizeof(float) );
	InputPos = 0;
	InputCutState = 0.f;
	for( int i=0; i<DIFFUSERS; i++ )
	{
		memset( Diffuser[i], 0, DiffuserSize[i] * sizeof(float) );
		DiffuserPos[i] = 0;
	}

	// The whole room's high frequencies, cut on the way in.
	InputCut = LowPassFor( FromMillibels( (float)Env.RoomHF ), SampleRate );

	// The early reflections, each side's taps together as loud as the
	// environment's reflections.
	float First = ClampF( Env.ReflectionsDelay, 0.f, MaxReflectionsDelay );
	float Reflections = FromMillibels( (float)(Env.Room + Env.Reflections) );
	float SumL = 0.f, SumR = 0.f;
	for( int i=0; i<TAPS; i++ )
	{
		TapDelay[i] = (unsigned)((First + TapTimes[i] * Scale) * Rate);
		if( TapDelay[i]>=InputSize )
			TapDelay[i] = InputSize - 1;
		float Gain = powf( TapDecay, (float)i );
		TapGainL[i] = Gain * ((i & 1) ? TapOtherSide : 1.f);
		TapGainR[i] = Gain * ((i & 1) ? 1.f : TapOtherSide);
		SumL += TapGainL[i] * TapGainL[i];
		SumR += TapGainR[i] * TapGainR[i];
	}
	for( int i=0; i<TAPS; i++ )
	{
		TapGainL[i] *= Reflections / sqrtf( SumL );
		TapGainR[i] *= Reflections / sqrtf( SumR );
	}

	// The tail: from the first reflection on by the reverb delay, diffused
	// as much as the environment asks.
	LateDelay = (unsigned)((First + ClampF( Env.ReverbDelay, 0.f, MaxReverbDelay )) * Rate);
	if( LateDelay>=InputSize )
		LateDelay = InputSize - 1;
	// Each diffuser rings for a while itself, whatever the frequency: no
	// longer than a quarter of the shorter decay time, so that a room whose
	// highs die fast still sounds so.
	for( int i=0; i<DIFFUSERS; i++ )
	{
		float Most = powf( 10.f, -3.f * DiffuserSize[i] / Rate / (0.25f * DecayHF<Decay ? 0.25f * DecayHF : 0.25f * Decay) );
		DiffuserGain[i] = fminf( MaxDiffusion * ClampF( Env.Diffusion, 0.f, 1.f ), Most );
	}

	// Each line loses, each time round, what the decay time asks for its
	// length, and its two shelves take more off the high frequencies, or
	// less, as far as their own decay time asks. No frequency may come back
	// louder than it went round.
	LineCut = expf( -2.f * 3.14159265f * ShelfCorner / Rate );
	for( int i=0; i<LINES; i++ )
	{
		unsigned Length = (unsigned)(BaseLines[i] * Scale * RateScale);
		LineSize[i] = Length<16 ? 16 : Length>LineMax ? LineMax : Length;
		memset( Line[i], 0, LineMax * sizeof(float) );
		LinePos[i] = 0;
		LineCutState[i][0] = LineCutState[i][1] = 0.f;
		float Seconds = LineSize[i] / Rate;
		float Gain   = powf( 10.f, -3.f * Seconds / Decay );
		float GainHF = powf( 10.f, -3.f * Seconds / DecayHF );
		LineShelf[i] = ShelfFor( sqrtf( GainHF / Gain ), LineCut, SampleRate );
		LineGain[i]  = Gain;
		float Most = LineGain[i] * (LineShelf[i]>1.f ? LineShelf[i] * LineShelf[i] : 1.f);
		if( Most>0.999f )
			LineGain[i] *= 0.999f / Most;
	}

	// The tail's level: half the lines go to each side.
	LateGain = FromMillibels( (float)(Env.Room + Env.Reverb) ) / sqrtf( (float)LINES / 2.f );
}

void FReverbCore::Process( const float* In, float* OutLeft, float* OutRight, unsigned Frames, float Fade0, float FadeStep )
{
	if( !Input )
		return;
	static const float InjectGain = 1.f / sqrtf( (float)LINES );
	static const float Mix = 2.f / (float)LINES;
	for( unsigned n=0; n<Frames; n++ )
	{
		float Fade = ClampF( Fade0 + FadeStep * n, 0.f, 1.f );

		// The input, its high frequencies cut, into the delay.
		InputCutState = (1.f - InputCut) * In[n] + InputCut * InputCutState;
		Input[InputPos] = InputCutState;

		// The early reflections.
		float Left = 0.f, Right = 0.f;
		for( int i=0; i<TAPS; i++ )
		{
			unsigned At = InputPos>=TapDelay[i] ? InputPos - TapDelay[i] : InputPos + InputSize - TapDelay[i];
			Left  += TapGainL[i] * Input[At];
			Right += TapGainR[i] * Input[At];
		}

		// The tail's input, diffused by all-pass filters.
		unsigned LateAt = InputPos>=LateDelay ? InputPos - LateDelay : InputPos + InputSize - LateDelay;
		float Late = Input[LateAt];
		for( int i=0; i<DIFFUSERS; i++ )
		{
			float Delayed = Diffuser[i][DiffuserPos[i]];
			float Out = Delayed - DiffuserGain[i] * Late;
			Diffuser[i][DiffuserPos[i]] = Late + DiffuserGain[i] * Out;
			Late = Out;
			if( ++DiffuserPos[i]==DiffuserSize[i] )
				DiffuserPos[i] = 0;
		}

		// The lines: each one's output, shelved and lessened, mixed with
		// the others' by a Householder reflection (lossless, so the decay is
		// the lines' own), and fed back with the input.
		float Outs[LINES], Back[LINES], Sum = 0.f;
		for( int i=0; i<LINES; i++ )
		{
			Outs[i] = Line[i][LinePos[i]];
			float Shelved = Outs[i];
			for( int j=0; j<2; j++ )
			{
				LineCutState[i][j] = (1.f - LineCut) * Shelved + LineCut * LineCutState[i][j];
				Shelved = LineShelf[i] * Shelved + (1.f - LineShelf[i]) * LineCutState[i][j];
			}
			Back[i] = LineGain[i] * Shelved;
			Sum += Back[i];
		}
		for( int i=0; i<LINES; i++ )
		{
			float Sign = (i & 2) ? -1.f : 1.f;
			Line[i][LinePos[i]] = Back[i] - Mix * Sum + Sign * InjectGain * Late;
			if( ++LinePos[i]>=LineSize[i] )
				LinePos[i] = 0;
		}
		Left  += LateGain * (Outs[0] - Outs[2] + Outs[4] - Outs[6]);
		Right += LateGain * (Outs[1] - Outs[3] + Outs[5] - Outs[7]);

		OutLeft[n]  += Fade * Left;
		OutRight[n] += Fade * Right;
		if( ++InputPos==InputSize )
			InputPos = 0;
	}
}

/*-----------------------------------------------------------------------------
	FRoomReverb.
-----------------------------------------------------------------------------*/

FRoomReverb::FRoomReverb()
:	Current( 0 ), CurrentEnv( -1 ), Fade( 1.f ), FadeStep( 0.f ), Wanted( -1 )
{}

bool FRoomReverb::Init( unsigned Rate )
{
	FadeStep = 1.f / (0.05f * Rate);
	return Cores[0].Init( Rate ) && Cores[1].Init( Rate );
}

void FRoomReverb::SetEnvironment( int Index )
{
	if( Index>=0 && Index<REVERB_ENVIRONMENTS )
		Wanted.store( Index );
}

void FRoomReverb::Process( const float* In, float* Out, unsigned Frames, unsigned Channels )
{
	while( Frames )
	{
		// A new environment starts on the other core, empty, and fades in
		// as the old one fades out; one that comes during a fade waits for
		// it to end.
		int Want = Wanted.load();
		if( Want>=0 && Want!=CurrentEnv && Fade>=1.f )
		{
			FReverbEnvironment Env = MakeReverbEnvironment( Want );
			if( CurrentEnv<0 )
				Cores[Current].Configure( Env );
			else
			{
				Current = 1 - Current;
				Cores[Current].Configure( Env );
				Fade = 0.f;
			}
			CurrentEnv = Want;
		}

		unsigned Count = Frames<MAX_BLOCK ? Frames : MAX_BLOCK;
		for( unsigned n=0; n<Count; n++ )
		{
			float Sum = 0.f;
			for( unsigned c=0; c<Channels; c++ )
				Sum += In[n*Channels + c];
			Mono[n]  = Sum / Channels;
			Left[n]  = 0.f;
			Right[n] = 0.f;
		}
		if( CurrentEnv>=0 )
		{
			Cores[Current].Process( Mono, Left, Right, Count, Fade, FadeStep );
			if( Fade<1.f )
				Cores[1-Current].Process( Mono, Left, Right, Count, 1.f - Fade, -FadeStep );
			Fade = ClampF( Fade + FadeStep * Count, 0.f, 1.f );
		}
		for( unsigned n=0; n<Count; n++ )
		{
			if( Channels==1 )
				Out[n] = 0.5f * (Left[n] + Right[n]);
			else
			{
				Out[n*Channels]   = Left[n];
				Out[n*Channels+1] = Right[n];
				for( unsigned c=2; c<Channels; c++ )
					Out[n*Channels + c] = 0.f;
			}
		}
		In     += Count * Channels;
		Out    += Count * Channels;
		Frames -= Count;
	}
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
