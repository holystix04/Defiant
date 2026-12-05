/*=============================================================================
	CTVE_Document.cpp: The documents a player finds and reads.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(ACTVE_Document);

/*-----------------------------------------------------------------------------
	Natives.
-----------------------------------------------------------------------------*/

// Tells the script if the document list has a document of this name.
void ACTVE_Document::execFindDocument( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Document::execFindDocument);
	P_GET_STR(DocumentName);
	P_FINISH;

	FString File( TEXT("..\\int\\Document.int") );
	TCHAR   Text[32767];
	if( GConfig->GetSection( *DocumentName, Text, ARRAY_COUNT(Text), *File ) )
		eventFoundDocument( DocumentName );
	unguardexecSlow;
}

// Sets the localized properties from a section of a file in the Int directory.
void ACTVE_Document::execLocalizeDocument( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Document::execLocalizeDocument);
	P_GET_STR(Section);
	P_GET_STR(File);
	P_FINISH;

	if( File==TEXT("") || Section==TEXT("") )
		return;

	UClass*      Class       = GetClass();
	const TCHAR* SectionName = *Section;
	FString      BaseName( StripExtension(*File) );
	TCHAR        Path[64] = TEXT("..\\int\\");
	appStrcat( Path, *BaseName );
	for( TFieldIterator<UProperty> It(Class); It; ++It )
	{
		if( It->PropertyFlags & CPF_Localized )
		{
			for( INT i=0; i<It->ArrayDim; i++ )
			{
				TCHAR TempKey[256];
				const TCHAR* Key = It->GetName();
				if( It->ArrayDim != 1 )
				{
					appSprintf( TempKey, TEXT("%s[%i]"), Key, i );
					Key = TempKey;
				}
				const TCHAR* Text = Localize( SectionName, Key, Path, NULL, 1 );
				if( *Text )
					It->ImportText( Text, (BYTE*)this + It->Offset + i*It->ElementSize, 0 );
			}
		}
	}
	unguardexecSlow;
}

// Reads a document: a section of a file in the Int directory, line by line.
void ACTVE_Document::execLoadDocument( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Document::execLoadDocument);
	P_GET_STR(Section);
	P_GET_STR(File);
	P_FINISH;

	FString BaseName( StripExtension(*File) );
	TCHAR   Path[64] = TEXT("..\\int\\");
	appStrcat( Path, *BaseName );
	appStrcat( Path, TEXT(".int") );

	TCHAR Text[32767];
	if( GConfig->GetSection( *Section, Text, ARRAY_COUNT(Text), Path ) )
	{
		for( const TCHAR* Line=Text; *Line; Line+=appStrlen(Line)+1 )
			DocumentLine( Line );
	}
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Reading.
-----------------------------------------------------------------------------*/

// Hands one line of a document to the script.
void ACTVE_Document::DocumentLine( const TCHAR* Text )
{
	guard(ACTVE_Document::DocumentLine);
	if( !Text )
	{
		debugf( TEXT("ERROR: ACTVE_Document::DocumentLine() - Empty Line.") );
		return;
	}

	const TCHAR* Str = Text;
	FString      Image;
	if( ParseCommand(&Str,TEXT("TEXT")) )
		eventLoadText( Str+1 );

	if( ParseCommand(&Str,TEXT("TITLE")) )
	{
		eventSetTitle( Str+1 );
	}
	else if( ParseCommand(&Str,TEXT("COLOR")) )
	{
		eventSetColor( Str+1 );
	}
	else if( ParseCommand(&Str,TEXT("SIZE")) )
	{
		eventSetFontSize( appAtoi(Str+1) );
	}
	else if( Parse(Str,TEXT("IMAGE="),Image) )
	{
		FString JustifyText, StyleText;
		INT Style   = 1;
		INT Justify = 3;
		if( Parse(Str,TEXT("STYLE="),StyleText) )
			Style = 2;
		if( Parse(Str,TEXT("JUSTIFY="),JustifyText) )
		{
			if( JustifyText==TEXT("Right") )
				Justify = 2;
			else if( JustifyText==TEXT("Left") )
				Justify = 1;
			else if( JustifyText==TEXT("Center") )
				Justify = 3;
		}
		eventDefineImage( *Image, Justify, Style );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
