/*=============================================================================
	AStatLog.cpp: game statistics logging.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(AMutator);

/*-----------------------------------------------------------------------------
	AStatLog.
-----------------------------------------------------------------------------*/

// Runs the local batcher on the local log.
void AStatLog::execExecuteLocalLogBatcher( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execExecuteLocalLogBatcher);
	P_FINISH;
	appCreateProc( *LocalBatcherURL, *Level->Game->LocalLogFileName );
	unguardexec;
}

// The same, without asking.
void AStatLog::execExecuteSilentLogBatcher( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execExecuteSilentLogBatcher);
	P_FINISH;
	FString Parms = FString::Printf( TEXT("-b false %s"), *Level->Game->LocalLogFileName );
	appCreateProc( *LocalBatcherURL, *Parms );
	unguardexec;
}

// Runs the batcher on the log directory, both as the defaults have them.
void AStatLog::execBatchLocal( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execBatchLocal);
	P_FINISH;
	appCreateProc( *((AStatLog*)GetClass()->GetDefaultObject())->LocalBatcherURL, *((AStatLog*)GetClass()->GetDefaultObject())->LocalLogDir );
	unguardexec;
}

void AStatLog::execBrowseRelativeLocalURL( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execBrowseRelativeLocalURL);
	P_GET_STR(URL);
	P_FINISH;
	appLaunchURL( *(GFileManager->GetDefaultDirectory() * URL) );
	unguardexec;
}

void AStatLog::execExecuteWorldLogBatcher( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execExecuteWorldLogBatcher);
	P_FINISH;
	appCreateProc( *WorldBatcherURL, *WorldBatcherParams );
	unguardexec;
}

// Logs the game's class, from here so a script can't lie about it.
void AStatLog::execInitialCheck( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execInitialCheck);
	P_GET_OBJECT(AGameInfo,Game);
	P_FINISH;
	eventLogGameSpecial( TEXT("GameClass"), Game->GetClass()->GetFullName() );
	unguardexec;
}

void AStatLog::execLogMutator( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execInitialCheck);
	P_GET_OBJECT(AMutator,Mutator);
	P_FINISH;
	eventLogGameSpecial( TEXT("GameMutator"), Mutator->GetClass()->GetFullName() );
	unguardexec;
}

void AStatLog::execGetGMTRef( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execGetGMTRef);
	P_FINISH;
	*(FString*)Result = appGetGMTRef();
	unguardexec;
}

void AStatLog::execGetMapFileName( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLog::execGetMapFileName);
	P_FINISH;
	*(FString*)Result = XLevel->URL.Map;
	unguardexec;
}

/*-----------------------------------------------------------------------------
	AStatLogFile.
-----------------------------------------------------------------------------*/

void AStatLogFile::execOpenLog( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execOpenLog);
	P_FINISH;
	GFileManager->MakeDirectory( TEXT("..\\Logs") );
	LogAr = (UPTRINT)GFileManager->CreateFileWriter( *StatLogFile, FILEWRITE_EvenIfReadOnly );
	if( bWorld )
	{
		Context = (UPTRINT)new FMD5Context;
		appMD5Init( (FMD5Context*)Context );
	}
	unguardexec;
}

// Closes the log and gives it its final name.
void AStatLogFile::execCloseLog( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execCloseLog);
	P_FINISH;
	if( Context )
		delete (FMD5Context*)Context;
	Context = 0;
	if( LogAr )
		delete (FArchive*)LogAr;
	LogAr = 0;
	GFileManager->Move( *StatLogFinal, *StatLogFile );
	unguardexec;
}

// Counts a line into the checksum.
void AStatLogFile::execWatermark( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execWatermark);
	P_GET_STR(EventString);
	P_FINISH;
	EventString += TEXT("\r\n");
	appMD5Update( (FMD5Context*)Context, (BYTE*)*EventString, EventString.Len()*sizeof(TCHAR) );
	unguardexec;
}

// The log's checksum, seeded with a secret, as hexadecimal.
void AStatLogFile::execGetChecksum( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execGetChecksum);
	P_GET_STR_REF(Checksum);
	P_FINISH;
	BYTE Secret[16];
	Secret[ 0] = 'M';
	Secret[ 5] = 'p';
	Secret[ 2] = 'y';
	Secret[ 3] = 'f';
	Secret[ 1] = '4';
	Secret[11] = 'd';
	Secret[ 7] = '9';
	Secret[ 4] = 'G';
	Secret[12] = 'D';
	Secret[ 6] = '6';
	Secret[ 9] = 'e';
	Secret[10] = 'J';
	Secret[14] = '1';
	Secret[15] = 'q';
	Secret[ 8] = 'k';
	Secret[13] = 'V';
	BYTE Digest[16];
	appMD5Update( (FMD5Context*)Context, Secret, 16 );
	appMD5Final( Digest, (FMD5Context*)Context );
	for( INT i=0; i<16; i++ )
		*Checksum += FString::Printf( TEXT("%02x"), Digest[i] );
	unguardexec;
}

void AStatLogFile::execFileFlush( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execFileFlush);
	P_FINISH;
	if( LogAr )
		((FArchive*)LogAr)->Flush();
	unguardexec;
}

// Writes a line. World logs are scrambled.
void AStatLogFile::execFileLog( FFrame& Stack, RESULT_DECL )
{
	guard(AStatLogFile::execFileLog);
	P_GET_STR(EventString);
	P_FINISH;
	FString Line = EventString + TEXT("\r\n");
	if( bWorld )
	{
		FString Encoded;
		for( INT i=0; i<Line.Len(); i++ )
		{
			TCHAR Ch = 0;
			BYTE* Src = (BYTE*)&(*Line)[i];
			BYTE* Dst = (BYTE*)&Ch;
			for( INT j=0; j<sizeof(TCHAR); j++ )
				Dst[j] = Src[j] ^ 0xa7;
			Encoded += FString::Printf( TEXT("%c"), Ch );
		}
		((FArchive*)LogAr)->Serialize( (void*)*Encoded, Encoded.Len()*sizeof(TCHAR) );
	}
	else
	{
		if( LogAr )
			((FArchive*)LogAr)->Serialize( (void*)*Line, Line.Len()*sizeof(TCHAR) );
	}
	unguardexec;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
