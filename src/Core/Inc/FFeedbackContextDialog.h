/*=============================================================================
	FFeedbackContextDialog.h: warnings and questions for the player.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.

	Revision history:
		* Created by Tim Sweeney
		* Was FFeedbackContextWindows.h; the message boxes are SDL's now
		  (appMessageBox).
=============================================================================*/

/*-----------------------------------------------------------------------------
	FFeedbackContextDialog.
-----------------------------------------------------------------------------*/

//
// Feedback context.
//
class FFeedbackContextDialog : public FFeedbackContext
{
public:
	// Variables.
	INT SlowTaskCount;

	// Constructor. (UnrealEd's progress bar, which this used to update,
	// went with Window.dll; the game never had one.)
	FFeedbackContextDialog()
	: SlowTaskCount( 0 )
	{}
	void Serialize( const TCHAR* V, EName Event )
	{
		guard(FFeedbackContextDialog::Serialize);
		if( Event==NAME_UserPrompt && (GIsClient || GIsEditor) )
			appMessageBox( MESSAGEBOX_Info, LocalizeError("Warning",TEXT("Core")), V );
		else
			debugf( NAME_Warning, TEXT("%s"), V );
		unguard;
	}
	UBOOL YesNof( const TCHAR* Fmt, ... )
	{
		TCHAR TempStr[4096];
		GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), Fmt );

		guard(FFeedbackContextDialog::YesNof);
		if( GIsClient || GIsEditor )
			return appMessageBox( MESSAGEBOX_YesNo, LocalizeError("Question",TEXT("Core")), TempStr );
		else
			return 0;
		unguard;
	}
	void BeginSlowTask( const TCHAR* Task, UBOOL StatusWindow, UBOOL Cancelable )
	{
		guard(FFeedbackContextDialog::BeginSlowTask);
		GIsSlowTask = ++SlowTaskCount>0;
		unguard;
	}
	void EndSlowTask()
	{
		guard(FFeedbackContextDialog::EndSlowTask);
		check(SlowTaskCount>0);
		GIsSlowTask = --SlowTaskCount>0;
		unguard;
	}
	UBOOL VARARGS StatusUpdatef( INT Numerator, INT Denominator, const TCHAR* Fmt, ... )
	{
		return 1;
	}
	void SetContext( FContextSupplier* InSupplier )
	{}
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
