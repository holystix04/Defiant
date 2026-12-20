/*=============================================================================
	CTVEDialog.h: the level's dialogue engine (CTVE_Dialog.cpp).
=============================================================================*/

/*-----------------------------------------------------------------------------
	Lines and names.
-----------------------------------------------------------------------------*/

//
// A name a dialogue file may use, and its number.
//
struct FDialogName
{
	SWORD		Index;
	FString		Name;
	friend FArchive& operator<<( FArchive& Ar, FDialogName& N )
	{
		guard(DialogName<<);
		Ar << N.Index;
		Ar << N.Name;
		return Ar;
		unguard;
	}
};

//
// Bits of FDialogLine::Flags.
//
enum EDialogLineFlags
{
	DLF_Continued	= 0x0001,	// Only follows the line before it.
	DLF_Generic		= 0x0002,	// From the file every level uses.
};

//
// One line of dialogue. The field is what lines are found by: the type, the
// speaker, the listener and a number, of three characters each, and the mission.
//
struct FDialogLine
{
	_WORD		Flags;
	SWORD		Priority;		// Number of the type; the lower goes first.
	SWORD		TimesPlayed;
	SWORD		Index;
	SWORD		FileLine;
	SWORD		NextLine;		// What the speaker goes on with.
	SWORD		ReturnLine;		// What the line before this one ends with.
	FString		SoundName;
	FString		Field;
	FString		Text;
	FLOAT		Delay;
	FString		NextField;		// To find NextLine by,
	FString		ReturnField;	// and ReturnLine.
	FName		Tag;
	FString		Events;			// Happen when the line ends.
	FString		Condition;
	FName		CameraTag;
	SWORD		Camera;
	FName		SpeakerAnim;
	FName		ListenerAnim;
	FName		SpeakerFace;
	FName		ListenerFace;
	FDialogLine()
	:	Camera(INDEX_NONE)
	{}
	friend FArchive& operator<<( FArchive& Ar, FDialogLine& L )
	{
		guard(DialogLine<<);
		Ar << L.Flags << L.Priority << L.TimesPlayed << L.Index << L.FileLine << L.NextLine << L.ReturnLine;
		Ar << L.SoundName << L.Field << L.Text << L.Delay << L.NextField << L.ReturnField
			<< L.Tag << L.Events << L.Condition;
		if( Ar.Ver() > 70 )
		{
			Ar << L.CameraTag << L.Camera;
			Ar << L.SpeakerAnim << L.ListenerAnim << L.SpeakerFace << L.ListenerFace;
		}
		return Ar;
		unguard;
	}
};

//
// A line being spoken, and one waiting to be.
//
struct FDialogPlaying
{
	INT			Thread;
	SWORD		Line;
	SWORD		ReturnTo;		// The line whose return line ends this thread.
	FLOAT		EndTime;
	AActor*		Speaker;
	USound*		Sound;
	friend FArchive& operator<<( FArchive& Ar, FDialogPlaying& P )
	{
		guard(DialogPlaying<<);
		Ar << P.Line << P.ReturnTo << P.EndTime << P.Speaker;
		if( Ar.Ver() > 71 )
			Ar << P.Thread;
		// A saved game doesn't hold the sound: a line loaded from one goes on
		// without it. Other archives see it, so that the garbage collector
		// keeps the sound while the line plays; StopLine destroys it when the
		// line ends, and a pointer the collector didn't see would be freed
		// under it. The undo buffer writes and reads it the same way.
		if( Ar.IsPersistent() )
		{
			if( Ar.IsLoading() )
				P.Sound = NULL;
		}
		else
			Ar << *(UObject**)&P.Sound;	// USound is only declared here.
		return Ar;
		unguard;
	}
};
struct FDialogQueued
{
	INT			Thread;
	SWORD		Line;
	AActor*		Speaker;
	friend FArchive& operator<<( FArchive& Ar, FDialogQueued& Q )
	{
		guard(DialogQueued<<);
		Ar << Q.Line << Q.Speaker;
		if( Ar.Ver() > 71 )
			Ar << Q.Thread;
		return Ar;
		unguard;
	}
};

//
// Bits of FCameraDirection::Flags.
//
enum ECameraDirectionFlags
{
	CAMF_Absolute	= 0x0001,	// At a place in the level,
	CAMF_Relative	= 0x0002,	// or seen from the speaker,
	CAMF_Distance	= 0x0004,	// or only so far away.
	CAMF_Moving		= 0x0008,	// Moves while the line is spoken.
	CAMF_Viewer		= 0x0010,	// The speaker is on the viewer.
	CAMF_Hud		= 0x0020,	// The speaker is on the hud.
};

//
// Where the camera looks from while a line is spoken.
//
struct FCameraDirection
{
	DWORD		Flags;
	FVector		Location;		// The distance is in X.
	FVector		Degrees;
	FLOAT		FOV;
	FLOAT		ZoomRate;
	FLOAT		DollyRate;
	FVector		TumbleRate;
	FCameraDirection()
	:	Flags(0)
	{}
	FCameraDirection( const TCHAR* Text );
	UBOOL operator==( const FCameraDirection& Other ) const;
	friend FArchive& operator<<( FArchive& Ar, FCameraDirection& C )
	{
		guard(FCameraDirection<<);
		Ar << C.Flags << C.Location << C.Degrees << C.FOV << C.ZoomRate << C.DollyRate << C.TumbleRate;
		return Ar;
		unguard;
	}
};

/*-----------------------------------------------------------------------------
	FDialogEngine.
-----------------------------------------------------------------------------*/

//
// Everything that can be said in a level, and what is being said.
//
class FDialogEngine
{
public:
	INT							bInitialized;
	INT							NextThread;
	ULevel*						Level;
	TArray<FDialogName>			Missions;
	TArray<FDialogName>			Types;
	TArray<FDialogName>			Speakers;
	TArray<FDialogName>			Faces;
	TArray<FDialogLine>			Lines;
	TArray<FDialogPlaying>		Playing;
	TArray<FDialogQueued>		Queued;
	TArray<FCameraDirection>	Cameras;
	FDialogEngine()
	:	bInitialized(0)
	{}

	// Speaking.
	INT PlayDialog( AActor* Speaker, FString& Type, FName FilterTag, FName ListenerTag, FName SpeakerTag, FString LineID );
	INT PlayDialogLine( AActor* Speaker, const FString& Field, FName Tag, INT Exclude, INT PlayIndex );
	INT StartLine( AActor* Speaker, INT LineNum, INT PlayIndex, INT Thread );
	void StopLine( INT PlayIndex );
	void TickDialog( FLOAT DeltaSeconds );
	void NoteActorDestroyed( AActor* Actor );
	UBOOL IsThreadPlaying( INT Thread );
	UBOOL IsTypePlaying( const TCHAR* Type );
	UBOOL GetCameraData( FVector& Location, FRotator& Rotation, FLOAT& FOV, FLOAT& Dist );

	// Finding lines.
	INT MakeField( FString& Field, AActor* Speaker, const FString& Type, FName ListenerTag, FName SpeakerTag, FString LineID );
	INT FindBestDialogLine( INT& LineNum, AActor* Speaker, const FString& Field, FName Tag, INT Exclude );
	INT FindMatchingLines( const FString& Field, TArray<FDialogLine*>& Matches, _WORD Exclude );
	UBOOL PreDetermineFollowingLine( const FString& Field, SWORD& LineNum, _WORD Exclude );
	UBOOL IsShortLine( INT LineNum );
	INT CheckMissionType( INT LineNum, UBOOL bSwitch );

	// The files.
	void InitDialog( ULevel* InLevel );
	void ParseDialogFile( FString File );
	void FillOutValidNames( const TCHAR* ListName, TArray<FDialogName>& Names, const TCHAR* Str, INT Len );
	INT IsValidName( const TCHAR* ListName, INT FileLine, const TCHAR* Name, TArray<FDialogName>& Names );
	INT AddCameraDirection( const TCHAR* Text );

	// Events and conditions.
	void ProcessEvent( const TCHAR* Events );
	INT Conditional( AActor* Speaker, const TCHAR* Condition );
	INT VariableConditional( AActor* Speaker, const TCHAR* Condition );
	INT EventConditional( AActor* Speaker, const TCHAR* Condition );

	friend FArchive& operator<<( FArchive& Ar, FDialogEngine& D )
	{
		guard(DialogEngine<<);
		Ar << D.bInitialized;
		Ar << D.Missions << D.Types << D.Speakers << D.Lines << D.Playing << D.Queued;
		if( Ar.Ver() > 70 )
		{
			Ar << D.Faces;
			Ar << D.Cameras;
			if( Ar.Ver() > 71 )
				Ar << D.NextThread;
		}
		return Ar;
		unguard;
	}
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
