/*=============================================================================
	CTVEUnScript.cpp: The Collective's natives of actors.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include <math.h>

// C3DEngine.cpp.
void C3DFromCoords( FCoords& Coords, C3DTRMATRIX& Matrix );
void C3DToCoords( C3DTRMATRIX& Matrix, FCoords& Coords );

// UnScript.cpp.
INT FindCoplanarSurface( UModel* Model, INT iNode, FVector IntersectionPoint, INT Depth );

// Where C3DGetNextClassProps is in its list of classes.
static INT GClassPropsIndex;

IMPLEMENT_CLASS(UCTVE_DllObject);
IMPLEMENT_CLASS(UCTVE_MultiMesh);
IMPLEMENT_CLASS(AEffects);
IMPLEMENT_CLASS(ACTVE_Sprite);
IMPLEMENT_CLASS(ACTVE_Particle);
IMPLEMENT_CLASS(ACTVE_Generator);
IMPLEMENT_CLASS(ACTVE_NavigationAssist);
IMPLEMENT_CLASS(ACTVE_PlayerStart);
IMPLEMENT_CLASS(ACTVE_Camera);
IMPLEMENT_CLASS(ACTVE_BeamFX);
IMPLEMENT_CLASS(ATriggerLight);
IMPLEMENT_CLASS(ASpecialEvent);
IMPLEMENT_CLASS(ACTVE_EXP_Smoke);
IMPLEMENT_CLASS(ACTVE_RenderConstraint);
IMPLEMENT_CLASS(ACTVE_TricorderInfo);

/*-----------------------------------------------------------------------------
	Script tracing.
-----------------------------------------------------------------------------*/

// When the native being run was called, if its object is being traced.
static DOUBLE GExecTime;

// Ends the parameters. Times the native from here.
#undef  P_FINISH
#define P_FINISH \
	Stack.Code++; \
	if( GetFlags() & RF_DebugScript ) \
		GExecTime = appSeconds();

// Logs a native and what it returns.
#define DEBUG_EXEC(func,ret) \
	if( GetFlags() & RF_DebugScript ) \
		debugs( 0, TEXT("** [%.2f][%d] EXEC : %s - %s - %s (%s)"), (appSeconds()-GExecTime)*1000.0, (INT)GTicks, GetName(), *GetStateName(), TEXT(#func), ret );

/*-----------------------------------------------------------------------------
	Sounds and titles.
-----------------------------------------------------------------------------*/

// Lets pawns hear a sound that isn't played.
void AActor::execPlayDummySound( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPlayDummySound);
	P_GET_FLOAT_OPTX(Volume,TransientSoundVolume);
	P_GET_FLOAT_OPTX(Radius,TransientSoundRadius);
	P_FINISH;

	FLOAT RadiusSq = Square( Radius ? Radius : 1600.f );
	for( APawn* P=Level->PawnList; P; P=P->nextPawn )
	{
		if( this!=P && Owner && Owner!=P && P->IsProbing(NAME_HearNoise) )
		{
			FLOAT DistSq = (Location - P->Location).SizeSquared();
			if( DistSq < RadiusSq )
			{
				FLOAT Perceived = DistSq / RadiusSq;
				if( P->HearingThreshold > Perceived )
				{
					if( !GetLevel()->Model->FastLineCheck( P->Location, Location ) )
						Perceived += 0.65;
					if( Perceived < 1.0 )
						P->eventHearNoise( 1.0 - Perceived, this );
				}
			}
		}
	}
	DEBUG_EXEC(execPlayDummySound,TEXT("0"));
	unguardexecSlow;
}

void AActor::execGetMapTitle( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetMapTitle);
	P_FINISH;
	FString Title = GetLevel()->GetLevelInfo()->LevelName;
	*(FString*)Result = Title;
	DEBUG_EXEC(execGetMapTitle,*Title);
	unguard;
}

// A file's name up to its first dot.
const TCHAR* AActor::StripExtension( const TCHAR* Filename )
{
	guard(StripExtension);
	TCHAR* Result = appStaticString1024();
	appStrcpy( Result, Filename );
	for( INT i=0; Result[i]; i++ )
		if( Result[i]=='.' )
			Result[i] = 0;
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	UCTVE_DllObject.
-----------------------------------------------------------------------------*/

// The list's objects are kept once they are deleted, at its tail: a new one
// takes over the last of those, if there is one.
UCTVE_MultiMesh* UCTVE_DllObject::NativeCreate( AActor* Owner )
{
	UCTVE_DllObject* Object;
	if( !Tail )
		Tail = this;
	if( Tail->bDeleted == 1 )
	{
		Object = Tail;
		Object->RemoveFromList();
	}
	else Object = new(Owner)UCTVE_MultiMesh;
	Object->bDeleted = 0;
	NativeAddToHead( Object );
	return (UCTVE_MultiMesh*)Object;
}

void UCTVE_DllObject::AddToTail( UCTVE_DllObject* Object )
{
	Object->Head = this;
	Object->Prev = Tail;
	Object->Next = NULL;
	Tail->Next = Object;
	Tail = Object;
}

void UCTVE_DllObject::RemoveFromList()
{
	Prev->Next = Next;
	if( Next )
		Next->Prev = Prev;
	else
		Head->Tail = Prev;
}

void UCTVE_DllObject::MarkDeleted()
{
	bDeleted = 1;
	if( Next )
	{
		RemoveFromList();
		Head->AddToTail( this );
	}
}

void UCTVE_DllObject::NativeRemove()
{
	RemoveFromList();
}

void UCTVE_DllObject::NativeAddToHead( UCTVE_DllObject* Object )
{
	Object->Head = this;
	Object->Prev = this;
	Object->Next = Next;
	if( !Next )
		Tail = Object;
	else
		Next->Prev = Object;
	Next = Object;
}

/*-----------------------------------------------------------------------------
	Collision.
-----------------------------------------------------------------------------*/

// Gives an actor a new collision cylinder, if it fits where the actor is.
static UBOOL XResizeActor( AActor* Actor, FLOAT NewRadius, FLOAT NewHeight, UBOOL bAlignToFloor, UBOOL bAdjustToFit, UBOOL bAdjustToTop )
{
	guard(XResizeActor);
	FCheckResult Hit(1.0);
	if( Actor->bStatic )
		return 0;
	if( Actor->CollisionRadius==NewRadius && Actor->CollisionHeight==NewHeight )
		return 1;

	FVector NewLocation = Actor->Location;
	FLOAT OldRadius = Actor->CollisionRadius;
	FLOAT OldHeight = Actor->CollisionHeight;
	if( Actor->bCollideActors && Actor->XLevel->Hash )
		Actor->XLevel->Hash->RemoveActor( Actor );
	Actor->CollisionRadius = NewRadius;
	Actor->CollisionHeight = NewHeight;
	if( bAlignToFloor )
		NewLocation.Z += NewHeight - OldHeight;
	if( bAdjustToTop )
		NewLocation.Z -= NewHeight - OldHeight;

	UBOOL Result = 1;
	if( Actor->bCollideWorld || Actor->bCollideWhenPlacing )
	{
		if( bAdjustToFit )
			Result = Actor->XLevel->FindSpot( FVector(NewRadius,NewRadius,NewHeight), NewLocation, 0, 1 );
		else
			Result = Actor->XLevel->SinglePointCheck( Hit, NewLocation, Actor->GetCylinderExtent(), 1, Actor->XLevel->GetLevelInfo(), 0 );
		if( Result )
			Result = !Actor->XLevel->CheckEncroachment( Actor, NewLocation, Actor->Rotation, 1 );
		if( Result )
		{
			Actor->bJustTeleported = 1;
			Actor->Location = NewLocation;
		}
		else
		{
			Actor->CollisionRadius = OldRadius;
			Actor->CollisionHeight = OldHeight;
		}
	}
	if( Actor->bCollideActors && Actor->XLevel->Hash )
		Actor->XLevel->Hash->AddActor( Actor );
	if( Result )
	{
		if( bAlignToFloor || bAdjustToTop )
			Actor->OldLocation = NewLocation;
		Actor->XLevel->SetActorZone( Actor, 0, 0 );
	}
	return Result;
	unguard;
}

void AActor::execResizeActor( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execResizeActor);
	P_GET_FLOAT(NewRadius);
	P_GET_FLOAT(NewHeight);
	P_GET_UBOOL_OPTX(bAlignToFloor,0);
	P_GET_UBOOL_OPTX(bAdjustToFit,0);
	P_GET_UBOOL_OPTX(bAdjustToTop,0);
	P_FINISH;
	*(DWORD*)Result = XResizeActor( this, NewRadius, NewHeight, bAlignToFloor, bAdjustToFit, bAdjustToTop );
	DEBUG_EXEC(execResizeActor,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execPointCheck( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPointCheck);
	P_GET_VECTOR(Pos);
	P_GET_VECTOR_OPTX(Extents,FVector(0,0,0));
	P_FINISH;
	FCheckResult Hit(1.0);
	*(DWORD*)Result = GetLevel()->Model->PointCheck( Hit, NULL, Pos, Extents, 0 );
	DEBUG_EXEC(execPointCheck,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execGetRegion( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGetRegion);
	P_GET_VECTOR(Pos);
	P_GET_STRUCT_REF(FPointRegion,Region);
	P_FINISH;
	*Region = GetLevel()->Model->PointRegion( Level, Pos );
	DEBUG_EXEC(execGetRegion,TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	C3D meshes.
-----------------------------------------------------------------------------*/

void AActor::execC3DIsBoned( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DIsBoned);
	P_FINISH;
	if( !Mesh || !Mesh->C3DMesh )
	{
		Stack.Logf( TEXT("C3DIsBoned: Not a C3D mesh.") );
	}
	else if( Mesh->C3DMesh->Root.Children.Num )
	{
		*(DWORD*)Result = 1;
		return;
	}
	*(DWORD*)Result = 0;
	DEBUG_EXEC(execC3DIsBoned,TEXT("0"));
	unguardexecSlow;
}

void AActor::execC3DDoesBoneExist( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DDoesBoneExist);
	P_GET_NAME(BoneName);
	P_FINISH;
	if( C3DOurMeshState )
	{
		C3DSTRING Name( *BoneName );
		C3DBONESTATE* Bone = C3DOurMeshState->Root.FindBone( Name );
		if( Bone )
		{
			*(DWORD*)Result = 1;
			return;
		}
	}
	*(DWORD*)Result = 0;
	DEBUG_EXEC(execDoesBoneExist,TEXT("0"));
	unguardexecSlow;
}

// The thumb after the one of a bone.
#define NEXT_THUMB \
	if( Bone->Name == "Thumb1-L" ) \
		Name = "Thumb2-L"; \
	else if( Bone->Name == "Thumb2-L" ) \
		Name = "Thumb1-R"; \
	else if( Bone->Name == "Thumb1-R" ) \
		Name = "Thumb2-R"; \
	else if( Bone->Name == "Thumb2-R" ) \
		Name = "Thumb1-L"; \
	Bone = Mesh->C3DMesh->Root.FindBone( Name );

// Turns the mesh's thumbs, and logs the commands that would do so.
void AActor::execC3DThumbDebug( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DThumbDebug);
	P_GET_INT(Action);
	P_FINISH;
	C3DSTRING Name;
	if( !C3DOurMeshState )
		return;

	static C3DBONE* Bone = NULL;
	if( !Bone )
	{
		Name = "Thumb1-L";
		Bone = Mesh->C3DMesh->Root.FindBone( Name );
	}
	switch( Action )
	{
		case 1:
		{
			NEXT_THUMB;
			break;
		}
		case 2:
			Bone->Roll( 5.f );
			break;
		case 3:
			Bone->Roll( -5.f );
			break;
		case 4:
			Bone->Base = C3DRotationY( 5.0*PI/180.0 ) * Bone->Base;
			break;
		case 5:
			Bone->Base = C3DRotationY( -5.0*PI/180.0 ) * Bone->Base;
			break;
		case 6:
			Bone->Base = C3DRotationX( 5.0*PI/180.0 ) * Bone->Base;
			break;
		case 7:
			Bone->Base = C3DRotationX( -5.0*PI/180.0 ) * Bone->Base;
			break;
		case 8:
		{
			C3DVECT3 HPos, HScale, RPos, RScale;
			C3DQUAT HRot, RRot;
			C3DDecompose( Bone->Pose, HPos, HRot, HScale );
			C3DDecompose( Bone->Base, RPos, RRot, RScale );
			Name = "Thumb2-R";
			for( INT i=0; i<4; i++ )
			{
				NEXT_THUMB;
				debugf
				(
					TEXT("#exec MESH C3D_H_BONEADJ MESH= BONE=%s H11=%f H12=%f H13=%f H21=%f H22=%f H23=%f H31=%f H32=%f H33=%f H41=%f H42=%f H43=%f HFLAG=%d"),
					*Bone->Name,
					Bone->Pose.M[0][0], Bone->Pose.M[0][1], Bone->Pose.M[0][2],
					Bone->Pose.M[1][0], Bone->Pose.M[1][1], Bone->Pose.M[1][2],
					Bone->Pose.M[2][0], Bone->Pose.M[2][1], Bone->Pose.M[2][2],
					Bone->Pose.M[3][0], Bone->Pose.M[3][1], Bone->Pose.M[3][2],
					Bone->Pose.Flags
				);
				debugf
				(
					TEXT("#exec MESH C3D_R_BONEADJ MESH= BONE=%s R11=%f R12=%f R13=%f R21=%f R22=%f R23=%f R31=%f R32=%f R33=%f R41=%f R42=%f R43=%f RFLAG=%d"),
					*Bone->Name,
					Bone->Base.M[0][0], Bone->Base.M[0][1], Bone->Base.M[0][2],
					Bone->Base.M[1][0], Bone->Base.M[1][1], Bone->Base.M[1][2],
					Bone->Base.M[2][0], Bone->Base.M[2][1], Bone->Base.M[2][2],
					Bone->Base.M[3][0], Bone->Base.M[3][1], Bone->Base.M[3][2],
					Bone->Base.Flags
				);
			}
			break;
		}
	}
	unguardexecSlow;
}

// Steps through the default actors of every class with a C3D mesh, sorted
// by name. The first call finds them, loading all packages.
void AActor::execC3DGetNextClassProps( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetNextClassProps);
	P_GET_ACTOR_REF(OutActor);
	P_GET_NAME_REF(OutName);
	P_GET_INT(Flags);
	P_FINISH;

	static C3DSARRAY<AActor*> Actors(1000);
	static C3DSARRAY<FName> Names(1000);
	static C3DSARRAY<UClass*> Classes(1000);
	if( !Actors.Num )
	{
		C3DSARRAY<C3DSTRING> Packages(10);
		{
			FString Spec;
			Spec = FString( TEXT("*.u") );
			TArray<FString> Files = GFileManager->FindFiles( *Spec, 1, 0 );
			for( INT i=0; i<Files.Num(); i++ )
			{
				LoadPackage( NULL, *Files(i), LOAD_NoWarn );
				C3DSTRING File( *Files(i) );
				Packages.Add( C3DSTRING(File) );
			}
		}

		INT i;
		for( i=0; i<Packages.Num; i++ )
			Packages[i] = Packages[i].StripExtension();

		for( TObjectIterator<UClass> It; It; ++It )
		{
			UClass* Class = *It;
			if( Class->IsChildOf(AActor::StaticClass()) )
			{
				AActor* Default = (AActor*)Class->GetDefaultObject();
				if( Default->Mesh && Default->Mesh->C3DMesh )
				{
					C3DSTRING Name( Class->GetFullName() );
					Name = Name.Mid( 6, Name.Len() - 6 );
					C3DSTRING Package( Name );
					Package.Resize( Package.FindChar('.') );
					for( i=0; i<Packages.Num; i++ )
					{
						if( Package.EqualsNoCase( Packages[i] ) )
						{
							FName ActorName( *Name );
							Names.Add( ActorName );
							Actors.Add( Default );
							Classes.Add( Class );
						}
					}
				}
			}
		}

		for( i=0; i<Names.Num-1; i++ )
		{
			for( INT j=i+1; j<Names.Num; j++ )
			{
				C3DSTRING A( *Names[i] );
				C3DSTRING B( *Names[j] );
				if( A.CompareNoCase( B ) > 0 )
				{
					FName TempName = Names[i];
					Names[i] = Names[j];
					Names[j] = TempName;
					AActor* TempActor = Actors[i];
					Actors[i] = Actors[j];
					Actors[j] = TempActor;
					UClass* TempClass = Classes[i];
					Classes[i] = Classes[j];
					Classes[j] = TempClass;
				}
			}
		}
		GClassPropsIndex = 0;
		*OutActor = Actors[GClassPropsIndex];
		*OutName = Names[GClassPropsIndex];
		return;
	}
	if( !Flags )
	{
		GClassPropsIndex++;
		if( GClassPropsIndex >= Actors.Num )
			GClassPropsIndex = 0;
	}
	else
	{
		do
		{
			GClassPropsIndex++;
			if( GClassPropsIndex >= Actors.Num )
				GClassPropsIndex = 0;
		} while( !Classes[GClassPropsIndex]->IsChildOf(APawn::StaticClass()) );
	}
	*OutActor = Actors[GClassPropsIndex];
	*OutName = Names[GClassPropsIndex];
	unguardexecSlow;
}

void AActor::execC3DGetBoundingBox( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetBoundingBox);
	P_GET_VECTOR_REF(Min);
	P_GET_VECTOR_REF(Max);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetBoundingBox: This Actor is not a C3D mesh") );
		return;
	}
	Min->X = -C3DOurMeshState->Bounds0.Max.z;
	Min->Y = -C3DOurMeshState->Bounds0.Max.x;
	Min->Z = C3DOurMeshState->Bounds0.Min.y;
	Max->X = -C3DOurMeshState->Bounds0.Min.z;
	Max->Y = -C3DOurMeshState->Bounds0.Min.x;
	Max->Z = C3DOurMeshState->Bounds0.Max.y;
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Geometry.
-----------------------------------------------------------------------------*/

// Finds where a line that starts in water leaves it.
void AActor::execGetWaterLine( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGetWaterLine);
	P_GET_VECTOR(Start);
	P_GET_VECTOR_REF(End);
	P_FINISH;
	do
	{
		FVector Middle = (Start + *End) * 0.5f;
		FPointRegion Region = GetLevel()->Model->PointRegion( Level, Middle );
		if( Region.Zone->bWaterZone )
			Start = Middle;
		else
			*End = Middle;
	} while( (*End - Start).SizeSquared() >= 1.f );
	*End = Start;
	unguardexecSlow;
}

void AActor::execInterpolateRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execInterpolateRotation);
	P_GET_ROTATOR(A);
	P_GET_ROTATOR(B);
	P_GET_FLOAT(Alpha);
	P_FINISH;
	C3DTRMATRIX M;
	C3DQUAT QuatA, QuatB, Quat;
	FCoords Coords = GMath.UnitCoords / A;
	C3DFromCoords( Coords, M );
	QuatA = M;
	Coords = GMath.UnitCoords / B;
	C3DFromCoords( Coords, M );
	QuatB = M;
	QuatB.MakeClosest( QuatA );
	Quat = C3DSlerp( QuatA, QuatB, Alpha );
	Quat.ToMatrix( M );
	C3DToCoords( M, Coords );
	*(FRotator*)Result = Coords.OrthoRotation();
	DEBUG_EXEC(execInterpolateRotation,TEXT("0"));
	unguardexecSlow;
}

// How much of an actor is seen from a place, 0 to 1.
void AActor::execCheckFOV( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execCheckFOV);
	P_GET_VECTOR(Pos);
	P_GET_ROTATOR(Rot);
	P_GET_ACTOR(Target);
	P_GET_FLOAT(Radius);
	P_GET_FLOAT(CosFOV);
	P_GET_VECTOR_REF(BestHitLocation);
	P_GET_UBOOL_OPTX(bCheckExtents,0);
	P_GET_UBOOL_OPTX(bCalcVisible,0);
	P_GET_FLOAT_OPTX(LocationZAdjust,0);
	P_GET_FLOAT_OPTX(HeightAdjust,0);
	P_FINISH;

	FLOAT Visible = 0;
	bool bFound = false;
	FVector TargetLocation = Target->Location;
	TargetLocation.Z += LocationZAdjust;
	FLOAT Height = Target->CollisionHeight + HeightAdjust;
	FVector Dir = TargetLocation - Pos;
	FLOAT Dist = Dir.Size();
	if( Dist < Radius )
	{
		FVector Axis = (GMath.UnitCoords / Rot).XAxis;
		if( ((Dir / Dist) | Axis) > CosFOV )
		{
			FCheckResult Hit(1.0);
			if( !bCalcVisible || (Height <= 10.0 && !bCheckExtents) )
			{
				GetLevel()->SingleLineCheck( Hit, this, TargetLocation, Pos, TRACE_ProjTargets, FVector(0,0,0), 0 );
				if( Hit.Actor == Target )
				{
					*BestHitLocation = TargetLocation;
					*(FLOAT*)Result = 1.0;
					return;
				}
				if( Height <= 10.0 && !bCheckExtents )
				{
					*(FLOAT*)Result = 0;
					return;
				}
			}

			// Several points of the target.
			FVector Step = FVector(0,0,0);
			FLOAT StepZ = 0;
			INT NumX = 1;
			INT NumZ = 1;
			if( Height > 10.0 )
			{
				NumZ = 2;
				FLOAT Offset = Height * 0.9;
				TargetLocation.Z += Offset;
				StepZ = Offset * 2;
			}
			if( bCheckExtents )
			{
				NumX = 2;
				Step = (Axis ^ FVector(0,0,1)) * Target->CollisionRadius * 0.9f;
				TargetLocation += Step;
				Step *= 2;
			}
			for( INT i=0; i<NumZ; i++ )
			{
				for( INT j=0; j<NumX; j++ )
				{
					GetLevel()->SingleLineCheck( Hit, this, TargetLocation, Pos, TRACE_ProjTargets, FVector(0,0,0), 0 );
					if( Hit.Actor == Target )
					{
						if( !bFound )
						{
							bFound = true;
							*BestHitLocation = TargetLocation;
						}
						if( !bCalcVisible )
						{
							*(FLOAT*)Result = 1.0;
							return;
						}
						Visible += 1.0 / (NumX * NumZ);
					}
					TargetLocation -= Step;
				}
				TargetLocation += Step;
				TargetLocation.Z -= StepZ;
			}
		}
	}
	*(FLOAT*)Result = Visible;
	DEBUG_EXEC(execCheckFOV,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Surfaces.
-----------------------------------------------------------------------------*/

// Changes the texture of the surface a line hits, and with bReplaceAllWorld
// that of every surface with the same one.
void AActor::execSetSurfaceTexture( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetSurfaceTexture);
	P_GET_VECTOR(Start);
	P_GET_VECTOR(End);
	P_GET_OBJECT(UTexture,NewTexture);
	P_GET_UBOOL_OPTX(bReplaceAllWorld,0);
	P_GET_INT_OPTX(XORPolyFlags,0);
	P_FINISH;

	FCheckResult Hit(1.0);
	UModel* Model = GetLevel()->Model;
	if( Model->LineCheck( Hit, NULL, End, Start, FVector(0,0,0), TRACE_VisBlocking )==0 && Hit.Item>0 )
	{
		FBspSurf& Surf = Model->Surfs( Model->Nodes(Hit.Item).iSurf );
		FVector SurfNormal = Model->Vectors( Surf.vNormal );
		FVector SurfBase = Model->Points( Surf.pBase );
		INT SurfIndex = FindCoplanarSurface( Model, Hit.Item, FLinePlaneIntersection( Start, End, SurfBase, SurfNormal ), 0 );
		if( SurfIndex >= 0 )
		{
			UTexture* OldTexture = Model->Surfs(SurfIndex).Texture;
			HitTexture = OldTexture;
			if( !OldTexture || OldTexture==NewTexture )
				return;
			if( bReplaceAllWorld )
			{
				for( TArray<AActor*>::TIterator It(GetLevel()->Actors); It; ++It )
				{
					AActor* Actor = *It;
					if( Actor )
					{
						UModel* Brush = Actor->IsA(ALevelInfo::StaticClass()) ? GetLevel()->Model : Actor->Brush;
						if( Brush )
						{
							for( TArray<FBspSurf>::TIterator SurfIt(Brush->Surfs); SurfIt; ++SurfIt )
							{
								if( SurfIt->Texture == OldTexture )
								{
									SurfIt->Texture = NewTexture;
									SurfIt->PolyFlags ^= XORPolyFlags;
								}
							}
							if( Brush->Polys )
								for( TArray<FPoly>::TIterator PolyIt(Brush->Polys->Element); PolyIt; ++PolyIt )
									if( PolyIt->Texture == OldTexture )
										PolyIt->Texture = NewTexture;
						}
					}
				}
				return;
			}
			for( INT iNode=Hit.Item; iNode!=INDEX_NONE; iNode=Model->Nodes(iNode).iPlane )
			{
				FBspSurf& Surf = Model->Surfs( Model->Nodes(iNode).iSurf );
				if( Surf.Texture == OldTexture )
				{
					Surf.Texture = NewTexture;
					Surf.PolyFlags ^= XORPolyFlags;
				}
			}
		}
	}
	DEBUG_EXEC(execSetSurfaceTexture,TEXT("0"));
	unguardexecSlow;
}

void AActor::execGetSurfaceTexture( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGetSurfaceTexture);
	P_GET_VECTOR(Start);
	P_GET_VECTOR(End);
	P_FINISH;

	*(UTexture**)Result = NULL;
	FCheckResult Hit(1.0);
	UModel* Model = GetLevel()->Model;
	if( Model->LineCheck( Hit, NULL, End, Start, FVector(0,0,0), 0 )==0 && Hit.Item>0 )
	{
		FBspSurf& Surf = Model->Surfs( Model->Nodes(Hit.Item).iSurf );
		FVector SurfNormal = Model->Vectors( Surf.vNormal );
		FVector SurfBase = Model->Points( Surf.pBase );
		INT SurfIndex = FindCoplanarSurface( Model, Hit.Item, FLinePlaneIntersection( Start, End, SurfBase, SurfNormal ), 0 );
		if( SurfIndex != INDEX_NONE )
			*(UTexture**)Result = Model->Surfs(SurfIndex).Texture;
	}
	DEBUG_EXEC(execGetSurfaceTexture,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Input, skins and ghosts.
-----------------------------------------------------------------------------*/

void AActor::execIsKeyDown( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execIsKeyDown);
	P_GET_INT(Key);
	P_FINISH;
	UViewport* Viewport = Cast<UViewport>( Level->Player->Player );
	*(DWORD*)Result = Viewport ? Viewport->Input->KeyDown( Key ) : 0;
	DEBUG_EXEC(execIsKeyDown,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

// Takes the mesh's own textures as the skins.
void AActor::execUpdateMultiSkins( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execUpdateMultiSkins);
	P_FINISH;
	if( !Mesh )
		return;
	for( INT i=0; i<Mesh->Textures.Num() && i<8; i++ )
		MultiSkins[i] = Mesh->Textures(i);
	DEBUG_EXEC(execUpdateMultiSkins,TEXT("0"));
	unguardexecSlow;
}

void AActor::execMakeGhost( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execMakeGhost);
	P_GET_UBOOL(bGhost);
	P_FINISH;
	if( bGhost )
		GetLevel()->MakeGhostActor( this );
	else
		GetLevel()->ReviveGhostActor( this );
	DEBUG_EXEC(execMakeGhost,TEXT("0"));
	unguardexecSlow;
}

void AActor::execGetAnimDuration( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGetAnimDuration);
	P_GET_NAME(SequenceName);
	P_FINISH;
	FLOAT Duration = 0;
	if( Mesh && SequenceName!=NAME_None )
	{
		FMeshAnimSeq* Seq = Mesh->GetAnimSeq( SequenceName );
		if( Seq )
			Duration = 1.0 / (Seq->Rate / Seq->NumFrames);
	}
	*(FLOAT*)Result = Duration;
	DEBUG_EXEC(execGetAnimDuration,TEXT("0"));
	unguardexecSlow;
}

void AActor::execScriptTick( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execScriptTick);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;
	Tick( DeltaTime, LEVELTICK_All );
	DEBUG_EXEC(execScriptTick,TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Localization.
-----------------------------------------------------------------------------*/

// Reads the localized properties of the actor from its own section of a file.
void AActor::LocalizeSpecial()
{
	if( TextInfo==TEXT("") || FileName==TEXT("") )
		return;

	UClass* Class = GetClass();
	const TCHAR* Section = *TextInfo;
	FString Name( StripExtension( *FileName ) );
	TCHAR Path[64]=TEXT("..\\int\\");
	if( FileName != TEXT("") )
		appStrcat( Path, *Name );
	for( TFieldIterator<UProperty> It(Class); It; ++It )
	{
		if( It->PropertyFlags & CPF_Localized )
		{
			for( INT i=0; i<It->ArrayDim; i++ )
			{
				TCHAR TempKey[256];
				const TCHAR* KeyName = It->GetName();
				if( It->ArrayDim!=1 )
				{
					appSprintf( TempKey, TEXT("%s[%i]"), It->GetName(), i );
					KeyName = TempKey;
				}
				const TCHAR* LocalizedText = Localize( Section, KeyName, Path, NULL, 1 );
				if( *LocalizedText )
					It->ImportText( LocalizedText, (BYTE*)this + It->Offset + i*It->ElementSize, 0 );
			}
		}
	}
}

// Reads the localized properties of the actor from the sections of its
// localized classes.
void AActor::LocalizeGeneral()
{
	UClass* List[8];
	INT Num = 0;
	UClass* Class;
	for( Class=GetClass(); Class && Num<8; Class=Class->GetSuperClass() )
		if( Class->ClassFlags & CLASS_Localized )
			List[Num++] = Class;
	if( !Num )
		return;
	Num--;
	for( Class=List[Num]; Class; Class=List[Num] )
	{
		const TCHAR* Section = Class->GetName();
		for( TFieldIterator<UProperty> It(Class); It; ++It )
		{
			if( It->PropertyFlags & CPF_Localized )
			{
				for( INT i=0; i<It->ArrayDim; i++ )
				{
					TCHAR TempKey[256];
					const TCHAR* KeyName = It->GetName();
					if( It->ArrayDim!=1 )
					{
						appSprintf( TempKey, TEXT("%s[%i]"), It->GetName(), i );
						KeyName = TempKey;
					}
					const TCHAR* LocalizedText = Localize( Section, KeyName, TEXT("..\\int\\Classes"), NULL, 1 );
					if( *LocalizedText )
						It->ImportText( LocalizedText, (BYTE*)this + It->Offset + i*It->ElementSize, 0 );
				}
			}
		}
		Num--;
		if( Num < 0 )
			break;
	}
}

// Turns an angle to another, the shorter way round.
FLOAT AActor::InterpolateToAngle( FLOAT Current, FLOAT Desired, FLOAT Rate )
{
	if( Current < Desired )
	{
		FLOAT Delta = Desired - Current;
		if( Delta >= Rate && Delta <= 65536.f - Rate )
		{
			if( Delta < 32768.f )
				Desired = Current + Rate;
			else
				Desired = Current - Rate;
		}
	}
	else if( Current > Desired )
	{
		FLOAT Delta = Current - Desired;
		if( Delta >= Rate && Delta <= 65536.f - Rate )
		{
			if( Delta < 32768.f )
				Desired = Current - Rate;
			else
				Desired = Current + Rate;
		}
	}
	return Desired;
}

/*-----------------------------------------------------------------------------
	Ghosts and beams.
-----------------------------------------------------------------------------*/

// Goes through the actors shut down, reviving each.
void AActor::execGhostActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGhostActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_NAME_OPTX(MatchTag,NAME_None);
	P_GET_UBOOL_OPTX(bDontUnghost,0);
	P_FINISH;
	if( MatchTag==NAME_None && !bDontUnghost )
		debugf( TEXT("ERROR: Actor '%s' is iterating over ghost actors without specifying a Tag. All ghosts would have been revived!"), GetName() );
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	*OutActor = NULL;
	PRE_ITERATOR;
		// The last one left the list if it was revived.
		if( *OutActor && !(*OutActor)->bIsGhost )
			iActor--;
		*OutActor = NULL;
		if( MatchTag!=NAME_None || bDontUnghost )
		{
			while( iActor<GetLevel()->Ghosts.Num() && *OutActor==NULL )
			{
				AActor* TestActor = GetLevel()->Ghosts(iActor++);
				if
				(	TestActor
				&&	TestActor->IsA(BaseClass)
				&&	(MatchTag==NAME_None || TestActor->Tag==MatchTag) )
				{
					if( !bDontUnghost )
						GetLevel()->ReviveGhostActor( TestActor );
					*OutActor = TestActor;
				}
			}
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execGhostActors,TEXT("0"));
	unguardexecSlow;
}

// Places and colors the sections of a beam.
void AActor::execUpdateBeamSections( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execUpdateBeamSections);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;
	if( Physics==PHYS_BeamSustain )
	{
		ACTVE_BeamFX* Beam = (ACTVE_BeamFX*)this;
		if( Beam && Beam->MultiMesh )
		{
			Beam->WaveStartOffset -= DeltaTime * Beam->WaveTravelVelocity;
			INT Roll = (INT)(Beam->BeamSectionList[Beam->BeamSectionIndexFirst]->Rotation.Roll + DeltaTime * 25600.0);
			for( INT i=Beam->BeamSectionIndexFirst; i<Beam->BeamSectionIndexLast; i++ )
			{
				Beam->BeamSectionList[i]->Location = Beam->BeamOrigin + i * Beam->BeamSectionAxesX;
				Beam->BeamSectionList[i]->Rotation = Beam->BeamRotation;
				Beam->BeamSectionList[i]->Rotation.Roll = Roll;
				Beam->BeamSectionList[i]->ColorFilter = Beam->BeamSectionColorFilter;
				FLOAT Random = appFrand() * Beam->SectionAxisYZRandomFactor;
				FLOAT Wave = sin( i * Beam->WaveLength * 803.84f + Beam->WaveStartOffset ) * Beam->WaveAmplitude * 0.5;
				Wave = (FLOAT)(Wave + Beam->WaveAmplitude * 0.5) + 1.0;
				Beam->BeamSectionList[i]->AxisScale.X = Beam->SectionAxisScale.X;
				Beam->BeamSectionList[i]->AxisScale.Y = (FLOAT)((Random + Beam->SectionAxisScale.Y) * Wave);
				Beam->BeamSectionList[i]->AxisScale.Z = (FLOAT)((Random + Beam->SectionAxisScale.Z) * Wave);
			}
		}
	}
	DEBUG_EXEC(execUpdateBeamSections,TEXT("0"));
	unguard;
}

/*-----------------------------------------------------------------------------
	Dialogue.
-----------------------------------------------------------------------------*/

void AActor::execStartDialog( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execStartDialog);
	P_GET_STR(Type);
	P_GET_NAME_OPTX(FilterTag,NAME_None);
	P_GET_NAME_OPTX(ListenerTag,NAME_None);
	P_GET_NAME_OPTX(SpeakerTag,NAME_None);
	P_GET_STR_OPTX(LineID,TEXT(""));
	P_FINISH;
	*(INT*)Result = GetLevel()->Dialog.PlayDialog( this, Type, FilterTag, ListenerTag, SpeakerTag, LineID );
	DEBUG_EXEC(execStartDialog,*Type);
	unguard;
}

void AActor::execIsDialogThreadPlaying( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execIsDialogThreadPlaying);
	P_GET_INT(Thread);
	P_FINISH;
	*(DWORD*)Result = GetLevel()->Dialog.IsThreadPlaying( Thread );
	DEBUG_EXEC(execIsDialogThreadPlaying,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguard;
}

void AActor::execTestCondition( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTestCondition);
	P_GET_STR(Condition);
	P_FINISH;
	INT Value = GetLevel()->Dialog.Conditional( this, *Condition );
	if( Value == -1 )
	{
		debugf( TEXT("Test Failed") );
		Value = 0;
	}
	*(INT*)Result = Value;
	DEBUG_EXEC(execTestCondition,*FString::Printf( TEXT("%s - %d"), *Condition, Value ));
	unguardexecSlow;
}

void AActor::execGetDialogueCameraData( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetDialogueCameraData);
	P_GET_VECTOR_REF(Pos);
	P_GET_ROTATOR_REF(Rot);
	P_GET_FLOAT_REF(FOV);
	P_GET_FLOAT_REF(Dist);
	P_FINISH;
	*(DWORD*)Result = GetLevel()->Dialog.GetCameraData( *Pos, *Rot, *FOV, *Dist );
	DEBUG_EXEC(execGetDialogueCameraData,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguard;
}

void AActor::execFindBestDialogLine( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execFindBestDialogLine);
	P_GET_INT_REF(Index);
	P_GET_STR(Type);
	P_GET_NAME_OPTX(FilterTag,NAME_None);
	P_GET_NAME_OPTX(ListenerTag,NAME_None);
	P_GET_NAME_OPTX(SpeakerTag,NAME_None);
	P_GET_STR_OPTX(LineID,TEXT(""));
	P_FINISH;
	FString Field;
	if( GetLevel()->Dialog.MakeField( Field, this, Type, ListenerTag, SpeakerTag, LineID )<4 && FilterTag==NAME_None )
	{
		*Index = -1;
		*(DWORD*)Result = 0;
	}
	else
	{
		INT Found = GetLevel()->Dialog.FindBestDialogLine( *Index, this, Field, FilterTag, 1 );
		*(DWORD*)Result = Found;
	}
	DEBUG_EXEC(execFindBestDialogLine,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguard;
}

void AActor::execIsDialogLineSpecial( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execIsDialogLineSpecial);
	P_GET_INT(Index);
	P_FINISH;
	*(DWORD*)Result = GetLevel()->Dialog.IsShortLine( Index );
	DEBUG_EXEC(execIsDialogLineSpecial,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguard;
}

/*-----------------------------------------------------------------------------
	The engine.
-----------------------------------------------------------------------------*/

void AActor::execFastForward( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execFastForward);
	P_GET_UBOOL(TurnOn);
	P_FINISH;
	UBOOL Old = GetLevel()->Engine->bFastForward;
	GetLevel()->Engine->bFastForward = TurnOn;
	if( TurnOn && GetLevel()->Engine->Audio )
		GetLevel()->Engine->Audio->SetViewport( GetLevel()->Engine->Audio->GetViewport() );
	*(DWORD*)Result = Old;
	DEBUG_EXEC(execFastForward,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguard;
}

// 1: the renderer isn't span based, 2: shadows are projected, 4: decals are drawn.
void AActor::execGetRendererFlags( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetRendererFlags);
	P_FINISH;
	UClient* Client = GetLevel()->Engine->Client;
	*(INT*)Result = (Client->Viewports(0)->RenDev->SpanBased ? 0 : 1) + (Client->ProjectedShadows ? 2 : 0) + (Client->Decals ? 4 : 0);
	unguard;
}

/*-----------------------------------------------------------------------------
	Iterators.
-----------------------------------------------------------------------------*/

void AActor::execAllPathNodes( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execAllPathNodes);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_NAME_OPTX(MatchTag,NAME_None);
	P_FINISH;
	ANavigationPoint* Nav = GetLevel()->GetLevelInfo()->NavigationPointList;
	PRE_ITERATOR;
		*OutActor = NULL;
		while( Nav && *OutActor==NULL )
		{
			if
			(	(!BaseClass || Nav->GetClass()->IsChildOf(BaseClass))
			&&	(MatchTag==NAME_None || Nav->Tag==MatchTag) )
				*OutActor = Nav;
			Nav = Nav->nextNavigationPoint;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execAllPathNodes,TEXT("0"));
	unguardexecSlow;
}

void AActor::execRadiusPathNodes( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execRadiusPathNodes);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT(Radius);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	TArray<FPathNodeEntry>* List = GetLevel()->GetClosestPathNodeList( TraceLocation, Radius );
	INT i=0;
	PRE_ITERATOR;
		*OutActor = NULL;
		INT Num = Min( List->Num(), 8 );
		for( ; i<Num && *OutActor==NULL; i++ )
		{
			ANavigationPoint* Nav = (*List)(i).Node;
			if( (!BaseClass || Nav->GetClass()->IsChildOf(BaseClass)) && (*List)(i).Distance <= Radius )
				*OutActor = Nav;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execRadiusPathNodes,TEXT("0"));
	unguardexecSlow;
}

void AActor::execRadiusVisiblePathNodes( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execRadiusVisiblePathNodes);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT(Radius);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	TArray<FPathNodeEntry>* List = GetLevel()->GetClosestPathNodeList( TraceLocation, Radius );
	INT i=0;
	FCheckResult Hit;
	PRE_ITERATOR;
		*OutActor = NULL;
		INT Num = Min( List->Num(), 8 );
		for( ; i<Num && *OutActor==NULL; i++ )
		{
			ANavigationPoint* Nav = (*List)(i).Node;
			if
			(	(!BaseClass || Nav->GetClass()->IsChildOf(BaseClass))
			&&	(*List)(i).Distance <= Radius
			&&	GetLevel()->SingleLineCheck( Hit, this, Nav->Location, TraceLocation, TRACE_VisBlocking ) )
				*OutActor = Nav;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execRadiusVisiblePathNodes,TEXT("0"));
	unguardexecSlow;
}

void AActor::execAllPawns( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execAllPawns);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_NAME_OPTX(MatchTag,NAME_None);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	APawn* Pawn = GetLevel()->GetLevelInfo()->PawnList;
	PRE_ITERATOR;
		*OutActor = NULL;
		while( Pawn && *OutActor==NULL )
		{
			if
			(	Pawn->IsA(BaseClass)
			&&	(MatchTag==NAME_None || Pawn->Tag==MatchTag) )
				*OutActor = Pawn;
			Pawn = Pawn->nextPawn;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execAllPawns,TEXT("0"));
	unguardexecSlow;
}

void AActor::execRadiusPawns( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execRadiusPawns);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT(Radius);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	APawn* Pawn = GetLevel()->GetLevelInfo()->PawnList;
	PRE_ITERATOR;
		*OutActor = NULL;
		while( Pawn && *OutActor==NULL )
		{
			if
			(	Pawn->IsA(BaseClass)
			&&	(Pawn->Location - TraceLocation).SizeSquared() < Square(Radius + Pawn->CollisionRadius) )
				*OutActor = Pawn;
			Pawn = Pawn->nextPawn;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execRadiusPawns,TEXT("0"));
	unguardexecSlow;
}

// Goes through what a tricorder shows.
void AActor::execTricorderActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTricorderActors);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT(Radius);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	INT iActor=0;
	PRE_ITERATOR;
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	(	TestActor->IsA(ADecoration::StaticClass())
				||	TestActor->IsA(ACTVE_TricorderInfo::StaticClass())
				||	TestActor->IsA(APawn::StaticClass())
				||	TestActor->IsA(AInventory::StaticClass()) )
			&&	(TestActor->Location - TraceLocation).SizeSquared() < Square(Radius + TestActor->CollisionRadius) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execTricorderActors,TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
