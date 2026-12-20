/*=============================================================================
	UnSettings.cpp: the settings overlay (UnSettings.h, PLAN.md M85).
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

ENGINE_API FSettingsOverlay GSettingsOverlay;

/*-----------------------------------------------------------------------------
	The settings.
-----------------------------------------------------------------------------*/

// Whose setting a line is.
enum ESettingOwner
{
	OWNER_Client,		// The client's: a property of it, saved with SaveConfig.
	OWNER_Device,		// The render device's, in its class's section of the ini.
	OWNER_RenderDevice,	// Which render device the game starts.
	OWNER_Reverb,		// The audio's reverb provider and Use Reverb, together.
};

// When a change takes effect.
enum ESettingApply
{
	APPLY_Now,			// At once.
	APPLY_Device,		// When the overlay closes, as the device starts again in place.
	APPLY_Game,			// When the overlay closes, as the game starts again.
};

// What a line needs before it can be changed.
enum ESettingNeeds
{
	NEEDS_Nothing,
	NEEDS_Tracing,		// A device that traces rays.
	NEEDS_Shadows,		// That, and the ray-traced shadows on.
};

struct FSettingChoice
{
	const TCHAR*	Value;		// As the ini has it.
	const TCHAR*	Caption;	// As the overlay shows it.
};

struct FSetting
{
	const TCHAR*			Label;
	BYTE					Owner, Apply, Needs;
	const TCHAR*			Property;
	const FSettingChoice*	Choices;	// NULL for the displays the client has (Monitor).
	INT						NumChoices;
	const TCHAR*			Help;		// Up to two lines, split by \n.
	const TCHAR*			MenuHelp;	// One short line, for the options dialog's status bar.
};

#define CHOICES(Name) Name, ARRAY_COUNT(Name)

static const FSettingChoice OnOff[] =
{
	{ TEXT("False"), TEXT("Off") },
	{ TEXT("True"),  TEXT("On") },
};
static const FSettingChoice OptionsScales[] =
{
	{ TEXT("0"), TEXT("Largest that fits") },
	{ TEXT("1"), TEXT("1x (the original's)") },
	{ TEXT("2"), TEXT("2x") },
	{ TEXT("3"), TEXT("3x") },
	{ TEXT("4"), TEXT("4x") },
};
static const FSettingChoice FrameRates[] =
{
	{ TEXT("0"),   TEXT("No limit") },
	{ TEXT("30"),  TEXT("30") },
	{ TEXT("60"),  TEXT("60") },
	{ TEXT("75"),  TEXT("75") },
	{ TEXT("100"), TEXT("100") },
	{ TEXT("120"), TEXT("120") },
	{ TEXT("144"), TEXT("144") },
	{ TEXT("165"), TEXT("165") },
};
static const FSettingChoice MetricsLevels[] =
{
	{ TEXT("Off"),    TEXT("Off") },
	{ TEXT("Normal"), TEXT("Normal") },
	{ TEXT("High"),   TEXT("High") },
};
#if _WIN32
static const FSettingChoice RenderDevices[] =
{
	{ TEXT("D3D12Drv.D3D12RenderDevice"),   TEXT("Direct3D 12") },
	{ TEXT("VulkanDrv.VulkanRenderDevice"), TEXT("Vulkan") },
};
#endif
static const FSettingChoice SampleCounts[] =
{
	{ TEXT("1"), TEXT("Off") },
	{ TEXT("2"), TEXT("2x") },
	{ TEXT("4"), TEXT("4x") },
	{ TEXT("8"), TEXT("8x") },
};
static const FSettingChoice Anisotropies[] =
{
	{ TEXT("1"),  TEXT("Off") },
	{ TEXT("2"),  TEXT("2x") },
	{ TEXT("4"),  TEXT("4x") },
	{ TEXT("8"),  TEXT("8x") },
	{ TEXT("16"), TEXT("16x") },
};
static const FSettingChoice Bounces[] =
{
	{ TEXT("0"), TEXT("Off") },
	{ TEXT("1"), TEXT("1") },
	{ TEXT("2"), TEXT("2") },
	{ TEXT("3"), TEXT("3") },
	{ TEXT("4"), TEXT("4") },
};

static const FSetting DisplaySettings[] =
{
	{ TEXT("Monitor"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("Monitor"), NULL, 0,
		TEXT("The display the game and its intro movie open on. Main is the\ndesktop's main display."),
		TEXT("The display the game opens on.") },
	{ TEXT("Wide view (Hor+)"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("HorPlusFOV"), CHOICES(OnOff),
		TEXT("On a wide frame, keep the height of view a 4:3 frame has and see\nmore at the sides. Off crops the view instead, as the original did."),
		TEXT("On a wide frame, see more at the sides. Off crops the view, as the original did.") },
	{ TEXT("Menus at 4:3"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("MenusAt4By3"), CHOICES(OnOff),
		TEXT("On a wide frame, draw the menus and the console in a 4:3 part\nin the middle."),
		TEXT("On a wide frame, the menus and the console in a 4:3 part in the middle.") },
	{ TEXT("Options window size"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("OptionsScale"), CHOICES(OptionsScales),
		TEXT("The size of the options window, which the original drew the same\nsize in pixels at any resolution."),
		TEXT("The size of this window. The original's was 1x at any resolution.") },
	{ TEXT("Frame rate limit"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("MaxFrameRate"), CHOICES(FrameRates),
		TEXT("The most frames a second; the game's own limit is 200. On a fast\ndisplay, a rate that divides its refresh evenly moves more smoothly."),
		TEXT("The most frames a second. The game's own limit is 200.") },
	{ TEXT("Vertical sync"), OWNER_Device, APPLY_Device, NEEDS_Nothing, TEXT("UseVSync"), CHOICES(OnOff),
		TEXT("Wait for the display's refresh, without tearing."),
		TEXT("Wait for the display's refresh, without tearing.") },
	{ TEXT("Performance overlay"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("Metrics"), CHOICES(MetricsLevels),
		TEXT("In the top right corner: Normal shows the frame rate, and High\nthe frame times and what was drawn as well. F12 steps through them."),
		TEXT("The frame rate (Normal), or frame times and more (High). F12 steps through them.") },
};

static const FSetting GraphicsSettings[] =
{
#if _WIN32
	{ TEXT("Render device"), OWNER_RenderDevice, APPLY_Game, NEEDS_Nothing, NULL, CHOICES(RenderDevices),
		TEXT("Direct3D 12, or Vulkan, which alone traces rays. If the one chosen\ncan't start, the game tries the other.") },
#endif
	{ TEXT("Antialiasing"), OWNER_Device, APPLY_Device, NEEDS_Nothing, TEXT("MultiSamples"), CHOICES(SampleCounts),
		TEXT("Smoother edges, from more samples a pixel. Off draws as the\noriginal did."),
		TEXT("Smoother edges, from more samples a pixel.") },
	{ TEXT("Anisotropic filtering"), OWNER_Device, APPLY_Device, NEEDS_Nothing, TEXT("Anisotropy"), CHOICES(Anisotropies),
		TEXT("Sharper textures at a slant. Off filters as the original did."),
		TEXT("Sharper textures at a slant.") },
	{ TEXT("Smooth masked edges"), OWNER_Device, APPLY_Device, NEEDS_Nothing, TEXT("SmoothMaskedEdges"), CHOICES(OnOff),
		TEXT("With antialiasing, smooth the edges that see-through textures cut\n(grates, railings, foliage) as well, keeping their shapes."),
		TEXT("With antialiasing, smooth the edges of grates, railings and foliage too.") },
	{ TEXT("Brighter light"), OWNER_Device, APPLY_Device, NEEDS_Nothing, TEXT("UnclampedLightMaps"), CHOICES(OnOff),
		TEXT("Let light go past where the original stopped it, up to twice as\nbright; what goes past full fades smoothly towards white."),
		TEXT("Let light go past the original's ceiling, up to twice as bright.") },
	{ TEXT("Ray-traced shadows"), OWNER_Device, APPLY_Device, NEEDS_Tracing, TEXT("RayTracedShadows"), CHOICES(OnOff),
		TEXT("Shadows traced on the graphics card, over the original lighting:\nactors cast them, and lights no longer shine through walls."),
		TEXT("Shadows traced on the graphics card: actors cast them, and walls stop light.") },
	{ TEXT("Ambient occlusion"), OWNER_Device, APPLY_Device, NEEDS_Shadows, TEXT("RayTracedAO"), CHOICES(OnOff),
		TEXT("Darken corners, creases and the ground under things as well,\ntraced the same way."),
		TEXT("Darken corners, creases and the ground under things as well.") },
	{ TEXT("Soft shadows"), OWNER_Device, APPLY_Device, NEEDS_Shadows, TEXT("RayTracedSoftShadows"), CHOICES(OnOff),
		TEXT("Soften the shadows' edges, the more the further from what casts\nthem. It costs frame rate."),
		TEXT("Soften the shadows' edges. It costs frame rate.") },
	{ TEXT("Bounce light"), OWNER_Device, APPLY_Device, NEEDS_Shadows, TEXT("RayTracedBounce"), CHOICES(Bounces),
		TEXT("Give some light back into the shadows, so that a shadow in a lit\nroom is dim rather than black: 1 as much as the room reflects."),
		TEXT("Light reflected into the shadows, so that they are dim rather than black.") },
};

static const FSetting ControlsSettings[] =
{
	{ TEXT("Raw mouse"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("RawMouse"), CHOICES(OnOff),
		TEXT("The mouse's own motion, without the desktop's acceleration."),
		TEXT("The mouse's own motion, without the desktop's acceleration.") },
	{ TEXT("Gamepad"), OWNER_Client, APPLY_Now, NEEDS_Nothing, TEXT("UseGamepad"), CHOICES(OnOff),
		TEXT("Play with a gamepad, plugged in at any time."),
		TEXT("Play with a gamepad, plugged in at any time.") },
};

static const FSetting SoundSettings[] =
{
	{ TEXT("Room reverb"), OWNER_Reverb, APPLY_Now, NEEDS_Nothing, NULL, CHOICES(OnOff),
		TEXT("The echo of the place each sound is in, as an EAX sound card gave\nit. It sets the 3D provider and Use Reverb, as the audio options do.") },
};

struct FSettingsPage
{
	const TCHAR*	Name;
	const FSetting*	Settings;
	INT				Num;
};
static const FSettingsPage Pages[] =
{
	{ TEXT("Display"),  CHOICES(DisplaySettings) },
	{ TEXT("Graphics"), CHOICES(GraphicsSettings) },
	{ TEXT("Controls"), CHOICES(ControlsSettings) },
	{ TEXT("Sound"),    CHOICES(SoundSettings) },
};

// The Miles shim's providers, as the ini names them (UnMiles.cpp's
// ProviderEnumName of MilesShim.cpp's names).
static const TCHAR* ReverbProvider = TEXT("Defiant_Positional_Audio_with_Reverb");
static const TCHAR* PlainProvider  = TEXT("Defiant_Positional_Audio");

/*-----------------------------------------------------------------------------
	Reading and writing a setting.
-----------------------------------------------------------------------------*/

//
// A line's choices, as the ini has them and as the overlay shows them: its
// own, or for Monitor, the main display and each display the client has
// now, which it names (UWindowsClient::Exec).
//
static void GetChoices( UViewport* Viewport, const FSetting& S, TArray<FString>& Values, TArray<FString>& Captions )
{
	if( S.Choices )
	{
		for( INT i=0; i<S.NumChoices; i++ )
		{
			new(Values)FString( S.Choices[i].Value );
			new(Captions)FString( S.Choices[i].Caption );
		}
		return;
	}
	UClient* Client = Viewport->GetOuterUClient();
	new(Values)FString( TEXT("0") );
	new(Captions)FString( TEXT("Main display") );
	FStringOutputDevice Count;
	Client->Exec( TEXT("GetMonitorCount"), Count );
	for( INT i=1; i<=appAtoi(*Count); i++ )
	{
		FStringOutputDevice Name;
		Client->Exec( *FString::Printf( TEXT("GetMonitorName %i"), i ), Name );
		new(Values)FString( FString::Printf( TEXT("%i"), i ) );
		new(Captions)FString( FString::Printf( TEXT("%i: %s"), i, *Name ) );
	}
}

static UBOOL IsNumber( const TCHAR* S )
{
	if( *S=='-' || *S=='+' )
		S++;
	UBOOL Digits = 0;
	while( appIsDigit(*S) )
		S++, Digits = 1;
	if( *S=='.' )
		for( S++; appIsDigit(*S); S++ )
			Digits = 1;
	return Digits && *S==0;
}

static UBOOL SameValue( const TCHAR* A, const TCHAR* B )
{
	if( IsNumber(A) && IsNumber(B) )
		return Abs( appAtof(A) - appAtof(B) ) < 0.001f;
	return appStricmp( A, B )==0;
}

// The section of the ini the render device in use keeps its settings in.
static FString DeviceSection( UViewport* Viewport )
{
	return Viewport->RenDev ? Viewport->RenDev->GetClass()->GetPathName() : FString();
}

//
// Use Reverb, as the audio code reads it: the whole of its UBOOL, which the
// audio code sets to 1 when it turns reverb on, and which is the property's
// bit too, now that a native class's bools each have their own word's first
// bit (UStruct::Link).
//
static UBOOL UseReverbOn( UAudioSubsystem* Audio )
{
	UBoolProperty* Property = Audio ? FindField<UBoolProperty>( Audio->GetClass(), TEXT("UseReverb") ) : NULL;
	return Property && *(BITFIELD*)((BYTE*)Audio + Property->Offset)!=0;
}

//
// A setting's value as the ini has it, or false if this game has no such
// setting (no sound, or a device without it).
//
static UBOOL ReadSetting( UViewport* Viewport, const FSetting& S, FString& Value )
{
	UClient* Client = Viewport->GetOuterUClient();
	TCHAR Text[256] = TEXT("");
	switch( S.Owner )
	{
		case OWNER_Client:
		{
			UProperty* Property = FindField<UProperty>( Client->GetClass(), S.Property );
			if( !Property )
				return 0;
			Property->ExportTextItem( Text, (BYTE*)Client + Property->Offset, NULL, 0 );
			Value = Text;
			return 1;
		}
		case OWNER_Device:
		{
			// The ini has what the device takes when it starts again; until
			// then, the one running may have started with something else.
			URenderDevice* RenDev = Viewport->RenDev;
			UProperty* Property = RenDev ? FindField<UProperty>( RenDev->GetClass(), S.Property ) : NULL;
			if( !Property )
				return 0;
			if( GConfig->GetString( *DeviceSection(Viewport), S.Property, Value ) )
				return 1;
			Property->ExportTextItem( Text, (BYTE*)RenDev + Property->Offset, NULL, 0 );
			Value = Text;
			return 1;
		}
		case OWNER_RenderDevice:
		{
			Value = GConfig->GetStr( TEXT("Engine.Engine"), TEXT("GameRenderDevice") );
			return 1;
		}
		case OWNER_Reverb:
		{
			UAudioSubsystem* Audio = Client->Engine->Audio;
			if( !Audio )
				return 0;
			FStringOutputDevice Provider;
			Audio->Exec( TEXT("GetCurrentSoundProvider"), Provider );
			Value = appStricmp( *Provider, ReverbProvider )==0 && UseReverbOn( Audio ) ? TEXT("True") : TEXT("False");
			return 1;
		}
	}
	return 0;
}

//
// Sets a setting and saves it, and notes what has to start again for it.
//
static void WriteSetting( UViewport* Viewport, const FSetting& S, const TCHAR* Value, UBOOL& RestartDevice, UBOOL& RestartGame )
{
	UClient* Client = Viewport->GetOuterUClient();
	debugf( TEXT("Settings: %s = %s"), S.Property ? S.Property : S.Label, Value );
	switch( S.Owner )
	{
		case OWNER_Client:
		{
			UProperty* Property = FindField<UProperty>( Client->GetClass(), S.Property );
			if( !Property )
				return;
			Property->ImportText( Value, (BYTE*)Client + Property->Offset, 0 );
			Client->PostEditChange();
			Client->SaveConfig();
			break;
		}
		case OWNER_Device:
		{
			// The device takes it when it starts again, from its class's
			// defaults, which the ini gave it once; the one running keeps
			// what it started with until then.
			UClass* Class = Viewport->RenDev ? Viewport->RenDev->GetClass() : NULL;
			UProperty* Property = Class ? FindField<UProperty>( Class, S.Property ) : NULL;
			if( !Property )
				return;
			if( Class->Defaults.Num() )
				Property->ImportText( Value, &Class->Defaults(0) + Property->Offset, 0 );
			GConfig->SetString( *DeviceSection(Viewport), S.Property, Value );
			RestartDevice = 1;
			break;
		}
		case OWNER_RenderDevice:
		{
			GConfig->SetString( TEXT("Engine.Engine"), TEXT("GameRenderDevice"), Value );
			GConfig->SetString( TEXT("Engine.Engine"), TEXT("WindowedRenderDevice"), Value );
			RestartGame = 1;
			break;
		}
		case OWNER_Reverb:
		{
			// As the audio options page does it: Use Reverb, then the
			// provider, whose change applies both and saves them.
			UAudioSubsystem* Audio = Client->Engine->Audio;
			UBoolProperty* Property = Audio ? FindField<UBoolProperty>( Audio->GetClass(), TEXT("UseReverb") ) : NULL;
			if( !Property )
				return;
			// Off clears the whole word, as the audio code reads it
			// (UseReverbOn).
			UBOOL On = appStricmp( Value, TEXT("True") )==0;
			BITFIELD& Bits = *(BITFIELD*)((BYTE*)Audio + Property->Offset);
			Bits = On ? (Bits | Property->BitMask) : 0;
			FStringOutputDevice Ignored;
			Audio->Exec( *FString::Printf( TEXT("SetSoundProvider %s"), On ? ReverbProvider : PlainProvider ), Ignored );
			Audio->PostEditChange();
			Audio->SaveConfig();
			break;
		}
	}
	GConfig->Flush( 0 );
}

//
// Why a setting can't be changed now, or an empty string if it can.
//
static FString WhyNot( UViewport* Viewport, const FSetting& S, UBOOL Has, const FString& Tracing )
{
	if( !Has )
	{
		if( S.Owner==OWNER_Reverb )
			return TEXT("Sound is off.");
		return TEXT("The render device in use doesn't have this setting.");
	}
	if( S.Needs>=NEEDS_Tracing && Tracing.Len() )
		return Tracing;
	if( S.Needs==NEEDS_Shadows )
	{
		FString Shadows;
		if( !GConfig->GetString( *DeviceSection(Viewport), TEXT("RayTracedShadows"), Shadows ) || !SameValue( *Shadows, TEXT("True") ) )
			return TEXT("It needs the ray-traced shadows on.");
	}
	return TEXT("");
}

//
// Why the render device in use can't trace rays, or an empty string if it
// can. The hardware devices answer GetRayTracing with the reason or nothing.
//
static FString TracingProblem( UViewport* Viewport )
{
	FStringOutputDevice Reason;
	if( !Viewport->RenDev || !Viewport->RenDev->Exec( TEXT("GetRayTracing"), Reason ) )
		return TEXT("The render device in use can't trace rays.");
	return Reason;
}

/*-----------------------------------------------------------------------------
	Opening and closing.
-----------------------------------------------------------------------------*/

FSettingsOverlay::FSettingsOverlay()
:	Viewport( NULL )
,	Page( 0 )
,	Selected( 1 )
,	Paused( 0 )
,	PauseChecked( NULL )
,	RestartDevice( 0 )
,	RestartGame( 0 )
,	CheckedCommandLine( 0 )
,	CursorX( 0.f )
,	CursorY( 0.f )
,	CursorMoved( 0 )
,	SwallowRelease( IK_None )
,	NumRows( 0 )
,	PanelLeft( 0.f )
,	PanelRight( 0.f )
,	Shade( NULL )
,	White( NULL )
{
	appMemzero( RowTop, sizeof(RowTop) );
	appMemzero( RowBottom, sizeof(RowBottom) );
	appMemzero( TabLeft, sizeof(TabLeft) );
	appMemzero( TabRight, sizeof(TabRight) );
}

// The name the game is paused by, as PAUSE gives it: the player's.
static FString PauserName( UViewport* Viewport )
{
	APawn* Pawn = Viewport->Actor;
	if( Pawn && Pawn->PlayerReplicationInfo && Pawn->PlayerReplicationInfo->PlayerName.Len() )
		return Pawn->PlayerReplicationInfo->PlayerName;
	return TEXT("Player");
}

//
// Starts again what the settings changed wait for, once the overlay or the
// options dialog closes: the game, or the render device in place.
//
static void ApplyRestarts( UViewport* V, UBOOL& RestartDevice, UBOOL& RestartGame )
{
	UEngine* Engine = V->GetOuterUClient()->Engine;
	if( RestartGame )
	{
		RestartGame = RestartDevice = 0;
		Engine->Exec( TEXT("RELAUNCH"), *GLog );
	}
	else if( RestartDevice && V->RenDev )
	{
		RestartDevice = 0;
		FStringOutputDevice Ignored;
		V->Exec( *FString::Printf( TEXT("SetRenderDevice %s"), *DeviceSection(V) ), Ignored );
		Engine->Flush();
	}
}

void FSettingsOverlay::Open( UViewport* InViewport, const TCHAR* PageName )
{
	guard(FSettingsOverlay::Open);
	if( !InViewport || !InViewport->Actor || GIsEditor )
		return;
	Viewport		= InViewport;
	Selected		= 1;
	CursorMoved		= 0;
	CursorX			= Viewport->SizeX / 2;
	CursorY			= Viewport->SizeY / 2;
	SwallowRelease	= IK_None;
	PauseChecked	= NULL;
	if( PageName && *PageName )
	{
		for( INT i=0; i<ARRAY_COUNT(Pages); i++ )
			if( appStricmp( PageName, Pages[i].Name )==0 || (IsNumber(PageName) && appAtoi(PageName)==i+1) )
				Page = i;
	}
	KeepPaused();
	debugf( TEXT("Settings: opened on %s"), Pages[Page].Name );
	unguard;
}

void FSettingsOverlay::Close()
{
	guard(FSettingsOverlay::Close);
	UViewport* V = Viewport;
	if( !V )
		return;
	Viewport = NULL;

	// Unpause, unless the game was paused by someone else meanwhile.
	ALevelInfo* Info = V->Actor ? V->Actor->Level : NULL;
	if( Paused && Info && Info->Pauser==PauserName(V) )
		Info->Pauser = TEXT("");
	Paused = 0;
	PauseChecked = NULL;
	GConfig->Flush( 0 );
	debugf( TEXT("Settings: closed") );
	ApplyRestarts( V, RestartDevice, RestartGame );
	unguard;
}

//
// Pauses each level it is open on, once: a new level, which starts
// unpaused, is paused again, but a level the game itself unpauses is left
// running. Pausing it again every frame would fight the game, and the audio
// would stop and start each sound every other frame.
//
// The intro levels (the main menu's) are never paused: the HUD unpauses
// them every tick, as the retail menus over them find.
//
void FSettingsOverlay::KeepPaused()
{
	ALevelInfo* Info = Viewport && Viewport->Actor ? Viewport->Actor->Level : NULL;
	if( !Info || Info==PauseChecked )
		return;
	PauseChecked = Info;
	if( !Info->bIntroLevel && Info->Pauser==TEXT("") )
	{
		Info->Pauser = PauserName( Viewport );
		Paused = 1;
	}
}

/*-----------------------------------------------------------------------------
	Input.
-----------------------------------------------------------------------------*/

void FSettingsOverlay::SelectRow( INT Delta )
{
	INT Rows = Pages[Page].Num + 1;
	Selected = (Selected + Delta + Rows) % Rows;
}

void FSettingsOverlay::ChangePage( INT Delta )
{
	Page = (Page + Delta + ARRAY_COUNT(Pages)) % ARRAY_COUNT(Pages);
	Selected = Min( Selected, Pages[Page].Num );
}

//
// Steps the line picked to its next value, or the one before.
//
void FSettingsOverlay::Change( INT Delta )
{
	guard(FSettingsOverlay::Change);
	if( Selected==0 )
	{
		ChangePage( Delta );
		return;
	}
	const FSetting& S = Pages[Page].Settings[Selected-1];
	FString Value;
	UBOOL Has = ReadSetting( Viewport, S, Value );
	if( WhyNot( Viewport, S, Has, S.Needs ? TracingProblem(Viewport) : FString() ).Len() )
		return;

	// From a value that isn't one of the choices (a number of the
	// player's own), to the nearest one that way.
	TArray<FString> Values, Captions;
	GetChoices( Viewport, S, Values, Captions );
	INT N = Values.Num(), Next = INDEX_NONE;
	if( !N )
		return;
	for( INT i=0; i<N && Next==INDEX_NONE; i++ )
		if( SameValue( *Values(i), *Value ) )
			Next = (i + Delta + N) % N;
	if( Next==INDEX_NONE )
	{
		Next = Delta>0 ? 0 : N-1;
		if( IsNumber(*Value) )
		{
			FLOAT Now = appAtof( *Value );
			if( Delta>0 )
			{
				for( INT i=0; i<N; i++ )
					if( appAtof(*Values(i))>Now )
						{ Next = i; break; }
			}
			else
			{
				for( INT i=N-1; i>=0; i-- )
					if( appAtof(*Values(i))<Now )
						{ Next = i; break; }
			}
		}
	}
	WriteSetting( Viewport, S, *Values(Next), RestartDevice, RestartGame );
	unguard;
}

//
// The line at a place in the frame (0 for the pages, then the settings),
// or INDEX_NONE; on the pages' line, which page.
//
INT FSettingsOverlay::RowAt( FLOAT X, FLOAT Y, INT* Tab ) const
{
	if( X<PanelLeft || X>PanelRight )
		return INDEX_NONE;
	for( INT i=0; i<NumRows; i++ )
	{
		if( Y>=RowTop[i] && Y<RowBottom[i] )
		{
			if( Tab )
			{
				*Tab = INDEX_NONE;
				for( INT j=0; j<ARRAY_COUNT(Pages) && i==0; j++ )
					if( X>=TabLeft[j] && X<TabRight[j] )
						*Tab = j;
			}
			return i;
		}
	}
	return INDEX_NONE;
}

UBOOL FSettingsOverlay::InputEvent( UViewport* InViewport, EInputKey Key, EInputAction Action, FLOAT Delta )
{
	guard(FSettingsOverlay::InputEvent);

	// The release of the key that closed it is the overlay's too.
	if( !IsOpen() )
	{
		if( Action==IST_Release && Key==SwallowRelease )
		{
			SwallowRelease = IK_None;
			return 1;
		}
		return 0;
	}
	if( InViewport!=Viewport )
		return 0;

	// The mouse, when captured, moves a cursor of the overlay's own.
	if( Action==IST_Axis )
	{
		if( Key==IK_MouseX || Key==IK_MouseY )
		{
			if( Key==IK_MouseX )
				CursorX = Clamp( CursorX + Delta, 0.f, (FLOAT)Viewport->SizeX );
			else
				CursorY = Clamp( CursorY - Delta, 0.f, (FLOAT)Viewport->SizeY );
			CursorMoved = 1;
			INT Row = RowAt( CursorX, CursorY, NULL );
			if( Row!=INDEX_NONE )
				Selected = Row;
		}
		return 1;
	}
	if( Action!=IST_Press )
		return 1;

	switch( Key )
	{
		case IK_Escape:
		case IK_F7:
		case IK_Joy4:		// B.
		case IK_Joy7:		// Back.
			Close();
			SwallowRelease = Key;
			break;
		case IK_Up:
		case IK_JoyPovUp:
		case IK_MouseWheelUp:
			SelectRow( -1 );
			break;
		case IK_Down:
		case IK_JoyPovDown:
		case IK_MouseWheelDown:
			SelectRow( +1 );
			break;
		case IK_Left:
		case IK_JoyPovLeft:
			Change( -1 );
			break;
		case IK_Right:
		case IK_JoyPovRight:
		case IK_Enter:
		case IK_Space:
		case IK_Joy2:		// A.
			Change( +1 );
			break;
		case IK_Tab:
		case IK_PageDown:
		case IK_Joy13:		// The right shoulder.
			ChangePage( +1 );
			break;
		case IK_PageUp:
		case IK_Joy11:		// The left shoulder.
			ChangePage( -1 );
			break;
		case IK_LeftMouse:
		case IK_RightMouse:
		{
			// A page's name shows it; a line steps on, or back with the
			// right button.
			INT Tab = INDEX_NONE;
			INT Row = RowAt( CursorX, CursorY, &Tab );
			if( Row==0 && Tab!=INDEX_NONE )
			{
				Page = Tab;
				Selected = Min( Selected, Pages[Page].Num );
			}
			else if( Row>0 )
			{
				Selected = Row;
				Change( Key==IK_LeftMouse ? +1 : -1 );
			}
			break;
		}
		default:
			break;
	}
	return 1;
	unguard;
}

void FSettingsOverlay::MousePosition( UViewport* InViewport, FLOAT X, FLOAT Y )
{
	if( !IsOpen() || InViewport!=Viewport )
		return;
	CursorX = X;
	CursorY = Y;
	INT Row = RowAt( X, Y, NULL );
	if( Row!=INDEX_NONE )
		Selected = Row;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

//
// An 8x8 texture of one grey of the default palette.
//
static UTexture* GreyTexture( BYTE Grey )
{
	UTexture* Texture = new( UObject::GetTransientPackage(), NAME_None, RF_Transient )UTexture;
	Texture->Format = TEXF_P8;
	Texture->Init( 8, 8 );
	Texture->PostLoad();
	appMemset( &Texture->Mips(0).DataArray(0), Grey, Texture->Mips(0).DataArray.Num() );
	Texture->AddToRoot();
	return Texture;
}

//
// Prints a line with a shadow, from X, or ending at X.
//
static void PrintLine( UCanvas* Canvas, FLOAT X, FLOAT Y, const TCHAR* Text, FColor Color, FLOAT Scale, UBOOL RightAligned=0 )
{
	INT XL=0, YL=0;
	if( RightAligned )
	{
		Canvas->CurX = Canvas->CurY = 0;
		Canvas->WrappedPrint( STY_None, XL, YL, Canvas->SmallFont, 0, Text );
		X -= XL * Scale;
	}
	Canvas->Color = FColor(0,0,0);
	Canvas->CurX  = X + Scale;
	Canvas->CurY  = Y + Scale;
	Canvas->WrappedScaledPrint( STY_Normal, XL, YL, Canvas->SmallFont, 0, Text, Scale );
	Canvas->Color = Color;
	Canvas->CurX  = X;
	Canvas->CurY  = Y;
	Canvas->WrappedScaledPrint( STY_Normal, XL, YL, Canvas->SmallFont, 0, Text, Scale );
}

static FLOAT TextWidth( UCanvas* Canvas, const TCHAR* Text )
{
	INT XL=0, YL=0;
	Canvas->CurX = Canvas->CurY = 0;
	Canvas->WrappedPrint( STY_None, XL, YL, Canvas->SmallFont, 0, Text );
	return XL;
}

void FSettingsOverlay::PostRender( FSceneNode* Frame )
{
	guard(FSettingsOverlay::PostRender);
	UViewport* V = Frame->Viewport;
	if( GIsEditor || !V->Actor )
		return;

	// The command line may ask for it to be open, for the harness's
	// pictures of the pages: once the level has run for a second, so that
	// its fade from black is over before the pause stops it.
	if( !CheckedCommandLine && V->Actor->Level && V->Actor->Level->TimeSeconds>=1.f )
	{
		CheckedCommandLine = 1;
		FString PageName;
		if( Parse( appCmdLine(), TEXT("OPENSETTINGS="), PageName ) )
			Open( V, *PageName );
		else if( ParseParam( appCmdLine(), TEXT("OPENSETTINGS") ) )
			Open( V );
	}
	if( !IsOpen() || V!=Viewport || !GDrawOverlays || !V->Canvas )
		return;
	KeepPaused();
	Draw( V->Canvas );
	unguard;
}

void FSettingsOverlay::Draw( UCanvas* Canvas )
{
	guard(FSettingsOverlay::Draw);
	if( !Canvas->SmallFont )
		return;
	if( !Shade )
	{
		Shade = GreyTexture( 48 );
		White = GreyTexture( 255 );
	}
	FLOAT SavedX = Canvas->CurX, SavedY = Canvas->CurY;
	FColor SavedColor = Canvas->Color;

	// The METRICS overlay's scale: whole, growing with the frame.
	FLOAT Scale = Max( 1, appRound(Canvas->ClipY/540.f) );
	INT XL=0, YL=0;
	Canvas->CurX = Canvas->CurY = 0;
	Canvas->WrappedPrint( STY_None, XL, YL, Canvas->SmallFont, 0, TEXT("Wg") );
	FLOAT Line = (YL + 3) * Scale;

	// The panel, in the 4:3 part in the middle of the frame.
	const FSettingsPage& P = Pages[Page];
	FLOAT Wide	= Min( Canvas->ClipX, Canvas->ClipY * 4.f / 3.f );
	FLOAT Pad	= 10 * Scale;
	PanelLeft	= (Canvas->ClipX - Wide) / 2 + 16 * Scale;
	PanelRight	= (Canvas->ClipX + Wide) / 2 - 16 * Scale;
	FLOAT Height = Pad * 2 + Line * (P.Num + 9);
	FLOAT Top	= Max( 0.f, (Canvas->ClipY - Height) / 2 );
	Canvas->DrawTile( Shade, PanelLeft, Top, PanelRight-PanelLeft, Height, 0, 0, Shade->USize, Shade->VSize, NULL, 1.f, FPlane(1,1,1,0), FPlane(0,0,0,0), PF_Modulated );

	FColor Title(160,200,255), Normal(224,224,224), Picked(255,224,64), Greyed(128,128,128), Note(160,200,255), Problem(255,144,96);
	FLOAT Left = PanelLeft + Pad, Right = PanelRight - Pad, Y = Top + Pad;
	PrintLine( Canvas, Left, Y, TEXT("Settings"), Title, Scale );
	PrintLine( Canvas, Right, Y, TEXT("F7 to close"), Greyed, Scale, 1 );
	Y += Line * 1.5f;

	// The pages' names.
	NumRows = 0;
	RowTop[NumRows] = Y;
	FLOAT X = Left;
	for( INT i=0; i<ARRAY_COUNT(Pages); i++ )
	{
		FString Name = i==Page ? FString::Printf( TEXT("[%s]"), Pages[i].Name ) : FString::Printf( TEXT(" %s "), Pages[i].Name );
		FLOAT Width = TextWidth( Canvas, *Name ) * Scale;
		PrintLine( Canvas, X, Y, *Name, i==Page ? (Selected==0 ? Picked : Title) : Normal, Scale );
		TabLeft[i]  = X;
		TabRight[i] = X + Width;
		X += Width + 12 * Scale;
	}
	Y += Line;
	RowBottom[NumRows++] = Y;
	Y += Line * 0.5f;

	// The settings, one a line.
	FString Tracing = TracingProblem( Viewport );
	FString Why;
	for( INT i=0; i<P.Num && NumRows<MAX_ROWS; i++ )
	{
		const FSetting& S = P.Settings[i];
		FString Value;
		UBOOL Has = ReadSetting( Viewport, S, Value );
		FString Reason = WhyNot( Viewport, S, Has, Tracing );
		UBOOL Picking = Selected==i+1;
		if( Picking )
			Why = Reason;

		// The value's caption, or the number itself if it is the player's own.
		TArray<FString> Values, Captions;
		GetChoices( Viewport, S, Values, Captions );
		FString Caption = Value;
		for( INT j=0; j<Values.Num(); j++ )
			if( SameValue( *Values(j), *Value ) )
				Caption = Captions(j);
		if( Has && !S.Choices && Caption==Value )
			Caption = FString::Printf( TEXT("%s: not there, so the main display"), *Value );
		if( !Has )
			Caption = TEXT("-");
		else if( Caption==Value && IsNumber(*Value) )
			Caption = FString::Printf( TEXT("%g"), appAtof(*Value) );
		if( Picking && !Reason.Len() )
			Caption = FString::Printf( TEXT("< %s >"), *Caption );

		FColor Color = Reason.Len() ? Greyed : Picking ? Picked : Normal;
		RowTop[NumRows] = Y;
		if( Picking )
			PrintLine( Canvas, Left, Y, TEXT(">"), Picked, Scale );
		PrintLine( Canvas, Left + 10 * Scale, Y, S.Label, Color, Scale );
		PrintLine( Canvas, Right, Y, *Caption, Color, Scale, 1 );
		Y += Line;
		RowBottom[NumRows++] = Y;
	}

	// What the line picked does, and when it takes effect.
	Y = Top + Pad + Line * (P.Num + 3.5f);
	if( Selected==0 )
	{
		PrintLine( Canvas, Left, Y, TEXT("Left and right, or Tab, pick a page."), Normal, Scale );
	}
	else
	{
		const FSetting& S = P.Settings[Selected-1];
		FString Help = S.Help, First, Second;
		if( Help.Split( TEXT("\n"), &First, &Second ) )
		{
			PrintLine( Canvas, Left, Y, *First, Normal, Scale );
			PrintLine( Canvas, Left, Y + Line, *Second, Normal, Scale );
		}
		else PrintLine( Canvas, Left, Y, *Help, Normal, Scale );
		Y = Top + Pad + Line * (P.Num + 6.f);
		if( Why.Len() )
			PrintLine( Canvas, Left, Y, *Why, Problem, Scale );
		else
			PrintLine
			(
				Canvas, Left, Y,
				S.Apply==APPLY_Now		? TEXT("It takes effect at once.")
			:	S.Apply==APPLY_Device	? TEXT("It takes effect when this closes, as the graphics start again.")
			:							  TEXT("It takes effect when this closes, as the game starts again."),
				Note, Scale
			);
	}

	// How to use it.
	Y = Top + Pad + Line * (P.Num + 7.5f);
	PrintLine( Canvas, Left, Y, TEXT("Up, down: pick   Left, right, Enter: change   Tab: page   Esc: close"), Greyed, Scale );

	// The cursor, while the mouse is captured and the desktop's is hidden.
	if( CursorMoved && !Viewport->bWindowsMouseAvailable )
	{
		Canvas->DrawTile( White, CursorX - 3*Scale, CursorY - 3*Scale, 7*Scale, 7*Scale, 0, 0, 8, 8, NULL, 1.f, FPlane(0,0,0,0), FPlane(0,0,0,0), 0 );
		Canvas->DrawTile( White, CursorX - 2*Scale, CursorY - 2*Scale, 5*Scale, 5*Scale, 0, 0, 8, 8, NULL, 1.f, FPlane(1,1,1,0), FPlane(0,0,0,0), 0 );
	}

	Canvas->CurX  = SavedX;
	Canvas->CurY  = SavedY;
	Canvas->Color = SavedColor;
	unguard;
}

/*-----------------------------------------------------------------------------
	The options dialog's Advanced tab (UnSettings.h, PLAN.md M95).
-----------------------------------------------------------------------------*/

ENGINE_API FSettingsMenu GSettingsMenu;

// The tab's name: the last, after the retail five.
static const TCHAR* MenuTabName = TEXT("Advanced");

// UWindow's font for the controls' text (F_Normal).
enum { MENU_FontNormal = 0 };

//
// A call from here to a script function, its parameters set by name. A
// parameter the call doesn't set is zero, as an optional one left out is.
//
class FScriptCall
{
public:
	FScriptCall( UObject* InObject, const TCHAR* Name )
	:	Object( InObject )
	,	Function( NULL )
	{
		FName FunctionName( Name, FNAME_Find );
		if( Object && FunctionName!=NAME_None )
			Function = Object->FindFunction( FunctionName );
		if( Function )
			Parms.AddZeroed( Max<INT>( Function->ParmsSize, 1 ) );
	}
	~FScriptCall()
	{
		if( Function )
			for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags & CPF_Parm); ++It )
				It->DestroyValue( &Parms(0) + It->Offset );
	}
	FScriptCall& SetStr( const TCHAR* Name, const TCHAR* Value )
	{
		UStrProperty* P = Parm<UStrProperty>( Name );
		if( P )
			*(FString*)(&Parms(0) + P->Offset) = Value;
		return *this;
	}
	FScriptCall& SetObj( const TCHAR* Name, UObject* Value )
	{
		UObjectProperty* P = Parm<UObjectProperty>( Name );
		if( P )
			*(UObject**)(&Parms(0) + P->Offset) = Value;
		return *this;
	}
	FScriptCall& SetFloat( const TCHAR* Name, FLOAT Value )
	{
		UFloatProperty* P = Parm<UFloatProperty>( Name );
		if( P )
			*(FLOAT*)(&Parms(0) + P->Offset) = Value;
		return *this;
	}
	FScriptCall& SetInt( const TCHAR* Name, INT Value )
	{
		UIntProperty* P = Parm<UIntProperty>( Name );
		if( P )
			*(INT*)(&Parms(0) + P->Offset) = Value;
		return *this;
	}
	FScriptCall& SetBool( const TCHAR* Name, UBOOL Value )
	{
		UBoolProperty* P = Parm<UBoolProperty>( Name );
		if( P && Value )
			*(BITFIELD*)(&Parms(0) + P->Offset) |= P->BitMask;
		return *this;
	}

	// Calls it, and gives back the object it returns, if it returns one.
	UObject* Call()
	{
		if( !Function )
		{
			debugf( NAME_Warning, TEXT("Settings: %s has no such function"), Object ? Object->GetName() : TEXT("None") );
			return NULL;
		}
		Object->ProcessEvent( Function, &Parms(0) );
		for( TFieldIterator<UObjectProperty> It(Function); It; ++It )
			if( It->PropertyFlags & CPF_ReturnParm )
				return *(UObject**)(&Parms(0) + It->Offset);
		return NULL;
	}

private:
	UObject*		Object;
	UFunction*		Function;
	TArray<BYTE>	Parms;

	template<class T> T* Parm( const TCHAR* Name )
	{
		if( Function )
			for( TFieldIterator<T> It(Function); It; ++It )
				if( (It->PropertyFlags & CPF_Parm) && appStricmp( It->GetName(), Name )==0 )
					return *It;
		return NULL;
	}
};

//
// A script object's variables, by name. A variable the object hasn't got
// reads as nothing, and isn't written.
//
template<class T> static T* ScriptField( UObject* Object, const TCHAR* Name )
{
	return Object ? FindField<T>( Object->GetClass(), Name ) : NULL;
}
static UObject* GetObjectVar( UObject* Object, const TCHAR* Name )
{
	UObjectProperty* P = ScriptField<UObjectProperty>( Object, Name );
	return P ? *(UObject**)((BYTE*)Object + P->Offset) : NULL;
}
static void SetObjectVar( UObject* Object, const TCHAR* Name, UObject* Value )
{
	UObjectProperty* P = ScriptField<UObjectProperty>( Object, Name );
	if( P )
		*(UObject**)((BYTE*)Object + P->Offset) = Value;
}
static UBOOL GetBoolVar( UObject* Object, const TCHAR* Name )
{
	UBoolProperty* P = ScriptField<UBoolProperty>( Object, Name );
	return P && (*(BITFIELD*)((BYTE*)Object + P->Offset) & P->BitMask);
}
static void SetBoolVar( UObject* Object, const TCHAR* Name, UBOOL Value )
{
	UBoolProperty* P = ScriptField<UBoolProperty>( Object, Name );
	if( !P )
		return;
	BITFIELD& Bits = *(BITFIELD*)((BYTE*)Object + P->Offset);
	Bits = Value ? (Bits | P->BitMask) : (Bits & ~P->BitMask);
}
static FLOAT GetFloatVar( UObject* Object, const TCHAR* Name )
{
	UFloatProperty* P = ScriptField<UFloatProperty>( Object, Name );
	return P ? *(FLOAT*)((BYTE*)Object + P->Offset) : 0.f;
}
static void SetFloatVar( UObject* Object, const TCHAR* Name, FLOAT Value )
{
	UFloatProperty* P = ScriptField<UFloatProperty>( Object, Name );
	if( P )
		*(FLOAT*)((BYTE*)Object + P->Offset) = Value;
}
static FString GetStringVar( UObject* Object, const TCHAR* Name )
{
	UStrProperty* P = ScriptField<UStrProperty>( Object, Name );
	return P ? *(FString*)((BYTE*)Object + P->Offset) : FString();
}
static void SetStringVar( UObject* Object, const TCHAR* Name, const TCHAR* Value )
{
	UStrProperty* P = ScriptField<UStrProperty>( Object, Name );
	if( P )
		*(FString*)((BYTE*)Object + P->Offset) = Value;
}
static UBOOL IsOn( const TCHAR* Value )
{
	return appStricmp( Value, TEXT("True") )==0 || appStricmp( Value, TEXT("On") )==0 || appStricmp( Value, TEXT("Yes") )==0 || (IsNumber(Value) && appAtof(Value)!=0.f);
}

// Whether the tab has a setting: not the two the dialog has already, the
// render device (the Video page's Change) and reverb (the Audio page's).
static UBOOL OnMenu( const FSetting& S )
{
	return S.Owner!=OWNER_RenderDevice && S.Owner!=OWNER_Reverb;
}

// A setting with two values, off and on, is a checkbox; any other a list.
static UBOOL IsCheckbox( const FSetting& S )
{
	return S.Choices==OnOff;
}

// A line's help, in the dialog's status bar: its short one, and when a
// change takes effect, unless at once.
static FString MenuHelp( const FSetting& S )
{
	FString Help = S.MenuHelp;
	if( S.Apply==APPLY_Device )
		Help += TEXT(" Applies when the options close.");
	else if( S.Apply==APPLY_Game )
		Help += TEXT(" Applies when the game starts again.");
	return Help;
}

FSettingsMenu::FSettingsMenu()
:	Dialog( NULL )
,	Tab( NULL )
,	Client( NULL )
,	WasOpen( 0 )
,	RestartDevice( 0 )
,	RestartGame( 0 )
,	CheckedCommandLine( 0 )
,	GreyedLines( 0 )
,	WindowClass( NULL )
,	ParentOfs( 0 )
{}

//
// The console's options dialog, if it has been made, and whether it's open:
// a framed window among the root's children, whose client area is UMenu's
// DS9_OptionsClientWindow.
//
UObject* FSettingsMenu::FindDialog( UViewport* Viewport, UBOOL& Open )
{
	Open = 0;
	UClass* OptionsClass = FindObject<UClass>( ANY_PACKAGE, TEXT("DS9_OptionsClientWindow") );
	UObject* Root = GetObjectVar( Viewport->Console, TEXT("Root") );
	if( !OptionsClass || !Root )
		return NULL;
	for( UObject* Window=GetObjectVar(Root,TEXT("FirstChildWindow")); Window; Window=GetObjectVar(Window,TEXT("NextSiblingWindow")) )
	{
		UObject* ClientArea = GetObjectVar( Window, TEXT("ClientArea") );
		if( ClientArea && ClientArea->IsA(OptionsClass) )
		{
			Open = GetBoolVar( Root, TEXT("bWindowVisible") ) && GetBoolVar( Window, TEXT("bWindowVisible") );
			return ClientArea;
		}
	}
	return NULL;
}

//
// Adds the tab to the dialog: a scrolling page, as the retail tabs are,
// whose client area is UMenu's plain page, and on it a heading for each
// of the overlay's pages and a control for each of its settings, laid out
// as the retail pages lay theirs out.
//
void FSettingsMenu::AddTab( UViewport* Viewport, UObject* InDialog )
{
	guard(FSettingsMenu::AddTab);
	UObject* PageControl  = GetObjectVar( InDialog, TEXT("Pages") );
	UClass*  ScrollClass  = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowScrollingDialogClient") );
	UClass*  PageClass    = FindObject<UClass>( ANY_PACKAGE, TEXT("UMenuPageWindow") );
	UClass*  LabelClass   = FindObject<UClass>( ANY_PACKAGE, TEXT("UMenuLabelControl") );
	UClass*  CheckClass   = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowCheckbox") );
	UClass*  ComboClass   = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowComboControl") );
	UClassProperty* ClientClass = ScrollClass ? FindField<UClassProperty>( ScrollClass, TEXT("ClientClass") ) : NULL;
	if( !PageControl || !PageClass || !LabelClass || !CheckClass || !ComboClass || !ClientClass || !ScrollClass->Defaults.Num() )
	{
		debugf( NAME_Warning, TEXT("Settings: the options dialog isn't as expected; no %s tab"), MenuTabName );
		Dialog = InDialog;
		return;
	}

	// The scrolling page makes its client area from its class's default,
	// which is set for this page alone.
	UClass*& DefaultClientClass = *(UClass**)(&ScrollClass->Defaults(0) + ClientClass->Offset);
	UClass* SavedClientClass = DefaultClientClass;
	DefaultClientClass = PageClass;
	UObject* NewTab = FScriptCall( PageControl, TEXT("AddPage") ).SetStr( TEXT("Caption"), MenuTabName ).SetObj( TEXT("PageClass"), ScrollClass ).Call();
	DefaultClientClass = SavedClientClass;
	UObject* Page = GetObjectVar( NewTab, TEXT("Page") );
	UObject* NewClient = GetObjectVar( Page, TEXT("ClientArea") );
	Dialog = InDialog;
	if( !NewClient )
		return;
	Tab    = NewTab;
	Client = NewClient;

	// Laid out as the retail pages are: a list across the middle three
	// quarters of the page, its box 92 wide on the right; a checkbox half
	// the page wide, from the same place; a line every 25. Their labels
	// start with a #, which the look's font draws as a bullet.
	FLOAT Width   = GetFloatVar( Client, TEXT("WinWidth") );
	INT   Across  = (INT)(Width / 4 * 3);
	INT   Left    = (INT)((Width - Across) / 2);
	INT   Half    = (INT)(Width / 2);
	FLOAT Y       = 10.f;
	for( INT p=0; p<ARRAY_COUNT(Pages); p++ )
	{
		INT Count = 0;
		for( INT i=0; i<Pages[p].Num; i++ )
			Count += OnMenu( Pages[p].Settings[i] );
		if( !Count )
			continue;

		if( Y>10.f )
			Y += 10.f;
		UObject* Heading = FScriptCall( Client, TEXT("CreateControl") ).SetObj( TEXT("ControlClass"), LabelClass )
			.SetFloat( TEXT("X"), Left ).SetFloat( TEXT("Y"), Y ).SetFloat( TEXT("W"), Across ).SetFloat( TEXT("H"), 1 ).Call();
		FScriptCall( Heading, TEXT("SetText") ).SetStr( TEXT("NewText"), *FString(Pages[p].Name).Caps() ).Call();
		FScriptCall( Heading, TEXT("SetFont") ).SetInt( TEXT("NewFont"), MENU_FontNormal ).Call();
		Y += 20.f;

		for( INT i=0; i<Pages[p].Num; i++ )
		{
			const FSetting& S = Pages[p].Settings[i];
			if( !OnMenu(S) )
				continue;
			UBOOL Check = IsCheckbox( S );
			UObject* Control = FScriptCall( Client, TEXT("CreateControl") ).SetObj( TEXT("ControlClass"), Check ? CheckClass : ComboClass )
				.SetFloat( TEXT("X"), Left ).SetFloat( TEXT("Y"), Y ).SetFloat( TEXT("W"), Check ? Half : Across ).SetFloat( TEXT("H"), 1 ).Call();
			if( !Control )
				continue;
			FScriptCall( Control, TEXT("SetText") ).SetStr( TEXT("NewText"), *(FString(TEXT("# ")) + FString(S.Label).Caps()) ).Call();
			FScriptCall( Control, TEXT("SetHelpText") ).SetStr( TEXT("NewHelpText"), *MenuHelp(S) ).Call();
			FScriptCall( Control, TEXT("SetFont") ).SetInt( TEXT("NewFont"), MENU_FontNormal ).Call();
			if( !Check )
			{
				FScriptCall( Control, TEXT("SetEditable") ).SetBool( TEXT("bNewCanEdit"), 0 ).Call();
				SetFloatVar( Control, TEXT("EditBoxWidth"), 92.f );
			}
			FLine& Line   = *new(Lines)FLine;
			Line.Setting  = &S;
			Line.Control  = Control;
			Line.Checkbox = Check;
			Y += 25.f;
		}
	}
	SetFloatVar( Client, TEXT("DesiredHeight"), Y );
	WindowClass = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowWindow") );
	UObjectProperty* Parent = WindowClass ? FindField<UObjectProperty>( WindowClass, TEXT("ParentWindow") ) : NULL;
	ParentOfs = Parent ? Parent->Offset : 0;
	debugf( TEXT("Settings: added the %s tab to the options, with %i settings"), MenuTabName, Lines.Num() );
	unguard;
}

//
// Shows a value on a line's control, and remembers it as the one shown.
//
void FSettingsMenu::Show( UViewport* Viewport, FLine& Line, const FString& Value )
{
	if( Line.Checkbox )
	{
		UBOOL On = IsOn( *Value );
		SetBoolVar( Line.Control, TEXT("bChecked"), On );
		Line.Shown = On ? TEXT("True") : TEXT("False");
		return;
	}

	// The value's caption, or a number of the player's own as it is.
	TArray<FString> Values, Captions;
	GetChoices( Viewport, *Line.Setting, Values, Captions );
	FString Caption = Value, Shown = Value;
	UBOOL Found = 0;
	for( INT i=0; i<Values.Num() && !Found; i++ )
		if( SameValue( *Values(i), *Value ) )
			Caption = Captions(i), Shown = Values(i), Found = 1;
	if( !Found && IsNumber(*Value) )
		Caption = FString::Printf( TEXT("%g"), appAtof(*Value) );
	FScriptCall( Line.Control, TEXT("SetValue") ).SetStr( TEXT("NewValue"), *Caption ).SetStr( TEXT("NewValue2"), *Shown ).Call();
	Line.Shown = Shown;
}

//
// Keeps the tab and the settings in step, while the dialog is open: a
// control the player changed is saved, unless its line can't be changed
// now, when it is put back; a setting changed elsewhere is shown; and each
// line is greyed or not, its help saying why.
//
void FSettingsMenu::Update( UViewport* Viewport )
{
	guard(FSettingsMenu::Update);
	FString Tracing = TracingProblem( Viewport );
	UTexture* Checked   = FindObject<UTexture>( ANY_PACKAGE, TEXT("DS9_Check") );
	UTexture* Unchecked = FindObject<UTexture>( ANY_PACKAGE, TEXT("DS9_UnCheck") );
	for( INT i=0; i<Lines.Num(); i++ )
	{
		FLine& Line = Lines(i);
		const FSetting& S = *Line.Setting;
		FString Value;
		UBOOL Has = ReadSetting( Viewport, S, Value );
		FString Why = WhyNot( Viewport, S, Has, S.Needs ? Tracing : FString() );

		// What the control shows now.
		FString Now;
		if( Line.Checkbox )
			Now = GetBoolVar( Line.Control, TEXT("bChecked") ) ? TEXT("True") : TEXT("False");
		else
			Now = GetStringVar( GetObjectVar( Line.Control, TEXT("EditBox") ), TEXT("Value2") );

		if( !SameValue( *Now, *Line.Shown ) )
		{
			if( Why.Len() )
				Show( Viewport, Line, Value );
			else
			{
				WriteSetting( Viewport, S, *Now, RestartDevice, RestartGame );
				Line.Shown = Now;
			}
		}
		else if( Has && !SameValue( *(Line.Checkbox ? FString(IsOn(*Value) ? TEXT("True") : TEXT("False")) : Value), *Line.Shown ) )
			Show( Viewport, Line, Value );

		// Greyed, or not.
		UBOOL Greyed = Why.Len()!=0;
		if( Line.Checkbox )
		{
			// The look draws a disabled checkbox with its DisabledTexture,
			// which it doesn't set: the box as it is, then.
			SetObjectVar( Line.Control, TEXT("DisabledTexture"), GetBoolVar( Line.Control, TEXT("bChecked") ) ? Checked : Unchecked );
			if( Greyed!=Line.Greyed )
				SetBoolVar( Line.Control, TEXT("bDisabled"), Greyed );
		}
		if( Greyed!=Line.Greyed )
		{
			GreyedLines += Greyed ? 1 : -1;
			SetStringVar( Line.Control, TEXT("HelpText"), Greyed ? *Why : *MenuHelp(S) );
			Line.Greyed = Greyed;
		}
	}
	unguard;
}

UBOOL FSettingsMenu::Dims( UObject* Window ) const
{
	if( !GreyedLines || !Client || !ParentOfs || !Window || !Window->IsA(WindowClass) )
		return 0;

	// Up the window's parents to the tab's client area: the window just
	// below it is the line's control. The controls' parts are only a few
	// windows deep.
	for( INT Depth=0; Window && Depth<8; Depth++ )
	{
		UObject* Parent = *(UObject**)((BYTE*)Window + ParentOfs);
		if( Parent==Client )
		{
			for( INT i=0; i<Lines.Num(); i++ )
				if( Lines(i).Control==Window )
					return Lines(i).Greyed;
			return 0;
		}
		Window = Parent;
	}
	return 0;
}

void FSettingsMenu::Tick( UViewport* Viewport )
{
	guard(FSettingsMenu::Tick);
	if( GIsEditor || !Viewport || !Viewport->Actor || !Viewport->Console )
		return;

	// The command line may ask for the dialog to be open on a tab, for the
	// harness's pictures: once the level has run for a second, so that its
	// fade from black is over, as the overlay's -opensettings waits.
	ALevelInfo* Info = Viewport->Actor->Level;
	if( !CheckedCommandLine && Info && Info->TimeSeconds>=1.f )
	{
		CheckedCommandLine = 1;
		FString Name;
		if( Parse( appCmdLine(), TEXT("OPENOPTIONS="), Name ) || ParseParam( appCmdLine(), TEXT("OPENOPTIONS") ) )
		{
			OpenOn = Name.Len() ? Name : FString(MenuTabName);
			Viewport->Console->GotoState( FName(TEXT("Menuing")) );
		}
	}

	// The dialog, and the tab on it. A dialog not seen before, or one whose
	// tab has gone, gets it.
	UBOOL Open = 0;
	UObject* Found = FindDialog( Viewport, Open );
	UBOOL TabThere = 0;
	if( Found && Found==Dialog )
	{
		if( !Tab )
			TabThere = 1;
		UObject* Items = GetObjectVar( GetObjectVar( Found, TEXT("Pages") ), TEXT("Items") );
		for( UObject* Item=GetObjectVar(Items,TEXT("Next")); Item && !TabThere; Item=GetObjectVar(Item,TEXT("Next")) )
			TabThere = Item==Tab;
	}
	if( !TabThere )
	{
		Dialog = Tab = Client = NULL;
		Lines.Empty();
		GreyedLines = 0;
		if( Found )
			AddTab( Viewport, Found );
	}

	if( Open && Client )
	{
		// Just opened: the lists again (the displays may have changed),
		// and every line as the settings are.
		if( !WasOpen )
		{
			debugf( TEXT("Settings: the options opened") );
			for( INT i=0; i<Lines.Num(); i++ )
			{
				FLine& Line = Lines(i);
				if( !Line.Checkbox )
				{
					FScriptCall( Line.Control, TEXT("Clear") ).Call();
					TArray<FString> Values, Captions;
					GetChoices( Viewport, *Line.Setting, Values, Captions );
					for( INT j=0; j<Values.Num(); j++ )
						FScriptCall( Line.Control, TEXT("AddItem") ).SetStr( TEXT("S"), *Captions(j) ).SetStr( TEXT("S2"), *Values(j) ).Call();
				}
				FString Value;
				ReadSetting( Viewport, *Line.Setting, Value );
				Show( Viewport, Line, Value );
			}
		}
		Update( Viewport );

		// The tab -openoptions asked for.
		if( OpenOn.Len() )
		{
			// By its caption, in any case, as the command line may have it.
			UObject* PageControl = GetObjectVar( Dialog, TEXT("Pages") );
			UObject* Wanted = NULL;
			for( UObject* Item=GetObjectVar(GetObjectVar(PageControl,TEXT("Items")),TEXT("Next")); Item && !Wanted; Item=GetObjectVar(Item,TEXT("Next")) )
				if( GetStringVar( Item, TEXT("Caption") )==OpenOn )
					Wanted = Item;
			if( Wanted )
			{
				FScriptCall( PageControl, TEXT("GotoTab") ).SetObj( TEXT("NewSelected"), Wanted ).Call();
				debugf( TEXT("Settings: the options opened on %s"), *OpenOn );
			}
			else debugf( NAME_Warning, TEXT("Settings: the options have no %s tab"), *OpenOn );
			OpenOn = TEXT("");
		}
	}

	// Closed: what waits for it starts again.
	if( WasOpen && !Open )
	{
		debugf( TEXT("Settings: the options closed") );
		GConfig->Flush( 0 );
		ApplyRestarts( Viewport, RestartDevice, RestartGame );
	}
	WasOpen = Open && Client;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
