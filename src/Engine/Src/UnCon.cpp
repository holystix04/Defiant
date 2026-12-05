/*=============================================================================
	UnCon.cpp: The viewport console.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

IMPLEMENT_CLASS(UConsole);
// The vtable pointer of UConsole's FOutputDevice.
IMPLEMENT_SCRIPT_SLOT(Console,vtblOut,sizeof(void*),alignof(void*))

/*-----------------------------------------------------------------------------
	Set-up.
-----------------------------------------------------------------------------*/

UConsole::UConsole()
{}

// Attaches the console to its viewport and starts its script.
void UConsole::_Init( UViewport* InViewport )
{
	guard(UConsole::_Init);
	VERIFY_CLASS_SIZE(UConsole);

	Viewport   = InViewport;
	TopLine    = MAX_LINES-1;
	BorderSize = 1;
	InitExecution();
	unguard;
}

/*-----------------------------------------------------------------------------
	Output.
-----------------------------------------------------------------------------*/

// Log text reaches the script as a message.
void UConsole::Serialize( const TCHAR* Data, EName ThisType )
{
	guard(UConsole::Serialize);
	eventMessage( 0, Data, 0, ThisType );
	unguard;
}

void UConsole::execConsoleCommand( FFrame& Stack, RESULT_DECL )
{
	guardSlow(UConsole::execConsoleCommand);
	P_GET_STR(S);
	P_FINISH;

	*(DWORD*)Result = Viewport->Exec( *S, *this );

	unguardexecSlow;
}
IMPLEMENT_FUNCTION( UConsole, INDEX_NONE, execConsoleCommand );

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

UBOOL UConsole::GetDrawWorld()
{
	guard(UConsole::GetDrawWorld);
	return !bNoDrawWorld;
	unguard;
}

// The scene as PreRender found it, for PostRender to put back.
FSceneNode SavedFrame;

// Makes room in the frame for the console's borders before the world is drawn.
void UConsole::PreRender( FSceneNode* Frame )
{
	guard(UConsole::PreRender);

	eventTick( Viewport->CurrentTime - Viewport->LastUpdateTime );
	SavedFrame = *Frame;

	BorderLines  = 0;
	BorderPixels = 0;
	ConsoleLines = 0;

	// The console may cover the frame from the top.
	if( ConsolePos > 0.0 )
		ConsoleLines = (INT)(Min(ConsolePos * (FLOAT)Frame->Y, (FLOAT)Frame->Y));

	// Borders take up to a quarter of the frame on each side.
	if( BorderSize>=2 )
	{
		FLOAT Fraction = (FLOAT)(BorderSize-1) / (FLOAT)(MAX_BORDER-1);

		BorderLines = (INT)(Min((FLOAT)Frame->Y * 0.25f * Fraction, (FLOAT)Frame->Y));
		BorderLines = ::Max(0,BorderLines);
		Frame->Y -= 2 * BorderLines;

		BorderPixels = (INT)(Min((FLOAT)Frame->X * 0.25f * Fraction, (FLOAT)Frame->X)) & ~3;
		Frame->X -= 2 * BorderPixels;
	}

	Frame->XB += BorderPixels;
	Frame->YB += BorderLines;
	Frame->ComputeRenderSize();

	unguard;
}

// Puts the frame back and tells the script its size.
void UConsole::PostRender( FSceneNode* Frame )
{
	guard(UConsole::PostRender);
	*Frame = SavedFrame;
	FrameX = Frame->X;
	FrameY = Frame->Y;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
