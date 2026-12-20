/*=============================================================================
	UnCanvas.cpp: Drawing on the screen.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

/*-----------------------------------------------------------------------------
	The menus' part of a wide frame.
-----------------------------------------------------------------------------*/

//
// The game's menus are laid out by the canvas's width, in the proportions
// of a 4:3 frame: on a wider one they would run off the top and the bottom.
// The HUD draws them, while it shows the menus (bShowMenu). With
// MenusAt4By3 it then has a canvas of the 4:3 part in the middle of the
// frame (CanvasMenuArea); otherwise it keeps the whole frame, for what
// spans it (the letterbox of cinematics, the communications panel). Script's
// drawing natives move what they draw over to that part (FScriptDraw); the
// renderer, which draws on the canvas too (coronas, sprites, its stats),
// draws where it would anyway. The console draws on the whole frame again;
// UWindow's dialogs, the only readers of the mouse's position, among them.
//
static INT MenuX = 0;		// The menus' part starts here, while the HUD draws them.
static INT FrameX = 0;		// The whole frame's width, to give back.
static INT ScriptDrawX = 0;		// What script's natives draw moves over by this.
struct FScriptDraw
{
	INT Saved;
	FScriptDraw() : Saved(ScriptDrawX) { ScriptDrawX = MenuX; }
	~FScriptDraw() { ScriptDrawX = Saved; }
};

//
// Gives the canvas the menus' part of the frame, or the whole frame back.
// The whole frame's width is the one it had before: by the time it is given
// back, the HUD may have narrowed the frame itself (SetRenderFrame), which
// only the console's PostRender restores.
//
ENGINE_API void CanvasMenuArea( UCanvas* Canvas, UBOOL Menus )
{
	guard(CanvasMenuArea);
	FSceneNode* Frame = Canvas->Frame;
	UClient* Client = Canvas->Viewport->GetOuterUClient();
	if( Menus && Client && Client->MenusAt4By3 && Frame->X*3 > Frame->Y*4 )
	{
		INT Width		= Frame->Y * 4 / 3;
		MenuX			= (Frame->X - Width) / 2;
		FrameX			= Frame->X;
		Canvas->ClipX	= Width;
		Canvas->X		= Width;
	}
	else if( MenuX )
	{
		MenuX			= 0;
		Canvas->ClipX	= FrameX;
		Canvas->X		= FrameX;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	UWindow's dialogs.
-----------------------------------------------------------------------------*/

//
// The options dialog is a UWindow window, laid out in pixels for 640x480:
// unlike the HUD and the LCARS menus, it doesn't grow with the frame.
// UWindow has a scale of its own, its root window's GUIScale, by which it
// places and sizes everything it draws, except text, for which it meant
// to load larger fonts. The game has no larger fonts, and never sets the
// scale. With OptionsScale, the console's root window gets a scale before
// the console draws (CanvasWindowScale), and while it draws, the text that
// UWindow's windows draw and measure is scaled by their root's GUIScale
// (WindowTextScale), as larger fonts would have been.
//
static UClass*	WindowClass		= NULL;	// UWindowWindow, while the console draws.
static UClass*	RootClass		= NULL;	// UWindowRootWindow, likewise.
static INT		WindowRootOfs	= 0;	// Where a window keeps its root window.
static INT		RootScaleOfs	= 0;	// Where the root keeps its GUIScale.

//
// The scale: the largest whole one at which a 640x480 layout fits the
// canvas, or the configured one.
//
static INT WindowScale( UCanvas* Canvas )
{
	UClient* Client = Canvas->Viewport->GetOuterUClient();
	if( Client && Client->OptionsScale>0 )
		return Client->OptionsScale;
	return Max( 1, Min( appFloor(Canvas->ClipX/640.f), appFloor(Canvas->ClipY/480.f) ) );
}

//
// Before the console draws, gives its root window the scale, and asks for a
// new layout when that changes it, as a change of resolution would. After
// it draws, with Console NULL, forgets UWindow's classes, which may go away.
//
ENGINE_API void CanvasWindowScale( UCanvas* Canvas, UConsole* Console )
{
	guard(CanvasWindowScale);
	WindowClass = RootClass = NULL;
	if( !Console )
		return;
	UObjectProperty* ConsoleRoot = FindField<UObjectProperty>( Console->GetClass(), TEXT("Root") );
	UFloatProperty*  OldClipX    = FindField<UFloatProperty>( Console->GetClass(), TEXT("OldClipX") );
	UClass*          Window      = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowWindow") );
	UClass*          Root        = FindObject<UClass>( ANY_PACKAGE, TEXT("UWindowRootWindow") );
	if( !ConsoleRoot || !OldClipX || !Window || !Root )
		return;
	UObjectProperty* WindowRoot = FindField<UObjectProperty>( Window, TEXT("Root") );
	UFloatProperty*  GUIScale   = FindField<UFloatProperty>( Root, TEXT("GUIScale") );
	if( !WindowRoot || !GUIScale )
		return;
	WindowClass   = Window;
	RootClass     = Root;
	WindowRootOfs = WindowRoot->Offset;
	RootScaleOfs  = GUIScale->Offset;

	// A root window made while the console draws gets its scale next frame.
	UObject* RootWindow = *(UObject**)((BYTE*)Console + ConsoleRoot->Offset);
	if( RootWindow && RootWindow->IsA(RootClass) )
	{
		FLOAT& Scale = *(FLOAT*)((BYTE*)RootWindow + RootScaleOfs);
		FLOAT  New   = WindowScale( Canvas );
		if( Scale!=New )
		{
			Scale = New;
			*(FLOAT*)((BYTE*)Console + OldClipX->Offset) = -1.f;
		}
	}
	unguard;
}

//
// The scale of the text Caller draws or measures: its root's GUIScale, when
// it is one of UWindow's windows.
//
static FLOAT WindowTextScale( UObject* Caller )
{
	if( !WindowClass || !Caller || !Caller->IsA(WindowClass) )
		return 1.f;
	UObject* Root = *(UObject**)((BYTE*)Caller + WindowRootOfs);
	if( !Root || !Root->IsA(RootClass) )
		return 1.f;
	FLOAT Scale = *(FLOAT*)((BYTE*)Root + RootScaleOfs);
	return Scale>1.f ? Scale : 1.f;
}

//
// How bright a greyed control of the options' Advanced tab is drawn
// (FSettingsMenu::Dims).
//
static const FLOAT GreyedControl = 0.4f;

/*-----------------------------------------------------------------------------
	Tiles.
-----------------------------------------------------------------------------*/

//
// Draw a scaled part of a texture, clipped to the frame.
//
void UCanvas::DrawTile
(
	UTexture*		Texture,
	FLOAT			X,
	FLOAT			Y,
	FLOAT			XL,
	FLOAT			YL,
	FLOAT			U,
	FLOAT			V,
	FLOAT			UL,
	FLOAT			VL,
	FSpanBuffer*	SpanBuffer,
	FLOAT			Z,
	FPlane			Color,
	FPlane			Fog,
	DWORD			PolyFlags
)
{
	guard(UCanvas::DrawTile);
	check(Texture);
	X += ScriptDrawX;

	// Vertical clipping range.
	FLOAT ClipY0 = 0;
	FLOAT ClipY1 = Frame->FY;

	// Off the frame?
	if( XL<=0 || YL<=0 || X+XL<=0 || Y+YL<=ClipY0 || X>=Frame->FX || Y>=ClipY1 )
		return;

	// Clip.
	if( X<0 )
		{FLOAT C=X*UL/XL; U-=C; UL+=C; XL+=X; X=0;}
	if( Y<0 )
		{FLOAT C=Y*VL/YL; V-=C; VL+=C; YL+=Y; Y=0;}
	if( XL>Frame->FX-X )
		{UL+=(Frame->FX-X-XL)*UL/XL; XL=Frame->FX-X;}
	if( YL>Frame->FY-Y )
		{VL+=(Frame->FY-Y-YL)*VL/YL; YL=Frame->FY-Y;}

	// Draw.
	FTextureInfo Info;
	if( !GIsEditor )
		Texture = Texture->Get( Viewport->CurrentTime );
	Texture->Lock( Info, Viewport->CurrentTime, -1, Viewport->RenDev );
	FLOAT UF = Info.UScale * Info.USize / Texture->USize; U *= UF; UL *= UF;
	FLOAT VF = Info.VScale * Info.VSize / Texture->VSize; V *= VF; VL *= VF;
	Viewport->RenDev->DrawTile( Frame, Info, X, Y, XL, YL, U, V, UL, VL, SpanBuffer, Z, Color, Fog, PolyFlags | (Texture->PolyFlags&PF_Masked) );
	Texture->Unlock( Info );

	unguard;
}

//
// Fill an area with a pattern.
//
void UCanvas::DrawPattern
(
	UTexture*		Texture,
	FLOAT			X,
	FLOAT			Y,
	FLOAT			XL,
	FLOAT			YL,
	FLOAT			Scale,
	FLOAT			OrgX,
	FLOAT			OrgY,
	FSpanBuffer*	SpanBuffer,
	FLOAT			Z,
	FPlane			Color,
	FPlane			Fog,
	DWORD			PolyFlags
)
{
	guard(UCanvas::DrawPattern);
	DrawTile( Texture, X, Y, XL, YL, (X-OrgX)*Scale + Texture->USize, (Y-OrgY)*Scale + Texture->VSize, XL*Scale, YL*Scale, SpanBuffer, Z, Color, Fog, PolyFlags );
	unguard;
}

//
// Draw a whole texture, scaled to a size in pixels.
//
void UCanvas::DrawIcon
(
	UTexture*			Texture,
	FLOAT				ScreenX,
	FLOAT				ScreenY,
	FLOAT				XSize,
	FLOAT				YSize,
	FSpanBuffer*		SpanBuffer,
	FLOAT				Z,
	FPlane				Color,
	FPlane				Fog,
	DWORD				PolyFlags
)
{
	guard(UCanvas::DrawIcon);
	DrawTile( Texture, ScreenX, ScreenY, XSize, YSize, 0, 0, Texture->USize, Texture->VSize, SpanBuffer, Z, Color, Fog, PolyFlags | PF_Selected );
	unguard;
}

/*-----------------------------------------------------------------------------
	Clipping.
-----------------------------------------------------------------------------*/

void UCanvas::SetClip( INT X, INT Y, INT XL, INT YL )
{
	guard(UCanvas::SetClip);

	CurX  = 0;
	CurY  = 0;
	OrgX  = X;
	OrgY  = Y;
	ClipX = XL;
	ClipY = YL;

	unguard;
}

/*-----------------------------------------------------------------------------
	Text.
-----------------------------------------------------------------------------*/

//
// Draw one character, clipped to the frame.
//
static inline void DrawChar( DWORD Flags, UCanvas* Canvas, FTextureInfo& Info, INT X, INT Y, INT XL, INT YL, INT U, INT V, INT UL, INT VL, FPlane Color )
{
	guardSlow(DrawChar);

	X += ScriptDrawX;
	FSceneNode* Frame=Canvas->Frame;
	if( !(Flags & PF_Invisible) && X+XL>0 && Y+YL>0 && X<Frame->X && Y<Frame->Y && XL>0 && YL>0 )
	{
		// Clip.
		if( X<0 )
			{INT C=X*UL/XL; U-=C; UL+=C; XL+=X; X=0;}
		if( Y<0 )
			{INT C=Y*VL/YL; V-=C; VL+=C; YL+=Y; Y=0;}
		if( XL>Frame->X-X )
			{UL+=(Frame->X-X-XL)*UL/XL; XL=Frame->X-X;}
		if( YL>Frame->Y-Y )
			{VL+=(Frame->Y-Y-YL)*VL/YL; YL=Frame->Y-Y;}

		// Draw.
		Frame->Viewport->RenDev->DrawTile( Frame, Info, X, Y, UL, VL, U, V, UL, VL, NULL, Canvas->Z, Color, FPlane(0,0,0,0), Flags );
	}
	unguardSlow;
}

//
// Draw one character at a scale: XL and YL are its size on the screen, UL
// and VL its texels'.
//
static inline void DrawScaledChar( DWORD Flags, UCanvas* Canvas, FTextureInfo& Info, INT X, INT Y, FLOAT XL, FLOAT YL, INT U, INT V, INT UL, INT VL, FPlane Color )
{
	guardSlow(DrawScaledChar);

	X += ScriptDrawX;
	FSceneNode* Frame=Canvas->Frame;
	if( !(Flags & PF_Invisible) && X+XL>0 && Y+YL>0 && X<Frame->X && Y<Frame->Y && XL>0 && YL>0 )
	{
		// Clip.
		if( X<0 )
			{FLOAT C=X*UL/XL; U-=C; UL+=C; XL+=X; X=0;}
		if( Y<0 )
			{FLOAT C=Y*VL/YL; V-=C; VL+=C; YL+=Y; Y=0;}
		if( XL>Frame->X-X )
			{UL+=(Frame->X-X-XL)*UL/XL; XL=Frame->X-X;}
		if( YL>Frame->Y-Y )
			{VL+=(Frame->Y-Y-YL)*VL/YL; YL=Frame->Y-Y;}

		// Draw.
		Frame->Viewport->RenDev->DrawTile( Frame, Info, X, Y, XL, YL, U, V, UL, VL, NULL, Canvas->Z, Color, FPlane(0,0,0,0), Flags );
	}
	unguardSlow;
}

//
// Size of one character.
//
static inline void GetCharSize( UFont* Font, TCHAR InCh, INT& Width, INT& Height )
{
	guardSlow(GetCharSize);
	Width = 0;
	Height = 0;
	INT Ch    = (TCHARU)InCh;
	INT Page  = Ch / Font->CharactersPerPage;
	INT Index = Ch - Page * Font->CharactersPerPage;
	if( Page<Font->Pages.Num() && Index<Font->Pages(Page).Characters.Num() )
	{
		FFontCharacter& Char = Font->Pages(Page).Characters(Index);
		Width = Char.USize;
		Height = Char.VSize;
	}
	unguardSlow;
}

//
// Draw a string. Returns its width.
//
static INT DrawString( DWORD Flags, UCanvas* Canvas, UFont* Font, INT DrawX, INT DrawY, const TCHAR* Text, FPlane Color, UBOOL bClip, UBOOL bHandleApersand )
{
	guardSlow(DrawString);

	// The font's pages, locked as they are needed.
	FTextureInfo Infos[5];
	Infos[0].Texture=Infos[1].Texture=Infos[2].Texture=Infos[3].Texture=Infos[4].Texture=NULL;

	INT LineX = 0;
	INT bDrawUnderline = 0;
	INT UnderlineWidth = 0;
	INT i;
	for( i=0; Text[i]; i++ )
	{
		INT bUnderlineNext = 0;
		INT Ch = (TCHARU)Text[i];

		// An ampersand underlines the next character.
		if( bHandleApersand )
		{
			if( bDrawUnderline )
				Ch = '_';
			if( Text[i]=='&' )
			{
				if( !Text[i+1] )
					break;
				if( Text[i+1]!='&' )
				{
					bUnderlineNext = 1;
					Ch = (TCHARU)Text[i+1];
				}
			}
		}

		// Draw it if the font has it.
		INT NewPage = Ch / Font->CharactersPerPage;
		UTexture* Tex;
		if( NewPage<Font->Pages.Num() && (Tex=Font->Pages(NewPage).Texture)!=NULL )
		{
			INT        Index    = Ch - NewPage*Font->CharactersPerPage;
			FFontPage& PageInfo = Font->Pages(NewPage);
			if( Index<PageInfo.Characters.Num() )
			{
				// Lock its page.
				FTextureInfo& Info = Infos[Min(NewPage,4)];
				if( Info.Texture!=Tex )
				{
					if( Info.Texture )
						Info.Texture->Unlock( Info );
					Tex->Lock( Info, Canvas->Viewport->CurrentTime, 0, Canvas->Viewport->RenDev );
				}
				FFontCharacter& Char = PageInfo.Characters(Index);

				INT CharWidth;
				if( bDrawUnderline )
					CharWidth = Min(UnderlineWidth, Char.USize);
				else
					CharWidth = Char.USize;

				INT X      = LineX + DrawX;
				INT Y      = DrawY;
				INT CU     = Char.StartU;
				INT CV     = Char.StartV;
				INT CUSize = CharWidth;
				INT CVSize = Char.VSize;

				// Clip.
				if
				(	(!bClip)
				||	(X+CUSize>0 && X<=Canvas->ClipX && Y+CVSize>0 && Y<=Canvas->ClipY) )
				{
					if( bClip )
					{
						if( X        < 0.f           ) { CU-=X; CUSize+=X; X=0;  }
						if( Y        < 0.f           ) { CV-=Y; CVSize+=Y; Y=0;  }
						if( X+CUSize > Canvas->ClipX ) { CUSize=(INT) (Canvas->ClipX-X); }
						if( Y+CVSize > Canvas->ClipY ) { CVSize=(INT) (Canvas->ClipY-Y); }
					}
					DrawChar( Flags, Canvas, Info, (INT) (Canvas->OrgX+X), (INT) (Canvas->OrgY+Y), CUSize, CVSize, CU, CV, CUSize, CVSize, Color );
				}

				// Move on, unless the next character goes over this one.
				if( bDrawUnderline )
					CharWidth = UnderlineWidth;

				if( !bUnderlineNext )
					LineX += (INT) (CharWidth + Canvas->SpaceX);
				else
					UnderlineWidth = Char.USize;

				bDrawUnderline = bUnderlineNext;
			}
		}
	}

	// Unlock the pages.
	for( i=0; i<5; i++ )
		if( Infos[i].Texture )
			Infos[i].Texture->Unlock( Infos[i] );

	return LineX;
	unguardSlow;
}

//
// Draw a string at a scale. Returns its width.
//
static INT DrawScaledString( DWORD Flags, UCanvas* Canvas, UFont* Font, INT DrawX, INT DrawY, const TCHAR* Text, FPlane Color, UBOOL bClip, UBOOL bHandleApersand, FLOAT Scale )
{
	guardSlow(DrawScaledString);

	// The font's pages, locked as they are needed.
	FTextureInfo Infos[5];
	Infos[0].Texture=Infos[1].Texture=Infos[2].Texture=Infos[3].Texture=Infos[4].Texture=NULL;

	INT LineX = 0;
	INT bDrawUnderline = 0;
	INT UnderlineWidth = 0;
	INT i;
	for( i=0; Text[i]; i++ )
	{
		INT bUnderlineNext = 0;
		INT Ch = (TCHARU)Text[i];

		// An ampersand underlines the next character.
		if( bHandleApersand )
		{
			if( bDrawUnderline )
				Ch = '_';
			if( Text[i]=='&' )
			{
				if( !Text[i+1] )
					break;
				if( Text[i+1]!='&' )
				{
					bUnderlineNext = 1;
					Ch = (TCHARU)Text[i+1];
				}
			}
		}

		// Draw it if the font has it.
		INT NewPage = Ch / Font->CharactersPerPage;
		UTexture* Tex;
		if( NewPage<Font->Pages.Num() && (Tex=Font->Pages(NewPage).Texture)!=NULL )
		{
			INT        Index    = Ch - NewPage*Font->CharactersPerPage;
			FFontPage& PageInfo = Font->Pages(NewPage);
			if( Index<PageInfo.Characters.Num() )
			{
				// Lock its page.
				FTextureInfo& Info = Infos[Min(NewPage,4)];
				if( Info.Texture!=Tex )
				{
					if( Info.Texture )
						Info.Texture->Unlock( Info );
					Tex->Lock( Info, Canvas->Viewport->CurrentTime, -1, Canvas->Viewport->RenDev );
				}
				FFontCharacter& Char = PageInfo.Characters(Index);

				INT CharWidth;
				if( bDrawUnderline )
					CharWidth = Min(UnderlineWidth, Char.USize);
				else
					CharWidth = Char.USize;

				INT X      = LineX + DrawX;
				INT Y      = DrawY;
				INT CU     = Char.StartU;
				INT CV     = Char.StartV;
				INT CUSize = CharWidth;
				INT CVSize = Char.VSize;

				// Clip, by whole texels.
				if
				(	(!bClip)
				||	(X+CUSize*Scale>0 && X<=Canvas->ClipX && Y+CVSize*Scale>0 && Y<=Canvas->ClipY) )
				{
					if( bClip )
					{
						if( X<0 )						{ INT T=appCeil(-X/Scale); CU+=T; CUSize-=T; X+=appRound(T*Scale); }
						if( Y<0 )						{ INT T=appCeil(-Y/Scale); CV+=T; CVSize-=T; Y+=appRound(T*Scale); }
						if( X+CUSize*Scale>Canvas->ClipX )	{ CUSize=appFloor((Canvas->ClipX-X)/Scale); }
						if( Y+CVSize*Scale>Canvas->ClipY )	{ CVSize=appFloor((Canvas->ClipY-Y)/Scale); }
					}
					if( CUSize>0 && CVSize>0 )
						DrawScaledChar( Flags, Canvas, Info, (INT) (Canvas->OrgX+X), (INT) (Canvas->OrgY+Y), CUSize*Scale, CVSize*Scale, CU, CV, CUSize, CVSize, Color );
				}

				// Move on, unless the next character goes over this one.
				if( bDrawUnderline )
					CharWidth = UnderlineWidth;

				if( !bUnderlineNext )
					LineX += (CharWidth + Canvas->SpaceX) * Scale;
				else
					UnderlineWidth = Char.USize;

				bDrawUnderline = bUnderlineNext;
			}
		}
	}

	// Unlock the pages.
	for( i=0; i<5; i++ )
		if( Infos[i].Texture )
			Infos[i].Texture->Unlock( Infos[i] );

	return LineX;
	unguardSlow;
}

//
// Measure text wrapped at the clip width, and print it unless the style is
// STY_None.
//
void VARARGS UCanvas::WrappedPrint( ERenderStyle Style, INT& XL, INT& YL, UFont* Font, UBOOL Center, const TCHAR* Text )
{
	guard(UCanvas::WrappedPrint);
	if( ClipX<0 || ClipY<0 )
		return;
	if( (Font==LargeFont || Font==BigFont) && appStricmp(UObject::GetLanguage(),TEXT("INT")) )
		Font = MedFont;
	check(Font);
	FPlane DrawColor = Color.Plane();

	// Render style.
	DWORD PolyFlags
	=	(PF_NoSmooth | PF_Masked | PF_RenderHint)
	|(	(Style==STY_None       ) ? PF_Invisible
	:	(Style==STY_Translucent) ? PF_Translucent
	:	(Style==STY_Modulated  ) ? PF_Modulated
	:	                           0);

	// Take words until the line is full.
	XL = YL = 0;
	do
	{
		INT iCleanWordEnd = 0, iTestWord;
		INT TestXL = (INT)CurX, CleanXL = 0;
		INT TestYL = 0, CleanYL = 0;
		UBOOL GotWord=0;
		for( iTestWord=0; Text[iTestWord]!=0 && Text[iTestWord]!='\n'; )
		{
			INT ChW, ChH;
			GetCharSize(Font, Text[iTestWord], ChW, ChH);
			TestXL              += (INT) (ChW + SpaceX);
			TestYL               = Max( TestYL, ChH + (INT)SpaceY );
			if( TestXL>ClipX )
				break;
			iTestWord++;
			UBOOL WordBreak = Text[iTestWord]==' ' || Text[iTestWord]=='\n' || Text[iTestWord]==0;
			if( WordBreak || !GotWord )
			{
				iCleanWordEnd = iTestWord;
				CleanXL       = TestXL;
				CleanYL       = TestYL;
				GotWord       = GotWord || WordBreak;
			}
		}
		if( iCleanWordEnd==0 )
			break;

		// Draw the line.
		if( Style!=STY_None && OrgY+CurY<Frame->Y && OrgY+CurY+CleanYL>0 )
		{
			FString TextLine(Text);
			INT LineX = Center ? (INT) (CurX+(ClipX-CleanXL)/2) : (INT) (CurX);
			LineX += DrawString( PolyFlags, this, Font, LineX, (INT) CurY, *(TextLine.Left(iCleanWordEnd)), DrawColor, 0, 0 );
			CurX = LineX;
		}

		// Next line.
		CurX  = 0;
		CurY += CleanYL;
		YL   += CleanYL;
		XL    = Max(XL,CleanXL);
		Text += iCleanWordEnd;

		// Drop the spaces it starts with.
		while( *Text==' ' )
			Text++;
	}
	while( *Text );

	unguardf(( TEXT("(%s)"), Text ));
}

//
// WrappedPrint at a scale.
//
void VARARGS UCanvas::WrappedScaledPrint( ERenderStyle Style, INT& XL, INT& YL, UFont* Font, UBOOL Center, const TCHAR* Text, FLOAT Scale )
{
	guard(UCanvas::WrappedScaledPrint);
	if( ClipX<0 || ClipY<0 )
		return;
	if( (Font==LargeFont || Font==BigFont) && appStricmp(UObject::GetLanguage(),TEXT("INT")) )
		Font = MedFont;
	check(Font);
	FPlane DrawColor = Color.Plane();

	// Render style.
	DWORD PolyFlags
	=	(PF_NoSmooth | PF_Masked | PF_RenderHint)
	|(	(Style==STY_None       ) ? PF_Invisible
	:	(Style==STY_Translucent) ? PF_Translucent
	:	(Style==STY_Modulated  ) ? PF_Modulated
	:	                           0);

	// Take words until the line is full.
	XL = YL = 0;
	FLOAT OrigX = CurX;
	FLOAT Width = (ClipX - CurX) / Scale;
	do
	{
		INT iCleanWordEnd = 0, iTestWord;
		INT TestXL = (INT)CurX, CleanXL = 0;
		INT TestYL = 0, CleanYL = 0;
		UBOOL GotWord=0;
		for( iTestWord=0; Text[iTestWord]!=0 && Text[iTestWord]!='\n'; )
		{
			INT ChW, ChH;
			GetCharSize(Font, Text[iTestWord], ChW, ChH);
			TestXL              += ChW + SpaceX;
			TestYL               = Max( TestYL, ChH + (INT)SpaceY );
			if( TestXL-CurX>Width )
				break;
			iTestWord++;
			UBOOL WordBreak = Text[iTestWord]==' ' || Text[iTestWord]=='\n' || Text[iTestWord]==0;
			if( WordBreak || !GotWord )
			{
				iCleanWordEnd = iTestWord;
				CleanXL       = TestXL;
				CleanYL       = TestYL;
				GotWord       = GotWord || WordBreak;
			}
		}
		if( iCleanWordEnd==0 )
			break;

		// Draw the line.
		if( Style!=STY_None && OrgY+CurY<Frame->Y && OrgY+CurY+CleanYL>0 )
		{
			FString TextLine(Text);
			INT LineX = Center ? (INT) (CurX+(ClipX-CleanXL)/2) : (INT) (CurX);
			LineX += DrawScaledString( PolyFlags, this, Font, LineX, (INT) CurY, *(TextLine.Left(iCleanWordEnd)), DrawColor, 0, 0, Scale );
			CurX = LineX;
		}

		// Next line.
		CurX  = OrigX;
		CurY += CleanYL * Scale;
		YL   += CleanYL;
		XL    = Max(XL,CleanXL);
		Text += iCleanWordEnd;

		// Drop the spaces it starts with.
		while( *Text==' ' )
			Text++;
	}
	while( *Text );

	unguardf(( TEXT("(%s)"), Text ));
}

//
// Measure wrapped text.
//
void VARARGS UCanvas::WrappedStrLenf( UFont* Font, INT& XL, INT& YL, const TCHAR* Fmt, ... )
{
	TCHAR Text[4096];
	GET_VARARGS( Text, ARRAY_COUNT(Text), Fmt );

	guard(UCanvas::WrappedStrLenf);
	WrappedPrint( STY_None, XL, YL, Font, 0, Text );
	unguard;
}

//
// Print wrapped text.
//
void VARARGS UCanvas::WrappedPrintf( UFont* Font, UBOOL Center, const TCHAR* Fmt, ... )
{
	TCHAR Text[4096];
	GET_VARARGS( Text, ARRAY_COUNT(Text), Fmt );

	guard(UCanvas::WrappedPrintf);
	INT XL=0, YL=0;
	WrappedPrint( STY_Normal, XL, YL, Font, Center, Text );
	unguard;
}

/*-----------------------------------------------------------------------------
	UCanvas interface.
-----------------------------------------------------------------------------*/

void UCanvas::Init( UViewport* InViewport )
{
	guard(UCanvas::UCanvas);
	Viewport = InViewport;
	unguard;
}

//
// Start drawing on a frame.
//
void UCanvas::Update( FSceneNode* InFrame )
{
	guard(UCanvas::Update);

	// Reset it in script.
	eventReset();

	// Take the frame's size.
	Frame = InFrame;
	ClipX = Frame->X;
	X = (INT) ClipX;
	ClipY = Frame->Y;
	Y = (INT) ClipY;

	unguard;
}

/*-----------------------------------------------------------------------------
	UCanvas natives.
-----------------------------------------------------------------------------*/

void UCanvas::execStrLen( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execStrLen);
	P_GET_STR(InText);
	P_GET_FLOAT_REF(XL);
	P_GET_FLOAT_REF(YL);
	P_FINISH;

	INT XLi, YLi;
	INT OldCurX, OldCurY;
	OldCurX = (INT) CurX;
	OldCurY = (INT) CurY;
	CurX = 0;
	CurY = 0;
	WrappedStrLenf( Font, XLi, YLi, TEXT("%s"), *InText );
	CurY = OldCurY;
	CurX = OldCurX;
	*XL = XLi;
	*YL = YLi;

	unguard;
}
IMPLEMENT_FUNCTION( UCanvas, 464, execStrLen );

void UCanvas::execDrawText( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawText);
	FScriptDraw ScriptDraw;
	P_GET_STR(InText);
	P_GET_UBOOL_OPTX(CR,1);
	P_FINISH;

	if( !Font )
	{
		Stack.Logf( TEXT("DrawText: No font") );
		return;
	}
	INT XL=0, YL=0;
	if( Style!=STY_None )
		WrappedPrint( (ERenderStyle)Style, XL, YL, Font, bCenter, *InText );
	CurX += XL;
	CurYL = Max(CurYL,(FLOAT)YL);
	if( CR )
	{
		CurX  = 0;
		CurY += CurYL;
		CurYL = 0;
	}

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 465, execDrawText );

void UCanvas::execDrawTile( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawTile);
	FScriptDraw ScriptDraw;
	P_GET_OBJECT(UTexture,Tex);
	P_GET_FLOAT(XL);
	P_GET_FLOAT(YL);
	P_GET_FLOAT(U);
	P_GET_FLOAT(V);
	P_GET_FLOAT(UL);
	P_GET_FLOAT(VL);
	P_FINISH;

	if( !Tex )
	{
		Stack.Logf( TEXT("DrawTile: Missing Texture") );
		return;
	}
	if( Style!=STY_None ) DrawTile
	(
		Tex,
		OrgX+CurX,
		OrgY+CurY,
		XL,
		YL,
		U,
		V,
		UL,
		VL,
		NULL,
		Z,
		Color.Plane(),
		FPlane(0,0,0,0),
		PF_TwoSided | (Style==STY_Translucent ? PF_Translucent : Style==STY_Modulated ? PF_Modulated : 0) | (bNoSmooth ? PF_NoSmooth : 0)
	);
	CurX += XL + SpaceX;
	CurYL = Max(CurYL,YL);

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 466, execDrawTile );

void UCanvas::execSetRenderFrame( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execSetRenderFrame);
	P_GET_INT(X);
	P_GET_INT(Y);
	P_GET_INT(Width);
	P_GET_INT(Height);
	P_GET_VECTOR(CamLocation);
	P_GET_ROTATOR(CamRotation);
	P_GET_INT_OPTX(FOV, 90);
	P_GET_UBOOL_OPTX(ClearZ, 1);
	P_FINISH;

	Viewport->Actor->FovAngle = FOV;
	Frame->X = Width;
	Frame->Y = Height;
	Frame->XB = X + MenuX;
	Frame->YB = Y;
	Frame->ComputeRenderCoords( CamLocation, CamRotation );
	if( ClearZ )
		Viewport->RenDev->ClearZ( Frame );

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 482, execSetRenderFrame );

void UCanvas::execResetRenderFrame( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execResetRenderFrame);
	P_FINISH;
	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 483, execResetRenderFrame );

void UCanvas::execGetScreenCoords( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execGetScreenCoords);
	P_GET_VECTOR(V);
	P_GET_INT_REF(X);
	P_GET_INT_REF(Y);
	P_GET_FLOAT_REF(Scale);
	P_FINISH;

	FLOAT ScreenX, ScreenY;
	UBOOL Visible = Render->Project( Frame, V, ScreenX, ScreenY, Scale );
	*X = (INT)ScreenX - MenuX;
	*Y = (INT)ScreenY;
	*(UBOOL*)Result = Visible;

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 484, execGetScreenCoords );

void UCanvas::execDrawActor( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawActor);
	P_GET_OBJECT(AActor, Actor);
	P_GET_UBOOL(WireFrame);
	P_GET_UBOOL_OPTX(ClearZ, 0);
	P_FINISH;

	if( !Actor->bDeleteMe )
	{
		INT OldRendMap;
		OldRendMap = Viewport->Actor->RendMap;
		if( WireFrame )
			Viewport->Actor->RendMap = REN_Wire;
		Actor->bHidden = 0;
		if( ClearZ )
			Viewport->RenDev->ClearZ( Frame );

		// Bring its C3D mesh up to date, and draw it in full detail.
		if( Actor && Actor->Mesh && Actor->Mesh->C3DMesh && !Actor->bHidden )
			C3DReinitialiseIfNecessary( Actor );
		if( !Actor->bForceFullLOD )
		{
			Actor->bForceFullLOD = 1;
			Render->DrawActor( Frame, Actor );
			Actor->bForceFullLOD = 0;
		}
		else Render->DrawActor( Frame, Actor );

		Actor->bHidden = 1;
		Viewport->Actor->RendMap = OldRendMap;
	}

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 467, execDrawActor );

void UCanvas::execDrawClippedActor( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawClippedActor);
	P_GET_OBJECT(AActor, Actor);
	P_GET_UBOOL(WireFrame);
	P_GET_INT(X);
	P_GET_INT(Y);
	P_GET_INT(XB);
	P_GET_INT(YB);
	P_GET_UBOOL_OPTX(ClearZ, 0);
	P_FINISH;

	INT OldX, OldY, OldXB, OldYB;
	INT OldRendMap;

	OldX = Frame->X;
	OldY = Frame->Y;
	OldXB = Frame->XB;
	OldYB = Frame->YB;

	Frame->X = X;
	Frame->Y = Y;
	Frame->XB = XB + MenuX;
	Frame->YB = YB;

	FVector V(0,0,0);
	FRotator R(0,0,0);

	Frame->ComputeRenderCoords( V, R );
	Frame->ComputeRenderSize();

	OldRendMap = Viewport->Actor->RendMap;
	if( WireFrame )
		Viewport->Actor->RendMap = REN_Wire;
	Actor->bHidden = 0;
	if( ClearZ )
		Viewport->RenDev->ClearZ( Frame );
	Render->DrawActor( Frame, Actor );
	Actor->bHidden = 1;
	Viewport->Actor->RendMap = OldRendMap;

	Frame->X = OldX;
	Frame->Y = OldY;
	Frame->XB = OldXB;
	Frame->YB = OldYB;
	Frame->ComputeRenderSize();

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 471, execDrawClippedActor );

void UCanvas::execDrawTileClipped( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawTileClipped);
	FScriptDraw ScriptDraw;
	P_GET_OBJECT(UTexture,Tex);
	P_GET_FLOAT(XL);
	P_GET_FLOAT(YL);
	P_GET_FLOAT(U);
	P_GET_FLOAT(V);
	P_GET_FLOAT(UL);
	P_GET_FLOAT(VL);
	P_FINISH;

	if( !Tex )
	{
		Stack.Logf( TEXT("DrawTileClipped: Missing Texture") );
		return;
	}

	FPlane DrawColor = Color.Plane();
	if( GSettingsMenu.Dims( Stack.Object ) )
		DrawColor *= GreyedControl;

	// Keep to the clip window.
	if( XL > 0 && YL > 0 )
	{
		if( CurX<0 )
			{FLOAT C=CurX*UL/XL; U-=C; UL+=C; XL+=CurX; CurX=0;}
		if( CurY<0 )
			{FLOAT C=CurY*VL/YL; V-=C; VL+=C; YL+=CurY; CurY=0;}
		if( XL>ClipX-CurX )
			{UL+=(ClipX-CurX-XL)*UL/XL; XL=ClipX-CurX;}
		if( YL>ClipY-CurY )
			{VL+=(ClipY-CurY-YL)*VL/YL; YL=ClipY-CurY;}

		if( Style!=STY_None ) DrawTile
		(
			Tex,
			OrgX+CurX,
			OrgY+CurY,
			XL,
			YL,
			U,
			V,
			UL,
			VL,
			NULL,
			Z,
			DrawColor,
			FPlane(0,0,0,0),
			PF_TwoSided | (Style==STY_Translucent ? PF_Translucent : Style==STY_Modulated ? PF_Modulated : 0) | (bNoSmooth ? PF_NoSmooth : 0)
		);

		CurX += XL + SpaceX;
		CurYL = Max(CurYL,YL);
	}

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 468, execDrawTileClipped );

void UCanvas::execDrawTextClipped( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawTextClipped);
	FScriptDraw ScriptDraw;
	P_GET_STR(InText);
	P_GET_UBOOL_OPTX(CheckHotKey, 0);
	P_FINISH;

	if( !Font )
	{
		Stack.Logf( TEXT("DrawTextClipped: No font") );
		return;
	}

	if( (Font==LargeFont || Font==BigFont) && appStricmp(UObject::GetLanguage(),TEXT("INT")) )
		Font = MedFont;
	check(Font);

	// Render style.
	DWORD PolyFlags
	=	(PF_NoSmooth | PF_Masked | PF_RenderHint)
	|(	(Style==STY_None       ) ? PF_Invisible
	:	(Style==STY_Translucent) ? PF_Translucent
	:	(Style==STY_Modulated  ) ? PF_Modulated
	:	                           0);

	FPlane DrawColor = Color.Plane();
	if( GSettingsMenu.Dims( Stack.Object ) )
		DrawColor *= GreyedControl;
	FLOAT Scale = WindowTextScale( Stack.Object );
	if( Scale!=1.f )
		DrawScaledString( PolyFlags, this, Font, (INT) CurX, (INT) CurY, *InText, DrawColor, 1, CheckHotKey, Scale );
	else
		DrawString( PolyFlags, this, Font, (INT) CurX, (INT) CurY, *InText, DrawColor, 1, CheckHotKey );

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 469, execDrawTextClipped );

void UCanvas::execTextSize( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execTextSize);
	P_GET_STR(InText);
	P_GET_FLOAT_REF(XL);
	P_GET_FLOAT_REF(YL);
	P_FINISH;

	if( !Font )
	{
		Stack.Logf( TEXT("TextSize: No font") );
		return;
	}

	INT XLi = 0;
	INT YLi = 0;
	INT W, H;
	for( INT i=0; (*InText)[i]; i++ )
	{
		GetCharSize( Font, (*InText)[i], W, H );
		XLi += W;
		if( YLi < H )
			YLi = H;
	}
	FLOAT Scale = WindowTextScale( Stack.Object );
	*XL = XLi * Scale;
	*YL = YLi * Scale;
	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 470, execTextSize );

//
// Draw the level as another camera sees it.
//
void UCanvas::execDrawPortal( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawPortal);
	P_GET_INT(X);
	P_GET_INT(Y);
	P_GET_INT(Width);
	P_GET_INT(Height);
	P_GET_OBJECT(AActor,CamActor);
	P_GET_VECTOR(CamLocation);
	P_GET_ROTATOR(CamRotation);
	P_GET_INT_OPTX(FOV, 90);
	P_GET_UBOOL_OPTX(ClearZ, 1);
	P_FINISH;

	FSceneNode* NewNode;
	FScreenBounds Bounds;

	FLOAT SavedFovAngle = Viewport->Actor->FovAngle;
	Viewport->Actor->FovAngle = FOV;
	NewNode = Render->CreateMasterFrame
	(
		Viewport,
		CamLocation,
		CamRotation,
		&Bounds
	);
	check(NewNode);

	NewNode->XB = X + MenuX;
	NewNode->YB = Y;
	NewNode->X = Width;
	NewNode->Y = Height;
	NewNode->ComputeRenderSize();

	if( ClearZ )
		GRenderDevice->ClearZ( NewNode );

	Render->DrawWorld( NewNode );
	Render->FinishMasterFrame();

	Viewport->Actor->FovAngle = SavedFovAngle;

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 480, execDrawPortal );

void UCanvas::execDrawScaledText( FFrame& Stack, RESULT_DECL )
{
	guard(UCanvas::execDrawScaledText);
	FScriptDraw ScriptDraw;
	P_GET_STR(InText);
	P_GET_FLOAT(Scale);
	P_FINISH;

	if( !Font )
	{
		Stack.Logf( TEXT("DrawText: No font") );
		return;
	}
	INT XL=0, YL=0;
	if( Style!=STY_None )
		WrappedScaledPrint( (ERenderStyle)Style, XL, YL, Font, bCenter, *InText, Scale );
	CurX += XL;
	CurYL = Max(CurYL,(FLOAT)YL);

	unguardexec;
}
IMPLEMENT_FUNCTION( UCanvas, 481, execDrawScaledText );

IMPLEMENT_CLASS(UCanvas);
// UCanvas's Frame and Render.
IMPLEMENT_SCRIPT_SLOT(Canvas,FramePtr,sizeof(void*),alignof(void*))
IMPLEMENT_SCRIPT_SLOT(Canvas,RenderPtr,sizeof(void*),alignof(void*))

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
