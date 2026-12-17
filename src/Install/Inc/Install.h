/*=============================================================================
	Install.h: the installer, which puts the game's data in place from the
	player's retail disc (PLAN.md §7, M28-M31, M41).
=============================================================================*/

#ifndef _INC_INSTALL
#define _INC_INSTALL

//
// Makes sure the game's data is installed, before the engine starts.
//
// The data counts as installed when System/Installed.sha1, which the
// installer writes last, names one of the manifests this executable
// carries, one for each pressing of the disc it knows. If it doesn't, the
// data is installed from the disc: the image or directory that
// "-install=<path>" names, or else the first *.iso in the game's folder.
// Every file is checked against the disc's manifest as it is written,
// with a progress window while it runs; only data is taken, and the source
// is only read.
//
// Returns whether the game can start. If it can't (no disc, a file that
// doesn't match, the player stopped it), the player has been told why.
//
bool appInstallData( int argc, char** argv );

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
