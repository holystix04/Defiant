/*=============================================================================
	UnAudio.cpp: Sounds, music and the wave data inside them.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	FSoundData.
-----------------------------------------------------------------------------*/

//
// Bring the sound into memory and hand it to the audio subsystem. With low
// sound quality set, the wave is shrunk on the way.
//
void FSoundData::Load()
{
	guard(FSoundData::Load);
	UBOOL Loaded = SavedPos>0;
	TLazyArray<BYTE>::Load();
	if( Loaded )
	{
		Owner->Duration = GetPeriod();

		UBOOL LowQuality = 0;
		GConfig->GetBool( TEXT("Miles.MilesAudioSubsystem"), TEXT("LowSoundQuality"), LowQuality );
		if( LowQuality && !GIsEditor )
		{
			FWaveModInfo WaveInfo;
			if( WaveInfo.ReadWaveInfo(*this) && WaveInfo.SampleDataSize>4 )
			{
				// Only the rate is halved; low rates stay as they are.
				if( *WaveInfo.pSamplesPerSec >= 22050 )
					WaveInfo.HalveData();
				WaveInfo.UpdateWaveData( *this );
			}
		}

		Owner->OriginalSize = Num();
		if( USound::Audio && !GIsEditor )
			USound::Audio->RegisterSound( Owner );
		GSoundMem += Owner->OriginalSize;
	}
	unguard;
}

//
// Length of the sound in seconds.
//
FLOAT FSoundData::GetPeriod()
{
	TLazyArray<BYTE>::Load();

	FLOAT Period = 0.f;
	FWaveModInfo WaveInfo;
	if( WaveInfo.ReadWaveInfo(*this) )
	{
		INT DurDiv = *WaveInfo.pChannels * *WaveInfo.pBitsPerSample * *WaveInfo.pSamplesPerSec;
		if( DurDiv )
			Period = *WaveInfo.pWaveDataSize * 8.f / (FLOAT)DurDiv;
	}
	return Period;
}

/*-----------------------------------------------------------------------------
	USound.
-----------------------------------------------------------------------------*/

UAudioSubsystem* USound::Audio = NULL;

void USound::Serialize( FArchive& Ar )
{
	guard(USound::Serialize);
	Super::Serialize( Ar );
	Ar << FileType;
	if( Ar.IsLoading() || Ar.IsSaving() )
		Ar << Data;
	else
		Ar.CountBytes( Data.Num(), Data.Num() );
	unguard;
}

void USound::Destroy()
{
	guard(USound::Destroy);
	GSoundMem -= OriginalSize;
	if( Audio )
		Audio->UnregisterSound( this );
	Super::Destroy();
	unguard;
}

void USound::PostLoad()
{
	guard(USound::PostLoad);
	Super::PostLoad();
	unguard;
}

IMPLEMENT_CLASS(USound);

/*-----------------------------------------------------------------------------
	FWaveModInfo.
-----------------------------------------------------------------------------*/

//
// Find the wave's chunks and point at their fields.
// Returns 0 when a needed chunk is missing.
//
UBOOL FWaveModInfo::ReadWaveInfo( TArray<BYTE>& WavData )
{
	guard(FWaveModInfo::ReadWaveInfo);

	// Some of the retail sounds are only a few bytes, too few for a header.
	if( WavData.Num() < (INT)sizeof(FRiffWaveHeader) )
		return 0;
	FRiffWaveHeader* RiffHdr = (FRiffWaveHeader*)&WavData(0);
	WaveDataEnd = &WavData(0) + WavData.Num();
	if( RiffHdr->wID != mmioFOURCC('W','A','V','E') )
		return 0;
	pMasterSize = &RiffHdr->ChunkLen;

	// The format.
	FRiffChunkOld* Chunk = (FRiffChunkOld*)&WavData(3*sizeof(DWORD));
	while( (BYTE*)Chunk+8<WaveDataEnd && Chunk->ChunkID!=mmioFOURCC('f','m','t',' ') )
		Chunk = (FRiffChunkOld*)((BYTE*)Chunk + Pad16Bit(Chunk->ChunkLen) + 8);
	if( (BYTE*)Chunk+8>WaveDataEnd || Chunk->ChunkID != mmioFOURCC('f','m','t',' ') )
		return 0;
	FFormatChunk* Format = (FFormatChunk*)((BYTE*)Chunk + 8);
	pBitsPerSample  = &Format->wBitsPerSample;
	pSamplesPerSec  = &Format->nSamplesPerSec;
	pAvgBytesPerSec = &Format->nAvgBytesPerSec;
	pBlockAlign     = &Format->nBlockAlign;
	pChannels       = &Format->nChannels;

	// The samples.
	Chunk = (FRiffChunkOld*)&WavData(3*sizeof(DWORD));
	while( (BYTE*)Chunk+8<WaveDataEnd && Chunk->ChunkID!=mmioFOURCC('d','a','t','a') )
		Chunk = (FRiffChunkOld*)((BYTE*)Chunk + Pad16Bit(Chunk->ChunkLen) + 8);
	if( (BYTE*)Chunk+8>WaveDataEnd || Chunk->ChunkID != mmioFOURCC('d','a','t','a') )
		return 0;
	SampleDataStart  = (BYTE*)Chunk + 8;
	pWaveDataSize    = &Chunk->ChunkLen;
	SampleDataSize   = Chunk->ChunkLen;
	OldBitsPerSample = *pBitsPerSample;
	SampleDataEnd    = SampleDataStart + SampleDataSize;
	NewDataSize      = SampleDataSize;

	// The loops, if there are any.
	Chunk = (FRiffChunkOld*)&WavData(3*sizeof(DWORD));
	while( (BYTE*)Chunk+8<WaveDataEnd && Chunk->ChunkID!=mmioFOURCC('s','m','p','l') )
		Chunk = (FRiffChunkOld*)((BYTE*)Chunk + Pad16Bit(Chunk->ChunkLen) + 8);
	if( (BYTE*)Chunk+8<WaveDataEnd && Chunk->ChunkID==mmioFOURCC('s','m','p','l') )
	{
		FSampleChunk* Samples = (FSampleChunk*)((BYTE*)Chunk + 8);
		SampleLoopsNum = Samples->cSampleLoops;
		pSampleLoop    = (FSampleLoop*)((BYTE*)Samples + sizeof(FSampleChunk));
	}
	return 1;
	unguard;
}

//
// After the samples shrank: correct the header, move up what follows the
// samples, and drop the bytes left over.
//
UBOOL FWaveModInfo::UpdateWaveData( TArray<BYTE>& WavData )
{
	guard(FWaveModInfo::UpdateWaveData);
	if( NewDataSize < SampleDataSize )
	{
		DWORD Delta = Pad16Bit(SampleDataSize) - Pad16Bit(NewDataSize);

		*pWaveDataSize   = NewDataSize;
		*pMasterSize    -= Delta;
		*pBlockAlign     = (*pBitsPerSample >> 3) * *pChannels;
		*pAvgBytesPerSec = *pBlockAlign * *pSamplesPerSec;

		// Loop points are in samples.
		if( SampleLoopsNum )
		{
			FSampleLoop* Loop = pSampleLoop;
			DWORD Divisor = *pBitsPerSample * SampleDataSize / NewDataSize;
			for( INT i=0; i<SampleLoopsNum; i++ )
			{
				Loop->dwStart = OldBitsPerSample * Loop->dwStart / Divisor;
				Loop->dwEnd   = OldBitsPerSample * Loop->dwEnd   / Divisor;
				Loop++;
			}
		}

		// Move the chunks behind the samples.
		BYTE* NewEnd = SampleDataEnd - Delta;
		for( INT i=0; i<WaveDataEnd-SampleDataEnd; i++ )
			NewEnd[i] = SampleDataEnd[i];
		WavData.Remove( WavData.Num()-Delta, Delta );
	}
	return 1;
	unguard;
}

//
// From 16 to 8 bits at half the rate, carrying the rounding error along.
//
void FWaveModInfo::HalveReduce16to8()
{
	guard(FWaveModInfo::HalveReduce16to8);

	DWORD Words = SampleDataSize >> 1;
	INT Wanted, Out;
	INT Error = 0;
	DWORD Count = Words >> 1;
	INT Prev  = ((SWORD*)SampleDataStart)[0];
	INT Cur, Next;
	BYTE* Samples = SampleDataStart;
	for( DWORD i=0; i<Count; i++ )
	{
		Cur      = ((SWORD*)Samples)[i*2];
		Next     = ((SWORD*)Samples)[i*2+1];
		INT Sum  = 0x20000 + Prev + Cur + Cur + Next;
		Prev     = Next;
		Wanted   = Error + Sum;
		Out      = (Wanted + 0x200) & 0xfffffc00;
		if( Out > 0x3fc00 )
			Out = 0x3fc00;
		Samples[i] = (BYTE)(Out >> 10);
		Error    = Wanted - Out;
	}
	NewDataSize     = Count;
	*pBitsPerSample = 8;
	*pSamplesPerSec = *pSamplesPerSec >> 1;
	NoiseGate       = true;
	unguard;
}

//
// From 16 to 8 bits.
//
void FWaveModInfo::Reduce16to8()
{
	guard(FWaveModInfo::Reduce16to8);

	DWORD Count = SampleDataSize >> 1;
	INT Wanted, Out;
	INT Error = 0;
	BYTE* Samples = SampleDataStart;
	for( DWORD i=0; i<Count; i++ )
	{
		Wanted = Error + 0x8000 + ((SWORD*)Samples)[i];
		Out    = (Wanted + 0x7f) & 0xffffff00;
		if( Out > 0xff00 )
			Out = 0xff00;
		Samples[i] = Out >> 8;
		Error  = Wanted - Out;
	}
	NewDataSize     = Count;
	*pBitsPerSample = 8;
	NoiseGate       = true;
	unguard;
}

//
// Halve the rate.
//
void FWaveModInfo::HalveData()
{
	guard(FWaveModInfo::HalveData);
	if( *pBitsPerSample == 16 )
	{
		INT Wanted, Out;
		INT Error = 0;
		DWORD Count = (SampleDataSize >> 1) >> 1;
		INT Prev = ((SWORD*)SampleDataStart)[0];
		INT Cur, Next;
		BYTE* Samples = SampleDataStart;
		for( DWORD i=0; i<Count; i++ )
		{
			Cur      = ((SWORD*)Samples)[i*2];
			Next     = ((SWORD*)Samples)[i*2+1];
			INT Sum  = 0x20000 + Prev + Cur + Cur + Next;
			Prev     = Next;
			Wanted   = Error + Sum;
			Out      = (Wanted + 2) & 0x3fffc;
			if( Out > 0x3fffc )
				Out = 0x3fffc;
			((SWORD*)Samples)[i] = (Out >> 2) - 0x8000;
			Error    = Wanted - Out;
		}
		NewDataSize     = Count * 2;
		*pSamplesPerSec = *pSamplesPerSec >> 1;
	}
	else if( *pBitsPerSample == 8 )
	{
		INT Wanted, Out;
		INT Error = 0;
		DWORD Count = SampleDataSize >> 1;
		BYTE* Samples = SampleDataStart;
		INT Prev = Samples[0];
		INT Cur, Next;
		for( DWORD i=0; i<Count; i++ )
		{
			Cur      = Samples[i*2];
			Next     = Samples[i*2+1];
			INT Sum  = Prev + Cur + Cur + Next;
			Prev     = Next;
			Wanted   = Error + Sum;
			Out      = (Wanted + 2) & 0x3fc;
			if( Out > 0x3fc )
				Out = 0x3fc;
			Samples[i] = (BYTE)(Out >> 2);
			Error    = Wanted - Out;
		}
		NewDataSize     = Count;
		*pSamplesPerSec = *pSamplesPerSec >> 1;
	}
	unguard;
}

//
// Silence the quiet stretches of an 8-bit wave.
//
void FWaveModInfo::NoiseGateFilter()
{
	guard(FWaveModInfo::NoiseGateFilter);

	BYTE* Samples = SampleDataStart;
	INT   Count   = *pWaveDataSize;
	INT   MinOff  = 860 * (*pSamplesPerSec / 11025);
	INT   Level   = 18;
	INT   MinOn   = 32 * (*pSamplesPerSec / 11025);
	INT   Start   = 0;
	INT   End     = 0;

	for( INT i=0; i<Count; i++ )
	{
		// A short burst doesn't end a quiet stretch.
		UBOOL Loud;
		if( Abs(Samples[i]-128) >= Level )
		{
			Loud = true;
			if( Start > 0 )
			{
				if( i-Start < MinOn )
					Loud = false;
			}
		}
		else Loud = false;

		if( Start == 0 )
		{
			if( !Loud )
				Start = i;
		}
		else if( (End==0 && Loud) || i==Count-1 )
		{
			End = i;
			if( End-Start >= MinOff )
			{
				for( INT j=Start; j<End; j++ )
					Samples[j] = 128;
			}
			Start = 0;
			End   = 0;
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	UMusic.
-----------------------------------------------------------------------------*/

UAudioSubsystem* UMusic::Audio = NULL;

void UMusic::Serialize( FArchive& Ar )
{
	guard(UMusic::Serialize);
	Super::Serialize( Ar );
	Ar << FileType;
	if( Ar.IsLoading() || Ar.IsSaving() )
	{
		Ar << Data;
		if( Ar.IsLoading() )
			OriginalSize = Data.Num();
	}
	else Ar.CountBytes( OriginalSize, OriginalSize );
	unguard;
}

void UMusic::Destroy()
{
	guard(UMusic::Destroy);
	if( Audio )
		Audio->UnregisterMusic( this );
	Super::Destroy();
	unguard;
}

void UMusic::PostLoad()
{
	guard(UMusic::PostLoad);
	Super::PostLoad();
	unguard;
}

IMPLEMENT_CLASS(UMusic);

/*-----------------------------------------------------------------------------
	UAudioSubsystem.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UAudioSubsystem);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
