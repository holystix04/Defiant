/*=============================================================================
	ReverbEnvironments.cpp: the 26 environments of the reverb (Reverb.h,
	PLAN.md M84).

	Where the numbers come from (the owner accepted them under Hard Rule 3,
	2026-12-08):
	- Volume, Decay Time and Damping, for each environment: the table of
	  presets in Creative Technology's "Environmental Audio eXtensions"
	  guide for EAX 1.0 (1998), page 18, typed from it.
	- Everything else, the same for every environment: the defaults of
	  EAX's reverb in Creative Technology's EAX.H for EAX 4.0 (file
	  revision 1.6.3, 21 February 2003), which are its Generic
	  environment's. Creative's EAX 2.0 guide (1999) describes these
	  properties, but its values for each environment were only in the
	  EAX 2.0 SDK's header, which we don't have.
	- The size of each room: our own, from its name. EAX scales an
	  environment's delays with its size, and so does MakeReverbEnvironment.
=============================================================================*/

#include "Reverb.h"
#include <math.h>

const FEaxPreset GEaxPresets[REVERB_ENVIRONMENTS] =
{
	//	Name				Volume	Decay	Damping	Size (m)
	{ "Generic",			0.5f,	1.493f,	0.5f,	7.5f	},
	{ "PaddedCell",			0.25f,	0.1f,	0.0f,	2.f		},
	{ "Room",				0.417f,	0.4f,	0.666f,	4.f		},
	{ "Bathroom",			0.653f,	1.499f,	0.166f,	3.f		},
	{ "LivingRoom",			0.208f,	0.478f,	0.0f,	5.f		},
	{ "StoneRoom",			0.5f,	2.309f,	0.888f,	8.f		},
	{ "Auditorium",			0.403f,	4.279f,	0.5f,	25.f	},
	{ "ConcertHall",		0.5f,	3.961f,	0.5f,	30.f	},
	{ "Cave",				0.5f,	2.886f,	1.304f,	15.f	},
	{ "Arena",				0.361f,	7.284f,	0.332f,	40.f	},
	{ "Hangar",				0.5f,	10.0f,	0.3f,	50.f	},
	{ "CarpetedHallway",	0.153f,	0.259f,	2.0f,	3.f		},
	{ "Hallway",			0.361f,	1.493f,	0.0f,	3.f		},
	{ "StoneCorridor",		0.444f,	2.697f,	0.638f,	4.f		},
	{ "Alley",				0.25f,	1.752f,	0.776f,	6.f		},
	{ "Forest",				0.111f,	3.145f,	0.472f,	30.f	},
	{ "City",				0.111f,	2.767f,	0.224f,	20.f	},
	{ "Mountains",			0.194f,	7.841f,	0.472f,	100.f	},
	{ "Quarry",				1.0f,	1.499f,	0.5f,	25.f	},
	{ "Plain",				0.097f,	2.767f,	0.224f,	50.f	},
	{ "ParkingLot",			0.208f,	1.652f,	1.5f,	15.f	},
	{ "SewerPipe",			0.652f,	2.886f,	0.25f,	2.f		},
	{ "Underwater",			1.0f,	1.499f,	0.0f,	3.f		},
	{ "Drugged",			0.875f,	8.392f,	1.388f,	7.5f	},
	{ "Dizzy",				0.139f,	17.234f,0.666f,	7.5f	},
	{ "Psychotic",			0.486f,	7.563f,	0.806f,	7.5f	},
};

// EAX 4.0's defaults: Generic's, for a room of DefaultSize.
static const float	DefaultSize				= 7.5f;
static const float	DefaultDiffusion		= 1.0f;
static const int	DefaultRoom				= -1000;
static const int	DefaultRoomHF			= -100;
static const int	DefaultReflections		= -2602;
static const float	DefaultReflectionsDelay	= 0.007f;
static const int	DefaultReverb			= 200;
static const float	DefaultReverbDelay		= 0.011f;

// EAX 2.0's ranges for what is worked out here.
static const float	MinDecayHFRatio = 0.1f, MaxDecayHFRatio = 2.f;
static const float	MaxReflectionsDelay = 0.3f, MaxReverbDelay = 0.1f;

FReverbEnvironment MakeReverbEnvironment( int Index )
{
	const FEaxPreset& P = GEaxPresets[Index>=0 && Index<REVERB_ENVIRONMENTS ? Index : 0];
	float Scale = P.Size / DefaultSize;

	FReverbEnvironment Env;
	Env.Name				= P.Name;
	Env.Size				= P.Size;
	Env.Diffusion			= DefaultDiffusion;

	// EAX 1.0's Volume is a linear level, Generic's (0.5) EAX 4.0's Room.
	float Room = P.Volume>0.f ? DefaultRoom + 2000.f * log10f( P.Volume / 0.5f ) : -10000.f;
	Env.Room				= (int)(Room<-10000.f ? -10000.f : Room>0.f ? 0.f : Room);
	Env.RoomHF				= DefaultRoomHF;

	// Damping is the high frequencies' decay time over the rest's, as EAX
	// 2.0's Decay HF Ratio, which goes no lower than 0.1.
	Env.DecayTime			= P.DecayTime;
	Env.DecayHFRatio		= P.Damping<MinDecayHFRatio ? MinDecayHFRatio : P.Damping>MaxDecayHFRatio ? MaxDecayHFRatio : P.Damping;

	// The reflections and the tail, their delays as far apart as the room
	// is large.
	Env.Reflections			= DefaultReflections;
	Env.ReflectionsDelay	= fminf( DefaultReflectionsDelay * Scale, MaxReflectionsDelay );
	Env.Reverb				= DefaultReverb;
	Env.ReverbDelay			= fminf( DefaultReverbDelay * Scale, MaxReverbDelay );
	return Env;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
