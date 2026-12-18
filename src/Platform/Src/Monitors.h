/*=============================================================================
	Monitors.h: the display the game opens on, which the client's Monitor
	setting names (PLAN.md M91), for the viewport's window and the intro
	movie's. Include it after SDL and Core.
=============================================================================*/

//
// The display a Monitor setting names: 1 is the first SDL lists, 2 the
// second and so on. 0, or a number with no display now, is the primary.
//
inline SDL_DisplayID DisplayOfMonitor( INT Monitor )
{
	SDL_DisplayID Result = 0;
	INT Count = 0;
	SDL_DisplayID* Displays = SDL_GetDisplays( &Count );
	if( Displays && Monitor>=1 && Monitor<=Count )
		Result = Displays[Monitor-1];
	SDL_free( Displays );
	return Result ? Result : SDL_GetPrimaryDisplay();
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
