/*=============================================================================
	UnFractal.h: the procedural textures in Fire.dll.

	Part of Defiant, a reconstruction of Star Trek: Deep Space Nine - The
	Fallen (Unreal Engine 1, build 338). Member layouts follow the classes
	in Fire.u; names and signatures follow Fire.dll's export table.
=============================================================================*/

#include "Engine.h"

/*----------------------------------------------------------------------------
	Shared helpers.
----------------------------------------------------------------------------*/

// A line for the lightning sparks: start point and extent.
struct LineSeg
{
	BYTE Xpos GCC_BASE(UTexture), Ypos, Xlen, Ylen;
};

/*----------------------------------------------------------------------------
	UFractalTexture: the base of every texture here.
----------------------------------------------------------------------------*/

class DLL_EXPORT_CLASS UFractalTexture : public UTexture
{
	DECLARE_ABSTRACT_CLASS(UFractalTexture,UTexture,0,Fire)

	// All transient.
	INT		UMask;
	INT		VMask;
	INT		LightOutput;
	INT		SoundOutput;
	INT		GlobalPhase;
	BYTE	DrawPhase;
	BYTE	AuxPhase;

	UFractalTexture();

	// UObject interface.
	void PostLoad();
	void PostEditChange()
	{
		PostLoad();
	}

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	DWORD GetExtraTexturesPtr( UTexture** ExtraTextures );

	// UFractalTexture interface.
	virtual void TouchTexture( INT UPos, INT VPos, FLOAT Magnitude )
	{}
};

/*----------------------------------------------------------------------------
	UFireTexture.
----------------------------------------------------------------------------*/

// Spark limits.
#define MAXSPARKSINIT	1024	// Sparks a new texture has room for.
#define MAXSPARKSLIMIT	8192	// The most SparksLimit may ask for.
#define MINSPARKSLIMIT	4		// The fewest.

// Spark types (FireTexture.ESpark).
enum ESpark
{
	SPARK_Burn,
	SPARK_Sparkle,
	SPARK_Pulse,
	SPARK_Signal,
	SPARK_Blaze,
	SPARK_OzHasSpoken,
	SPARK_Cone,
	SPARK_BlazeRight,
	SPARK_BlazeLeft,
	SPARK_Cylinder,
	SPARK_Cylinder3D,
	SPARK_Lissajous,
	SPARK_Jugglers,
	SPARK_Emit,
	SPARK_Fountain,
	SPARK_Flocks,
	SPARK_Eels,
	SPARK_Organic,
	SPARK_WanderOrganic,
	SPARK_RandomCloud,
	SPARK_CustomCloud,
	SPARK_LocalCloud,
	SPARK_Stars,
	SPARK_LineLightning,
	SPARK_RampLightning,
	SPARK_SphereLightning,
	SPARK_Wheel,
	SPARK_Gametes,
	SPARK_Sprinkler,
	SPARK_LASTTYPE,
};

// Editor drawing modes (FireTexture.DMode).
enum DMode
{
	DRAW_Normal,
	DRAW_Lathe,
	DRAW_Lathe_2,
	DRAW_Lathe_3,
	DRAW_Lathe_4,
};

// One spark (FireTexture.Spark). What ByteA-ByteD mean depends on the type.
class DLL_EXPORT_CLASS FSpark
{
public:
	BYTE	Type;
	BYTE	Heat;
	BYTE	X;
	BYTE	Y;
	BYTE	ByteA;
	BYTE	ByteB;
	BYTE	ByteC;
	BYTE	ByteD;

	friend FArchive& operator<<( FArchive& Ar, FSpark& S )
	{
		return Ar << S.Type << S.Heat << S.X << S.Y << S.ByteA << S.ByteB << S.ByteC << S.ByteD;
	}
};

class DLL_EXPORT_CLASS UFireTexture : public UFractalTexture
{
	DECLARE_CLASS(UFireTexture,UFractalTexture,0,Fire)

	// Saved with the texture.
	BYTE		SparkType GCC_BASE(UFractalTexture);
	BYTE		RenderHeat;
	BITFIELD	bRising:1 GCC_PACK(4);
	BYTE		FX_Heat GCC_PACK(4);
	BYTE		FX_Size;
	BYTE		FX_AuxSize;
	BYTE		FX_Area;
	BYTE		FX_Frequency;
	BYTE		FX_Phase;
	BYTE		FX_HorizSpeed;
	BYTE		FX_VertSpeed;
	BYTE		DrawMode;
	INT			SparksLimit;
	INT			NumSparks;
	TArray<FSpark> Sparks;

	// Transient.
	INT			OldRenderHeat;
	BYTE		RenderTable[1028];
	BYTE		StarStatus;
	BYTE		PenDownX;
	BYTE		PenDownY;

	UFireTexture();

	// UObject interface.
	void PostLoad();
	void Serialize( FArchive& Ar );

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	void Clear( DWORD ClearFlags );
	void ConstantTimeTick();
	void MousePosition( DWORD Buttons, FLOAT X, FLOAT Y );
	void Click( DWORD Buttons, FLOAT X, FLOAT Y );

	// UFractalTexture interface.
	void TouchTexture( INT UPos, INT VPos, FLOAT Magnitude );

private:
	void AddSpark( INT SparkX, INT SparkY );
	void CloseSpark( INT SparkX, INT SparkY );
	void DeleteSparks( INT SparkX, INT SparkY, INT AreaWidth );
	void DrawSparkLine( INT StartX, INT StartY, INT DestX, INT DestY, INT Density );
	void FirePaint( INT MouseX, INT MouseY, DWORD Buttons );
	void MoveSparkXY( FSpark* Spark, SBYTE XSpeed, SBYTE YSpeed );
	void MoveSpark( FSpark* Spark );
	void MoveSparkAngle( FSpark* Spark, BYTE Direction );
	void MoveSparkTwo( FSpark* Spark );
	void DrawFlashRamp( LineSeg Line, BYTE Color1, BYTE Color2 );
	void RedrawSparks();
	void PostDrawSparks();
	void TempDrawSpark( INT PosX, INT PosY, INT Intensity );
};

/*----------------------------------------------------------------------------
	UWaterTexture.
----------------------------------------------------------------------------*/

#define MaxDrops 256

// Drop types (WaterTexture.WDrop).
enum EDrop
{
	DROP_FixedDepth,
	DROP_PhaseSpot,
	DROP_ShallowSpot,
	DROP_HalfAmpl,
	DROP_RandomMover,
	DROP_FixedRandomSpot,
	DROP_WhirlyThing,
	DROP_BigWhirly,
	DROP_HorizontalLine,
	DROP_VerticalLine,
	DROP_DiagonalLine1,
	DROP_DiagonalLine2,
	DROP_HorizontalOsc,
	DROP_VerticalOsc,
	DROP_DiagonalOsc1,
	DROP_DiagonalOsc2,
	DROP_RainDrops,
	DROP_AreaClamp,
	DROP_LeakyTap,
	DROP_DrippyTap,
};

// One drop (WaterTexture.ADrop). What ByteA-ByteD mean depends on the type.
struct DLL_EXPORT_CLASS FDrop
{
	BYTE	Type;
	BYTE	Depth;
	BYTE	X;
	BYTE	Y;
	BYTE	ByteA;
	BYTE	ByteB;
	BYTE	ByteC;
	BYTE	ByteD;
};

class DLL_EXPORT_CLASS UWaterTexture : public UFractalTexture
{
	DECLARE_ABSTRACT_CLASS(UWaterTexture,UFractalTexture,0,Fire)

	// Saved with the texture.
	BYTE		DropType GCC_BASE(UFractalTexture);
	BYTE		WaveAmp;
	BYTE		FX_Frequency;
	BYTE		FX_Phase;
	BYTE		FX_Amplitude;
	BYTE		FX_Speed;
	BYTE		FX_Radius;
	BYTE		FX_Size;
	BYTE		FX_Depth;
	BYTE		FX_Time;
	INT			NumDrops;
	FDrop		Drops[MaxDrops];

	// Transient.
	BYTE*		SourceFields;
	BYTE		RenderTable[1028];
	BYTE		WaterTable[1536];
	BYTE		WaterParity;
	INT			OldWaveAmp;

	UWaterTexture();

	// UObject interface.
	void PostLoad();
	void Destroy();

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	void Clear( DWORD ClearFlags );
	void MousePosition( DWORD Buttons, FLOAT X, FLOAT Y );
	void Click( DWORD Buttons, FLOAT X, FLOAT Y );

	// UFractalTexture interface.
	void TouchTexture( INT UPos, INT VPos, FLOAT Magnitude );

	// UWaterTexture interface.
	void CalculateWater();
	void WaterRedrawDrops();

private:
	void AddDrop( INT DropX, INT DropY );
	void DeleteDrops( INT DropX, INT DropY, INT AreaWidth );
	void WaterPaint( INT MouseX, INT MouseY, DWORD Buttons );
};

/*----------------------------------------------------------------------------
	UWaveTexture: water lit as a bump map.
----------------------------------------------------------------------------*/

class DLL_EXPORT_CLASS UWaveTexture : public UWaterTexture
{
	DECLARE_CLASS(UWaveTexture,UWaterTexture,0,Fire)

	BYTE	BumpMapLight GCC_BASE(UWaterTexture);
	BYTE	BumpMapAngle;
	BYTE	PhongRange;
	BYTE	PhongSize;

	UWaveTexture();

	// UObject interface.
	void PostLoad();

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	void Clear( DWORD ClearFlags );
	void ConstantTimeTick();

	// UWaveTexture interface.
	void SetWaveLight();
};

/*----------------------------------------------------------------------------
	UWetTexture: another texture seen through moving water.
----------------------------------------------------------------------------*/

class DLL_EXPORT_CLASS UWetTexture : public UWaterTexture
{
	DECLARE_CLASS(UWetTexture,UWaterTexture,0,Fire)

	UTexture*	SourceTexture GCC_BASE(UWaterTexture);
	UTexture*	OldSourceTex;
	BYTE*		LocalSourceBitmap;

	UWetTexture();

	// UObject interface.
	void PostLoad();
	void Destroy();

	// UBitmap interface: brings the source up to date first.
	void Lock( FTextureInfo& TextureInfo, FTime Time, INT LOD, URenderDevice* RenDev )
	{
		if( SourceTexture )
		{
			FTextureInfo SourceInfo;
			if( SourceTexture != this )
			{
				SourceTexture->Lock( SourceInfo, Time, 0, NULL );
				SourceTexture->Unlock( SourceInfo );
			}
		}
		Super::Lock( TextureInfo, Time, 0, RenDev );
	}

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	void Clear( DWORD ClearFlags );
	void ConstantTimeTick();
	DWORD GetExtraTexturesPtr( UTexture** ExtraTextures );

private:
	void SetRefractionTable();
	void ApplyWetTexture();
};

/*----------------------------------------------------------------------------
	UIceTexture: a texture panned over another as through glass.
----------------------------------------------------------------------------*/

#define MaxGuideKeys 64

// Panning styles (IceTexture.PanningType).
enum PanningType
{
	SLIDE_Linear,
	SLIDE_Circular,
	SLIDE_Gestation,
	SLIDE_WavyX,
	SLIDE_WavyY,
};

// Timing (IceTexture.TimingType).
enum TimingType
{
	TIME_FrameRateSync,
	TIME_RealTimeScroll,
};

// A guide point for panning; declared, and exported, but unused.
struct DLL_EXPORT_CLASS KeyPoint
{
	BYTE	X;
	BYTE	Y;
	BYTE	SpeedX;
	BYTE	SpeedY;
	BYTE	Pause1;
	BYTE	Pause2;
	BYTE	Pause3;
	BYTE	Pause4;
};

class DLL_EXPORT_CLASS UIceTexture : public UFractalTexture
{
	DECLARE_CLASS(UIceTexture,UFractalTexture,0,Fire)

	// Saved with the texture.
	UTexture*	GlassTexture GCC_BASE(UFractalTexture);
	UTexture*	SourceTexture;
	BYTE		PanningStyle;
	BYTE		TimeMethod;
	BYTE		HorizPanSpeed;
	BYTE		VertPanSpeed;
	BYTE		Frequency;
	BYTE		Amplitude;
	BITFIELD	MoveIce:1 GCC_PACK(4);
	FLOAT		MasterCount;
	FLOAT		UDisplace;
	FLOAT		VDisplace;
	FLOAT		UPosition;
	FLOAT		VPosition;

	// Transient.
	FLOAT		TickAccu;
	INT			OldUDisplace;
	INT			OldVDisplace;
	UTexture*	OldGlassTex;
	UTexture*	OldSourceTex;
	BYTE*		LocalSource;
	INT			ForceRefresh;

	UIceTexture();

	// UObject interface.
	void PostLoad();
	void Destroy();

	// UBitmap interface: brings the glass and source up to date first.
	void Lock( FTextureInfo& TextureInfo, FTime Time, INT LOD, URenderDevice* RenDev )
	{
		if( GlassTexture )
		{
			FTextureInfo GlassInfo;
			if( GlassTexture != this )
			{
				GlassTexture->Lock( GlassInfo, Time, 0, NULL );
				GlassTexture->Unlock( GlassInfo );
			}
		}
		if( SourceTexture )
		{
			FTextureInfo SourceInfo;
			if( SourceTexture != this )
			{
				SourceTexture->Lock( SourceInfo, Time, 0, NULL );
				SourceTexture->Unlock( SourceInfo );
			}
		}
		Super::Lock( TextureInfo, Time, 0, RenDev );
	}

	// UTexture interface.
	void Init( INT InUSize, INT InVSize );
	void Clear( DWORD ClearFlags );
	void ConstantTimeTick();
	void Tick( FLOAT DeltaSeconds );
	void MousePosition( DWORD Buttons, FLOAT X, FLOAT Y );
	void Click( DWORD Buttons, FLOAT X, FLOAT Y );
	DWORD GetExtraTexturesPtr( UTexture** ExtraTextures );

private:
	void MoveIcePosition( FLOAT VTicks );
	void RenderIce( FLOAT DeltaTime );
	void BlitTexIce();
	void BlitIceTex();
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
