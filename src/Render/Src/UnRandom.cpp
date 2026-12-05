/*=============================================================================
	UnRandom.cpp: the tables of random numbers that lighting effects use.
	RandomBases is new every tick; Randoms drifts towards it over a cycle.
=============================================================================*/

#include "Render.h"

/*-----------------------------------------------------------------------------
	FGlobalRandoms.
-----------------------------------------------------------------------------*/

class FGlobalRandoms : public FGlobalRandomsBase
{
public:
	void Init();
	void Exit();
	void Tick( FLOAT TimeSeconds );

private:
	static FLOAT RandomDeltas[N_RANDS];	// What Randoms gains per tick.
	static DWORD LastTicks;				// When Tick last ran.
};

FLOAT FGlobalRandomsBase::RandomBases[N_RANDS];
FLOAT FGlobalRandomsBase::Randoms[N_RANDS];
FLOAT FGlobalRandoms::RandomDeltas[N_RANDS];
DWORD FGlobalRandoms::LastTicks=0;

void FGlobalRandoms::Init()
{
	guard(FGlobalRandoms::Init);
	unguard;
}

void FGlobalRandoms::Exit()
{
	guard(FGlobalRandoms::Exit);
	unguard;
}

// Moves the tables on to the time given.
void FGlobalRandoms::Tick( FLOAT TimeSeconds )
{
	guard(FGlobalRandoms::Tick);
	DWORD Ticks = DWORD( TimeSeconds * 35.0 );

	int i;
	for( i=0; i<N_RANDS; i++ )
		RandomBases[i] = appFrand();

	if( ((DWORD)((Ticks - LastTicks) * RAND_CYCLE) < N_RANDS) && LastTicks )
	{
		// The entries whose turn it is get a new target.
		int End   = (Ticks     * RAND_CYCLE) & RAND_MASK;
		int Start = (LastTicks * RAND_CYCLE) & RAND_MASK;
		for( int n=Start; n!=End; n=(n+1) & RAND_MASK )
			RandomDeltas[n] = (RandomBases[n] - Randoms[n]) / ((INT)N_RANDS/RAND_CYCLE);

		// The others move on towards theirs.
		FLOAT Elapsed = (Ticks - LastTicks) & RAND_MASK;
		do
		{
			Randoms[End] += RandomDeltas[End] * Elapsed;
			End = (End+1) & RAND_MASK;
		}
		while( End != Start );
	}
	else
	{
		// The first tick, or one a whole cycle later: start over.
		for( i=0; i<N_RANDS; i++ )
		{
			Randoms     [i] = appFrand();
			RandomDeltas[i] = (RandomBases[i] - Randoms[i]) / ((INT)N_RANDS/RAND_CYCLE);
		}
	}

	for( i=0; i<N_RANDS; i++ )
		Randoms[i] = Clamp( Randoms[i], 0.f, 1.f );

	LastTicks = Ticks;
	unguard;
}

/*-----------------------------------------------------------------------------
	The instance.
-----------------------------------------------------------------------------*/

static FGlobalRandoms GRandomsInstance;
FGlobalRandomsBase* GRandoms = &GRandomsInstance;

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
