/*=============================================================================
	UnTex.cpp: Textures, palettes, mipmaps and FLIC textures.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

#include "Palette.h"
#include "UnDXT.h"


/*-----------------------------------------------------------------------------
	UBitmap.
-----------------------------------------------------------------------------*/

UBitmap::UBitmap()
{
	guard(UBitmap::UBitmap);

	Format			= TEXF_P8;
	Palette			= NULL;
	UBits			= 0;
	VBits			= 0;
	USize			= 0;
	VSize			= 0;
	MipZero			= FColor(64,128,64,0);
	MaxColor		= FColor(255,255,255,255);
	LastUpdateTime	= appSeconds();

	unguard;
}
UClient* UBitmap::__Client=NULL;
IMPLEMENT_CLASS(UBitmap);
// InternalTime, two ints to script, is UBitmap's LastUpdateTime, a double.
IMPLEMENT_SCRIPT_SLOT(Bitmap,InternalTime,sizeof(FTime),alignof(FTime))

/*-----------------------------------------------------------------------------
	FColor.
-----------------------------------------------------------------------------*/

//
// Red, green and blue from a hue, saturation and value in bytes.
//
FPlane ENGINE_API FGetHSV( BYTE H, BYTE S, BYTE V )
{
	FLOAT Brightness = V * 1.4 / 255.0;
	Brightness *= 0.7/(0.01 + appSqrt(Brightness));
	Brightness  = Clamp(Brightness,0.f,1.f);
	FVector Hue = (H<86) ? FVector((85-H)/85.f,(H-0)/85.f,0) : (H<171) ? FVector(0,(170-H)/85.f,(H-85)/85.f) : FVector((H-170)/85.f,0,(255-H)/84.f);
	return FPlane( (Hue + S/255.0 * (FVector(1,1,1) - Hue)) * Brightness, 0 );
}

/*-----------------------------------------------------------------------------
	Updating and locking textures.
-----------------------------------------------------------------------------*/

//
// Called at the start of each tick of the engine.
//
void UnCacheTextures()
{
	guard(UnCacheTextures);
	unguard;
}

DWORD UTexture::GetExtraTexturesPtr( UTexture** ExtraTextures )
{
	return 0;
}

//
// Bring the texture up to a time.
//
void UTexture::Update( FTime CurrentTime )
{
	guard(UTexture::Update);
	if( CurrentTime!=LastUpdateTime )
	{
		bRealtimeChanged = bRealtime;
		Tick( CurrentTime - LastUpdateTime );
		LastUpdateTime = CurrentTime;
	}
	unguard;
}

//
// Get the texture ready for rendering, and describe it.
//
void UTexture::Lock( FTextureInfo& TextureInfo, FTime CurrentTime, INT LOD, URenderDevice* RenDev )
{
	guard(UTexture::Lock);

	// Use the compressed mipmaps if the device can.
	UBOOL UseComp = bHasComp && RenDev && RenDev->SupportsTC && CompFormat==TEXF_DXT1;
	TArray<FMipmap>& WhichMips = UseComp ? CompMips : Mips;

	// Find the level of detail.
	if( LOD==-1 )
	{
		LOD = 0;
		if( __Client )
			LOD = __Client->TextureLODSet[LODSet];
		if( RenDev )
			LOD = Max(LOD,RenDev->RecommendedLOD);
		if( __Client && __Client->ForceTextureReduce )
			LOD++;
	}
	LOD = TextureInfo.LOD = Min(LOD,Min(WhichMips.Num()-1,MAX_TEXTURE_LOD-1));

	// Describe the texture.
	TextureInfo.Texture         = this;
	TextureInfo.Pan				= FVector( 0, 0, 0 );
	TextureInfo.MaxColor		= &MaxColor;
	FLOAT ScaleFactor           = Mips(0).USize / (FLOAT)WhichMips(LOD).USize * (bWasRunTimeReduced ? 2 : 1);
	TextureInfo.UScale          = DrawScale * ScaleFactor;
	TextureInfo.VScale          = DrawScale * ScaleFactor;
	TextureInfo.PaletteCacheID	= MakeCacheID( CID_RenderPalette, Palette );
	TextureInfo.Palette			= GetColors();
	TextureInfo.CacheID			= MakeCacheID( (ECacheIDBase)(CID_RenderTexture+LOD), this );
	TextureInfo.USize			= TextureInfo.UClamp			= WhichMips(LOD).USize;
	TextureInfo.VSize			= TextureInfo.VClamp			= WhichMips(LOD).VSize;
	TextureInfo.NumMips			= WhichMips.Num() - LOD;
	TextureInfo.Format          = (ETextureFormat)(UseComp ? CompFormat : Format);
	if( !bParametric && (!RenDev || !RenDev->PrefersDeferredLoad) )
		for( INT i=LOD; i<WhichMips.Num(); i++ )
			WhichMips(i).DataArray.Load();
	for( INT i=LOD; i<WhichMips.Num(); i++ )
	{
		WhichMips(i).DataPtr    = &WhichMips(i).DataArray(0);
		TextureInfo.Mips[i-LOD] = &WhichMips(i);
	}

	// Update the texture.
	if( CurrentTime != 0.0 )
		Update( CurrentTime );

	// Copy the flags.
	TextureInfo.bHighColorQuality   = bHighColorQuality;
	TextureInfo.bHighTextureQuality = bHighTextureQuality;
	TextureInfo.bRealtime           = bRealtime;
	TextureInfo.bParametric         = bParametric;
	TextureInfo.bRealtimeChanged    = bRealtimeChanged;
	bIsLoaded = 1;

	unguardobj;
}
void UTexture::Unlock( FTextureInfo& TextureInfo )
{}
INT UTexture::DefaultLOD()
{
	return __Client ? Min(__Client->TextureLODSet[LODSet],Mips.Num()-1) : 0;
}

/*---------------------------------------------------------------------------------------
	Texture animation.
---------------------------------------------------------------------------------------*/

//
// Advance the animation at the texture's frame rate.
//
void UTexture::Tick( FLOAT DeltaSeconds )
{
	guard(UTexture::Tick);

	// Prime it first.
	while( PrimeCurrent < PrimeCount )
	{
		PrimeCurrent++;
		ConstantTimeTick();
	}

	if( MaxFrameRate == 0.0 )
	{
		// No limit on the rate.
		ConstantTimeTick();
	}
	else
	{
		FLOAT MinTime  = 1.f/Clamp(MaxFrameRate,0.01f,100.f);
		FLOAT MaxTime  = 1.f/Clamp(MinFrameRate,0.01f,100.f);
		Accumulator   += DeltaSeconds;
		if( Accumulator < MinTime )
		{
			// Too early.
		}
		else if( Accumulator < MaxTime )
		{
			// On time.
			ConstantTimeTick();
			Accumulator = 0;
		}
		else
		{
			// Late.
			ConstantTimeTick();
			Accumulator -= MaxTime;
			if( Accumulator > MaxTime )
				Accumulator = MaxTime;
		}
	}
	unguardobj;
}

//
// Show the next frame.
//
void UTexture::ConstantTimeTick()
{
	guard(UTexture::ConstantTimeTick);

	if( !AnimCur ) AnimCur = this;
	AnimCur = AnimCur->AnimNext;
	if( !AnimCur ) AnimCur = this;

	unguardobj;
}

/*---------------------------------------------------------------------------------------
	UTexture object implementation.
---------------------------------------------------------------------------------------*/

UTexture::UTexture()
{
	guard(UTexture::UTexture);

	Diffuse				= 1.f;
	Specular			= 1.f;
	Alpha				= 0.f;
	DrawScale			= 1.f;
	Friction			= 1.f;
	MipMult				= 1.f;
	bWasRunTimeReduced	= 0;
	bIsLoaded			= 0;

	unguardobj;
}
static void SerializeMips( UTexture* Texture, FArchive& Ar, TArray<FMipmap>& Mips )
{
	guard(SerializeMips);
	Mips.CountBytes( Ar );
	if( Ar.IsLoading() )
	{
		// Load them, the ones not in use lazily.
		INT NewNum;
		Ar << AR_INDEX(NewNum);
		Mips.Empty( NewNum );
		INT LOD = Min<INT>( UTexture::__Client ? UTexture::__Client->TextureLODSet[Texture->LODSet] + (Texture->LODSet>0 && UTexture::__Client->ForceTextureReduce ? 1 : 0) : 0, NewNum-1 );
		for( INT i=0; i<NewNum; i++ )
		{
			UBOOL SavedLazyLoad = GLazyLoad;
			if( i<LOD )
				GLazyLoad = 1;
			Ar << *new(Mips)FMipmap;
			GLazyLoad = SavedLazyLoad;
		}
	}
	else
	{
		// Save them.
		INT Num = Mips.Num();
		Ar << AR_INDEX(Num);
		for( INT i=0; i<Mips.Num(); i++ )
			Ar << Mips( i );
	}
	unguard;
}
void UTexture::Serialize( FArchive& Ar )
{
	guard(UTexture::Serialize);
	Super::Serialize( Ar );

	// The data of an algorithmic texture isn't stored.
	if( (Ar.IsSaving() || Ar.IsLoading()) && bParametric )
		for( INT i=0; i<Mips.Num(); i++ )
			Mips(i).DataArray.Empty();

	SerializeMips( this, Ar, Mips );
	if( bHasComp )
		SerializeMips( this, Ar, CompMips );

	// Make room for it again.
	if( (Ar.IsSaving() || Ar.IsLoading()) && bParametric )
	{
		for( INT i=0; i<Mips.Num(); i++ )
		{
			INT Size = Mips(i).USize * Mips(i).VSize;
			Mips(i).DataArray.Empty    ( Size );
			Mips(i).DataArray.AddZeroed( Size );
		}
	}

	unguard;
}
void UTexture::PostLoad()
{
	guard(UTexture::PostLoad);
	Super::PostLoad();

	// Make a palette if there is none.
	if( !Palette )
	{
		Palette = new(GetOuter())UPalette;
		for( INT i=0; i<256; i++ )
			new(Palette->Colors)FColor(i,i,i,0);
	}
	UClamp = Clamp(UClamp,0,USize);
	VClamp = Clamp(VClamp,0,VSize);

	// Start the animation.
	Accumulator = 0;
	LastUpdateTime = appSeconds();

	unguardobj;
}
void UTexture::Destroy()
{
	guard(UTexture::Destroy);
	for( INT i=0; i<Mips.Num(); i++ )
		GTextureMem -= Mips(i).DataArray.Num();
	GTextureMips -= Mips.Num()-1;
	Super::Destroy();
	unguard;
}
IMPLEMENT_CLASS(UTexture);

/*---------------------------------------------------------------------------------------
	Mipmaps.
---------------------------------------------------------------------------------------*/

//
// Set the texture's size and give it one mipmap.
//
void UTexture::Init( INT InUSize, INT InVSize )
{
	guard(UTexture::Init);
	check(!(USize & (USize-1)));
	check(!(VSize & (VSize-1)));

	USize = UClamp = InUSize;
	VSize = VClamp = InVSize;
	UBits = appCeilLogTwo(USize);
	VBits = appCeilLogTwo(VSize);

	Mips.Empty();
	if( Format==TEXF_RGBA8 )
		new(Mips)FMipmap(UBits,VBits, USize * VSize * 4);
	else
		new(Mips)FMipmap(UBits,VBits);
	Mips(0).Clear();

	unguardobj;
}

//
// Make the texture's mipmaps, each one from the one above with a 2x2 box filter.
//
void UTexture::CreateMips( UBOOL FullMips, UBOOL Downsample )
{
	guard(UTexture::CreateMips);

	check(Palette!=NULL);
	FColor* Colors = GetColors();

	// Average color.
	FPlane C(0,0,0,0);
	if( Format == TEXF_P8 )
	{
		for( INT i=0; i<Mips(0).DataArray.Num(); i++ )
			C += Colors[Mips(0).DataArray(i)].Plane();
	}
	MipZero = FColor(C/Mips(0).DataArray.Num());

	// Throw away the old mipmaps.
	if( Mips.Num() > 1 )
		Mips.Remove( 1, Mips.Num()-1 );

	if( Format == TEXF_RGBA8 )
	{
		// Compress it, and decompress that into mipmaps.
		Compress( TEXF_DXT1, FullMips );
		Decompress( TEXF_P8 );
	}
	else if( FullMips )
	{
		// Allocate the mipmaps.
		while( UBits-Mips.Num()>=0 || VBits-Mips.Num()>=0 )
		{
			INT Num = Mips.Num();
			new(Mips)FMipmap( Max(UBits-Num,0), Max(VBits-Num,0) );
		}
		if( Downsample )
		{
			// Keep each level in true color for the next one.
			FColor* TrueSource = NULL;
			FColor* TrueDest   = NULL;
			for( INT MipLevel=1; MipLevel<Mips.Num(); MipLevel++ )
			{
				FMipmap&  Src        = Mips(MipLevel-1);
				FMipmap&  Dest       = Mips(MipLevel  );
				INT       ThisUTile  = Src.USize;
				INT       ThisVTile  = Src.VSize;

				TrueSource = TrueDest;
				TrueDest = new(TEXT("FColor"))FColor[Src.USize * Src.VSize];
				if( !(PolyFlags & PF_Masked) )
				{
					// A level may be one texel wide or high.
					DWORD MaskU = (ThisUTile-1);
					DWORD MaskV = (ThisVTile-1);
					INT   UD    = (1 & MaskU);
					INT   VD    = (1 & MaskV)*ThisUTile;

					for( INT V=0; V<Dest.VSize; V++ )
					{
						for( INT U=0; U<Dest.USize; U++)
						{
							INT TexCoord = U*2 + V*2*ThisUTile;
							FVector C(0,0,0);
							if( TrueSource )
							{
								C += TrueSource[ TexCoord +  0 +  0 ].Plane();
								C += TrueSource[ TexCoord + UD +  0 ].Plane();
								C += TrueSource[ TexCoord +  0 + VD ].Plane();
								C += TrueSource[ TexCoord + UD + VD ].Plane();
							}
							else
							{
								C += Colors[ Src.DataArray( TexCoord +  0 +  0 ) ].Plane();
								C += Colors[ Src.DataArray( TexCoord + UD +  0 ) ].Plane();
								C += Colors[ Src.DataArray( TexCoord +  0 + VD ) ].Plane();
								C += Colors[ Src.DataArray( TexCoord + UD + VD ) ].Plane();
							}
							FColor MipTexel;
							TrueDest[V*Dest.USize+U] = MipTexel = FColor( C/4.0 );
							Dest.DataArray(V*Dest.USize+U) = Palette->BestMatch( MipTexel, 0 );
						}
					}
				}
				else
				{
					// Leave the masked texels out.
					DWORD MaskU = (ThisUTile-1);
					DWORD MaskV = (ThisVTile-1);
					for( INT V=0; V<Dest.VSize; V++ )
					{
						for( INT U=0; U<Dest.USize; U++)
						{
							INT F = 0;
							BYTE B;
							FPlane C(0,0,0,0);
							INT TexCoord = V*2*ThisUTile + U*2;
							for( INT I=0; I<2; I++ )
							{
								for( INT J=0; J<2; J++ )
								{
									B = Src.DataArray(TexCoord + (I&MaskU) + (J&MaskV)*ThisUTile);
									if( B )
									{
										F++;
										if( TrueSource )
											C += TrueSource[TexCoord + (I&MaskU) + (J&MaskV)*ThisUTile].Plane();
										else
											C += Colors[B].Plane();
									}
								}
							}

							// Two texels make a visible one.
							if( F >= 2 )
							{
								FColor MipTexel = TrueDest[V*Dest.USize+U] = FColor( C / F );
								Dest.DataArray(V*Dest.USize+U) = Palette->BestMatch( MipTexel, 1 );
							}
							else
							{
								TrueDest[V*Dest.USize+U] = FColor(0,0,0);
								Dest.DataArray(V*Dest.USize+U) = 0;
							}
						}
					}
				}
				if( TrueSource )
					delete TrueSource;
			}
			if( TrueDest )
				delete TrueDest;
		}
	}

	// Count the memory used.
	for( INT i=0; i<Mips.Num(); i++ )
		GTextureMem += Mips(i).DataArray.Num();
	GTextureMips += Mips.Num()-1;

	unguardobj;
}

//
// Find the brightest of each component, for scaling to fewer bits.
//
void UTexture::CreateColorRange()
{
	guard(UTexture::CreateColorRange);
	if( Palette )
	{
		MaxColor = FColor(0,0,0,0);
		FColor* Colors = GetColors();
		for( INT i=0; i<Mips.Num(); i++ )
		{
			for( INT j=0; j<Mips(i).DataArray.Num(); j++ )
			{
				FColor& Color = Colors[Mips(i).DataArray(j)];
				MaxColor.R    = ::Max(MaxColor.R, Color.R);
				MaxColor.G    = ::Max(MaxColor.G, Color.G);
				MaxColor.B    = ::Max(MaxColor.B, Color.B);
				MaxColor.A    = ::Max(MaxColor.A, Color.A);
			}
		}
	}
	else MaxColor = FColor(255,255,255,255);
	unguardobj;
}

/*---------------------------------------------------------------------------------------
	UTexture functions.
---------------------------------------------------------------------------------------*/

void UTexture::Clear( DWORD ClearFlags )
{
	guard(UTexture::Clear);
	if( ClearFlags & TCLEAR_Bitmap )
		for( INT i=0; i<Mips.Num(); i++ )
			Mips(i).Clear();
	unguardobj;
}

/*---------------------------------------------------------------------------------------
	UPalette.
---------------------------------------------------------------------------------------*/

UPalette::UPalette()
{
	guard(UPalette::UPalette);
	unguard;
}
void UPalette::Serialize( FArchive& Ar )
{
	guard(UPalette::Serialize);
	Super::Serialize( Ar );

	Ar << Colors;
	if( Ar.Ver()<66 )
		for( INT i=0; i<Colors.Num(); i++ )
			Colors(i).A = 255;

	unguard;
}
IMPLEMENT_CLASS(UPalette);

//
// Arrange an imported palette in ramps, and number its colors.
//
void UPalette::FixPalette()
{
	guard(UPalette::FixPalette);

	FColor TempColors[256];
	int i;
	for( i=0; i<256; i++ )
		TempColors[i] = Colors(0);

	for( int iColor=0; iColor<8; iColor++ )
	{
		int iStart = (iColor==0) ? 1 : 32*iColor;
		for( int iShade=0; iShade<28; iShade++ )
			TempColors[16 + iColor + (iShade<<3)] = Colors(iStart + iShade);

	}
	for( i=0; i<256; i++ )
	{
		Colors(i) = TempColors[i];
		Colors(i).A = i+0x10;
	}
	Colors(0).A=0;

	unguardobj;
}

//
// Find the palette's nearest color, green counting most and blue least.
//
BYTE UPalette::BestMatch( FColor Color, INT First )
{
	guard(UPalette::BestMatch);
	INT BestDelta         = MAXINT;
	INT BestUnscaledDelta = MAXINT;
	INT BestColor         = First;
	INT TexRed            = Color.R;
	INT TexBlue           = Color.B;
	INT TexGreen          = Color.G;
	for( INT TestColor=First; TestColor<NUM_PAL_COLORS; TestColor++ )
	{
		// Green alone rules most colors out.
		FColor* ColorPtr   = &Colors(TestColor);
		INT     GreenDelta = Square(ColorPtr->G - TexGreen);
		if( GreenDelta < BestUnscaledDelta )
		{
			INT Delta =
			(
				8 * GreenDelta                     +
				4 * Square(ColorPtr->R - TexRed  ) +
				1 * Square(ColorPtr->B - TexBlue )
			);
			if( Delta < BestDelta )
			{
				BestColor         = TestColor;
				BestDelta         = Delta;
				BestUnscaledDelta = (Delta + 7) >> 3;
			}
		}
	}
	return BestColor;
	unguardobj;
}

//
// If the package has the same palette already, delete this one and return
// that one.
//
UPalette* UPalette::ReplaceWithExisting()
{
	guard(UPalette::ReplaceWithExisting);
	for( TObjectIterator<UPalette>It; It; ++It )
	{
		if( *It!=this && It->GetOuter()==GetOuter() )
		{
			FColor* C1 = &Colors(0);
			FColor* C2 = &It->Colors(0);
			int i;
			for( i=0; i<NUM_PAL_COLORS; i++ )
				if( *C1++ != *C2++ ) break;
			if( i == NUM_PAL_COLORS )
			{
				debugf( NAME_Log, TEXT("Replaced palette %s with %s"), GetName(), It->GetName() );
				delete this;
				return *It;
			}
		}
	}
	return this;
	unguardobj;
}

/*-----------------------------------------------------------------------------
	Texture compression.
-----------------------------------------------------------------------------*/

typedef struct {BYTE rgba[4];} COLOR;

//
// Make the compressed mipmaps.
//
UBOOL UTexture::Compress( ETextureFormat InFormat, UBOOL Mipmap )
{
	guard(UTexture::Compress);

	// Make it true color.
	TArray<COLOR> Buffer(USize*VSize);
	guard(CopyData);
	if( Format==TEXF_RGBA8 )
		appMemcpy( &Buffer(0), &Mips(0).DataArray(0), USize*VSize*4 );
	else
		for( INT i=0; i<USize*VSize; i++ )
			*(DWORD*)&Buffer(i) = Palette->Colors(Mips(0).DataArray(i)).TrueColor();
	unguard;

	// Compress the first level.
	CompMips.Empty();
	new(CompMips)FMipmap( UBits, VBits, appDXT1Size(USize,VSize) );
	appEncodeDXT1( (DWORD*)&Buffer(0), USize, VSize, &CompMips(0).DataArray(0) );

	// Filter it down in place and compress the other levels.
	guard(DoMips);
	INT Width = USize;
	INT Height = VSize;
	if( Mipmap )
	{
		while( Width>1 || Height>1 )
		{
			COLOR* pDst = &Buffer(0);
			for( INT y=0; y<Height; y+=2 )
			{
				COLOR* pSrc = &Buffer(y*Width),
				*pSrc2 = (y+1==Height)?pSrc:pSrc+Width;
				for( INT x=0; x<Width; x+=2,pSrc+=2,pSrc2+=2 )
				{
					COLOR c1, c2, c3, c4;
					c1 = *pSrc;
					c2 = (x+1==Width)?*pSrc:pSrc[1];
					c3 = *pSrc2;
					c4 = (x+1==Width)?*pSrc2:pSrc2[1];
					for( INT i=0;i<4;i++ )
						c1.rgba[i]=(c1.rgba[i]+c2.rgba[i]+c3.rgba[i]+c4.rgba[i]+2)/4;
					*pDst++= c1;
				}
			}

			Width  = (Width+1)/2;
			Height = (Height+1)/2;

			INT Num = CompMips.Num();
			new(CompMips)FMipmap( Max(UBits-Num,0), Max(VBits-Num,0), appDXT1Size(Width,Height) );
			appEncodeDXT1( (DWORD*)&Buffer(0), Width, Height, &CompMips(Num).DataArray(0) );
		}
	}
	unguard;
	CompFormat = TEXF_DXT1;
	return 1;
	unguardobj;
}

//
// Make the mipmaps from the compressed ones.
//
UBOOL UTexture::Decompress( ETextureFormat InFormat )
{
	guard(UTexture::Decompress);
	if( CompFormat==TEXF_DXT1 )
	{
		if( InFormat!=TEXF_P8 && InFormat!=TEXF_RGBA8 )
			return 0;

		FMemMark Mark(GMem);
		CompMips(0).DataArray.Load();

		// Allocate the mipmaps.
		INT DecompColorBytes = InFormat==TEXF_P8 ? 1 : 4;
		Mips.Empty();
		for( INT i=0; i<CompMips.Num(); i++ )
			new(Mips)FMipmap( CompMips(i).UBits, CompMips(i).VBits, CompMips(i).USize*CompMips(i).VSize*DecompColorBytes );

		// Decompress the first level, to 32-bit color.
		BYTE* Decoded32 = InFormat==TEXF_P8 ? NewZeroed<BYTE>(GMem,USize*VSize*4) : &Mips(0).DataArray(0);
		appDecodeDXT1( &CompMips(0).DataArray(0), USize, VSize, (DWORD*)Decoded32 );

		if( InFormat==TEXF_P8 )
		{
			_WORD* PaletteData = New<_WORD>(GMem,256);
			INT PalCount = 0;
			if( CompMips.Num() != 1 )
			{
				// All the levels share the palette, so the quantizer makes them from the first.
				BYTE* pMipmaps = New<BYTE>(GMem,(USize*VSize * 22)/16);
				PalCount       = HeckbertQuantize( Decoded32, pMipmaps, PaletteData, XRGB_8888, 256, USize, VSize, 0, 0, 1 );
				INT   XSize    = USize;
				INT   YSize    = VSize;
				BYTE* pCurrMip = pMipmaps;
				for( INT i=0; i<CompMips.Num(); i++ )
				{
					appMemcpy( &Mips(i).DataArray(0), pCurrMip, XSize*YSize );
					pCurrMip += XSize * YSize;
					XSize /= 2;
					YSize /= 2;
				}
			}
			else
			{
				// Just the one level.
				PalCount = HeckbertQuantize( Decoded32, &Mips(0).DataArray(0), PaletteData, XRGB_8888, 256, USize, VSize, 0, 0xff0000, 0 );
			}

			// Set the palette.
			if( !Palette )
				Palette = new(GetOuter())UPalette;
			Palette->Colors.Empty( NUM_PAL_COLORS );
			Palette->Colors.Add  ( NUM_PAL_COLORS );
			INT i;
			for( i=0; i<PalCount; i++ )
				Palette->Colors(i) = FColor
				(
					(PaletteData[i] & 0xf800) >> 8,
					(PaletteData[i] & 0x07e0) >> 3,
					(PaletteData[i] & 0x001f) << 3,
					255
				);
			for( ; i<256; i++ )
				Palette->Colors(i) = FColor(0,0,0,255);
		}
		else
		{
			// Make the other levels.
			for( INT i=1; i<Mips.Num(); i++ )
			{
				FMipmap& This = Mips(i);
				FMipmap& Prev = Mips(i-1);
				for( INT j=0; j<This.VSize; j++ )
					for( INT k=0; k<This.USize; k++ )
						This.DataArray(k + j*This.USize) = Prev.DataArray(k*2 + j*2*Prev.USize);
			}
		}
		Mark.Pop();
		Format = InFormat;
		return 1;
	}
	else return 0;
	unguardobj;
}

/*-----------------------------------------------------------------------------
	FTextureInfo.
-----------------------------------------------------------------------------*/

void FTextureInfo::Load()
{
	if( Texture && !bParametric )
	{
		guard(FTextureInfo::Load);
		for( INT i=0; i<NumMips; i++ )
		{
			FMipmap* Mip = (FMipmap*)Mips[i];
			check(Mip);
			Mip->DataArray.Load();
			Mip->DataPtr = &Mip->DataArray(0);
		}
		unguard;
	}
}
void FTextureInfo::Unload()
{
	if( Texture && !bParametric )
	{
		guard(FTextureInfo::Unload);
		for( INT i=0; i<NumMips; i++ )
		{
			FMipmap* Mip = (FMipmap*)Mips[i];
			Mip->DataArray.Unload();
		}
		unguard;
	}
}

//
// Find the brightest of each component, unless it's known.
//
void FTextureInfo::CacheMaxColor()
{
	if( Format==TEXF_RGBA7 && GET_COLOR_DWORD(*MaxColor)==0xffffffff )
	{
		DWORD* Tmp = (DWORD*)Mips[0]->DataPtr;
		DWORD  Max = 0x01010101;
		for( INT i=0; i<VClamp; i++ )
		{
			for( INT j=0; j<UClamp; j++ )
			{
				DWORD Flow = (Max - *Tmp) & 0x80808080;
				if( Flow )
				{
					DWORD MaxMask = Flow - (Flow >> 7);
					Max = (*Tmp & MaxMask) | (Max & (0x7f7f7f7f - MaxMask)) ;
				}
				Tmp++;
			}
			Tmp += USize - UClamp;
		}
		check(!(Max&0x80808080));
		GET_COLOR_DWORD(*MaxColor) = Max;
		*MaxColor = FColor(MaxColor->B*2,MaxColor->G*2,MaxColor->R*2,255);
	}
}

/*-----------------------------------------------------------------------------
	UFliTexture.
-----------------------------------------------------------------------------*/

// The rate of all the animations.
#define FLIC_FRAME_RATE 30.0

UFliTexture::UFliTexture()
{
	Length			= 0;
	Rate			= 1.f;
	Mode			= 2;
	bRealtime		= 1;
	bParametric		= 1;
	FrameTime		= 0;
	FrameNum		= 1;
	bFinishAtEnd	= 1;
	bDoInitialise	= 1;
}
void UFliTexture::Init( INT InUSize, INT InVSize )
{
	guard(UFliTexture::Init);
	UTexture::Init( InUSize, InVSize );
	Length = Flic->Frames * (1.0/FLIC_FRAME_RATE);
	GFlicTextureMem += Flic->Width * Flic->Height + Flic->DataSize;
	unguard;
}
void UFliTexture::PostLoad()
{
	guard(UFliTexture::PostLoad);
	check(sizeof(UFliTexture)==UFliTexture::StaticClass()->GetPropertiesSize());
	UTexture::PostLoad();
	PolyFlags &= ~PF_Masked;
	Flic->SetOutput( C3DFLIC_Caller, (char*)&Mips(0).DataArray(0), USize, C3DFLIC_Caller, (char*)&Palette->Colors(0) );
	unguard;
}

//
// Play the animation.
//
void UFliTexture::Tick( FLOAT DeltaSeconds )
{
	guard(UFliTexture::Tick);

	bRealtimeChanged = 0;
	if( DeltaSeconds >= Length )
		DeltaSeconds = 0;

	// Start over if another texture has taken the animation.
	if( Flic->Pixels!=(char*)&Mips(0).DataArray(0) || Flic->Palette!=(char*)&Palette->Colors(0) )
	{
		FrameTime = 0;
		FrameNum  = 1;
		Flic->SetOutput( C3DFLIC_Caller, (char*)&Mips(0).DataArray(0), USize, C3DFLIC_Caller, (char*)&Palette->Colors(0) );
		bDoInitialise = 1;
	}
	if( bDoInitialise )
	{
		Flic->NextFrame();
		bDoInitialise    = 0;
		bRealtimeChanged = 1;
	}

	if( Mode==1 || Mode==2 )
	{
		bool bStop = false;
		FrameTime += DeltaSeconds * Rate;
		if( FrameTime >= Length )
		{
			if( Mode==1 )
			{
				// Played once.
				FrameTime = 0;
				Mode      = 0;
				if( bFinishAtEnd )
					bStop = true;
			}
			else FrameTime = appFmod( FrameTime, Length );
		}

		// Decode up to the new frame.
		INT NewFrame = 1 - (INT)(-FrameTime * FLIC_FRAME_RATE);
		INT Count;
		if( NewFrame >= FrameNum )
			Count = NewFrame - FrameNum;
		else
			Count = Flic->Frames - FrameNum + NewFrame;
		FrameNum = NewFrame;
		if( bStop && Count>0 )
		{
			Count--;
			FrameNum--;
		}
		for( INT i=0; i<Count; i++ )
			Flic->NextFrame();
		if( Count>0 )
			bRealtimeChanged = 1;
	}

	unguard;
}
void UFliTexture::Serialize( FArchive& Ar )
{
	guard(UFliTexture::Serialize);
	UTexture::Serialize( Ar );
	Ar << Length;
	Ar << Rate;
	Ar << (C3DFLIC*)Flic;

	// Find the size that holds a frame.
	if( Ar.IsLoading() )
	{
		INT U=1;
		INT i;
		for( i=0; i<8 && U<Flic->Width; i++ )
			U *= 2;
		INT V=1;
		for( i=0; i<8 && V<Flic->Height; i++ )
			V *= 2;
		Init( U, V );
	}
	unguard;
}
void UFliTexture::Destroy()
{
	guard(UFliTexture::Destroy);
	GFlicTextureMem -= Flic->Width * Flic->Height + Flic->DataSize;
	UTexture::Destroy();
	unguard;
}
DWORD UFliTexture::GetExtraTexturesPtr( UTexture** ExtraTextures )
{
	*ExtraTextures = NULL;
	return 1;
}
IMPLEMENT_CLASS(UFliTexture);

/*-----------------------------------------------------------------------------
	UC3DFLIC.
-----------------------------------------------------------------------------*/

void UC3DFLIC::Destroy()
{
	guard(UC3DFLIC::Destroy);
	UObject::Destroy();
	unguard;
}
UC3DFLIC::UC3DFLIC()
{
}
void UC3DFLIC::Serialize( FArchive& Ar )
{
	UObject::Serialize( Ar );
}
IMPLEMENT_CLASS(UC3DFLIC);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
