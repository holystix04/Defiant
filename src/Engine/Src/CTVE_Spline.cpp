/*=============================================================================
	CTVE_Spline.cpp: The splines cameras and actors move along.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

IMPLEMENT_CLASS(ACTVE_Spline);
IMPLEMENT_CLASS(ACTVE_Director);
IMPLEMENT_CLASS(ACTVE_Commander);
IMPLEMENT_CLASS(ACTVE_Engine);
IMPLEMENT_CLASS(ACTVE_Tangent);

/*-----------------------------------------------------------------------------
	ACTVE_Spline.
-----------------------------------------------------------------------------*/

void ACTVE_Spline::execGetSplineData( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Spline::execGetSplineData);
	P_GET_FLOAT(NewTime);
	P_GET_FLOAT_REF(NewAlpha);
	P_GET_OBJECT_REF(ACTVE_Spline,NewSpline);
	P_GET_VECTOR_REF(NewPos);
	P_GET_ROTATOR_REF(NewRot);
	P_FINISH;

	GetData( NewTime, NewSpline, *NewAlpha, *NewPos, *NewRot );
	unguardexecSlow;
}

//
// A point between two others.
//
FVector ACTVE_Spline::HermiteInterpolation( FLOAT Alpha, FVector& P0, FVector& P1, FVector& T0, FVector& T1 )
{
	guardSlow(ACTVE_Spline::HermiteInterpolation);
	if( Interpolation==INT_Linear )
		return P0 + (P1-P0)*Alpha;
	FLOAT Alpha2 = Alpha*Alpha;
	FLOAT Alpha3 = Alpha2*Alpha;
	return
		P0 * (2.f*Alpha3 - 3.f*Alpha2 + 1.f)
	+	T0 * (Alpha3 - 2.f*Alpha2 + Alpha)
	+	T1 * (Alpha3 - Alpha2)
	+	P1 * (3.f*Alpha2 - 2.f*Alpha3);
	unguardSlow;
}

//
// The direction a spline passes the second of three points in.
//
FVector ACTVE_Spline::ComputeHermiteTangent( FVector& P0, FVector& P1, FVector& P2 )
{
	guardSlow(ACTVE_Spline::ComputeHermiteTangent);
	return (P1 - P0 + P2 - P1) * 0.5f;
	unguardSlow;
}

//
// How long the part up to the next point is.
//
FLOAT ACTVE_Spline::ComputeLength()
{
	guard(ACTVE_Spline::ComputeLength);
	if( !Next )
		return 0.f;
	FVector P0 = Location;
	FVector P1 = Next->Location;
	FVector T0 = Tangent;
	FVector T1 = Next->Tangent;
	FVector Last = Location;
	FLOAT Dist   = (P1-P0).Size();
	FLOAT Result = 0.f;
	FLOAT T      = 0.f;
	while( T<Dist )
	{
		T += 1.f;
		if( T>Dist )
			T = Dist;
		FVector Point = HermiteInterpolation( T/Dist, P0, P1, T0, T1 );
		Result += (Point-Last).Size();
		Last = Point;
	}
	return Result;
	unguard;
}

//
// Where something at a place on the spline looks.
//
FRotator ACTVE_Spline::ComputeRotation( FLOAT Alpha, FVector& Direction )
{
	guard(ACTVE_Spline::ComputeRotation);
	ULevel* Level = XLevel;
	FRotator Result;
	switch( Focus )
	{
		case FOC_Direction:
			Result = Rotation;
			break;
		case FOC_World:
			Result = (FocusOffset - Direction).Rotation();
			break;
		case FOC_Orient:
			Result = FocusOffset.Rotation();
			break;
		case FOC_Actor:
		case FOC_ActorFollow:
			if( !FocalActor || FocusActorTag!=FocalActor->Tag )
			{
				for( INT i=0; i<Level->Actors.Num(); i++ )
				{
					if( Level->Actors(i) && Level->Actors(i)->Tag==FocusActorTag )
					{
						FocalActor = Level->Actors(i);
						break;
					}
				}
			}
			if( FocalActor )
			{
				FVector Offset = FocusOffset.TransformVectorBy( GMath.UnitCoords * FocalActor->Rotation );
				Result = (Offset + FocalActor->Location + FocalActor->PrePivot - Direction).Rotation();
				break;
			}
		default:
			FVector P0 = Location;
			FVector P1 = Next ? Next->Location : P0;
			FVector T0 = Tangent;
			FVector T1 = Next ? Next->Tangent : T0;
			if( Alpha<0.5 )
			{
				FVector Ahead = HermiteInterpolation( Alpha+0.01f, P0, P1, T0, T1 );
				Result = (Ahead - Direction).Rotation();
			}
			else
			{
				FVector Behind = HermiteInterpolation( Alpha-0.01f, P0, P1, T0, T1 );
				Result = (Direction - Behind).Rotation();
			}
			break;
	}
	Result.Roll += ((Next ? Next->RollDegrees - RollDegrees : 0.f)*Alpha + RollDegrees)*(65536.f/360.f);
	return Result;
	unguard;
}

//
// Draw the part up to the next point.
//
void ACTVE_Spline::Draw( UViewport* Viewport, FSceneNode* Frame )
{
	guard(ACTVE_Spline::Draw);
	FVector P0 = Location;
	FVector P1 = Next->Location;
	FVector T0 = Tangent;
	FVector T1 = Next->Tangent;
	FVector Last = Location;
	FLOAT   Dist = Length;
	FLOAT   T    = 0.f;
	while( T<Dist )
	{
		T += 4.f;
		if( T>Dist )
			T = Dist;
		FVector Point = HermiteInterpolation( T/Dist, P0, P1, T0, T1 );
		Viewport->RenDev->Draw3DLine( Frame, FColor(255,255,0).Plane(), 0, Last, Point );
		Last = Point;
	}
	unguard;
}

//
// Keep what the editor shows of a point up to date: the tangent, and the actor
// that moves while the point is selected.
//
void ACTVE_Spline::EditorUpdate( UViewport* Viewport, FSceneNode* Frame )
{
	guard(ACTVE_Spline::EditorUpdate);
	ULevel* Level = XLevel;
	if( bManualTangent )
	{
		if( !TangentActor )
		{
			UClass* TangentClass = (UClass*)UObject::StaticFindObject( NULL, ANY_PACKAGE, TEXT("CTVE_Tangent") );
			if( TangentClass )
				TangentActor = Level->SpawnActor( TangentClass, NAME_None, NULL, NULL, Location + Tangent );
		}
		if( TangentActor )
		{
			if( bSelected && !TangentActor->bSelected )
				TangentActor->Location = Location + Tangent;
			else
				Tangent = TangentActor->Location - Location;
			if( bSelected || TangentActor->bSelected )
			{
				Viewport->RenDev->Draw3DLine( Frame, FColor(255,200,0).Plane(), 0, Location, TangentActor->Location );
				TangentActor->bHiddenEd = 0;
			}
			else TangentActor->bHiddenEd = 1;
		}
	}
	else if( TangentActor )
	{
		Level->DestroyActor( TangentActor );
		TangentActor = NULL;
	}

	// Put back what was moved.
	if( !bSelected )
	{
		Time = 0.f;
		if( MoveActor )
		{
			MoveActor->Location = OriginalMovePos;
			MoveActor->Rotation = OriginalMoveRot;
			MoveActor = NULL;
		}
	}

	// Look like the actor that will move, or like a point.
	ACTVE_Spline* Head = this;
	while( Head->Prev && !Head->bHeadOfChain )
		Head = Head->Prev;
	FLOAT HeadScale = Head->TailScale;
	if( bSelected && MoveActorTag!=NAME_None )
	{
		if( !Mesh )
		{
			for( INT i=0; i<Level->Actors.Num(); i++ )
			{
				AActor* Actor = Level->Actors(i);
				if( Actor && MoveActorTag==Actor->Tag )
				{
					if( Actor->Mesh )
					{
						Mesh      = Actor->Mesh;
						TailScale = DrawScale;
						DrawScale = Actor->DrawScale;
						Style     = Actor->Style;
						DrawType  = DT_Mesh;
					}
					break;
				}
			}
		}
	}
	else
	{
		if( DrawType!=DT_Mesh )
			TailScale = DrawScale;
		if( bHeadOfChain )
		{
			Texture   = HeadTexture;
			DrawScale = TailScale;
		}
		else
		{
			Texture   = TailTexture;
			DrawScale = HeadScale*0.7;
		}
		if( Mesh )
		{
			DrawType = DT_Sprite;
			Style    = STY_Masked;
			Mesh     = NULL;
		}
	}
	unguard;
}

//
// Work out the tangents, lengths and times of a chain, from its head on.
//
void ACTVE_Spline::Compute( UViewport* Viewport, FSceneNode* Frame )
{
	guard(ACTVE_Spline::Compute);
	ACTVE_Spline* Spline = this;
	FLOAT TotalTime = 0.f;
	while( 1 )
	{
		FVector P0, P1, P2;
		if( Spline->Prev && Spline->Interpolation==INT_Spline )
			P0 = Spline->Prev->Location;
		else
			P0 = Spline->Location;
		P1 = Spline->Location;
		if( Spline->Next && Spline->Interpolation==INT_Spline )
			P2 = Spline->Next->Location;
		else
			P2 = Spline->Location;
		if( !Spline->bManualTangent )
			Spline->Tangent = Spline->ComputeHermiteTangent( P0, P1, P2 );
		Spline->Length = Spline->ComputeLength();
		ACTVE_Spline* Following = Spline->Next;
		FLOAT NewSpeed = (Following && Following->bSmoothSpeed) ? (Following->Speed + Spline->Speed)*0.5 : Spline->Speed;
		Spline->AveSpeed = NewSpeed;
		Spline->Duration = Spline->ExtraDuration + Spline->Pause + ((NewSpeed!=0.f && Spline->Length!=0.f) ? Spline->Length/NewSpeed : 0.f);
		Spline->TimeLine = TotalTime;
		TotalTime += Spline->Duration;
		if( !Spline->Next )
			break;
		Spline = Spline->Next;
		if( Spline->bHeadOfChain )
			break;
	}
	MaxTime = TotalTime;
	unguard;
}

//
// Where something is after some time, and how it is turned. Tells if it has come
// to the end.
//
bool ACTVE_Spline::GetData( FLOAT Distance, ACTVE_Spline** Spline, FLOAT& Alpha, FVector& Location, FRotator& Rotation )
{
	guard(ACTVE_Spline::GetData);
	bool bEnd = true;
	ACTVE_Spline* S = this;
	if( Next )
	{
		bEnd = false;
		while( 1 )
		{
			Distance -= S->Duration;
			if( Distance<=0.0 )
				break;
			if( !S->Next )
				break;
			S = S->Next;
			if( S==this )
				bEnd = true;
		}
		FLOAT MoveTime = S->Duration - S->Pause;
		Distance += MoveTime;
		if( Distance<=0.0 )
			Alpha = 0.f;
		else if( !S->Next )
		{
			bEnd  = true;
			Alpha = 0.f;
		}
		else if( S->AveSpeed!=0.f && S->AveSpeed!=S->Speed )
		{
			FLOAT Moved = (S->Next->Speed - S->Speed)*S->AveSpeed*Distance*Distance*0.5/S->Length + Distance*S->Speed;
			Alpha = Clamp( Moved*(Distance/(Moved/S->Length*S->ExtraDuration + Distance))/S->Length, 0.f, 1.f );
		}
		else Alpha = Clamp( Distance/MoveTime, 0.f, 1.f );
	}
	if( S->Focus==FOC_ActorFollow )
	{
		if( !S->FocalActor || S->FocusActorTag!=S->FocalActor->Tag )
		{
			ULevel* Level = XLevel;
			for( INT i=0; i<Level->Actors.Num(); i++ )
			{
				if( Level->Actors(i) && Level->Actors(i)->Tag==S->FocusActorTag )
				{
					S->FocalActor = Level->Actors(i);
					break;
				}
			}
		}
		if( S->FocalActor )
		{
			FVector Follow = S->FocusFollowOffset;
			if( S->bFocusFollowLocal )
				Follow = Follow.TransformVectorBy( GMath.UnitCoords * S->FocalActor->Rotation );
			Location = Follow + (S->FocalActor->Location + S->FocusOffset.TransformVectorBy( GMath.UnitCoords * S->FocalActor->Rotation ));
		}
		else Location = S->Location;
	}
	else
	{
		FVector P0 = S->Location;
		FVector P1 = S->Next ? S->Next->Location : P0;
		FVector T0 = S->Tangent;
		FVector T1 = S->Next ? S->Next->Tangent : T0;
		Location = S->HermiteInterpolation( Alpha, P0, P1, T0, T1 );
	}
	Rotation = S->ComputeRotation( Alpha, Location );
	if( S->Next && S->Next->bSmoothRotate )
	{
		if( S->Focus!=FOC_Actor || S->Next->Focus!=FOC_Actor || S->FocalActor!=S->Next->FocalActor )
			if( S->Focus!=FOC_Spline || S->Next->Focus!=FOC_Spline )
			{
				FRotator NextRotation = S->Next->ComputeRotation( 0.f, S->Next->Location );
				Rotation = C3DInterpolateRotationX( Alpha, Rotation, NextRotation );
			}
	}
	Rotation += LocalRotation;
	*Spline = S;
	return bEnd;
	unguard;
}

//
// Fly the viewport, or the actor that moves, along the spline in the editor.
//
void ACTVE_Spline::InterpolateViewport( UViewport* Viewport, FSceneNode* Frame )
{
	guard(ACTVE_Spline::InterpolateViewport);
	ULevel* Level = XLevel;
	FLOAT DeltaTime;
	if( Viewport->Input->KeyDown(IK_Ctrl) && Viewport->Input->KeyDown(IK_Alt) )
		DeltaTime = 1.f;
	else
	{
		DeltaTime = Viewport->CurrentTime - Viewport->LastUpdateTime;
		Time += DeltaTime;
	}
	ACTVE_Spline* Spline;
	FLOAT         Alpha;
	FVector       NewLocation;
	FRotator      NewRotation;
	if( GetData( Time, &Spline, Alpha, NewLocation, NewRotation ) )
	{
		if( !Spline->Next )
			Time = MaxTime;
		else
			Time -= MaxTime;
	}
	if( !MoveActor && MoveActorTag!=NAME_None )
	{
		for( INT i=0; i<Level->Actors.Num(); i++ )
		{
			if( Level->Actors(i) && MoveActorTag==Level->Actors(i)->Tag )
			{
				MoveActor       = Level->Actors(i);
				OriginalMovePos = Level->Actors(i)->Location;
				OriginalMoveRot = Level->Actors(i)->Rotation;
				break;
			}
		}
	}
	if( MoveActor )
	{
		MoveActor->Location = NewLocation;
		if( Spline->bSmoothRotate )
			MoveActor->Rotation = C3DInterpolateRotationX( Clamp<DOUBLE>(DeltaTime*6.0,0.0,1.0), MoveActor->Rotation, NewRotation );
		else
			MoveActor->Rotation = NewRotation;
	}
	else
	{
		for( INT i=0; i<Level->Actors.Num(); i++ )
		{
			if( Level->Actors(i) && Cast<ACamera>(Level->Actors(i)) && appStricmp(*Level->Actors(i)->Tag,Viewport->GetName())==0 )
			{
				AActor* Actor = Level->Actors(i);
				Actor->Location = NewLocation;
				if( Spline->bSmoothRotate )
					Actor->Rotation = C3DInterpolateRotationX( Clamp<DOUBLE>(DeltaTime*6.0,0.0,1.0), Actor->Rotation, NewRotation );
				else
					Actor->Rotation = NewRotation;
				if( Cast<ACTVE_Director>(Spline) )
				{
					ACTVE_Director* Director     = Cast<ACTVE_Director>( Spline );
					ACTVE_Director* NextDirector = Cast<ACTVE_Director>( Spline->Next );
					Viewport->Actor->FovAngle = (NextDirector ? (NextDirector->FOV - Director->FOV)*Alpha : 0.0) + Director->FOV;
				}
				Cast<APawn>(Actor)->ViewRotation = Actor->Rotation;
				break;
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The splines of a level.
-----------------------------------------------------------------------------*/

//
// Put back what the selected splines have moved.
//
void C3DCleanUpSplines( ULevel* Level )
{
	guard(C3DCleanUpSplines);
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->bSelected && Cast<ACTVE_Spline>(Actor) )
		{
			ACTVE_Spline* Spline = Cast<ACTVE_Spline>( Actor );
			Spline->bSelected = 0;
			Spline->EditorUpdate( NULL, NULL );
			Spline->bSelected = 1;
		}
	}
	unguard;
}

//
// Keep what the editor shows of the splines up to date.
//
void C3DUpdateSplineVisuals( UViewport* Viewport, FSceneNode* Frame )
{
	guard(C3DUpdateSplineVisuals);
	ULevel* Level = Viewport->Actor->XLevel;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Cast<ACTVE_Spline>(Actor) )
			Cast<ACTVE_Spline>(Actor)->EditorUpdate( Viewport, Frame );
	}
	unguard;
}

//
// Keep a commander's time on its spline up to date.
//
void C3DFixupCommander( ACTVE_Spline* Spline, ACTVE_Commander* Commander, INT Unused )
{
	guard(C3DFixupCommander);
	if( Spline )
	{
		if( !Spline->bHeadOfChain )
		{
			while( Spline->Prev && !Spline->bHeadOfChain )
				Spline = Spline->Prev;
			if( Commander->Spline )
				Commander->Spline = Spline;
		}
		if( Commander->Spline && Commander->Spline->Commander!=Commander )
			Commander->Spline = NULL;
		if( Unused && Commander->Closest && Commander->OldStartTime==Commander->StartTime )
		{
			FLOAT Delta = Commander->Closest->TimeLine + Commander->ClosestT - Commander->StartTime;
			Commander->StartTime = Clamp( Delta + Commander->StartTime, 0.f, Spline->MaxTime );
			if( Commander->StopTime>=0.f )
				Commander->StopTime = Clamp( Delta + Commander->StopTime, 0.f, Spline->MaxTime );
		}
		FVector  Location;
		FRotator Rotation;
		Spline->GetData( Commander->StartTime, &Commander->Closest, Commander->ClosestT, Location, Rotation );
		Commander->ClosestT     = Commander->StartTime - Commander->Closest->TimeLine;
		Commander->OldStartTime = Commander->StartTime;
	}
	unguard;
}

//
// Draw the head of an arrow.
//
void C3DDraw3DArrow( FVector Start, FVector End, FPlane Color, UViewport* Viewport, FSceneNode* Frame )
{
	guard(C3DDraw3DArrow);
	FVector Dir    = End - Start;
	FCoords Coords = GMath.UnitCoords / Dir.Rotation();
	Viewport->RenDev->Draw3DLine( Frame, Color, 0, Start, Start - Coords.XAxis*5.f + Coords.YAxis*2.5f );
	Viewport->RenDev->Draw3DLine( Frame, Color, 0, Start, Start - Coords.XAxis*5.f - Coords.YAxis*2.5f );
	Viewport->RenDev->Draw3DLine( Frame, Color, 0, Start, Start - Coords.XAxis*5.f + Coords.ZAxis*2.5f );
	Viewport->RenDev->Draw3DLine( Frame, Color, 0, Start, Start - Coords.XAxis*5.f - Coords.ZAxis*2.5f );
	unguard;
}

//
// Draw the splines of the level, and the commanders along them.
//
void C3DDrawSplinePaths( UViewport* Viewport, FSceneNode* Frame )
{
	guard(C3DDrawSplinePaths);
	ULevel* Level = Viewport->Actor->XLevel;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Cast<ACTVE_Spline>(Actor) )
		{
			ACTVE_Spline* Spline = Cast<ACTVE_Spline>( Actor );
			if( Spline->bHeadOfChain )
			{
				ACTVE_Spline* Head = Spline;
				if( GIsEditor )
					Spline->Compute( Viewport, Frame );
				if( GIsEditor && !Viewport->IsOrtho() )
				{
					if( Spline->bSelected && (Viewport->Actor->ShowFlags & SHOW_PlayerCtrl) )
						Spline->InterpolateViewport( Viewport, Frame );
					else if( Spline->Time!=0.0 )
					{
						Spline->Time = 0.f;
						Viewport->Actor->FovAngle = 90.f;
						for( INT j=0; j<Level->Actors.Num(); j++ )
							if( Cast<ACamera>(Level->Actors(j)) && appStricmp(*Level->Actors(j)->Tag,Viewport->GetName())==0 )
								Cast<APawn>(Level->Actors(j))->ViewRotation.Roll = 0;
					}
				}

				// The path.
				while( Spline->Next )
				{
					if( Head->bSelected || (Head->bShowPaths && (Viewport->Actor->ShowFlags & 0x10000)) )
						Spline->Draw( Viewport, Frame );
					Spline = Spline->Next;
					if( Spline->bHeadOfChain )
						break;
					Spline->bHiddenEd = !Head->bSelected && !Head->bShowPaths;
				}

				// Where something is at each second.
				if( Head->bSelected || (Head->bShowPaths && (Viewport->Actor->ShowFlags & 0x10000)) )
				{
					FLOAT         T = 0.f;
					ACTVE_Spline* S;
					FLOAT         Alpha;
					FVector       Location;
					FRotator      Rotation;
					while( !Head->GetData( T, &S, Alpha, Location, Rotation ) )
					{
						FVector P0 = S->Location;
						FVector P1 = S->Next ? S->Next->Location : P0;
						FVector T0 = S->Tangent;
						FVector T1 = S->Next ? S->Next->Tangent : T0;
						FVector End = S->HermiteInterpolation( Alpha+0.01, P0, P1, T0, T1 );
						C3DDraw3DArrow( Location, End, FPlane(255,255,0,0), Viewport, Frame );
						if( S->bSelected || (S->Next && S->Next->bSelected) )
						{
							End = Location + (GMath.UnitCoords / Rotation).XAxis*8.f;
							Viewport->RenDev->Draw3DLine( Frame, FPlane(255,0,0,0), 0, Location, End );
							C3DDraw3DArrow( End, End + Rotation.Vector(), FPlane(255,0,0,0), Viewport, Frame );
							Viewport->RenDev->Draw3DLine( Frame, FPlane(255,0,0,0), 0, Location, Location + (GMath.UnitCoords / Rotation).ZAxis*5.f );
						}
						T += 1.f;
					}
				}

				// Hide the commanders with the points.
				for( ACTVE_Commander* Commander=Head->Commander; Commander; Commander=Commander->Commander )
				{
					for( ACTVE_Commander* Other=Commander->Next; Other; Other=Other->Next )
						Other->bHiddenEd = !Head->bSelected && !Head->bShowPaths;
					Commander->bHiddenEd = !Head->bSelected && !Head->bShowPaths;
				}
			}
		}
		else if( Cast<ACTVE_Commander>(Actor) )
		{
			ACTVE_Commander* Commander = Cast<ACTVE_Commander>( Actor );
			ACTVE_Spline*    Spline    = Commander->Spline;
			if( Spline )
			{
				while( Commander )
				{
					if( GIsEditor )
						C3DFixupCommander( Spline, Commander, 1 );
					ACTVE_Spline* S;
					FLOAT         Alpha;
					FVector       Location;
					FRotator      Rotation;
					Spline->GetData( Commander->StartTime, &S, Alpha, Location, Rotation );
					if( Commander->bLockToSpline )
						Commander->Location = Location;
					else if( Spline->bSelected || (Viewport->Actor->ShowFlags & 0x10000) )
						Viewport->RenDev->Draw3DLine( Frame, FColor(0,255,0).Plane(), 0, Location, Commander->Location );
					if( (Commander->StopTime!=0.f && Commander->StopTime>Commander->StartTime) || Commander->bOnlyStopWhenSplineEnds )
					{
						FLOAT StopTime;
						if( Commander->bOnlyStopWhenSplineEnds )
							StopTime = Spline->MaxTime;
						else
							StopTime = Commander->StopTime;
						Spline->GetData( StopTime, &S, Alpha, Location, Rotation );
						if( Spline->bSelected || (Viewport->Actor->ShowFlags & 0x10000) )
							Viewport->RenDev->Draw3DLine( Frame, FColor(255,0,0).Plane(), 0, Location, Commander->Location );
					}

					// The others at the same time are put next to it.
					ACTVE_Commander* Other = Commander;
					while( Other->Next )
					{
						Location = Other->Location;
						Other = Other->Next;
						if( Other->bLockToSpline )
							Other->Location = Location + FVector(8,8,8);
					}
					Commander = Commander->Commander;
				}
			}

			// Join those at the same time.
			ACTVE_Commander* First = Cast<ACTVE_Commander>( Actor );
			if( First->Spline || !First->Refs )
			{
				FLOAT Scale = First->DrawScale*0.7;
				for( ACTVE_Commander* Other=First; Other; Other=Other->Next )
				{
					if( Other->Next )
					{
						Other->Next->DrawScale = Scale;
						if( (First->Spline && First->Spline->bSelected) || (Viewport->Actor->ShowFlags & 0x10000) )
							Viewport->RenDev->Draw3DLine( Frame, FColor(200,200,200).Plane(), 0, Other->Location, Other->Next->Location );
					}
				}
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
