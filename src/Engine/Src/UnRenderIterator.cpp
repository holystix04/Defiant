/*=============================================================================
	UnRenderIterator.cpp: Draws an actor several times.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	URenderIterator.
-----------------------------------------------------------------------------*/

URenderIterator::URenderIterator()
:	Index		( 0 )
,	Observer	( NULL )
{
	guard(URenderIterator::URenderIterator);
	check( GetOuter()->IsA( AActor::StaticClass() ) );
	check(sizeof(URenderIterator)==URenderIterator::StaticClass()->GetPropertiesSize());
	unguard;
}

void URenderIterator::Init( APlayerPawn* Camera )
{
	guard(URenderIterator::Init);
	Observer = Camera;
	unguard;
}

void URenderIterator::First()
{
	guard(URenderIterator::First);
	Index = 0;
	unguard;
}

void URenderIterator::Next()
{
	guard(URenderIterator::Next);
	Index++;
	unguard;
}

bool URenderIterator::IsDone()
{
	guard(URenderIterator::IsDone);
	return Index >= MaxItems;
	unguard;
}

AActor* URenderIterator::CurrentItem()
{
	guard(URenderIterator::CurrentItem);
	return (AActor*)GetOuter();
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
