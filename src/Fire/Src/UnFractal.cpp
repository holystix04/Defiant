/*=============================================================================
	UnFractal.cpp: the procedural textures in Fire.dll: fire, water, waves,
	wet and ice.

	Part of Defiant, a reconstruction of Star Trek: Deep Space Nine - The
	Fallen (Unreal Engine 1, build 338). The inner loops of fire, water, wet
	and ice are in UnFireLoops.cpp.
=============================================================================*/

#include "UnFractal.h"
#include "UnFireLoops.h"

/*----------------------------------------------------------------------------
	Globals.
----------------------------------------------------------------------------*/

// Tables shared by every texture, filled once by InitTables.
DWORD	SpeedRindex;
DWORD	StaleRindex;
BYTE	SpeedRandArr[512];
BYTE	PhaseTable[256];
BYTE	SignedPhaseTable[256];
BYTE	LightPhaseTable[256];

/*----------------------------------------------------------------------------
	Package.
----------------------------------------------------------------------------*/

IMPLEMENT_PACKAGE(Fire);

/*----------------------------------------------------------------------------
	Random numbers.
----------------------------------------------------------------------------*/

// A fast byte generator: a lagged XOR over SpeedRandArr. The index steps
// four bytes at a time through the first 256; the four bytes it lands on
// take the XOR of the four 124 bytes further on, and the first of those is
// the result.
inline BYTE SpeedRand()
{
	DWORD Read  = (SpeedRindex + 4*(1+31)) & 0xfc;
	DWORD Write = (SpeedRindex + 4*(1)) & 0xfc;
	SpeedRindex = Write;
	for( INT i=0; i<4; i++ )
		SpeedRandArr[Write+i] ^= SpeedRandArr[Read+i];
	return SpeedRandArr[Read];
}

// A cheap arctangent. Only SetWaveLight uses it, inlined, so the linker
// drops the function itself; its constants stay, at the head of .rdata.
DOUBLE FakeAtan( DOUBLE X )
{
	return 3.1415f * 0.5f * X / (Abs((FLOAT)X) + 1.0);
}

/*----------------------------------------------------------------------------
	Tables.
----------------------------------------------------------------------------*/

// Brightness added to the phase table to make the light-output table.
#define LIGHTPHASEBIAS 32

// Fills the sine, light and random tables, once.
void InitTables()
{
	static INT Initialized = 0;
	if( !Initialized )
	{
		INT i;
		for( i=0; i<256; i++ )
			PhaseTable[i] = appRound( 127.45f + 127.5f * appSin( ((FLOAT)i / 256.f) * 6.2831853f ) );

		for( i=0; i<256; i++ )
		{
			LightPhaseTable[i]  = Clamp( PhaseTable[i] + LIGHTPHASEBIAS, 0, 255 );
			SignedPhaseTable[i] = (BYTE)( -128 + (SBYTE)PhaseTable[i] );
		}

		for( i=0; i<512; i++ )
			SpeedRandArr[i] = (BYTE)appRand();

		SpeedRindex = 0;
		StaleRindex = 0;
		Initialized = 1;
	}
}

/*----------------------------------------------------------------------------
	UFractalTexture.
----------------------------------------------------------------------------*/

// A plain fractal texture draws on no other texture.
DWORD UFractalTexture::GetExtraTexturesPtr( UTexture** ExtraTextures )
{
	*ExtraTextures = NULL;
	return 1;
}

/*----------------------------------------------------------------------------
	UFireTexture: placing sparks.
----------------------------------------------------------------------------*/

// Spark types used internally, after the ones a level designer can pick.
// Everything from ISPARK_TRANSIENTS on is spawned by other sparks and dies.
enum
{
	SPARK_LissajX = SPARK_LASTTYPE,
	SPARK_LissajY,
	ISPARK_TRANSIENTS,
	ISPARK_Drifter,
	ISPARK_DriftSlow,
	ISPARK_Faller,
	ISPARK_VShooter,
	ISPARK_Drop,
	ISPARK_Move,
	ISPARK_SpawnedEel,
	ISPARK_SpawnedTwirl,
	ISPARK_SprinklerTwirl,
	ISPARK_Custom,
	ISPARK_Graviton,
	ISPARK_SpawnedSperm,
};

// Mouse range for erasing sparks and drops.
#define DEL_RANGE 12

// Heat below which a fountain's sparks die.
#define LOWESTGLOW 50

// Adds a spark of the current type at (MouseX,MouseY), set up from the FX_
// properties. The lightning types take two calls: the first pins one end,
// later ones stretch the bolt to the mouse.
void UFireTexture::AddSpark( INT MouseX, INT MouseY )
{
	guard(UFireTexture::AddSpark);

	static INT PinX = 0;
	static INT PinY = 0;

	if( MouseX<0 || MouseY<0 || MouseX>=USize || MouseY>=VSize || NumSparks>=SparksLimit )
		return;

	INT S = NumSparks++;
	Sparks(S).Type = SparkType;
	Sparks(S).X    = MouseX;
	Sparks(S).Y    = MouseY;
	Sparks(S).Heat = FX_Heat;

	switch( SparkType )
	{
		case SPARK_Sparkle:
			Sparks(S).ByteA = FX_Size;
			Sparks(S).ByteB = FX_AuxSize;
			break;

		case SPARK_Pulse:
			Sparks(S).Heat  = DrawPhase + AuxPhase;
			DrawPhase      += FX_Phase;
			Sparks(S).ByteD = FX_Frequency;
			break;

		case SPARK_Signal:
			Sparks(S).Heat  = SpeedRand();
			Sparks(S).ByteD = FX_Frequency;
			Sparks(S).ByteC = 255 - FX_Heat;
			break;

		case SPARK_Stars:
			// ByteA holds the star's starting brightness.
			Sparks(S).ByteA = FX_Heat;
			StarStatus = 1;
			break;

		case SPARK_Organic:
			Sparks(S).ByteC = FX_Area;
			break;

		case SPARK_Eels:
			Sparks(S).ByteC = FX_Size;
			break;

		case SPARK_BlazeLeft:
		case SPARK_BlazeRight:
			Sparks(S).ByteC = FX_Size;
			break;

		case SPARK_OzHasSpoken:
			break;

		case SPARK_Emit:
			Sparks(S).ByteA = FX_HorizSpeed - 128;
			Sparks(S).ByteB = 127 ^ FX_VertSpeed;
			Sparks(S).ByteD = 255 / ((INT)FX_Size + 1);
			break;

		case SPARK_Fountain:
			Sparks(S).ByteA = FX_HorizSpeed - 128;
			Sparks(S).ByteB = 127 ^ FX_VertSpeed;
			Sparks(S).ByteD = 255 / ((INT)FX_Size + 1);
			break;

		case SPARK_Cylinder:
		case SPARK_Cylinder3D:
		{
			INT Size  = FX_Size;
			INT Speed = FX_HorizSpeed - 128;
			INT First = S;
			INT Axis  = PenDownX*2 + FX_Size;

			// While a lathe mode holds the pen down, the size comes from the
			// distance to an axis through the pen-down point.
			if( DrawMode > DRAW_Normal && PenDownX != 0 )
			{
				Size = Axis - MouseX*2;
				if( Size < 0 )
				{
					// Past the axis: mirror.
					Size        = MouseX*2 - Axis;
					Sparks(S).X = MouseX - Size;
					Speed       = (256 - Speed) & 255;
				}
			}
			Sparks(S).ByteA = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Sparks(S).ByteB = Size;
			Sparks(S).ByteD = Speed;

			// The lathe modes add copies spread evenly around the axis.
			if( DrawMode == DRAW_Lathe_2 && NumSparks < SparksLimit )
			{
				INT S = NumSparks++;
				Sparks(S).Type  = SparkType;
				Sparks(S).X     = Sparks(First).X;
				Sparks(S).Y     = MouseY;
				Sparks(S).Heat  = FX_Heat;
				Sparks(S).ByteA = Sparks(First).ByteA + 128;
				Sparks(S).ByteB = Size;
				Sparks(S).ByteD = Speed;
			}
			if( DrawMode == DRAW_Lathe_3 && NumSparks + 2 <= SparksLimit )
			{
				for( INT i=1; i<3; i++ )
				{
					INT S = NumSparks++;
					Sparks(S).Type  = SparkType;
					Sparks(S).X     = Sparks(First).X;
					Sparks(S).Y     = MouseY;
					Sparks(S).Heat  = FX_Heat;
					Sparks(S).ByteA = Sparks(First).ByteA + i*(256/3);
					Sparks(S).ByteB = Size;
					Sparks(S).ByteD = Speed;
				}
			}
			if( DrawMode == DRAW_Lathe_4 && NumSparks + 3 <= SparksLimit )
			{
				for( INT i=1; i<4; i++ )
				{
					INT S = NumSparks++;
					Sparks(S).Type  = SparkType;
					Sparks(S).X     = Sparks(First).X;
					Sparks(S).Y     = MouseY;
					Sparks(S).Heat  = FX_Heat;
					Sparks(S).ByteA = Sparks(First).ByteA + i*64;
					Sparks(S).ByteB = Size;
					Sparks(S).ByteD = Speed;
				}
			}
			break;
		}

		case SPARK_Jugglers:
			Sparks(S).ByteA = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Sparks(S).ByteB = FX_Size;
			Sparks(S).ByteD = FX_HorizSpeed - 128;
			break;

		case SPARK_Lissajous:
			Sparks(S).Heat  = FX_Size;
			Sparks(S).ByteA = FX_Phase;
			Sparks(S).ByteB = FX_Frequency;
			Sparks(S).ByteC = FX_HorizSpeed - 128;
			Sparks(S).ByteD = FX_VertSpeed - 128;
			// Motion along one axis only has cheaper types of its own.
			if( Sparks(S).ByteC == 0 )
				Sparks(S).Type = SPARK_LissajY;
			if( Sparks(S).ByteD == 0 )
				Sparks(S).Type = SPARK_LissajX;
			break;

		case SPARK_SphereLightning:
			Sparks(S).Heat  = FX_Heat;
			Sparks(S).ByteC = FX_Size;
			if( Sparks(S).ByteC < 8 )
				Sparks(S).ByteC = 8;
			Sparks(S).ByteD = 96;
			break;

		case SPARK_Flocks:
			Sparks(S).ByteA = 128;
			Sparks(S).ByteB = FX_Size;
			Sparks(S).ByteC = 128;
			Sparks(S).ByteD = 255 - FX_Area;
			break;

		case SPARK_Wheel:
			Sparks(S).ByteA = FX_Phase;
			Sparks(S).ByteB = FX_Size;
			Sparks(S).ByteC = FX_Frequency;
			Sparks(S).ByteD = 255 - FX_Area;
			break;

		case SPARK_Sprinkler:
			Sparks(S).ByteA = FX_Phase;
			Sparks(S).ByteB = (BYTE)-128;
			Sparks(S).ByteC = 128;
			Sparks(S).ByteD = FX_Frequency;
			break;

		case SPARK_Gametes:
			Sparks(S).ByteC = FX_Size;
			break;

		case SPARK_LocalCloud:
			Sparks(S).ByteC = FX_Area;
			Sparks(S).ByteA = FX_HorizSpeed - 128;
			Sparks(S).ByteB = (255 ^ FX_VertSpeed) - 128;
			Sparks(S).ByteD = 255 - FX_Size;
			break;

		case SPARK_CustomCloud:
			Sparks(S).ByteA = FX_HorizSpeed - 128;
			Sparks(S).ByteB = (255 ^ FX_VertSpeed) - 128;
			Sparks(S).ByteD = 255 - FX_Size;
			break;

		case SPARK_LineLightning:
		case SPARK_RampLightning:
			// Look for a bolt of this type still being drawn (ByteD 0).
			do
				S--;
			while( S>=0 && !(Sparks(S).Type==SparkType && Sparks(S).ByteD==0) );
			if( S>=0 )
			{
				// Stretch it to the mouse instead of adding a spark.
				NumSparks--;
				Sparks(S).X    = PinX;
				Sparks(S).Y    = PinY;
				Sparks(S).Heat = 3 | FX_Heat;

				// The extent's low bit carries its sign.
				INT LenX = MouseX - (INT)Sparks(S).X;
				INT LenY = MouseY - (INT)Sparks(S).Y;
				if( LenX < 0 )
					LenX = (-LenX) | 1;
				else
					LenX &= ~1;
				if( LenY < 0 )
					LenY = (-LenY) | 1;
				else
					LenY &= ~1;
				if( LenX==0 && LenY==0 )
					Sparks(S).Heat = 0;
				Sparks(S).ByteA = LenX;
				Sparks(S).ByteB = LenY;
			}
			else
			{
				// None: this spark starts a new bolt here.
				S = NumSparks - 1;
				Sparks(S).ByteD = 0;
				Sparks(S).Heat  = 0;
				PinX = MouseX;
				PinY = MouseY;
			}
			break;
	}

	unguard;
}

// Ends the lightning bolt being drawn: ByteD becomes its (nonzero) rate.
void UFireTexture::CloseSpark( INT MouseX, INT MouseY )
{
	guard(UFireTexture::CloseSpark);
	INT S = NumSparks;
	do
		S--;
	while( S>=0 && !((Sparks(S).Type==SPARK_LineLightning || Sparks(S).Type==SPARK_RampLightning) && Sparks(S).ByteD==0) );
	if( S>=0 )
	{
		Sparks(S).ByteD = FX_Frequency;
		if( Sparks(S).ByteD == 0 )
			Sparks(S).ByteD = 1;
	}
	unguard;
}

// Removes the sparks within a diamond of radius AreaWidth around a point,
// moving the last spark into each freed slot.
void UFireTexture::DeleteSparks( INT SparkX, INT SparkY, INT AreaWidth )
{
	guard(UFireTexture::DeleteSparks);
	if( NumSparks > 0 )
	{
		for( INT S=0; S<NumSparks; S++ )
		{
			if( AreaWidth >= Abs(SparkX - Sparks(S).X) + Abs(SparkY - Sparks(S).Y) )
			{
				INT Last = --NumSparks;
				Sparks(S) = Sparks(Last);
			}
		}
	}
	unguard;
}

// Adds sparks along a line, one per step of a Bresenham walk.
void UFireTexture::DrawSparkLine( INT StartX, INT StartY, INT DestX, INT DestY, INT Density )
{
	guard(UFireTexture::DrawSparkLine);
	INT StepX, StepY;
	INT DX = DestX - StartX;
	INT DY = DestY - StartY;
	if( DX==0 && DY==0 )
		return;

	if( DX < 0 )
		StepX = -1;
	else if( DX > 0 )
		StepX = 1;
	else
		StepX = 0;

	if( DY < 0 )
		StepY = -1;
	else if( DY > 0 )
		StepY = 1;
	else
		StepY = 0;

	DX = Abs(DX);
	DY = Abs(DY);
	INT X = StartX;
	INT Y = StartY;

	if( DX >= DY )
	{
		INT Inc   = DY + DY;
		INT Error = Inc - DX;
		INT Back  = Inc - DX - DX;
		for( INT i=1; i<=DX; i++ )
		{
			AddSpark( X, Y );
			if( Error < 0 )
				Error += Inc;
			else
			{
				Error += Back;
				Y     += StepY;
			}
			X += StepX;
		}
	}
	else
	{
		INT Inc   = DX + DX;
		INT Error = Inc - DY;
		INT Back  = Inc - DY - DY;
		for( INT i=1; i<=DY; i++ )
		{
			AddSpark( X, Y );
			if( Error < 0 )
				Error += Inc;
			else
			{
				Error += Back;
				X     += StepX;
			}
			Y += StepY;
		}
	}
	unguard;
}

// The editor's spark brush: the left button draws (lines for the first four
// types, single sparks for the rest) and closes lightning bolts; the right
// button erases.
void UFireTexture::FirePaint( INT MouseX, INT MouseY, DWORD Buttons )
{
	guard(UFireTexture::FirePaint);

	UBOOL Right = Buttons & MOUSE_Right;
	UBOOL Left  = Buttons & MOUSE_Left;

	static INT LastX = 0, LastY = 0, LastLeft = 0, LastRight = 0;

	UBOOL Moved        = LastX != MouseX || LastY != MouseY;
	UBOOL RightChanged = LastRight != Right;
	UBOOL LeftChanged  = LastLeft != Left;

	if( LeftChanged && Left )
	{
		PenDownX = MouseX;
		PenDownY = MouseY;
	}
	if( LeftChanged && !Left )
	{
		PenDownX = 0;
		PenDownY = 0;
	}

	if( Left )
	{
		if( !LeftChanged && Moved && SparkType < 4 )
			DrawSparkLine( LastX, LastY, MouseX, MouseY, 1 );
		if( LeftChanged || (Moved && SparkType >= 4) )
			AddSpark( MouseX, MouseY );
	}
	else if( LeftChanged || Moved )
		CloseSpark( MouseX, MouseY );

	// Clicking again without moving also closes a bolt.
	if( !LeftChanged && !Moved && Left )
		CloseSpark( MouseX, MouseY );

	if( Right && (Moved || RightChanged) )
		DeleteSparks( MouseX, MouseY, DEL_RANGE );

	LastX     = MouseX;
	LastY     = MouseY;
	LastLeft  = Left;
	LastRight = Right;

	unguard;
}

/*----------------------------------------------------------------------------
	UFireTexture: moving sparks.
----------------------------------------------------------------------------*/

// The movers step a spark one pixel along each axis with a probability set
// by a signed speed: |speed| out of 128. Positions wrap around the texture.

// Moves by explicit speeds.
inline void UFireTexture::MoveSparkXY( FSpark* Spark, SBYTE XSpeed, SBYTE YSpeed )
{
	if( XSpeed < 0 )
	{
		if( (SpeedRand()&127) < -XSpeed )
			Spark->X = UMask & (Spark->X-1);
	}
	else
	{
		if( (SpeedRand()&127) < XSpeed )
			Spark->X = UMask & (Spark->X+1);
	}
	if( YSpeed < 0 )
	{
		if( (SpeedRand()&127) < -YSpeed )
			Spark->Y = VMask & (Spark->Y-1);
	}
	else
	{
		if( (SpeedRand()&127) < YSpeed )
			Spark->Y = VMask & (Spark->Y+1);
	}
}

// Moves by the spark's own speeds, ByteA and ByteB.
inline void UFireTexture::MoveSpark( FSpark* Spark )
{
	if( (SBYTE)Spark->ByteA < 0 )
	{
		if( (SpeedRand()&127) < -(SBYTE)Spark->ByteA )
			Spark->X = UMask & (Spark->X-1);
	}
	else
	{
		if( (SpeedRand()&127) < (SBYTE)Spark->ByteA )
			Spark->X = UMask & (Spark->X+1);
	}
	if( (SBYTE)Spark->ByteB < 0 )
	{
		if( (SpeedRand()&127) < -(SBYTE)Spark->ByteB )
			Spark->Y = VMask & (Spark->Y-1);
	}
	else
	{
		if( (SpeedRand()&127) < (SBYTE)Spark->ByteB )
			Spark->Y = VMask & (Spark->Y+1);
	}
}

// Moves at full speed in a direction (0-255 around the circle).
inline void UFireTexture::MoveSparkAngle( FSpark* Spark, BYTE Direction )
{
	SBYTE DX = -127 + (SBYTE)PhaseTable[Direction];
	SBYTE DY = -127 + (SBYTE)PhaseTable[BYTE(Direction+64)];
	if( (SBYTE)DX < 0 )
	{
		if( (SpeedRand()&127) < -(SBYTE)DX )
			Spark->X = UMask & (Spark->X-1);
	}
	else
	{
		if( (SpeedRand()&127) < (SBYTE)DX )
			Spark->X = UMask & (Spark->X+1);
	}
	if( (SBYTE)DY < 0 )
	{
		if( (SpeedRand()&127) < -(SBYTE)DY )
			Spark->Y = VMask & (Spark->Y-1);
	}
	else
	{
		if( (SpeedRand()&127) < (SBYTE)DY )
			Spark->Y = VMask & (Spark->Y+1);
	}
}

// Moves sideways by ByteA and always two rows up.
inline void UFireTexture::MoveSparkTwo( FSpark* Spark )
{
	if( (SBYTE)Spark->ByteA < 0 )
	{
		if( (SpeedRand()&127) < -(SBYTE)Spark->ByteA )
			Spark->X = UMask & (Spark->X-1);
	}
	else
	{
		if( (SpeedRand()&127) < (SBYTE)Spark->ByteA )
			Spark->X = UMask & (Spark->X+1);
	}
	Spark->Y = VMask & (Spark->Y-2);
}

/*----------------------------------------------------------------------------
	UFireTexture: lightning.
----------------------------------------------------------------------------*/

// Draws a jagged bolt along a line with a colour ramp from Color1 to Color2.
// The extents' low bits give their signs (see AddSpark). The line runs along
// its longer axis and wanders on the other by a random walk biased to end on
// target.
void UFireTexture::DrawFlashRamp( LineSeg Line, BYTE Color1, BYTE Color2 )
{
	DWORD	Dest;
	BYTE	Steps[256];
	INT		StepX, StepY, LenY, LenX;

	// Draw rightwards or downwards where possible, which suits the cache:
	// start from the other end, with the colours swapped.
	if( ((Line.Ylen & 1) && Line.Ylen*2 >= Line.Xlen) || ((Line.Xlen & 1) && Line.Ylen*2 < Line.Xlen) )
	{
		Line.Xpos = Line.Xpos + ((Line.Xlen & 1) ? -Line.Xlen : Line.Xlen);
		Line.Ypos = Line.Ypos + ((Line.Ylen & 1) ? -Line.Ylen : Line.Ylen);
		Line.Xlen ^= 1;
		Line.Ylen ^= 1;
		BYTE Temp = Color1;
		Color1 = Color2;
		Color2 = Temp;
	}

	INT Major = 1 | (Line.Xlen >= Line.Ylen ? Line.Xlen : Line.Ylen);
	INT Walk = 0;
	INT i;
	for( i=0; i<Major; i++ )
		Walk += (Steps[i] = SpeedRand());

	if( Line.Ylen & 1 )
	{
		StepY = -1;
		LenY  = -Line.Ylen;
	}
	else
	{
		StepY = 1;
		LenY  = Line.Ylen;
	}
	if( Line.Xlen & 1 )
	{
		StepX = -1;
		LenX  = -Line.Xlen;
	}
	else
	{
		StepX = 1;
		LenX  = Line.Xlen;
	}

	// Colour in 9.23 fixed point.
	INT Color = Color1 << 23;
	INT Slope = ((Color2 - Color1) << 23) / Major;

	if( Line.Xlen >= Line.Ylen )
	{
		INT Y    = Line.Ypos << 6;
		INT Bias = (((INT)LenY << 6) - Walk) / Major;
		for( i=0; i<Line.Xlen; i++ )
		{
			Y   += Steps[i] + Bias;
			Dest = (((Y >> 6) & VMask) << UBits) + (Line.Xpos & UMask);
			Line.Xpos += StepX;
			Mips(0).DataArray(Dest) = (Color += Slope) >> 23;
		}
	}
	else
	{
		INT X    = Line.Xpos << 6;
		INT Bias = (((INT)LenX << 6) - Walk) / Major;
		for( i=0; i<Line.Ylen; i++ )
		{
			X   += Steps[i] + Bias;
			Dest = ((Line.Ypos & VMask) << UBits) + ((X >> 6) & UMask);
			Line.Ypos += StepY;
			Mips(0).DataArray(Dest) = (Color += Slope) >> 23;
		}
	}
}

/*----------------------------------------------------------------------------
	UFireTexture: drawing sparks.
----------------------------------------------------------------------------*/

// Draws every spark into the texture and runs its behaviour: most move or
// change heat, emitters spawn short-lived sparks, and those die out. Any
// coordinate a spark is given goes through UMask and VMask, so it stays on
// the texture.
void UFireTexture::RedrawSparks()
{
	guard(UFireTexture::RedrawSparks);
	AuxPhase += FX_Frequency;
	GlobalPhase++;

	for( INT S=0; S<NumSparks; S++ )
	{
		FSpark* Spark = &Sparks(S);
		switch( Spark->Type )
		{
			case SPARK_Burn:
			{
				DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
				Mips(0).DataArray(Dest) = SpeedRand();
				break;
			}
			case SPARK_Sparkle:
			{
				// Jitter around the spot.
				DWORD NewX = Spark->X + ((SpeedRand() * Spark->ByteA) >> 8);
				DWORD NewY = Spark->Y + ((SpeedRand() * Spark->ByteB) >> 8);
				DWORD Dest = (DWORD)((UMask & NewX) + ((VMask & NewY) << UBits));
				Mips(0).DataArray(Dest) = Spark->Heat;
				break;
			}
			case SPARK_Pulse:
			{
				DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
				Mips(0).DataArray(Dest) = (BYTE)Spark->Heat;
				Spark->Heat += Spark->ByteD;
				break;
			}
			case SPARK_Signal:
			{
				// Shows only above a threshold; a new random phase on wrapping.
				DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
				if( Spark->Heat > Spark->ByteC )
					Mips(0).DataArray(Dest) = (BYTE)Spark->Heat;
				if( (Spark->Heat += Spark->ByteD) < Spark->ByteD )
					Spark->Heat = SpeedRand();
				break;
			}
			case SPARK_Cylinder:
			{
				// Swings across a cylinder; brighter at the front.
				BYTE Heat = Min( PhaseTable[(Spark->ByteA+64) & 255] + Spark->Heat, 255 );
				BYTE X    = Spark->X + ((PhaseTable[Spark->ByteA] * Spark->ByteB) >> 8);
				DWORD Dest = (DWORD)((X & UMask) + (Spark->Y << UBits));
				Mips(0).DataArray(Dest) = Heat;
				Spark->ByteA += Spark->ByteD;
				break;
			}
			case SPARK_Cylinder3D:
			{
				// As the cylinder, hidden while behind it.
				if( ((Spark->ByteA+64) & 255) < 128 )
				{
					BYTE Heat = Min( PhaseTable[(Spark->ByteA+64) & 255] + Spark->Heat, 255 );
					BYTE X    = Spark->X + ((PhaseTable[Spark->ByteA] * Spark->ByteB) >> 8);
					DWORD Dest = (DWORD)((X & UMask) + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Heat;
				}
				Spark->ByteA += Spark->ByteD;
				break;
			}
			case SPARK_Jugglers:
			{
				// The cylinder turned on its side.
				BYTE Heat = Min( PhaseTable[(Spark->ByteA+64) & 255] + Spark->Heat, 255 );
				BYTE Y    = Spark->Y + ((PhaseTable[Spark->ByteA] * Spark->ByteB) >> 8);
				DWORD Dest = (DWORD)(Spark->X + ((Y & VMask) << UBits));
				Mips(0).DataArray(Dest) = Heat;
				Spark->ByteA += Spark->ByteD;
				break;
			}
			case SPARK_Lissajous:
			{
				BYTE Heat = LightPhaseTable[(BYTE)(Spark->ByteA+64)];
				BYTE X    = Spark->X + ((PhaseTable[Spark->ByteA] * Spark->Heat) >> 8);
				BYTE Y    = Spark->Y + ((PhaseTable[Spark->ByteB] * Spark->Heat) >> 8);
				DWORD Dest = (DWORD)((X & UMask) + ((Y & VMask) << UBits));
				Mips(0).DataArray(Dest) = Heat;
				Spark->ByteA += Spark->ByteC;
				Spark->ByteB += Spark->ByteD;
				break;
			}
			case SPARK_LissajX:
			{
				BYTE X    = Spark->X + ((PhaseTable[Spark->ByteA] * Spark->Heat) >> 8);
				BYTE Heat = LightPhaseTable[(BYTE)(Spark->ByteA+64)];
				DWORD Dest = (DWORD)((X & UMask) + (Spark->Y << UBits));
				Mips(0).DataArray(Dest) = Heat;
				Spark->ByteA += Spark->ByteC;
				break;
			}
			case SPARK_LissajY:
			{
				BYTE Y    = Spark->Y + ((PhaseTable[Spark->ByteB] * Spark->Heat) >> 8);
				BYTE Heat = LightPhaseTable[(BYTE)(Spark->ByteB+64)];
				DWORD Dest = (DWORD)(Spark->X + ((Y & VMask) << UBits));
				Mips(0).DataArray(Dest) = Heat;
				Spark->ByteB += Spark->ByteD;
				break;
			}

			// Emitters: each update may spawn a transient spark.
			case SPARK_Blaze:
				if( NumSparks < SparksLimit && 128 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Drifter;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = SpeedRand();
					Sparks(N).ByteB = SpeedRand();
					Sparks(N).ByteC = Spark->ByteC;
					Sparks(N).ByteD = Spark->ByteD;
				}
				break;
			case SPARK_OzHasSpoken:
				if( NumSparks < SparksLimit && 128 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_DriftSlow;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = (SpeedRand()&127) - 63;
					Sparks(N).ByteB = (BYTE)-127;
					Sparks(N).ByteD = 2;
				}
				break;
			case SPARK_Cone:
				if( NumSparks < SparksLimit && 64 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Faller;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = (SpeedRand()&127) - 63;
					Sparks(N).ByteB = 0;
					Sparks(N).ByteC = 50;
				}
				break;
			case SPARK_BlazeRight:
				if( NumSparks < SparksLimit && 64 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Faller;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = (SpeedRand()&63) + 63;
					Sparks(N).ByteB = (BYTE)-29;
					Sparks(N).ByteC = Spark->ByteC;
				}
				break;
			case SPARK_BlazeLeft:
				if( NumSparks < SparksLimit && 64 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Faller;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = (SpeedRand()&63) - 128;
					Sparks(N).ByteB = (BYTE)-29;
					Sparks(N).ByteC = Spark->ByteC;
				}
				break;
			case SPARK_Emit:
				if( NumSparks < SparksLimit && 64 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_DriftSlow;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = Spark->ByteA;
					Sparks(N).ByteB = Spark->ByteB;
					Sparks(N).ByteD = Spark->ByteD;
				}
				break;
			case SPARK_Fountain:
				if( NumSparks < SparksLimit && 64 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Graviton;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteA = Spark->ByteA;
					Sparks(N).ByteB = Spark->ByteB;
					Sparks(N).ByteD = Spark->ByteD;
				}
				break;
			case SPARK_Organic:
				if( NumSparks < SparksLimit && 128 > SpeedRand() )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_VShooter;
					Sparks(N).X     = UMask & (Spark->X + ((SpeedRand() * Spark->ByteC) >> 8));
					Sparks(N).Y     = VMask & (Spark->Y + ((SpeedRand() * Spark->ByteC) >> 8));
					Sparks(N).ByteA = SpeedRand() - 127;
					Sparks(N).ByteB = 256 - 127;
					Sparks(N).ByteC = 255;
				}
				break;

			// Wandering emitters: these also shift about themselves. The
			// wander test reads "& 15 == 15", which C++ takes as "& 1", so
			// they move on about every other update.
			case SPARK_WanderOrganic:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_VShooter;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteA = SpeedRand() - 127;
					Sparks(N).ByteB = 256 - 127;
					Sparks(N).ByteC = 255;
				}
				if( SpeedRand() & 1 )
					Spark->X = UMask & (Spark->X + (SpeedRand()&15) - 7);
				if( SpeedRand() & 1 )
					Spark->Y = VMask & (Spark->Y + (SpeedRand()&15) - 7);
				break;
			case SPARK_RandomCloud:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Drop;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteA = (SpeedRand()&31) - 15;
					Sparks(N).ByteB = 256 - 127;
					Sparks(N).ByteC = 0;
				}
				if( SpeedRand() & 1 )
					Spark->X = UMask & (Spark->X + (SpeedRand()&15) - 7);
				if( SpeedRand() & 1 )
					Spark->Y = VMask & (Spark->Y + (SpeedRand()&15) - 7);
				break;
			case SPARK_Eels:
				if( SpeedRand() < 20 && NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).Type  = ISPARK_SpawnedEel;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteA = SpeedRand();
					Sparks(N).ByteB = SpeedRand();
					Sparks(N).ByteC = Spark->ByteC;
				}
				if( SpeedRand() & 1 )
					Spark->X = UMask & (Spark->X + (SpeedRand()&15) - 7);
				if( SpeedRand() & 1 )
					Spark->Y = VMask & (Spark->Y + (SpeedRand()&15) - 7);
				break;
			case SPARK_Gametes:
				if( SpeedRand() < 20 && NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_SpawnedSperm;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteA = SpeedRand();
					Sparks(N).ByteC = Spark->ByteC;
					Sparks(N).ByteD = SpeedRand();
				}
				if( SpeedRand() & 1 )
					Spark->X = UMask & (Spark->X + (SpeedRand()&15) - 7);
				if( SpeedRand() & 1 )
					Spark->Y = VMask & (Spark->Y + (SpeedRand()&15) - 7);
				break;
			case SPARK_CustomCloud:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Move;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteA = Spark->ByteA;
					Sparks(N).ByteB = Spark->ByteB;
					Sparks(N).ByteC = Spark->ByteD;
				}
				Spark->X = UMask & (Spark->X + (SpeedRand()&7) - (SpeedRand()&7));
				Spark->Y = VMask & (Spark->Y + (SpeedRand()&7) - (SpeedRand()&7));
				break;
			case SPARK_LocalCloud:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_Move;
					Sparks(N).X     = UMask & (Spark->X + ((SpeedRand() * Spark->ByteC) >> 8));
					Sparks(N).Y     = VMask & (Spark->Y + ((SpeedRand() * Spark->ByteC) >> 8));
					Sparks(N).ByteA = Spark->ByteA;
					Sparks(N).ByteB = Spark->ByteB;
					Sparks(N).ByteC = Spark->ByteD;
				}
				break;
			case SPARK_Flocks:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_SpawnedTwirl;
					Sparks(N).X     = UMask & (Spark->X + (SpeedRand()&31));
					Sparks(N).Y     = VMask & (Spark->Y + (SpeedRand()&31));
					Sparks(N).ByteB = Spark->ByteA;
					Sparks(N).ByteA = 0;
					Sparks(N).ByteC = Spark->ByteB;
					Sparks(N).ByteD = Spark->ByteD;
					Sparks(N).Heat  = Spark->Heat;
					Spark->ByteA   += Spark->ByteC;
				}
				Spark->X = UMask & (Spark->X + (SpeedRand()&7) - (SpeedRand()&7));
				Spark->Y = VMask & (Spark->Y + (SpeedRand()&7) - (SpeedRand()&7));
				break;
			case SPARK_Wheel:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_SpawnedTwirl;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).ByteB = Spark->ByteA;
					Sparks(N).ByteA = 0;
					Sparks(N).ByteC = Spark->ByteB;
					Sparks(N).ByteD = Spark->ByteD;
					Sparks(N).Heat  = Spark->Heat;
				}
				Spark->ByteA += Spark->ByteC;
				break;
			case SPARK_Sprinkler:
				if( NumSparks < SparksLimit )
				{
					INT N = NumSparks++;
					Sparks(N).Type  = ISPARK_SprinklerTwirl;
					Sparks(N).X     = Spark->X;
					Sparks(N).Y     = Spark->Y;
					Sparks(N).Heat  = Spark->Heat;
					Sparks(N).ByteA = Spark->ByteA;
					Sparks(N).ByteB = Spark->ByteB;
					Sparks(N).ByteC = Spark->ByteC;
					Sparks(N).ByteD = 2;
				}
				Spark->ByteA += Spark->ByteD;
				break;
			case SPARK_Stars:
			{
				// Stars are drawn after the fire update (PostDrawSparks); here
				// the pixel under the star (kept in ByteB) is put back.
				DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
				Mips(0).DataArray(Dest) = Spark->ByteB;
				break;
			}

			// Lightning: ByteC counts down a flash in progress; otherwise
			// a new one starts at random, less often for a larger ByteD.
			case SPARK_LineLightning:
				if( Spark->Heat == 0 )
					break;
				if( Spark->ByteC > 0 )
				{
					Spark->ByteC--;
					LineSeg Line;
					Line.Xlen = Spark->ByteA;
					Line.Ylen = Spark->ByteB;
					Line.Xpos = Spark->X;
					Line.Ypos = Spark->Y;
					BYTE Heat = Spark->Heat;
					DrawFlashRamp( Line, Heat, Heat );
				}
				else if( SpeedRand() >= Spark->ByteD )
					Spark->ByteC = (1 + SpeedRand()) & 5;
				break;
			case SPARK_RampLightning:
				if( Spark->Heat == 0 )
					break;
				if( Spark->ByteC > 0 )
				{
					Spark->ByteC--;
					LineSeg Line;
					Line.Xlen = Spark->ByteA;
					Line.Ylen = Spark->ByteB;
					Line.Xpos = Spark->X;
					Line.Ypos = Spark->Y;
					BYTE Heat = Spark->Heat;
					BYTE Fade = Heat >> 3;
					DrawFlashRamp( Line, Heat, Fade );
				}
				else if( SpeedRand() >= Spark->ByteD )
					Spark->ByteC = (1 + SpeedRand()) & 5;
				break;
			case SPARK_SphereLightning:
				// Bolts from the spark in random directions, fading out.
				if( SpeedRand() >= Spark->ByteD )
				{
					INT  Angle  = SpeedRand();
					INT  Radius = Spark->ByteC;
					BYTE Color1 = Spark->Heat;
					BYTE Color2 = Spark->Heat >> 2;
					INT  DX     = (Radius * (INT)PhaseTable[Angle]) >> 8;
					INT  DY     = (Radius * (INT)PhaseTable[(Angle+64) & 255]) >> 8;
					LineSeg Line;
					INT  LenX   = (INT)DX - (INT)(Radius/2);
					INT  LenY   = (INT)DY - (INT)(Radius/2);
					Line.Xpos   = Spark->X;
					Line.Ypos   = Spark->Y;
					if( LenX <= 0 )
						LenX = (-LenX) | 1;
					else
						LenX &= ~1;
					if( LenY <= 0 )
						LenY = (-LenY) | 1;
					else
						LenY &= ~1;
					Line.Xlen = LenX;
					Line.Ylen = LenY;
					DrawFlashRamp( Line, Color1, Color2 );
				}
				break;

			// Transient sparks. Each draws, moves, and when its time is up
			// is replaced by the last spark in the list.
			case ISPARK_Drifter:
				if( (Spark->Heat -= 5) < 251 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_DriftSlow:
				if( (Spark->Heat -= Spark->ByteD) > Spark->ByteD )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_Custom:
				if( (Spark->Heat -= Spark->ByteC) < 250 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_Faller:
				if( (Spark->ByteC -= 1) > 0 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
					// Gravity.
					if( (SBYTE)Spark->ByteB < 122 )
						Spark->ByteB += 3;
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_Graviton:
				if( (Spark->Heat -= Spark->ByteD) > LOWESTGLOW )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
					// Half the faller's gravity.
					if( GlobalPhase & 1 )
					{
						if( (SBYTE)Spark->ByteB < 124 )
							Spark->ByteB += 3;
					}
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_VShooter:
				if( (Spark->ByteC -= 3) > 190 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = (BYTE)Spark->ByteC;
					MoveSparkTwo( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_Drop:
				if( (Spark->ByteC += 4) < 250 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->ByteC;
					MoveSparkTwo( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_Move:
				if( (Spark->ByteC += 4) < 250 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->ByteC;
					MoveSpark( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_SpawnedEel:
				if( (Spark->ByteC -= 1) < 255 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					MoveSpark( Spark );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_SpawnedSperm:
				if( (Spark->ByteC -= 1) < 255 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					// Wiggle about the heading ByteD with a triangle wave.
					BYTE Wave = 127 & (Spark->ByteA += 7);
					if( Wave > 63 )
						Wave = 127 - Wave;
					MoveSparkAngle( Spark, 255 & (Wave + Spark->ByteD) );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_SpawnedTwirl:
				if( (Spark->ByteC -= 1) < 255 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					// ByteB:ByteA is the heading in 8.8 fixed point.
					BYTE SpeedX = SignedPhaseTable[(Spark->ByteB+64) & 255];
					BYTE SpeedY = SignedPhaseTable[Spark->ByteB];
					*(_WORD*)&Spark->ByteA += (_WORD)Spark->ByteD << 4;
					MoveSparkXY( Spark, SpeedX, SpeedY );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
			case ISPARK_SprinklerTwirl:
				if( (Spark->ByteC -= 1) < 255 )
				{
					DWORD Dest = (DWORD)(Spark->X + (Spark->Y << UBits));
					Mips(0).DataArray(Dest) = Spark->Heat;
					BYTE SpeedX = -128 + (SBYTE)PhaseTable[(Spark->ByteA+64) & 255];
					BYTE SpeedY = Spark->ByteB;
					Spark->ByteA += Spark->ByteD;
					MoveSparkXY( Spark, SpeedX, SpeedY );
				}
				else
					*Spark = Sparks(--NumSparks);
				break;
		}
	}
	unguard;
}

// Brightness of the fire above which a star is hidden.
#define STAR_CUTOFF 38

// After the fire update: puts each star back where the fire is dim enough,
// saving the pixel it covers. Stops looking once no stars are left.
void UFireTexture::PostDrawSparks()
{
	guard(UFireTexture::PostDrawSparks);
	DWORD Dest;
	BYTE  Found = 0;
	if( StarStatus == 0 )
		return;
	for( INT S=0; S<NumSparks; S++ )
	{
		if( Sparks(S).Type == SPARK_Stars )
		{
			Found = 1;
			Dest = (DWORD)(Sparks(S).X + (Sparks(S).Y << UBits));
			BYTE Sky = Mips(0).DataArray(Dest);
			Sparks(S).ByteB = Sky;
			if( Sky < STAR_CUTOFF )
				Mips(0).DataArray(Dest) = Sparks(S).ByteA;
		}
	}
	if( Found == 0 )
		StarStatus = 0;
	unguard;
}

/*----------------------------------------------------------------------------
	UWaterTexture: the update.
----------------------------------------------------------------------------*/

// Advances the water by one field.
void UWaterTexture::CalculateWater()
{
	Water( &Mips(0).DataArray(0), SourceFields, RenderTable, WaterTable, USize, VSize, ++WaterParity );
}

/*----------------------------------------------------------------------------
	UWetTexture: the refraction.
----------------------------------------------------------------------------*/

// Replaces each pixel of the water with the source texel it displaces to:
// source[ (u + water) & UMask ] on the same row.
void UWetTexture::ApplyWetTexture()
{
	guard(UWetTexture::ApplyWetTexture);
	if( SourceTexture == NULL )
		return;
	BYTE* Bits = &Mips(0).DataArray(0);
	BYTE* Source;
	if( LocalSourceBitmap )
		Source = LocalSourceBitmap;
	else
		Source = &SourceTexture->Mips(0).DataArray(0);
	INT XSize = USize;
	INT YSize = VSize;
	INT UMask = USize - 1;
	for( INT v=0; v<YSize; v++ )
	{
		BYTE* Line    = Bits   + (v << UBits);
		BYTE* SrcLine = Source + (v << UBits);
		WetRow( Line, SrcLine, XSize, UMask );
	}
	unguard;
}

/*----------------------------------------------------------------------------
	UIceTexture: panning.
----------------------------------------------------------------------------*/

// The textures an ice texture draws from: the source and glass textures,
// each with the one it last cached.
DWORD UIceTexture::GetExtraTexturesPtr( UTexture** ExtraTextures )
{
	ExtraTextures[0] = SourceTexture;
	ExtraTextures[1] = OldSourceTex;
	ExtraTextures[2] = GlassTexture;
	ExtraTextures[3] = OldGlassTex;
	return 4;
}

// Advances the panning by DeltaTime seconds: the plain displacement from the
// pan speeds, plus the style's wobble.
void UIceTexture::MoveIcePosition( FLOAT DeltaTime )
{
	guard(UIceTexture::MoveIcePosition);
	MasterCount += DeltaTime * 120.f;
	UDisplace   += 2.f * DeltaTime * -((SBYTE)(HorizPanSpeed - 128));
	VDisplace   += 2.f * DeltaTime *  ((SBYTE)(VertPanSpeed  - 128));
	switch( PanningStyle )
	{
		case SLIDE_Linear:
			UPosition = UDisplace;
			VPosition = VDisplace;
			break;
		case SLIDE_Circular:
			UPosition = UDisplace + appRound( (FLOAT)(Amplitude+1) * appSin( MasterCount * (Frequency+1) * 0.0012f ) );
			VPosition = VDisplace + appRound( (FLOAT)(Amplitude+1) * appCos( MasterCount * (Frequency+1) * 0.0012f ) );
			break;
		case SLIDE_Gestation:
			// As circular, with the axes slightly out of step.
			UPosition = UDisplace + appRound( (FLOAT)(Amplitude+1) * appSin( MasterCount * (Frequency+1) * 0.0012f ) );
			VPosition = VDisplace + appRound( (FLOAT)(Amplitude+1) * appCos( MasterCount * (Frequency+1) * 0.0011f ) );
			break;
		case SLIDE_WavyX:
			UPosition = UDisplace + appRound( (FLOAT)(Amplitude+1) * appSin( MasterCount * (Frequency+1) * 0.0012f ) * 0.5 );
			VPosition = VDisplace;
			break;
		case SLIDE_WavyY:
			UPosition = UDisplace;
			VPosition = VDisplace + appRound( (FLOAT)(Amplitude+1) * appCos( MasterCount * (Frequency+1) * 0.0012f ) * 0.5 );
			break;
	}
	unguard;
}

// Renders the ice: each pixel of the source texture, displaced along its row
// by the glass texture under it (the glass pans by UPosition/VPosition).
void UIceTexture::BlitTexIce()
{
	guard(UIceTexture::BlitTexIce);
	BYTE* Source = &SourceTexture->Mips(0).DataArray(0);
	BYTE* Glass  = &GlassTexture->Mips(0).DataArray(0);
	BYTE* Bits   = &Mips(0).DataArray(0);

	// A source kept locally needs no update.
	if( LocalSource )
		return;
	Source = &SourceTexture->Mips(0).DataArray(0);

	INT XSize    = USize;
	INT YSize    = VSize;
	INT LineMask = UMask;

	INT UDisp = appRound(UPosition) & UMask;
	INT VDisp = appRound(VPosition) & VMask;

	for( INT v=0; v<YSize; v++ )
	{
		BYTE* Line      = Bits   + (v << UBits);
		BYTE* SrcLine   = Source + (v << UBits);
		BYTE* GlassLine = Glass  + (((v + VDisp) & VMask) << UBits);

		IceRowGlassPans( Line, SrcLine, GlassLine, XSize, LineMask, UDisp );
	}
	unguard;
}

// The other way round: the glass stays put and the source texture pans
// (vertically by row, horizontally by an offset into the row).
void UIceTexture::BlitIceTex()
{
	guard(UIceTexture::BlitIceTex);
	BYTE* Source = &SourceTexture->Mips(0).DataArray(0);
	BYTE* Glass  = &GlassTexture->Mips(0).DataArray(0);
	BYTE* Bits   = &Mips(0).DataArray(0);
	if( LocalSource )
		return;

	INT XSize    = USize;
	INT YSize    = VSize;
	INT LineMask = UMask;

	INT UDisp = appRound(UPosition) & UMask;
	INT VDisp = appRound(VPosition) & VMask;

	for( INT v=0; v<YSize; v++ )
	{
		BYTE* Line      = Bits   + (v << UBits);
		BYTE* SrcLine   = Source + (((v + VDisp) & VMask) << UBits);
		BYTE* GlassLine = Glass  + (v << UBits);

		IceRowSourcePans( Line, SrcLine, GlassLine, XSize, LineMask, UDisp );
	}
	unguard;
}

/*----------------------------------------------------------------------------
	UWaterTexture: drops.
----------------------------------------------------------------------------*/

// Drop types used internally: the whirlers turn into these when they are
// placed against the drag direction, and run backwards.
enum
{
	DROP_WhirlyBack = 64,
	DROP_BigWhirlyBack,
};

// Writes every drop into both fields of the height map. The map is half
// the texture's size in each direction, so it has its own masks.
void UWaterTexture::WaterRedrawDrops()
{
	guard(UWaterTexture::WaterRedrawDrops);
	BYTE  HalfUMask = UMask >> 1;
	BYTE  HalfVMask = VMask >> 1;
	INT   HalfU     = USize / 2;
	BYTE* FieldA    = SourceFields;
	BYTE* FieldB    = SourceFields + HalfU;
	INT   Length;
	BYTE  Depth;
	GlobalPhase++;
	INT   t;

	for( INT S=0; S<NumDrops; S++ )
	{
		BYTE  X    = Drops[S].X;
		BYTE  Y    = Drops[S].Y;
		DWORD Dest = (DWORD)((Y << UBits) + X);
		switch( Drops[S].Type )
		{
			case DROP_FixedDepth:
				Depth = Drops[S].ByteD;
				FieldA[Dest] = Depth;
				FieldB[Dest] = Depth;
				break;
			case DROP_PhaseSpot:
				// Depth holds the phase, ByteD the rate.
				Drops[S].Depth += Drops[S].ByteD;
				Depth = PhaseTable[Drops[S].Depth];
				FieldA[Dest] = Depth;
				FieldB[Dest] = Depth;
				break;
			case DROP_HalfAmpl:
				Drops[S].Depth += Drops[S].ByteD;
				Depth = PhaseTable[Drops[S].Depth];
				if( Depth < 128 )
					Depth = 128;
				FieldA[Dest] = Depth;
				FieldB[Dest] = Depth;
				break;
			case DROP_ShallowSpot:
				Drops[S].Depth += Drops[S].ByteD;
				Depth = 64 + (PhaseTable[Drops[S].Depth] >> 1);
				FieldA[Dest] = Depth;
				FieldB[Dest] = Depth;
				break;
			case DROP_RandomMover:
				Drops[S].X = HalfUMask & (X - (SpeedRand()&3) + (SpeedRand()&3));
				Drops[S].Y = HalfVMask & (Y - (SpeedRand()&3) + (SpeedRand()&3));
				FieldA[Dest] = 128 + 57;
				FieldB[Dest] = 128 - 57;
				break;
			case DROP_FixedRandomSpot:
				FieldA[Dest] = SpeedRand();
				FieldB[Dest] = SpeedRand();
				break;

			// Circling drops: ByteB:ByteA is a 16-bit phase, ByteD:ByteC its
			// rate, and the drop circles X,Y.
			case DROP_WhirlyThing:
			{
				DWORD Phase = ((DWORD)Drops[S].ByteB << 8) + (DWORD)Drops[S].ByteA;
				Phase = 0xFFFF & (Phase + ((DWORD)Drops[S].ByteD << 8) + (DWORD)Drops[S].ByteC);
				Drops[S].ByteA = Phase & 0xFF;
				Drops[S].ByteB = (Phase >> 8) & 0xFF;
				DWORD DX =  HalfUMask & (X + (PhaseTable[Drops[S].ByteB] >> 4));
				DWORD DY = (HalfVMask & (Y + (PhaseTable[(Drops[S].ByteB+64) & 255] >> 4))) << UBits;
				FieldA[DX + DY] = Drops[S].Depth;
				FieldB[DX + DY] = Drops[S].Depth;
				break;
			}
			case DROP_WhirlyBack:
			{
				DWORD Phase = ((DWORD)Drops[S].ByteB << 8) + (DWORD)Drops[S].ByteA;
				Phase = 0xFFFF & (Phase - ((DWORD)Drops[S].ByteD << 8) - (DWORD)Drops[S].ByteC);
				Drops[S].ByteA = Phase & 0xFF;
				Drops[S].ByteB = (Phase >> 8) & 0xFF;
				DWORD DX =  HalfUMask & (X + (PhaseTable[Drops[S].ByteB] >> 4));
				DWORD DY = (HalfVMask & (Y + (PhaseTable[(Drops[S].ByteB+64) & 255] >> 4))) << UBits;
				FieldA[DX + DY] = Drops[S].Depth;
				FieldB[DX + DY] = Drops[S].Depth;
				break;
			}
			case DROP_BigWhirly:
			{
				DWORD Phase = *(DWORD*)&Drops[S].ByteA;
				Phase = 0xFFFF & (Phase + *(_WORD*)&Drops[S].ByteC);
				Drops[S].ByteB = (Phase >> 8) & 0xFF;
				Drops[S].ByteA = Phase & 0xFF;
				DWORD DX =  HalfUMask & (X + (PhaseTable[Drops[S].ByteB] >> 3));
				DWORD DY = (HalfVMask & (Y + (PhaseTable[(Drops[S].ByteB+64) & 255] >> 3))) << UBits;
				FieldA[DX + DY] = Drops[S].Depth;
				FieldB[DX + DY] = Drops[S].Depth;
				break;
			}
			case DROP_BigWhirlyBack:
			{
				DWORD Phase = ((DWORD)Drops[S].ByteB << 8) + (DWORD)Drops[S].ByteA;
				Phase = 0xFFFF & (Phase - ((DWORD)Drops[S].ByteD << 8) - (DWORD)Drops[S].ByteC);
				Drops[S].ByteB = (Phase >> 8) & 0xFF;
				Drops[S].ByteA = Phase & 0xFF;
				DWORD DX =  HalfUMask & (X + (PhaseTable[Drops[S].ByteB] >> 3));
				DWORD DY = (HalfVMask & (Y + (PhaseTable[(Drops[S].ByteB+64) & 255] >> 3))) << UBits;
				FieldA[DX + DY] = Drops[S].Depth;
				FieldB[DX + DY] = Drops[S].Depth;
				break;
			}

			// Lines of length ByteD/2 from X,Y; the oscillating ones take
			// their depth from a phase in Depth that advances by ByteC.
			case DROP_HorizontalLine:
			{
				Depth  = Drops[S].Depth;
				Length = Drops[S].ByteD >> 1;
				DWORD Row = (DWORD)(Y << UBits);
				for( t=0; t<=Length; t++ )
				{
					DWORD DX = (DWORD)((t + X) & HalfUMask);
					FieldA[Row + DX] = Depth;
					FieldB[Row + DX] = Depth;
				}
				break;
			}
			case DROP_VerticalLine:
				Depth  = Drops[S].Depth;
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					FieldA[X + DY] = Depth;
					FieldB[X + DY] = Depth;
				}
				break;
			case DROP_DiagonalLine1:
				Depth  = Drops[S].Depth;
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					DWORD DX = (DWORD)((X - t) & HalfUMask);
					FieldA[DY + DX] = Depth;
					FieldB[DY + DX] = Depth;
				}
				break;
			case DROP_DiagonalLine2:
				Depth  = Drops[S].Depth;
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					DWORD DX = (DWORD)((X + t) & HalfUMask);
					FieldA[DY + DX] = Depth;
					FieldB[DY + DX] = Depth;
				}
				break;
			case DROP_HorizontalOsc:
			{
				Drops[S].Depth += Drops[S].ByteC;
				Depth  = PhaseTable[Drops[S].Depth];
				Length = Drops[S].ByteD >> 1;
				DWORD Row = (DWORD)(Y << UBits);
				for( t=0; t<=Length; t++ )
				{
					DWORD DX = (DWORD)((t + X) & HalfUMask);
					FieldA[Row + DX] = Depth;
					FieldB[Row + DX] = Depth;
				}
				break;
			}
			case DROP_VerticalOsc:
				Drops[S].Depth += Drops[S].ByteC;
				Depth  = PhaseTable[Drops[S].Depth];
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					FieldA[X + DY] = Depth;
					FieldB[X + DY] = Depth;
				}
				break;
			case DROP_DiagonalOsc1:
				Drops[S].Depth += Drops[S].ByteC;
				Depth  = PhaseTable[Drops[S].Depth];
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					DWORD DX = (DWORD)((X - t) & HalfUMask);
					FieldA[DY + DX] = Depth;
					FieldB[DY + DX] = Depth;
				}
				break;
			case DROP_DiagonalOsc2:
				Drops[S].Depth += Drops[S].ByteC;
				Depth  = PhaseTable[Drops[S].Depth];
				Length = Drops[S].ByteD >> 1;
				for( t=0; t<=Length; t++ )
				{
					DWORD DY = (DWORD)(((Y + t) & HalfVMask) << UBits);
					DWORD DX = (DWORD)((X + t) & HalfUMask);
					FieldA[DY + DX] = Depth;
					FieldB[DY + DX] = Depth;
				}
				break;
			case DROP_AreaClamp:
			{
				// Holds a square of side ByteD/2 at a fixed depth.
				Depth  = Drops[S].Depth;
				Length = Drops[S].ByteD >> 1;
				DWORD Row = (DWORD)((Y & HalfVMask) << UBits);
				for( INT v=0; v<Length; v++ )
				{
					Row = (DWORD)(((Y + v) & HalfVMask) << UBits);
					DWORD Spot = Row + (X & HalfUMask);
					for( INT u=1; u<=Length; u++ )
					{
						FieldA[Spot] = Depth;
						FieldB[Spot] = Depth;
						Spot = Row + ((DWORD)(u + X) & HalfUMask);
					}
				}
				break;
			}
			case DROP_RainDrops:
			{
				// Now and then, a drop somewhere within ByteD of X,Y.
				if( (SpeedRand()&15) == 0 )
				{
					Depth = Drops[S].Depth;
					BYTE  Spread = Drops[S].ByteD;
					DWORD DY = (DWORD)(((Y + (SpeedRand()*Spread >> 8)) & HalfVMask) << UBits);
					DWORD DX = (DWORD)((X + (SpeedRand()*Spread >> 8)) & HalfUMask);
					FieldA[DY + DX] = Depth;
					FieldB[DY + DX] = 255 ^ Depth;
				}
				break;
			}
			case DROP_LeakyTap:
				// A drop each time the counter in ByteA wraps.
				if( (Drops[S].ByteA += Drops[S].ByteD) <= Drops[S].ByteD )
				{
					FieldA[Dest] = Drops[S].Depth;
					FieldB[Dest] = 255 ^ Drops[S].Depth;
				}
				break;
			case DROP_DrippyTap:
				// As the leaky tap, restarting the count at random.
				if( (Drops[S].ByteA += Drops[S].ByteD) <= Drops[S].ByteD )
				{
					Drops[S].ByteA = SpeedRand();
					FieldA[Dest] = Drops[S].Depth;
					FieldB[Dest] = 255 ^ Drops[S].Depth;
				}
				break;
		}
	}
	unguard;
}

// Adds a drop of the current type at a texture position, set up from the
// FX_ properties.
void UWaterTexture::AddDrop( INT DropX, INT DropY )
{
	guard(UWaterTexture::AddDrop);
	if( DropX>=USize || DropY>=VSize || DropX<0 || DropY<0 || NumDrops>=MaxDrops )
		return;

	INT S = NumDrops++;
	Drops[S].X    = DropX >> 1;
	Drops[S].Y    = DropY >> 1;
	Drops[S].Type = DropType;
	DrawPhase++;

	switch( DropType )
	{
		case DROP_PhaseSpot:
		case DROP_HalfAmpl:
			// In step with the drops already placed.
			Drops[S].Depth = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Drops[S].ByteD = FX_Frequency;
			Drops[S].ByteA = 0;
			Drops[S].ByteB = 0;
			Drops[S].ByteC = 0;
			break;
		case DROP_ShallowSpot:
			Drops[S].Depth = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Drops[S].ByteD = FX_Frequency;
			break;
		case DROP_FixedRandomSpot:
			break;
		case DROP_HorizontalLine:
		case DROP_VerticalLine:
		case DROP_DiagonalLine1:
		case DROP_DiagonalLine2:
		case DROP_RainDrops:
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteD = FX_Size;
			break;
		case DROP_HorizontalOsc:
		case DROP_VerticalOsc:
		case DROP_DiagonalOsc1:
		case DROP_DiagonalOsc2:
			Drops[S].Depth = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Drops[S].ByteC = FX_Frequency;
			Drops[S].ByteD = FX_Size;
			break;
		case DROP_AreaClamp:
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteD = FX_Size;
			break;
		case DROP_WhirlyThing:
		{
			// Frequencies over 127 turn the other way.
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteA = 0;
			INT Freq = FX_Frequency;
			if( Freq > 127 )
			{
				Drops[S].Type = DROP_WhirlyBack;
				Freq = 255 - Freq;
			}
			DWORD Rate = 65535 / ((INT)(127 - Freq) + 1);
			Drops[S].ByteC = Rate & 0x00FF;
			Drops[S].ByteD = (Rate & 0xFF00) >> 8;
			Drops[S].ByteB = (((GlobalPhase * Rate) + (FX_Phase << 8)) >> 8) & 255;
			break;
		}
		case DROP_BigWhirly:
		{
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteA = 0;
			INT Freq = FX_Frequency;
			if( Freq > 127 )
			{
				Drops[S].Type = DROP_BigWhirlyBack;
				Freq = 255 - Freq;
			}
			DWORD Rate = 65535 / ((INT)(127 - Freq) + 1);
			Drops[S].ByteC = Rate & 0x00FF;
			Drops[S].ByteD = (Rate & 0xFF00) >> 8;
			Drops[S].ByteB = (((GlobalPhase * Rate) + (FX_Phase << 8)) >> 8) & 255;
			break;
		}
		case DROP_LeakyTap:
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteA = (GlobalPhase * FX_Frequency + FX_Phase) & 255;
			Drops[S].ByteD = FX_Frequency >> 2;
			break;
		case DROP_DrippyTap:
			Drops[S].Depth = FX_Depth;
			Drops[S].ByteA = SpeedRand();
			Drops[S].ByteD = FX_Frequency >> 2;
			break;
	}
	unguard;
}

// Removes the drops within a diamond of radius AreaWidth (in texture
// pixels) around a point, moving the last drop into each freed slot.
void UWaterTexture::DeleteDrops( INT DropX, INT DropY, INT AreaWidth )
{
	guard(UWaterTexture::DeleteDrops);
	for( INT S=0; S<NumDrops; S++ )
	{
		if( AreaWidth >= Abs(DropX - (Drops[S].X << 1)) + Abs(DropY - (Drops[S].Y << 1)) )
		{
			INT Last = --NumDrops;
			Drops[S] = Drops[Last];
		}
	}
	unguard;
}

// Puts a single pixel into the fire, for the editor.
void UFireTexture::TempDrawSpark( INT PosX, INT PosY, INT Intensity )
{
	DWORD Dest = (DWORD)((UMask & PosX) + ((VMask & PosY) << UBits));
	Mips(0).DataArray(Dest) = (BYTE)Intensity;
}

/*----------------------------------------------------------------------------
	Default palette.
----------------------------------------------------------------------------*/

// Fills a palette with a blue ramp in four bands, for new water textures.
void BlueLagunaPalette( UPalette* Palette )
{
	for( INT i=0; i<64; i++ )
	{
		Palette->Colors(i    ).R = Min(   0 + (i* 59)/64, 255 );
		Palette->Colors(i    ).G = Min(   0 + (i* 67)/64, 255 );
		Palette->Colors(i    ).B = Min(   0 + (i*100)/64, 255 );
		Palette->Colors(i+ 64).R = Min(  59 + (i* 55)/64, 255 );
		Palette->Colors(i+ 64).G = Min(  67 + (i* 60)/64, 255 );
		Palette->Colors(i+ 64).B = Min( 100 + (i* 97)/64, 255 );
		Palette->Colors(i+128).R = Min( 114 + (i* 64)/64, 255 );
		Palette->Colors(i+128).G = Min( 127 + (i* 60)/64, 255 );
		Palette->Colors(i+128).B = Min( 197 + (i* 33)/64, 255 );
		Palette->Colors(i+192).R = Min( 178 + (i* 78)/64, 255 );
		Palette->Colors(i+192).G = Min( 187 + (i* 69)/64, 255 );
		Palette->Colors(i+192).B = Min( 230 + (i* 26)/64, 255 );
	}
}

/*----------------------------------------------------------------------------
	UFractalTexture.
----------------------------------------------------------------------------*/

UFractalTexture::UFractalTexture()
{
	guard(UFractalTexture::UFractalTexture);
	// Not saved, and redrawn every tick.
	bParametric = 1;
	bRealtime   = 1;
	InitTables();
	DrawPhase   = 0;
	AuxPhase    = 0;
	GlobalPhase = 0;
	unguard;
}

void UFractalTexture::Init( INT InUSize, INT InVSize )
{
	guard(UFractalTexture::Init);
	VERIFY_CLASS_OFFSET(U,FractalTexture,UMask);
	// The texture code relies on power-of-two sizes.
	check((InUSize&(InUSize-1))==0);
	check((InVSize&(InVSize-1))==0);
	UTexture::Init( InUSize, InVSize );
	unguard;
}

void UFractalTexture::PostLoad()
{
	Super::PostLoad();
	UMask = USize - 1;
	VMask = VSize - 1;
}

IMPLEMENT_CLASS(UFractalTexture);

/*----------------------------------------------------------------------------
	UFireTexture.
----------------------------------------------------------------------------*/

UFireTexture::UFireTexture()
{
	// Only what is not saved.
	OldRenderHeat = -1;
	AuxPhase      = 0;
	StarStatus    = 1;	// Assume stars until a redraw finds none.
}

// Sets up a new fire texture in the editor: a palette and default settings.
void UFireTexture::Init( INT InUSize, INT InVSize )
{
	guard(UFireTexture::Init);
	VERIFY_CLASS_OFFSET(U,FireTexture,SparkType);
	UFractalTexture::Init( InUSize, InVSize );

	Palette = new( GetOuter() )UPalette;
	for( INT i=0; i<256; i++ )
		new(Palette->Colors)FColor( i, i, 0 );
	BlueLagunaPalette( Palette );
	MipZero = Palette->Colors(128);

	RenderHeat  = 220;
	NumSparks   = 0;
	SparkType   = SPARK_Blaze;
	SparksLimit = MAXSPARKSINIT;
	Sparks.Add( SparksLimit );

	FX_Frequency  = 16;
	FX_Phase      = 16;
	FX_Heat       = 255;
	FX_Size       = 96;
	FX_Area       = 24;
	FX_HorizSpeed = 130;
	FX_VertSpeed  = 142;
	unguard;
}

void UFireTexture::Clear( DWORD ClearFlags )
{
	guard(UFireTexture::Clear);
	UFractalTexture::Clear( ClearFlags );
	if( ClearFlags & TCLEAR_Temporal )
	{
		NumSparks  = 0;
		StarStatus = 0;
	}
	unguard;
}

// Brings a loaded or edited texture up to date: its own copy of the palette,
// the decay table for the current RenderHeat, and room for SparksLimit
// sparks.
void UFireTexture::PostLoad()
{
	guard(UFireTexture::PostLoad);
	VERIFY_CLASS_SIZE(UFireTexture);
	VERIFY_CLASS_SIZE(UWetTexture);
	VERIFY_CLASS_SIZE(UWaveTexture);
	VERIFY_CLASS_SIZE(UFractalTexture);

	Super::PostLoad();
	PolyFlags &= ~PF_Masked;

	// A palette shared with another package is copied into this one.
	if( Palette!=NULL && GetOuter()!=Palette->GetOuter() )
	{
		UPalette* Copy = new( GetOuter(), GetName() )UPalette;
		for( INT i=0; i<256; i++ )
			new(Copy->Colors)FColor( Palette->Colors(i) );
		Palette = Copy->ReplaceWithExisting();
		MipZero = Palette->Colors(128);
		GCache.Flush();
	}

	// The decay table: the sum of four cells, in, gives the new pixel.
	if( OldRenderHeat != RenderHeat )
	{
		for( INT T=0; T<1024; T++ )
			RenderTable[T] = (BYTE)Clamp( T/4.0 + 1.0 - (255-RenderHeat)/16.0, 0.0, 255.0 );
		OldRenderHeat = RenderHeat;
	}

	// Drop sparks the texture no longer covers (it may have been resized).
	for( INT i=0; i<Sparks.Num(); i++ )
	{
		if( Sparks(i).X > UMask || Sparks(i).Y > VMask )
		{
			Sparks.Remove( i );
			if( i < NumSparks )
				NumSparks--;
			i--;
		}
	}

	if( Sparks.Num() != SparksLimit )
	{
		if( SparksLimit > MAXSPARKSLIMIT )
			SparksLimit = MAXSPARKSLIMIT;
		else if( SparksLimit < MINSPARKSLIMIT )
			SparksLimit = MINSPARKSLIMIT;

		if( Sparks.Num() > SparksLimit )
		{
			// Shrinking: drop transient sparks first.
			if( NumSparks > SparksLimit )
				for( INT t=NumSparks-1; t>=0; t-- )
				{
					if( Sparks(t).Type >= ISPARK_TRANSIENTS )
					{
						Sparks(t) = Sparks(--NumSparks);
						if( NumSparks <= SparksLimit )
							break;
					}
				}
			NumSparks = Min( NumSparks, SparksLimit );
			Sparks.Remove( SparksLimit, Sparks.Num()-SparksLimit );
		}
		else
			Sparks.Add( SparksLimit - Sparks.Num() );
	}
	unguard;
}

// Sets one pixel to a heat, for actors touching the texture.
void UFireTexture::TouchTexture( INT UPos, INT VPos, FLOAT Magnitude )
{
	guard(UFireTexture::TouchTexture);
	DWORD Dest = (DWORD)(UPos + (VPos << UBits));
	Mips(0).DataArray(Dest) = (BYTE)Magnitude;
	unguard;
}

// One step of the fire: sparks, then the fire itself, then stars.
void UFireTexture::ConstantTimeTick()
{
	guard(UFireTexture::ConstantTimeTick);
	if( USize>=8 && VSize>=8 )
	{
		RedrawSparks();
		if( bRising )
			FireWrap( &Mips(0).DataArray(0), RenderTable, USize, VSize );
		else
			FireSlow( &Mips(0).DataArray(0), RenderTable, USize, VSize );
		PostDrawSparks();
	}
	unguard;
}

// Editor painting, with a three-pixel torch under the cursor.
void UFireTexture::MousePosition( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UFireTexture::MousePosition);
	FirePaint( appRound(X), appRound(Y), Buttons );
	TempDrawSpark( (INT)X,       (INT)Y, 255 );
	TempDrawSpark( (INT)(X+1.f), (INT)Y, 255 );
	TempDrawSpark( (INT)(X-1.f), (INT)Y, 255 );
	unguard;
}

void UFireTexture::Click( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UFireTexture::Click);
	FirePaint( appRound(X), appRound(Y), Buttons );
	Mips(0).DataArray( (INT)X + (INT)Y * USize ) = 255;
	unguard;
}

// Saves only the sparks a level designer placed: the transients are dropped
// and the array trimmed, then grown back to SparksLimit.
void UFireTexture::Serialize( FArchive& Ar )
{
	guard(UFireTexture::Serialize);
	Super::Serialize( Ar );
	if( Ar.IsSaving() )
	{
		for( INT t=NumSparks-1; t>=0; t-- )
			if( Sparks(t).Type >= ISPARK_TRANSIENTS )
				Sparks(t) = Sparks(--NumSparks);
		if( NumSparks < Sparks.Num() )
			Sparks.Remove( NumSparks, Sparks.Num()-NumSparks );
	}
	Ar << Sparks;
	if( Sparks.Num() < SparksLimit )
		Sparks.Add( SparksLimit - Sparks.Num() );
	unguard;
}

IMPLEMENT_CLASS(UFireTexture);

/*----------------------------------------------------------------------------
	UWaterTexture.
----------------------------------------------------------------------------*/

UWaterTexture::UWaterTexture()
{
	guard(UWaterTexture::UWaterTexture);
	// The table the water update maps neighbour sums through.
	for( INT t=0; t<1024+512; t++ )
		WaterTable[t] = Clamp( (t/2 - 256) + ((t-512) < 256), 0, 255 );
	OldWaveAmp  = -1;
	WaterParity = 0;
	unguard;
}

// Sets up a new water texture in the editor.
void UWaterTexture::Init( INT InUSize, INT InVSize )
{
	guard(UWaterTexture::Init);
	VERIFY_CLASS_OFFSET(U,WaterTexture,DropType);
	UFractalTexture::Init( InUSize, InVSize );
	NumDrops     = 0;
	DropType     = 1;
	WaveAmp      = 128;
	FX_Frequency = 8;
	FX_Phase     = 8;
	FX_Amplitude = 255;
	FX_Speed     = 255;
	FX_Radius    = 128;
	FX_Size      = 30;
	FX_Depth     = 255;
	FX_Time      = 30;
	unguard;
}

// Allocates the height map (two half-size fields, side by side) once, flat.
void UWaterTexture::PostLoad()
{
	guard(UWaterTexture::PostLoad);
	Super::PostLoad();
	if( SourceFields == NULL )
	{
		SourceFields = new BYTE[USize * VSize / 2];
		for( INT i=0; i<USize * VSize / 2; i++ )
			SourceFields[i] = 128;
	}
	unguard;
}

// Sets one height-map sample, for actors touching the water.
void UWaterTexture::TouchTexture( INT UPos, INT VPos, FLOAT Magnitude )
{
	guard(UWaterTexture::TouchTexture);
	BYTE* FieldA = SourceFields;
	BYTE* FieldB = SourceFields + USize;
	DWORD Dest   = (DWORD)((VPos << UBits) + UPos);
	BYTE  Depth  = (BYTE)Magnitude;
	FieldA[Dest] = Depth;
	FieldB[Dest] = Depth;
	unguard;
}

void UWaterTexture::Destroy()
{
	guard(UWaterTexture::Destroy);
	if( SourceFields )
		delete SourceFields;
	Super::Destroy();
	unguard;
}

void UWaterTexture::Clear( DWORD ClearFlags )
{
	guard(UWaterTexture::Clear);
	UFractalTexture::Clear( ClearFlags );
	if( ClearFlags & TCLEAR_Bitmap )
		for( INT i=0; i<USize * VSize / 2; i++ )
			SourceFields[i] = 128;
	if( ClearFlags & TCLEAR_Temporal )
		NumDrops = 0;
	unguard;
}

// The editor's drop brush. The line and area types are placed one per
// click; the others continuously while the button is held and moving.
void UWaterTexture::WaterPaint( INT X, INT Y, DWORD Buttons )
{
	guard(UWaterTexture::WaterPaint);
	INT MouseX = X, MouseY = Y;
	UBOOL Left = Buttons & MOUSE_Left;

	// Never updated, so every call counts as moved and as a button change.
	static INT LastX = 0, LastY = 0, LastLeft = 0, LastRight = 0;
	UBOOL Moved       = LastX != MouseX || LastY != MouseY;
	UBOOL LeftChanged = LastLeft != Left;

	UBOOL Continuous = true;
	switch( DropType )
	{
		case DROP_HorizontalLine:
		case DROP_VerticalLine:
		case DROP_DiagonalLine1:
		case DROP_DiagonalLine2:
		case DROP_HorizontalOsc:
		case DROP_VerticalOsc:
		case DROP_DiagonalOsc1:
		case DROP_DiagonalOsc2:
		case DROP_AreaClamp:
			Continuous = false;
			break;
	}

	if( (Buttons & MOUSE_Left) && Continuous && (Moved || LeftChanged) )
		AddDrop( MouseX, MouseY );
	if( Buttons & MOUSE_Right )
		DeleteDrops( MouseX, MouseY, DEL_RANGE );
	unguard;
}

void UWaterTexture::MousePosition( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UWaterTexture::MousePosition);
	WaterPaint( appRound(X), appRound(Y), Buttons );
	unguard;
}

void UWaterTexture::Click( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UWaterTexture::Click);
	INT MouseX = (INT)X, MouseY = (INT)Y;
	if( Buttons & MOUSE_Left )
		AddDrop( MouseX, MouseY );
	if( Buttons & MOUSE_Right )
		DeleteDrops( MouseX, MouseY, DEL_RANGE );
	unguard;
}

IMPLEMENT_CLASS(UWaterTexture);
IMPLEMENT_SCRIPT_SLOT(WaterTexture,SourceFields,sizeof(BYTE*),alignof(BYTE*))

/*----------------------------------------------------------------------------
	UWaveTexture.
----------------------------------------------------------------------------*/

UWaveTexture::UWaveTexture()
{
	guard(UWaveTexture::UWaveTexture);
	unguard;
}

// Sets up a new wave texture in the editor: lighting and a palette.
void UWaveTexture::Init( INT InUSize, INT InVSize )
{
	guard(UWaveTexture::Init);
	VERIFY_CLASS_OFFSET(U,WaveTexture,BumpMapAngle);
	UWaterTexture::Init( InUSize, InVSize );
	BumpMapAngle = 170;
	BumpMapLight = 50;
	PhongRange   = 180;
	PhongSize    = 32;

	Palette = new( GetOuter() )UPalette;
	for( INT i=0; i<256; i++ )
		new(Palette->Colors)FColor( 0, 0, 0 );
	BlueLagunaPalette( Palette );
	MipZero = Palette->Colors(128);
	unguard;
}

// As for fire: a palette of its own, and the lighting table rebuilt.
void UWaveTexture::PostLoad()
{
	guard(UWaveTexture::PostLoad);
	Super::PostLoad();
	if( Palette!=NULL && GetOuter()!=Palette->GetOuter() )
	{
		UPalette* Copy = new( GetOuter(), GetName() )UPalette;
		for( INT i=0; i<256; i++ )
			new(Copy->Colors)FColor( Palette->Colors(i) );
		Palette = Copy->ReplaceWithExisting();
		MipZero = Palette->Colors(128);
		GCache.Flush();
	}
	SetWaveLight();
	unguard;
}

void UWaveTexture::Clear( DWORD ClearFlags )
{
	guard(UWaveTexture::Clear);
	UWaterTexture::Clear( ClearFlags );
	if( ClearFlags & TCLEAR_Bitmap )
		for( INT i=0; i<USize * VSize / 2; i++ )
			SourceFields[i] = 128;
	if( ClearFlags & TCLEAR_Temporal )
		NumDrops = 0;
	unguard;
}

void UWaveTexture::ConstantTimeTick()
{
	guard(UWaveTexture::ConstantTimeTick);
	if( USize>=8 && VSize>=8 )
	{
		WaterRedrawDrops();
		CalculateWater();
	}
	unguard;
}


// Builds the render table as the shading of a bumped surface: the sum of
// neighbour heights gives a slope, lit by a lamp at BumpMapLight, with a
// highlight where it reflects towards a viewer at BumpMapAngle.
void UWaveTexture::SetWaveLight()
{
	guard(UWaveTexture::SetWaveLight);
	FLOAT Lamp   = PI / 255.0 * BumpMapLight;
	FLOAT Viewer = PI / 255.0 * BumpMapAngle;
	for( INT i=0; i<1024; i++ )
	{
		FLOAT Normal = FakeAtan( ((FLOAT)WaveAmp/255.0f) * (512.0f - (FLOAT)i) / 196.0f ) + PI * 0.5f;
		INT   Light  = (INT)((256 - (PhongRange/2)) * appCos( Normal - Lamp ));
		FLOAT Radius = (FLOAT)PhongSize / 512.0f;
		FLOAT Reflected = Normal*2 - Lamp;
		if( Square(Reflected - Viewer) < Square(Radius) )
			Light += (INT)((PhongRange * 2) * (Radius - Abs(Reflected - Viewer)) / Radius);
		RenderTable[i] = Clamp( Light, 0, 255 );
	}
	unguard;
}

IMPLEMENT_CLASS(UWaveTexture);

/*----------------------------------------------------------------------------
	UWetTexture.
----------------------------------------------------------------------------*/

// The textures a wet texture draws from: the source and the one it last
// cached.
DWORD UWetTexture::GetExtraTexturesPtr( UTexture** ExtraTextures )
{
	ExtraTextures[0] = SourceTexture;
	ExtraTextures[1] = OldSourceTex;
	return 2;
}

UWetTexture::UWetTexture()
{
	guard(UWetTexture::UWetTexture);
	OldSourceTex      = NULL;
	LocalSourceBitmap = NULL;
	unguard;
}

void UWetTexture::Init( INT InUSize, INT InVSize )
{
	guard(UWetTexture::Init);
	UWaterTexture::Init( InUSize, InVSize );
	Palette = new( GetOuter() )UPalette;
	for( INT i=0; i<256; i++ )
		new(Palette->Colors)FColor( i, i, i );
	BlueLagunaPalette( Palette );
	MipZero = Palette->Colors(128);
	unguard;
}

// Takes up the source texture: a source of a different size is resampled
// into a private copy (only enlarging works; otherwise the source is
// dropped), and the texture uses the source's palette.
void UWetTexture::PostLoad()
{
	guard(UWetTexture::PostLoad);
	Super::PostLoad();
	if( !SourceTexture )
		return;

	FTextureInfo Info;
	if( SourceTexture != this )
	{
		SourceTexture->Lock( Info, 0.0, 0, NULL );
		SourceTexture->Unlock( Info );
	}

	if( SourceTexture->UBits != UBits || SourceTexture->VBits != VBits )
	{
		INT UShift = UBits - SourceTexture->UBits;
		INT VShift = VBits - SourceTexture->VBits;
		if( UShift>=0 && VShift>=0 )
		{
			if( LocalSourceBitmap )
				delete LocalSourceBitmap;
			LocalSourceBitmap = new BYTE[USize * VSize];
			BYTE* Source = &SourceTexture->Mips(0).DataArray(0);
			for( INT V=0; V<VSize; V++ )
				for( INT U=0; U<USize; U++ )
					LocalSourceBitmap[U + V*USize] = Source[(U >> UShift) + ((V >> VShift) << SourceTexture->UBits)];
		}
		else
			SourceTexture = NULL;
	}
	else if( LocalSourceBitmap )
	{
		delete LocalSourceBitmap;
		LocalSourceBitmap = NULL;
	}

	if( SourceTexture && SourceTexture != OldSourceTex )
		Palette = SourceTexture->Palette;
	OldSourceTex = SourceTexture;

	if( WaveAmp != OldWaveAmp )
		SetRefractionTable();
	OldWaveAmp = WaveAmp;
	unguard;
}

void UWetTexture::Clear( DWORD ClearFlags )
{
	guard(UWetTexture::Clear);
	UWaterTexture::Clear( ClearFlags );
	if( ClearFlags & TCLEAR_Bitmap )
		for( INT i=0; i<USize * VSize / 2; i++ )
			SourceFields[i] = 128;
	if( ClearFlags & TCLEAR_Temporal )
		NumDrops = 0;
	unguard;
}

// Brings the source up to date, then runs the water and refracts through it.
void UWetTexture::ConstantTimeTick()
{
	guard(UWetTexture::ConstantTimeTick);
	if( SourceTexture && USize>=8 && VSize>=8 )
	{
		FTextureInfo Info;
		if( SourceTexture != this )
		{
			SourceTexture->Lock( Info, LastUpdateTime, 0, NULL );
			SourceTexture->Unlock( Info );
		}
		WaterRedrawDrops();
		CalculateWater();
		ApplyWetTexture();
	}
	unguard;
}

// The render table holds signed displacements, scaled by WaveAmp.
void UWetTexture::SetRefractionTable()
{
	guard(UWetTexture::SetRefractionTable);
	for( INT i=0; i<1024; i++ )
	{
		INT Shift = (INT)((+i - 511) * ((FLOAT)WaveAmp / 512.0f));
		RenderTable[i] = Clamp( Shift, -128, 127 );
	}
	unguard;
}

void UWetTexture::Destroy()
{
	guard(UWetTexture::Destroy);
	if( LocalSourceBitmap )
		delete LocalSourceBitmap;
	Super::Destroy();
	unguard;
}

IMPLEMENT_CLASS(UWetTexture);
IMPLEMENT_SCRIPT_SLOT(WetTexture,LocalSourceBitmap,sizeof(BYTE*),alignof(BYTE*))

/*----------------------------------------------------------------------------
	UIceTexture.
----------------------------------------------------------------------------*/

UIceTexture::UIceTexture()
{
	guard(UIceTexture::UIceTexture);
	MasterCount  = 0.0f;
	OldUDisplace = -1;
	OldVDisplace = -1;
	OldSourceTex = NULL;
	OldGlassTex  = NULL;
	LocalSource  = NULL;
	ForceRefresh = 1;
	unguard;
}

// Takes up the source and glass textures. Both must match this texture's
// size; a smaller source is enlarged into the texture's own bitmap, which
// then stays as a still image.
void UIceTexture::PostLoad()
{
	guard(UIceTexture::PostLoad);
	Super::PostLoad();
	if( SourceTexture )
	{
		FTextureInfo Info;
		if( SourceTexture != this )
		{
			SourceTexture->Lock( Info, 0.0, 0, NULL );
			SourceTexture->Unlock( Info );
		}
		if( USize<8 || VSize<8 )
		{
			SourceTexture = NULL;
			GlassTexture  = NULL;
		}
		else
		{
			UBOOL BadSource = SourceTexture->USize != USize || SourceTexture->VSize != VSize;
			UBOOL BadGlass  = true;
			if( GlassTexture )
			{
				BadGlass = GlassTexture->USize != USize || GlassTexture->VSize != VSize;
				if( BadGlass )
					GlassTexture = NULL;
			}
			if( !BadSource && !BadGlass )
				LocalSource = NULL;
			else
			{
				INT UShift = UBits - SourceTexture->UBits;
				INT VShift = VBits - SourceTexture->VBits;
				if( UShift>=0 && VShift>=0 )
				{
					LocalSource = &Mips(0).DataArray(0);
					BYTE* Source = &SourceTexture->Mips(0).DataArray(0);
					for( INT V=0; V<VSize; V++ )
						for( INT U=0; U<USize; U++ )
							LocalSource[U + V*USize] = Source[(U >> UShift) + ((V >> VShift) << SourceTexture->UBits)];
				}
				else
					SourceTexture = NULL;
			}
		}
	}
	if( SourceTexture && SourceTexture != OldSourceTex )
	{
		Palette      = SourceTexture->Palette;
		ForceRefresh = 1;
	}
	OldSourceTex = SourceTexture;
	if( GlassTexture != OldGlassTex )
		ForceRefresh = 1;
	OldGlassTex = GlassTexture;
	unguard;
}

void UIceTexture::Init( INT InUSize, INT InVSize )
{
	guard(UIceTexture::Init);
	UFractalTexture::Init( InUSize, InVSize );
	UDisplace     = 0;
	VDisplace     = 0;
	HorizPanSpeed = 128;
	VertPanSpeed  = 128;
	PanningStyle  = SLIDE_Linear;
	Frequency     = 11;
	Amplitude     = 44;
	MoveIce       = 1;
	Palette = new( GetOuter() )UPalette;
	for( INT i=0; i<256; i++ )
		new(Palette->Colors)FColor( i, i, i );
	MipZero = Palette->Colors(128);
	unguard;
}

void UIceTexture::Clear( DWORD ClearFlags )
{
	guard(UIceTexture::Clear);
	UFractalTexture::Clear( ClearFlags );
	unguard;
}

// Frame-rate timing: a fixed step per tick.
void UIceTexture::ConstantTimeTick()
{
	guard(UIceTexture::ConstantTimeTick);
	if( SourceTexture )
	{
		FTextureInfo Info;
		if( SourceTexture != this )
		{
			SourceTexture->Lock( Info, LastUpdateTime, 0, NULL );
			SourceTexture->Unlock( Info );
		}
	}
	if( GlassTexture )
	{
		FTextureInfo Info;
		if( GlassTexture != this )
		{
			GlassTexture->Lock( Info, LastUpdateTime, 0, NULL );
			GlassTexture->Unlock( Info );
		}
	}
	RenderIce( 1.0f/120.0f );
	unguard;
}

// Real-time timing renders here, by the elapsed time; frame-rate timing
// leaves it to the base class's constant-time ticks.
void UIceTexture::Tick( FLOAT DeltaSeconds )
{
	guard(UIceTexture::Tick);
	if( TimeMethod == TIME_FrameRateSync )
	{
		UFractalTexture::Tick( DeltaSeconds );
		return;
	}
	if( SourceTexture )
	{
		FTextureInfo Info;
		if( SourceTexture != this )
		{
			SourceTexture->Lock( Info, 0.0, 0, NULL );
			SourceTexture->Unlock( Info );
		}
	}
	if( GlassTexture )
	{
		FTextureInfo Info;
		if( GlassTexture != this )
		{
			GlassTexture->Lock( Info, 0.0, 0, NULL );
			GlassTexture->Unlock( Info );
		}
	}
	RenderIce( DeltaSeconds );
	unguard;
}

// Moves the panning and redraws if the whole-pixel offset changed.
void UIceTexture::RenderIce( FLOAT DeltaTime )
{
	guard(UIceTexture::RenderIce);
	if( GlassTexture==NULL || SourceTexture==NULL )
		return;
	MoveIcePosition( DeltaTime );
	if( appRound(UPosition)==OldUDisplace && appRound(VPosition)==OldVDisplace && !ForceRefresh )
		return;
	OldUDisplace = appRound( UPosition );
	OldVDisplace = appRound( VPosition );
	if( !MoveIce )
		BlitIceTex();
	else
		BlitTexIce();
	ForceRefresh = 0;
	unguard;
}

// Dragging with the left button pans the ice by hand.
void UIceTexture::MousePosition( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UIceTexture::MousePosition);
	static FLOAT LastU = 0.0f;
	static FLOAT LastV = 0.0f;
	if( Buttons & MOUSE_Left )
	{
		UDisplace += LastU - X;
		VDisplace += LastV - Y;
		UPosition  = UDisplace;
		VPosition  = VDisplace;
	}
	LastU = X;
	LastV = Y;
	unguard;
}

void UIceTexture::Click( DWORD Buttons, FLOAT X, FLOAT Y )
{
	guard(UIceTexture::Click);
	unguard;
}

void UIceTexture::Destroy()
{
	// The original names the wet texture's Destroy here.
	guard(UWetTexture::Destroy);
	Super::Destroy();
	unguard;
}

IMPLEMENT_CLASS(UIceTexture);
IMPLEMENT_SCRIPT_SLOT(IceTexture,LocalSource,sizeof(BYTE*),alignof(BYTE*))
