/*=============================================================================
	C3DEngine.cpp: what joins Unreal's actors to The Collective's C3D
	library: posing, skinning, inverse kinematics and attachments.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"

// Unreal's units to C3D's radians.
FLOAT C3DUnrealToRadians( INT Angle );

// Between Unreal's world and a mesh's space.
void C3DWldToC3D( const C3DVECT3& In, C3DVECT3& Out, UMesh* Mesh, AActor* Actor );
void C3DC3DToWld( const C3DVECT3& In, C3DVECT3& Out, UMesh* Mesh, AActor* Actor );

// Between Unreal's coordinates and C3D's matrices.
void C3DFromUnreal( FVector& Location, FRotator& Rotation, C3DTRMATRIX& Matrix, UMesh* Mesh, AActor* Actor );
void C3DFromUnreal( FVector& Location, FRotator& Rotation, C3DTRMATRIX& Matrix );
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation );
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation, UMesh* Mesh, AActor* Actor );
void C3DFromCoords( FCoords& Coords, C3DTRMATRIX& Matrix );
void C3DToCoords( C3DTRMATRIX& Matrix, FCoords& Coords );

/*-----------------------------------------------------------------------------
	UC3DMESHSTATE.
-----------------------------------------------------------------------------*/

//
// An IK target in a saved state.
//
inline FArchive& operator<<( FArchive& Ar, C3DIKUNREAL& T )
{
	if( Ar.IsSaving() )
		T.Version = 1;
	Ar << T.Version;
	Ar << T.Chain;
	Ar << T.Mode;
	Ar << T.Target;
	Ar << T.Location;
	Ar << T.Rotation;
	return Ar;
}

//
// Pose the actor, once for each time the level was animated.
//
void AActor::C3DGetActorAnimState()
{
	guard(AActor::C3DGetActorAnimState);
	if( Mesh && Mesh->C3DMesh && C3DOurMeshState->LastUpdate < GetLevel()->AnimTime )
	{
		C3DOurMeshState->LastUpdate = GetLevel()->AnimTime;
		if( !IsA(ACTVE_PlayerPawn::StaticClass()) )
			C3DGetAnimState( this );
		if( IsA(APawn::StaticClass()) && XLevel->GetLevelInfo()->Pauser==TEXT("") )
			Cast<APawn>( this )->eventUpdateHeadAnimation();
		C3DApplyIK( this );
		if( C3DOurMeshState->IKSolved==1 || IsA(ACTVE_PlayerPawn::StaticClass()) )
		{
			appMemset( C3DOurMeshState->FxVerts.Data, 0, C3DOurMeshState->FxVerts.Num * sizeof(C3DVECT3) );
			C3DTRMATRIX Matrix;
			C3DOurMeshState->Mesh->Root.SkinFx( C3DOurMeshState->Root, *C3DOurMeshState, Matrix );
		}
		C3DGetAttachmentsState( this );
		C3DOurMeshState->IKSolved = 0;
	}
	unguard;
}

UC3DMESHSTATE::UC3DMESHSTATE()
{
	Version = 2;
	Unknown1A4 = 0;
	IKUnreal.Init( 5, 0 );
	Unknown1B8 = -1;
	Unknown1CC = 0;
	Unknown1CD = 0;
	LastUpdate = -1000000.0;
	LastRender = -1000000.0;
	Attached = NULL;
}

//
// States without the tag are older ones.
//
void UC3DMESHSTATE::Serialize( FArchive& Ar )
{
	Super::Serialize( Ar );

	enum {STATE_Tag=-8576};
	INT Tag, Pos=0;
	if( Ar.IsSaving() )
	{
		Tag = STATE_Tag;
		Version = 2;
		Ar << Tag;
		Ar << Version;
		INT LibVersion = C3DGlobals.Version;
		Ar << LibVersion;
	}
	else if( Ar.IsLoading() )
	{
		Pos = Ar.Tell();
		Ar << Tag;
		if( Tag == STATE_Tag )
		{
			Ar << Version;
			INT LibVersion;
			Ar << LibVersion;
			Ar.SetLibVersion( LibVersion );
		}
		else
		{
			Version = 1;
			Ar.SetLibVersion( 11 );
		}
	}

	if( Version < 2 )
	{
		Ar.Seek( Pos );
		if( Ar.IsLoading() )
		{
			FName OldName;
			Ar << OldName;
			MeshName = "";
		}
	}
	else
	{
		Ar << MeshName;
		Ar << Unknown1A4;
		Ar << IKUnreal;
		Ar << Unknown1B8;
	}
	Ar << *(C3DMESHSTATE*)this;
}
IMPLEMENT_CLASS(UC3DMESHSTATE);

/*-----------------------------------------------------------------------------
	Alternative meshes.
-----------------------------------------------------------------------------*/

//
// Find an animation by its name in a mesh or the meshes it borrows from.
//
ENGINE_API bool C3DFindAnimation( UMesh* Mesh, C3DSTRING& Name, INT& Anim, INT& Alt, UMesh*& AnimMesh )
{
	guard(C3DFindAnimation);
	AnimMesh = Mesh;
	Alt = 0;
	Anim = AnimMesh->C3DMesh->FindAnimNoCase( Name );
	if( Anim == -1 )
	{
		for( INT i=0; i<Mesh->C3DMesh->AltMeshes.Num && Anim==-1; i++ )
		{
			AnimMesh = (UMesh*)Mesh->C3DMesh->AltMeshes[i].Unknown08;
			Anim = AnimMesh->C3DMesh->FindAnimNoCase( Name );
			if( Anim != -1 )
			{
				Alt = i + 1;
				break;
			}
		}
	}
	if( Anim != -1 )
		return true;
	else
		return false;
	unguard;
}

//
// Load the meshes a mesh borrows animations from.
//
ENGINE_API void C3DSetupAltMeshPointers( C3DMESH& Mesh )
{
	guard(C3DSetupAltMeshPointers);
	for( INT i=0; i<Mesh.AltMeshes.Num; i++ )
	{
		UMesh* AltMesh = LoadObject<UMesh>( NULL, *Mesh.AltMeshes[i].Name, NULL, LOAD_NoWarn, NULL );
		if( AltMesh && AltMesh->C3DMesh )
		{
			Mesh.AltMeshes[i].Unknown08 = AltMesh;
			Mesh.AltMeshes[i].Mesh = AltMesh->C3DMesh;
		}
		else appThrowf( TEXT("ERROR - Couldn't find AltMesh '%s', or mesh is not a C3DMesh."), *Mesh.AltMeshes[i].Name );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Mesh states.
-----------------------------------------------------------------------------*/

//
// Make an actor's mesh state fit its mesh: what still applies of a state
// loaded or made for an earlier mesh stays.
//
ENGINE_API void C3DValidateMeshState( AActor* Actor )
{
	guard(C3DValidateMeshState);
	INT i;
	check(!Actor->bDeleteMe);

	C3DSetupAltMeshPointers( *Actor->Mesh->C3DMesh );
	if( !Actor->C3DOurMeshState )
	{
		UClass* StateClass = FindObject<UClass>( ANY_PACKAGE, TEXT("C3DMESHSTATE") );
		UObject* Default = StateClass->GetDefaultObject();
		Actor->C3DOurMeshState = (UC3DMESHSTATE*)UObject::StaticConstructObject( StateClass, Actor, NAME_None, 0, Default );
		if( !Actor->C3DOurMeshState )
			appThrowf( TEXT("ERROR - Failed to allocate a new C3DMeshState in C3DValidateMeshState") );
	}
	Actor->C3DOurMeshState->Attached = Actor;

	// Was it another mesh's?
	if( !(Actor->C3DOurMeshState->MeshName == "") && !(Actor->C3DOurMeshState->MeshName == appToAnsi(Actor->Mesh->GetName())) )
	{
		GWarn->Logf( TEXT("MeshState for '%s' was initialised for a different Mesh than the one currently being referenced."), Actor->GetFullName() );
		GWarn->Logf( TEXT("This actor may have been switched to use a different Mesh or the name of the Mesh changed.") );
		GWarn->Logf( TEXT("Clearing all serialized info in this MeshState.") );
		Actor->C3DOurMeshState->Clear();
		((C3DMESHSTATE*)Actor->C3DOurMeshState)->Empty();
	}

	// The mesh, its bones and effect vertices.
	Actor->C3DOurMeshState->MeshName = appToAnsi(Actor->Mesh->GetName());
	Actor->C3DOurMeshState->Mesh = Actor->Mesh->C3DMesh;
	Actor->C3DOurMeshState->Root.Reset();
	Actor->C3DOurMeshState->Root.SetBone( &Actor->C3DOurMeshState->Mesh->Root );
	Actor->C3DOurMeshState->Verts.Empty();
	Actor->C3DOurMeshState->FxVerts.Empty();
	Actor->C3DOurMeshState->FxVerts.Init( 10, Actor->C3DOurMeshState->Mesh->FxVerts.Num );
	Actor->C3DOurMeshState->Bounds0.Reset();
	Actor->C3DOurMeshState->Bounds1 = Actor->C3DOurMeshState->Bounds0;
	Actor->C3DOurMeshState->Bounds2 = Actor->C3DOurMeshState->Bounds0;

	// Animation groups.
	if( Actor->C3DOurMeshState->Groups.Num )
	{
		C3DSARRAY<C3DANIMGROUPSTATE> Groups;
		INT Num = Actor->Mesh->C3DMesh->Groups.Num;
		if( Actor->C3DOurMeshState->Groups.Num > Num )
			Num = Actor->C3DOurMeshState->Groups.Num;
		Groups.Init( 10, Num );
		for( i=0; i<Actor->Mesh->C3DMesh->Groups.Num; i++ )
			Groups[i].GroupName = Actor->Mesh->C3DMesh->Groups[i].Name;

		// Those of the same name go on, if their animation is still there.
		for( i=0; i<Actor->C3DOurMeshState->Groups.Num; i++ )
		{
			for( INT j=0; j<Actor->Mesh->C3DMesh->Groups.Num; j++ )
			{
				if( Actor->C3DOurMeshState->Groups[i].GroupName == Groups[j].GroupName )
				{
					C3DSTRING Name = Actor->C3DOurMeshState->Groups[i].Name;
					INT Anim, Alt;
					UMesh* AnimMesh = NULL;
					if( C3DFindAnimation( Actor->Mesh, Name, Anim, Alt, AnimMesh ) )
					{
						Actor->C3DOurMeshState->Groups[i].Alt = Alt;
						Actor->C3DOurMeshState->Groups[i].Anim = Anim;
						Groups[j] = Actor->C3DOurMeshState->Groups[i];
					}
				}
			}
		}
		for( i=Actor->Mesh->C3DMesh->Groups.Num; i<Actor->C3DOurMeshState->Groups.Num; i++ )
			Groups[i] = Actor->C3DOurMeshState->Groups[i];
		Actor->C3DOurMeshState->Groups = Groups;

		// The bones they turn.
		for( i=0; i<Actor->C3DOurMeshState->Groups.Num; i++ )
			if( !(Actor->C3DOurMeshState->Groups[i].Unknown5C == "") )
				Actor->C3DOurMeshState->Groups[i].Target = Actor->C3DOurMeshState->Root.FindBone( Actor->C3DOurMeshState->Groups[i].Unknown5C );
	}
	else
	{
		Actor->C3DOurMeshState->Groups.Init( 10, Actor->C3DOurMeshState->Mesh->Groups.Num );
		for( i=0; i<Actor->Mesh->C3DMesh->Groups.Num; i++ )
			Actor->C3DOurMeshState->Groups[i].GroupName = Actor->C3DOurMeshState->Mesh->Groups[i].Name;
	}

	// A target for each IK chain of the mesh and those it borrows from.
	if( Actor->C3DOurMeshState->IKTargets.Num )
	{
		C3DSARRAY<C3DIKTARGET> Targets;
		INT Num = Actor->C3DOurMeshState->Mesh->IKChains.Num;
		for( i=0; i<Actor->C3DOurMeshState->Mesh->AltMeshes.Num; i++ )
			Num += Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains.Num;
		Targets.Init( 10, Num );
		for( i=0; i<Actor->C3DOurMeshState->Mesh->IKChains.Num; i++ )
		{
			Targets[i].Name = Actor->C3DOurMeshState->Mesh->IKChains[i].Name;
			Targets[i].Mesh = Actor->C3DOurMeshState->Mesh;
			Targets[i].Chain = i;
		}
		INT n = Actor->C3DOurMeshState->Mesh->IKChains.Num;
		for( i=0; i<Actor->C3DOurMeshState->Mesh->AltMeshes.Num; i++ )
		{
			for( INT j=0; j<Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains.Num; j++ )
			{
				Targets[n].Chain = j;
				Targets[n].Mesh = Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh;
				Targets[n++].Name = Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains[j].Name;
			}
		}
		for( i=0; i<Actor->C3DOurMeshState->IKTargets.Num; i++ )
		{
			for( INT j=0; j<Targets.Num; j++ )
			{
				if( Actor->C3DOurMeshState->IKTargets[i].Name == Targets[j].Name )
				{
					Targets[j].Active = Actor->C3DOurMeshState->IKTargets[i].Active;
					Targets[j].Reset = Actor->C3DOurMeshState->IKTargets[i].Reset;
					Targets[j].Mode = Actor->C3DOurMeshState->IKTargets[i].Mode;
					Targets[j].Matrix = Actor->C3DOurMeshState->IKTargets[i].Matrix;
					Targets[j].Weight = Actor->C3DOurMeshState->IKTargets[i].Weight;
				}
			}
		}
		Actor->C3DOurMeshState->IKTargets = Targets;
	}
	else
	{
		INT Num = Actor->C3DOurMeshState->Mesh->IKChains.Num;
		for( i=0; i<Actor->C3DOurMeshState->Mesh->AltMeshes.Num; i++ )
			Num += Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains.Num;
		Actor->C3DOurMeshState->IKTargets.Init( 10, Num );
		for( i=0; i<Actor->C3DOurMeshState->Mesh->IKChains.Num; i++ )
		{
			Actor->C3DOurMeshState->IKTargets[i].Name = Actor->C3DOurMeshState->Mesh->IKChains[i].Name;
			Actor->C3DOurMeshState->IKTargets[i].Mesh = Actor->C3DOurMeshState->Mesh;
			Actor->C3DOurMeshState->IKTargets[i].Chain = i;
		}
		INT n = Actor->C3DOurMeshState->Mesh->IKChains.Num;
		for( i=0; i<Actor->C3DOurMeshState->Mesh->AltMeshes.Num; i++ )
		{
			for( INT j=0; j<Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains.Num; j++ )
			{
				Actor->C3DOurMeshState->IKTargets[n].Chain = j;
				Actor->C3DOurMeshState->IKTargets[n].Mesh = Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh;
				Actor->C3DOurMeshState->IKTargets[n++].Name = Actor->C3DOurMeshState->Mesh->AltMeshes[i].Mesh->IKChains[j].Name;
			}
		}
	}

	// Attachments whose actor or points are gone go too.
	for( i=0; i<Actor->C3DOurMeshState->Attachments.Num; i++ )
	{
		AActor* Other = FindObject<AActor>( ANY_PACKAGE, appFromAnsi(*Actor->C3DOurMeshState->Attachments.Data[i].Name) );
		if( !Other )
		{
			Actor->C3DOurMeshState->Attachments.Remove( i );
			i--;
			continue;
		}
		Actor->C3DOurMeshState->Attachments.Data[i].Other = Other->C3DOurMeshState;

		INT j;
		for( j=0; j<Actor->Mesh->C3DMesh->AttachPts.Num; j++ )
			if( Actor->C3DOurMeshState->Attachments.Data[i].Point == Actor->Mesh->C3DMesh->AttachPts[j].Name )
				break;
		if( j == Actor->Mesh->C3DMesh->AttachPts.Num )
		{
			Actor->C3DOurMeshState->Attachments.Remove( i );
			i--;
			continue;
		}

		for( j=0; j<Other->Mesh->C3DMesh->AttachPts.Num; j++ )
			if( Actor->C3DOurMeshState->Attachments.Data[i].OtherPoint == Other->Mesh->C3DMesh->AttachPts[j].Name )
				break;
		if( j == Other->Mesh->C3DMesh->AttachPts.Num )
		{
			Actor->C3DOurMeshState->Attachments.Remove( i );
			i--;
			continue;
		}
	}

	// The actor's name.
	if( !(Actor->C3DOurMeshState->C3DMESHSTATE::Name == "") )
	{
		if( !(Actor->C3DOurMeshState->C3DMESHSTATE::Name == appToAnsi(Actor->GetName())) )
		{
			GWarn->Logf( TEXT("MeshState for '%s' was initialised for a different named actor than the one currently being referenced."), appToAnsi(Actor->GetName()) );
			GWarn->Logf( TEXT("This should not happen.") );
		}
	}
	Actor->C3DOurMeshState->C3DMESHSTATE::Name = appToAnsi(Actor->GetName());
	Actor->C3DOurMeshState->AnimEnd = (C3DANIMENDFUNC)C3DAnimEndCallBack;
	Actor->C3DOurMeshState->Unknown0D0 = 0;
	Actor->C3DOurMeshState->Unknown0CC = 0;
	if( Actor->C3DOurMeshState->Unknown1A4 && Actor->C3DOurMeshState->Unknown1A4 >= Actor->C3DOurMeshState->Mesh->Groups.Num )
		Actor->C3DOurMeshState->Unknown1A4 = 0;

	// The game's IK targets, as long as their chain and actor are there.
	for( i=0; i<Actor->C3DOurMeshState->IKUnreal.Num; i++ )
	{
		INT j;
		for( j=0; j<Actor->C3DOurMeshState->IKTargets.Num; j++ )
			if( Actor->C3DOurMeshState->IKTargets[j].Name == Actor->C3DOurMeshState->IKUnreal[i].Chain )
				break;
		if( j == Actor->C3DOurMeshState->IKTargets.Num )
		{
			Actor->C3DOurMeshState->IKUnreal.Remove( i );
			i--;
		}
		else
		{
			Actor->C3DOurMeshState->IKUnreal[i].Index = j;
			if( !(Actor->C3DOurMeshState->IKUnreal[i].Target == "") )
			{
				AActor* Target = FindObject<AActor>( ANY_PACKAGE, appFromAnsi(*Actor->C3DOurMeshState->IKUnreal[i].Target) );
				if( !Target )
				{
					Actor->C3DOurMeshState->IKUnreal.Remove( i );
					i--;
				}
				else
					Actor->C3DOurMeshState->IKUnreal[i].TargetActor = Target;
			}
		}
	}
	if( Actor->C3DOurMeshState->Unknown1B8!=-1 && Actor->C3DOurMeshState->Unknown1B8 >= Actor->C3DOurMeshState->Mesh->AnimInfos.Num )
		Actor->C3DOurMeshState->Unknown1B8 = -1;
	C3DGetAnimState( Actor );

	// Bounds from the first frame of the first animation.
	Actor->C3DOurMeshState->Verts.Init( 1, Actor->Mesh->C3DMesh->Unknown008 );
	INT MeshKeys, BoneKeys, SkinKeys;
	Actor->Mesh->C3DMesh->GetAnimKeyCounts( MeshKeys, BoneKeys, SkinKeys, 0 );
	Actor->C3DOurMeshState->Groups[0].Name = Actor->Mesh->C3DMesh->AnimInfos[0].Name;
	Actor->C3DOurMeshState->Groups[0].Anim = 0;
	Actor->C3DOurMeshState->Groups[0].Frame = 0.f;
	if( MeshKeys )
		Actor->C3DOurMeshState->Groups[0].Type = 2;
	else
		Actor->C3DOurMeshState->Groups[0].Type = 1;
	Actor->C3DOurMeshState->Animate();
	Actor->C3DOurMeshState->Skin();
	if( Actor->C3DOurMeshState->Groups[0].Type == 2 )
		Actor->C3DOurMeshState->Bounds0.Scale( Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.25 );
	Actor->C3DOurMeshState->Bounds1 = Actor->C3DOurMeshState->Bounds0;
	Actor->C3DOurMeshState->Bounds2 = Actor->C3DOurMeshState->Bounds0;
	Actor->C3DOurMeshState->Verts.Empty();
	Actor->C3DOurMeshState->Unknown1CC = 1;

	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

//
// Start an actor's mesh state again if the actor has another mesh now.
//
ENGINE_API void C3DReinitialiseIfNecessary( AActor* Actor )
{
	guard(C3DReinitialiseIfNecessary);
	check(!Actor->bDeleteMe);
	if( !Actor->C3DOurMeshState || !(Actor->C3DOurMeshState->MeshName == Actor->Mesh->GetName()) )
	{
		C3DSetupAltMeshPointers( *Actor->Mesh->C3DMesh );
		if( !Actor->C3DOurMeshState )
		{
			UClass* StateClass = FindObject<UClass>( ANY_PACKAGE, TEXT("C3DMESHSTATE") );
			UObject* Default = StateClass->GetDefaultObject();
			Actor->C3DOurMeshState = (UC3DMESHSTATE*)UObject::StaticConstructObject( StateClass, Actor, NAME_None, 0, Default );
			if( !Actor->C3DOurMeshState )
				appThrowf( TEXT("ERROR - Failed to allocate a new C3DMeshState in C3DValidateMeshState") );
		}
		Actor->C3DOurMeshState->Unknown1CD = 0;
		Actor->C3DOurMeshState->MeshName = appToAnsi(Actor->Mesh->GetName());
		Actor->C3DOurMeshState->C3DMESHSTATE::Name = appToAnsi(Actor->GetName());
		Actor->C3DOurMeshState->AnimEnd = (C3DANIMENDFUNC)C3DAnimEndCallBack;
		Actor->C3DOurMeshState->SetMesh( Actor->Mesh->C3DMesh );
		C3DGetAnimState( Actor );

		// Bounds.
		INT MeshKeys, BoneKeys, SkinKeys;
		Actor->Mesh->C3DMesh->GetAnimKeyCounts( MeshKeys, BoneKeys, SkinKeys, 0 );
		if( MeshKeys )
			Actor->C3DOurMeshState->Groups[0].Type = 2;
		else
			Actor->C3DOurMeshState->Groups[0].Type = 1;
		Actor->C3DOurMeshState->Animate();
		Actor->C3DOurMeshState->Skin();
		if( Actor->C3DOurMeshState->Groups[0].Type == 2 )
			Actor->C3DOurMeshState->Bounds0.Scale( Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.25 );
		Actor->C3DOurMeshState->Bounds1 = Actor->C3DOurMeshState->Bounds0;
		Actor->C3DOurMeshState->Bounds2 = Actor->C3DOurMeshState->Bounds0;
	}
	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

//
// Set the first group to the actor's animation and pose the bones.
//
ENGINE_API void C3DGetAnimState( AActor* Actor )
{
	guard(C3DGetAnimState);
	check(!Actor->bDeleteMe);

	// The animation.
	UC3DMESHSTATE* State = Actor->C3DOurMeshState;
	C3DANIMGROUPSTATE OldGroup = State->Groups[0];
	UMesh* Mesh = Actor->Mesh;
	UMesh* AnimMesh = NULL;
	INT Anim, Alt;
	C3DSTRING Name( appToAnsi(*Actor->AnimSequence) );
	if( !C3DFindAnimation( Mesh, Name, Anim, Alt, AnimMesh ) )
	{
		AnimMesh = Mesh;
		Alt = 0;
		Anim = 0;
	}
	State->Groups[0].Alt = Alt;
	State->Groups[0].Name = AnimMesh->C3DMesh->AnimInfos[Anim].Name;
	State->Groups[0].Anim = Anim;

	// How long it is.
	FLOAT Length = AnimMesh->C3DMesh->AnimInfos[Anim].Rate;
	INT NumFrames = (INT)((FLOAT)(AnimMesh->C3DMesh->AnimInfos[Anim].Rate*30.f) + 0.5f);
	if( !NumFrames )
		NumFrames = 1;
	INT MeshKeys, BoneKeys, SkinKeys;
	AnimMesh->C3DMesh->GetAnimKeyCounts( MeshKeys, BoneKeys, SkinKeys, Anim );

	// Vertices or bones.
	if( Actor->AnimType == 0 )
	{
		if( MeshKeys )
			State->Groups[0].Type = 2;
		else
			State->Groups[0].Type = 1;
	}
	else if( Actor->AnimType == 1 )
		State->Groups[0].Type = 2;
	else
		State->Groups[0].Type = 1;

	if( Actor->AnimFrame < 0.0 )
	{
		// Tweening.
		if( State->Unknown1CD )
		{
			if( State->Unknown1B8 == -1 )
			{
				State->Unknown1B8 = Actor->AnimSequence.GetIndex();
			}
			else if( Actor->AnimSequence.GetIndex() != State->Unknown1B8 )
			{
				State->Groups[0].BlendFrame = 0.f;
				State->Unknown1B8 = Actor->AnimSequence.GetIndex();
			}
			State->Groups[0].Mode = C3DGROUP_BlendHold;
			State->Groups[0].BlendEnd = 1.0 / (NumFrames * Actor->TweenRate);
			State->Groups[0].BlendStart = State->Groups[0].BlendFrame;
			State->Groups[0].BlendFrame = (NumFrames * Actor->AnimFrame + 1.f) / (NumFrames * Actor->TweenRate);
			State->Groups[0].Frame = Length * Actor->TweenAnimFrame;
		}
		else
		{
			State->Groups[0].Mode = C3DGROUP_Playing;
			State->Groups[0].Frame = Length * Actor->TweenAnimFrame;
			State->Groups[0].BlendFrame = 0.f;
			State->Groups[0].BlendStart = 0.f;
		}
	}
	else
	{
		State->Unknown1B8 = -1;
		State->Groups[0].Mode = C3DGROUP_Playing;
		State->Groups[0].Frame = Length * Actor->AnimFrame;
		State->Groups[0].BlendFrame = 0.f;
		State->Groups[0].BlendStart = 0.f;
	}

	// Blending from bones to vertices starts from the bones' vertices.
	if( State->Groups[0].Mode == C3DGROUP_BlendHold )
	{
		if( State->Groups[0].Type==2 && OldGroup.Type==1 )
		{
			C3DANIMGROUPSTATE NewGroup = State->Groups[0];
			State->Groups[0] = OldGroup;
			State->Animate();
			State->Skin();
			State->Groups[0] = NewGroup;
			for( INT i=0; i<State->Verts.Num; i++ )
			{
				State->Verts[i].x *= 8.f / Mesh->C3DMesh->Scale;
				State->Verts[i].y *= 8.f / Mesh->C3DMesh->Scale;
				State->Verts[i].z *= 4.f / Mesh->C3DMesh->Scale;
			}
		}
		else if( State->Groups[0].Type==1 && OldGroup.Type==2 )
			State->Groups[0].Unknown40 = 1;
	}
	if( State->Groups[0].Mode!=C3DGROUP_BlendHold || State->Groups[0].Type!=1 )
		State->Groups[0].Unknown40 = 0;
	State->Animate();

	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

//
// Set up an actor's C3D mesh the first time it is needed.
//
void C3DActorInit( AActor* Actor )
{
	guard(C3DActorInit);
	check(!Actor->bDeleteMe);
	if( Actor->Mesh && Actor->Mesh->bC3D && Actor->C3DOurMeshState && !Actor->C3DOurMeshState->Unknown1CC )
	{
		C3DValidateMeshState( Actor );
		if( !Actor->MultiSkins[0] )
			for( INT i=0; i<Actor->Mesh->Textures.Num() && i<8; i++ )
				Actor->MultiSkins[i] = Actor->Mesh->Textures(i);

		// Bounds from the first frame of the first animation.
		Actor->C3DOurMeshState->Verts.Init( 1, Actor->Mesh->C3DMesh->Unknown008 );
		INT MeshKeys, BoneKeys, SkinKeys;
		Actor->Mesh->C3DMesh->GetAnimKeyCounts( MeshKeys, BoneKeys, SkinKeys, 0 );
		Actor->C3DOurMeshState->Groups[0].Name = Actor->Mesh->C3DMesh->AnimInfos[0].Name;
		Actor->C3DOurMeshState->Groups[0].Anim = 0;
		Actor->C3DOurMeshState->Groups[0].Frame = 0.f;
		if( MeshKeys )
			Actor->C3DOurMeshState->Groups[0].Type = 2;
		else
			Actor->C3DOurMeshState->Groups[0].Type = 1;
		Actor->C3DOurMeshState->Animate();
		Actor->C3DOurMeshState->Skin();
		if( Actor->C3DOurMeshState->Groups[0].Type == 2 )
			Actor->C3DOurMeshState->Bounds0.Scale( Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.125, Actor->C3DOurMeshState->Mesh->Scale*0.25 );
		Actor->C3DOurMeshState->Bounds1 = Actor->C3DOurMeshState->Bounds0;
		Actor->C3DOurMeshState->Bounds2 = Actor->C3DOurMeshState->Bounds0;
		Actor->C3DOurMeshState->Verts.Empty();
	}
	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

/*-----------------------------------------------------------------------------
	Inverse kinematics and attachments.
-----------------------------------------------------------------------------*/

//
// Set a vector's components.
//
inline void C3DSet( C3DVECT3& V, FLOAT X, FLOAT Y, FLOAT Z )
{
	V.x = X;
	V.y = Y;
	V.z = Z;
}

//
// Move the mesh's IK chains to the game's targets.
//
ENGINE_API void C3DApplyIK( AActor* Actor )
{
	guard(C3DApplyIK);
	for( INT i=0; i<Actor->C3DOurMeshState->IKUnreal.Num; i++ )
	{
		INT Index = Actor->C3DOurMeshState->IKUnreal[i].Index;
		if( Actor->C3DOurMeshState->IKTargets[Index].Mode == 0 )
		{
			// A location, in the target actor's coordinates if there is one.
			C3DVECT3 Pos;
			if( Actor->C3DOurMeshState->IKUnreal[i].Mode == 1 )
			{
				FCoords Coords = GMath.UnitCoords / Actor->C3DOurMeshState->IKUnreal[i].TargetActor->Rotation;
				FVector V = Actor->C3DOurMeshState->IKUnreal[i].TargetActor->Location
				+	Coords.XAxis * Actor->C3DOurMeshState->IKUnreal[i].Location.X
				+	Coords.YAxis * Actor->C3DOurMeshState->IKUnreal[i].Location.Y
				+	Coords.ZAxis * Actor->C3DOurMeshState->IKUnreal[i].Location.Z;
				Pos.x = V.X;
				Pos.y = V.Y;
				Pos.z = V.Z;
			}
			else if( Actor->C3DOurMeshState->IKUnreal[i].Mode == 0 )
			{
				C3DSet( Pos, Actor->C3DOurMeshState->IKUnreal[i].Location.X, Actor->C3DOurMeshState->IKUnreal[i].Location.Y, Actor->C3DOurMeshState->IKUnreal[i].Location.Z );
			}
			C3DWldToC3D( Pos, Pos, Actor->Mesh, Actor );
			Actor->C3DOurMeshState->IKTargets[Index].Matrix.SetTranslation( Pos );
		}
		else if( Actor->C3DOurMeshState->IKTargets[Index].Mode == 1 )
		{
			// A rotation, added to the target actor's if there is one.
			FRotator Rotation;
			if( Actor->C3DOurMeshState->IKUnreal[i].Mode == 1 )
				Rotation = Actor->C3DOurMeshState->IKUnreal[i].TargetActor->Rotation;
			else if( Actor->C3DOurMeshState->IKUnreal[i].Mode == 0 )
				Rotation = Actor->C3DOurMeshState->IKUnreal[i].Rotation;

			C3DTRMATRIX Matrix;
			FVector Unit( 1, 1, 1 );
			C3DFromUnreal( Unit, Rotation, Matrix, Actor->Mesh, Actor );
			if( Actor->C3DOurMeshState->IKUnreal[i].Mode == 1 )
			{
				FCoords Coords = GMath.UnitCoords / Actor->C3DOurMeshState->IKUnreal[i].Rotation;
				C3DTRMATRIX Offset;
				C3DFromCoords( Coords, Offset );
				Matrix = Offset * Matrix;
			}
			Actor->C3DOurMeshState->IKTargets[Index].Matrix = Matrix;
		}
	}
	Actor->C3DOurMeshState->SolveIK();
	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

//
// Move the attached actors along.
//
ENGINE_API void C3DGetAttachmentsState( AActor* Actor )
{
	guard(C3DGetAttachmentsState);
	Actor->C3DOurMeshState->UpdateAttachments();
	for( INT i=0; i<Actor->C3DOurMeshState->Attachments.Num; i++ )
	{
		FVector Location;
		FRotator Rotation;
		C3DToUnreal( Actor->C3DOurMeshState->Attachments[i].Matrix, Location, Rotation, Actor->Mesh, Actor );
		// The same lookup as C3DAnimEndCallBack's, then a second test of the
		// result (the optimizer threads both tests into one).
		AActor* Other = ((UC3DMESHSTATE*)Actor->C3DOurMeshState->Attachments[i].Other)->Attached;
		if( !Other )
		{
			debugf( TEXT("ERROR: MeshState '%s' is not linked to its ActorOwner '%s'"), ((UC3DMESHSTATE*)Actor->C3DOurMeshState->Attachments[i].Other)->GetName(), *Actor->C3DOurMeshState->Attachments[i].Name );
			FindObject<AActor>( ANY_PACKAGE, appFromAnsi(*Actor->C3DOurMeshState->Attachments[i].Name) );
		}
		if( Other )
		{
			Other->Rotation = Rotation;
			Actor->XLevel->FarMoveActor( Other, Location, 0, 0 );
		}
		else
			debugf( TEXT("Could not find attach object %s to %s"), appFromAnsi(*Actor->C3DOurMeshState->Attachments[i].Name), Actor->GetName() );
	}
	unguardf(( TEXT("(%s)"), Actor->GetName() ));
}

//
// The library calls this when a group's animation has ended.
//
ENGINE_API void C3DAnimEndCallBack( C3DMESHSTATE* State, C3DSTRING& Anim, C3DSTRING& Group )
{
	AActor* Actor = ((UC3DMESHSTATE*)State)->Attached;
	if( !Actor )
	{
		debugf( TEXT("ERROR: MeshState '%s' is not linked to its ActorOwner '%s'"), ((UC3DMESHSTATE*)State)->GetName(), *Anim );
		FindObject<AActor>( ANY_PACKAGE, appFromAnsi(*Anim) );
	}
	Actor->eventC3DAnimEnd( FName(appFromAnsi(*Group)) );
}

/*-----------------------------------------------------------------------------
	Vertices.
-----------------------------------------------------------------------------*/

//
// A C3D vertex turned to Unreal's axes (-z, -x, y) and transformed by the
// coordinates (FVector::C3DTransformPointBy).
//
inline FVector C3DTransformPoint( const C3DVECT3& In, const FCoords& Coords )
{
	return FVector( In.x, In.y, In.z ).C3DTransformPointBy( Coords );
}

//
// Coordinates moved by a vector.
//
inline FCoords C3DTranslate( FCoords& Coords, const FVector& V )
{
	return Coords * V;
}

//
// The vertices of an actor's C3D mesh, transformed by the coordinates.
// LODRequest is how many are wanted and becomes how many there are.
//
void C3DGetFrame( UMesh* Mesh, AActor* Owner, FCoords& Coords, FVector* Verts, INT Size, UC3DMESHSTATE* State, bool UseLod, INT& LODRequest )
{
	guard(C3DGetFrame);

	AActor* AnimOwner;
	if( Owner->bAnimByOwner && Owner->Owner!=NULL )
		AnimOwner = Owner->Owner;
	else
		AnimOwner = Owner;

	// The first time in this frame?
	BYTE NewFrame = 0;
	if( State->LastRender < Owner->XLevel->TimeSeconds )
	{
		NewFrame = 1;
		State->LastRender = Owner->XLevel->TimeSeconds;
	}

	// Where the mesh is.
	FLOAT DrawScale = AnimOwner->bParticles ? 1.0 : Owner->DrawScale;
	Coords = C3DTranslate( Coords, Owner->Location + Owner->PrePivot ) * Owner->Rotation * Owner->PreRotate * FScale(Owner->AxisScale * DrawScale, 0.f, SHEER_None);
	if( !UseLod )
		LODRequest = Mesh->FrameVerts;

	if( State->Unknown004 )
	{
		C3DTRMATRIX ToView;
		if( State->Groups[0].Unknown40 == 0 )
		{
			// Bones only: skin straight into the result.
			C3DTRMATRIX Origin;
			C3DTRMATRIX Axes;
			C3DTRMATRIX Turn;
			Origin.Identity();
			Origin.M[3][0] = -Coords.Origin.X;
			Origin.M[3][1] = -Coords.Origin.Y;
			Origin.M[3][2] = -Coords.Origin.Z;
			Origin.Flags = TRM_NOROTATION | TRM_NOSCALE;
			Axes.M[0][0] = Coords.XAxis.X;
			Axes.M[1][0] = Coords.XAxis.Y;
			Axes.M[2][0] = Coords.XAxis.Z;
			Axes.M[0][1] = Coords.YAxis.X;
			Axes.M[1][1] = Coords.YAxis.Y;
			Axes.M[2][1] = Coords.YAxis.Z;
			Axes.M[0][2] = Coords.ZAxis.X;
			Axes.M[1][2] = Coords.ZAxis.Y;
			Axes.M[2][2] = Coords.ZAxis.Z;
			Axes.M[3][2] = Axes.M[3][1] = Axes.M[3][0] = 0.f;
			Axes.Flags = TRM_NOTRANSLATION;
			Turn.Identity();
			Turn.M[0][0] =  0.f;
			Turn.M[0][1] = -1.f;
			Turn.M[0][2] =  0.f;
			Turn.M[1][0] =  0.f;
			Turn.M[1][1] =  0.f;
			Turn.M[1][2] =  1.f;
			Turn.M[2][0] = -1.f;
			Turn.M[2][1] =  0.f;
			Turn.M[2][2] =  0.f;
			Turn.Flags = TRM_NOTRANSLATION;
			ToView = Turn * Origin * Axes;

			FVector* Dest = Verts;
			FVector Zero(0,0,0);
			for( INT i=0; i<LODRequest; i++ )
			{
				*Dest = Zero;
				*(BYTE**)&Dest += Size;
			}
			State->Bounds0.Reset();
			C3DTRMATRIX ToMesh;
			if( LODRequest > State->Mesh->Unknown008 )
				LODRequest = State->Mesh->Unknown008;
			INT Last = LODRequest - 1;
			State->Unknown0D0 = Last + 1;
			INT First = 0;
			if( First > Last )
				First = Last;
			State->Mesh->Root.SkinBuffer( State->Root, *State, ToView, (BYTE*)Verts, Size, State->Bounds0, ToMesh, First, Last );
			C3DTRMATRIX FromView = C3DInverse( ToView );
			State->BlendBuffer( ToView, FromView, (BYTE*)Verts, Last + 1, Size );
		}
		else
		{
			// Blending to bones from the vertices there were.
			if( State->Verts.Num != State->Mesh->Unknown008 )
				State->Verts.Init( 10, State->Mesh->Unknown008 );
			C3DTRMATRIX ToMesh;
			if( LODRequest > State->Verts.Num )
				LODRequest = State->Verts.Num;
			if( LODRequest > State->Unknown0CC )
				LODRequest = State->Unknown0CC;
			INT Last = LODRequest - 1;
			INT First = State->Unknown0D0;
			if( State->Unknown0D0 <= Last )
				State->Unknown0D0 = Last + 1;
			if( First > Last )
				First = Last;
			INT Num = Last - First + 1;
			C3DSARRAY<C3DVECT3> NewVerts;
			NewVerts.Init( 5, Num );
			INT i;
			for( i=0; i<Num; i++ )
			{
				NewVerts[i].z = NewVerts[i].y = NewVerts[i].x = 0.f;
			}
			C3DBOX3 Box;
			State->Mesh->Root.SkinRange( State->Root, *State, ToMesh, NewVerts, Box, First, Last );
			for( i=0; i<Num; i++ )
			{
				NewVerts[i].x *= 8.0 / State->Mesh->Scale;
				NewVerts[i].y *= 8.0 / State->Mesh->Scale;
				NewVerts[i].z *= 4.0 / State->Mesh->Scale;
			}
			FLOAT Alpha = (State->Groups[0].BlendFrame - State->Groups[0].BlendStart) / (State->Groups[0].BlendEnd - State->Groups[0].BlendStart);
			for( i=First; i<=Last; i++ )
				State->Verts[i] = (1.0 - Alpha) * State->Verts[i] + Alpha * NewVerts[i-First];
			if( NewFrame )
				State->Bounds0.Lerp( State->Bounds0, Box, Alpha );

			Coords = Coords * FScale( FVector( State->Mesh->Scale*0.25, State->Mesh->Scale*0.125, State->Mesh->Scale*0.125 ), 0.f, SHEER_None );
			C3DVECT3* Src = State->Verts.Data;
			for( i=0; i<=Last; i++ )
			{
				*Verts = C3DTransformPoint( *Src, Coords );
				Src++;
				*(BYTE**)&Verts += Size;
			}
		}
	}
	else
	{
		// Vertex animation.
		INT Anim = State->Groups[0].Anim;
		if( Anim == -1 )
			return;
		if( State->Verts.Num != State->Mesh->Unknown008 )
			State->Verts.Init( 10, State->Mesh->Unknown008 );
		State->Mesh->MeshAnims[Anim].Sample( State->Mesh->AnimInfos[Anim], State->Groups[0], *State, State->Bounds0, LODRequest, NewFrame );
		State->BlendPacked();

		Coords = Coords * FScale( FVector( State->Mesh->Scale*0.25, State->Mesh->Scale*0.125, State->Mesh->Scale*0.125 ), 0.f, SHEER_None );
		C3DVECT3* Src = State->Verts.Data;
		for( INT i=0; i<LODRequest; i++ )
		{
			*Verts = C3DTransformPoint( *Src, Coords );
			Src++;
			*(BYTE**)&Verts += Size;
		}
		if( NewFrame )
			State->Bounds0.Scale( State->Mesh->Scale*0.125, State->Mesh->Scale*0.125, State->Mesh->Scale*0.25 );
	}

	// The drawn bounds lead the pose's by as much as it moved.
	if( NewFrame )
	{
		State->Bounds2 = State->Bounds0;
		if( State->Bounds0.Min.x < State->Bounds1.Min.x )
			State->Bounds2.Min.x += State->Bounds0.Min.x - State->Bounds1.Min.x;
		if( State->Bounds0.Min.y < State->Bounds1.Min.y )
			State->Bounds2.Min.y += State->Bounds0.Min.y - State->Bounds1.Min.y;
		if( State->Bounds0.Min.z < State->Bounds1.Min.z )
			State->Bounds2.Min.z += State->Bounds0.Min.z - State->Bounds1.Min.z;
		if( State->Bounds0.Max.x > State->Bounds1.Max.x )
			State->Bounds2.Max.x += State->Bounds0.Max.x - State->Bounds1.Max.x;
		if( State->Bounds0.Max.y > State->Bounds1.Max.y )
			State->Bounds2.Max.y += State->Bounds0.Max.y - State->Bounds1.Max.y;
		if( State->Bounds0.Max.z > State->Bounds1.Max.z )
			State->Bounds2.Max.z += State->Bounds0.Max.z - State->Bounds1.Max.z;
		State->Bounds1 = State->Bounds0;
	}
	State->Unknown1CD = 1;

	unguard;
}

/*-----------------------------------------------------------------------------
	Coordinates.
-----------------------------------------------------------------------------*/

//
// Unreal's angles in radians.
//
FLOAT C3DUnrealToRadians( INT Angle )
{
	return (FLOAT)((Angle / 32768.0) * 3.1415927f);
}

//
// A point in the world to the mesh's space.
//
void C3DWldToC3D( const C3DVECT3& In, C3DVECT3& Out, UMesh* Mesh, AActor* Actor )
{
	C3DTRMATRIX Matrix;
	C3DGetWldToC3DTM( Matrix, Mesh, Actor );
	Out = In * Matrix;
}

//
// A point in the mesh's space to the world.
//
void C3DC3DToWld( const C3DVECT3& In, C3DVECT3& Out, UMesh* Mesh, AActor* Actor )
{
	C3DTRMATRIX Matrix;
	C3DGetWldToC3DTM( Matrix, Mesh, Actor );
	Matrix = C3DInverse( Matrix );
	Out = In * Matrix;
}

//
// The matrix, in the mesh's space, of a place in the world.
//
void C3DFromUnreal( FVector& Location, FRotator& Rotation, C3DTRMATRIX& Matrix, UMesh* Mesh, AActor* Actor )
{
	C3DTRMATRIX ToUnreal;
	ToUnreal.M[0][0] =  0.f; ToUnreal.M[0][1] = -1.f; ToUnreal.M[0][2] =  0.f;
	ToUnreal.M[1][0] =  0.f; ToUnreal.M[1][1] =  0.f; ToUnreal.M[1][2] =  1.f;
	ToUnreal.M[2][0] = -1.f; ToUnreal.M[2][1] =  0.f; ToUnreal.M[2][2] =  0.f;
	ToUnreal.M[3][0] =  0.f; ToUnreal.M[3][1] =  0.f; ToUnreal.M[3][2] =  0.f;
	ToUnreal.Flags = TRM_NOTRANSLATION;

	FCoords Coords = GMath.UnitCoords / Rotation;
	Coords.Origin = Location;
	C3DTRMATRIX Place;
	C3DFromCoords( Coords, Place );
	C3DTRMATRIX ToMesh;
	C3DGetWldToC3DTM( ToMesh, Mesh, Actor );
	Matrix = ToUnreal * Place * ToMesh;
}

//
// The matrix of a location and rotation.
//
void C3DFromUnreal( FVector& Location, FRotator& Rotation, C3DTRMATRIX& Matrix )
{
	C3DTRMATRIX FromUnreal;
	FromUnreal.M[0][0] =  0.f; FromUnreal.M[0][1] =  0.f; FromUnreal.M[0][2] = -1.f;
	FromUnreal.M[1][0] = -1.f; FromUnreal.M[1][1] =  0.f; FromUnreal.M[1][2] =  0.f;
	FromUnreal.M[2][0] =  0.f; FromUnreal.M[2][1] =  1.f; FromUnreal.M[2][2] =  0.f;
	FromUnreal.M[3][0] =  0.f; FromUnreal.M[3][1] =  0.f; FromUnreal.M[3][2] =  0.f;
	FromUnreal.Flags = TRM_NOTRANSLATION;
	C3DTRMATRIX ToUnreal;
	ToUnreal.M[0][0] =  0.f; ToUnreal.M[0][1] = -1.f; ToUnreal.M[0][2] =  0.f;
	ToUnreal.M[1][0] =  0.f; ToUnreal.M[1][1] =  0.f; ToUnreal.M[1][2] =  1.f;
	ToUnreal.M[2][0] = -1.f; ToUnreal.M[2][1] =  0.f; ToUnreal.M[2][2] =  0.f;
	ToUnreal.M[3][0] =  0.f; ToUnreal.M[3][1] =  0.f; ToUnreal.M[3][2] =  0.f;
	ToUnreal.Flags = TRM_NOTRANSLATION;

	FCoords Coords = GMath.UnitCoords / Rotation;
	Coords.Origin = Location;
	C3DTRMATRIX Place;
	C3DFromCoords( Coords, Place );
	Matrix = ToUnreal * Place * FromUnreal;
}

//
// The location and rotation of a matrix.
//
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation )
{
	C3DTRMATRIX FromUnreal;
	FromUnreal.M[0][0] =  0.f; FromUnreal.M[0][1] =  0.f; FromUnreal.M[0][2] = -1.f;
	FromUnreal.M[1][0] = -1.f; FromUnreal.M[1][1] =  0.f; FromUnreal.M[1][2] =  0.f;
	FromUnreal.M[2][0] =  0.f; FromUnreal.M[2][1] =  1.f; FromUnreal.M[2][2] =  0.f;
	FromUnreal.M[3][0] =  0.f; FromUnreal.M[3][1] =  0.f; FromUnreal.M[3][2] =  0.f;
	FromUnreal.Flags = TRM_NOTRANSLATION;
	C3DTRMATRIX ToUnreal;
	ToUnreal.M[0][0] =  0.f; ToUnreal.M[0][1] = -1.f; ToUnreal.M[0][2] =  0.f;
	ToUnreal.M[1][0] =  0.f; ToUnreal.M[1][1] =  0.f; ToUnreal.M[1][2] =  1.f;
	ToUnreal.M[2][0] = -1.f; ToUnreal.M[2][1] =  0.f; ToUnreal.M[2][2] =  0.f;
	ToUnreal.M[3][0] =  0.f; ToUnreal.M[3][1] =  0.f; ToUnreal.M[3][2] =  0.f;
	ToUnreal.Flags = TRM_NOTRANSLATION;

	C3DTRMATRIX Place;
	Place = FromUnreal * Matrix * ToUnreal;
	FCoords Coords;
	C3DToCoords( Place, Coords );
	Location = Coords.Origin;
	Rotation = Coords.OrthoRotation();
}

//
// The place in the world of a matrix in the mesh's space.
//
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation, UMesh* Mesh, AActor* Actor )
{
	C3DTRMATRIX FromUnreal;
	FromUnreal.M[0][0] =  0.f; FromUnreal.M[0][1] =  0.f; FromUnreal.M[0][2] = -1.f;
	FromUnreal.M[1][0] = -1.f; FromUnreal.M[1][1] =  0.f; FromUnreal.M[1][2] =  0.f;
	FromUnreal.M[2][0] =  0.f; FromUnreal.M[2][1] =  1.f; FromUnreal.M[2][2] =  0.f;
	FromUnreal.M[3][0] =  0.f; FromUnreal.M[3][1] =  0.f; FromUnreal.M[3][2] =  0.f;
	FromUnreal.Flags = TRM_NOTRANSLATION;

	C3DTRMATRIX ToWorld;
	C3DGetWldToC3DTM( ToWorld, Mesh, Actor );
	ToWorld = C3DInverse( ToWorld );
	C3DTRMATRIX Place = FromUnreal * Matrix * ToWorld;
	FCoords Coords;
	C3DToCoords( Place, Coords );
	Location = Coords.Origin;
	Rotation = Coords.OrthoRotation();
}

//
// The matrix from the world to an actor's mesh's space.
//
ENGINE_API void C3DGetWldToC3DTM( C3DTRMATRIX& Matrix, UMesh* Mesh, AActor* Actor )
{
	C3DTRMATRIX FromUnreal;
	FromUnreal.M[0][0] =  0.f; FromUnreal.M[0][1] =  0.f; FromUnreal.M[0][2] = -1.f;
	FromUnreal.M[1][0] = -1.f; FromUnreal.M[1][1] =  0.f; FromUnreal.M[1][2] =  0.f;
	FromUnreal.M[2][0] =  0.f; FromUnreal.M[2][1] =  1.f; FromUnreal.M[2][2] =  0.f;
	FromUnreal.M[3][0] =  0.f; FromUnreal.M[3][1] =  0.f; FromUnreal.M[3][2] =  0.f;
	FromUnreal.Flags = TRM_NOTRANSLATION;

	// Rotation.
	C3DTRMATRIX Rotation = C3DRotationZ( C3DUnrealToRadians( Actor->Rotation.Yaw ) * -1.0 ) * C3DRotationY( C3DUnrealToRadians( Actor->Rotation.Pitch ) ) * C3DRotationX( C3DUnrealToRadians( Actor->Rotation.Roll ) );
	if( Actor->PreRotate.Yaw || Actor->PreRotate.Pitch || Actor->PreRotate.Roll )
		Rotation = Rotation * C3DRotationZ( C3DUnrealToRadians( Actor->PreRotate.Yaw ) * -1.0 ) * C3DRotationY( C3DUnrealToRadians( Actor->PreRotate.Pitch ) ) * C3DRotationX( C3DUnrealToRadians( Actor->PreRotate.Roll ) );

	// Scale.
	FLOAT DrawScale = Actor->bParticles ? 1.0 : Actor->DrawScale;
	FLOAT X = Actor->AxisScale.X;
	FLOAT Y = Actor->AxisScale.Y;
	FLOAT Z = Actor->AxisScale.Z;
	if( DrawScale < 0.001 )
		DrawScale = 0.001;
	if( X < 0.001 )
		X = 0.001;
	if( Y < 0.001 )
		Y = 0.001;
	if( Z < 0.001 )
		Z = 0.001;
	FLOAT F = 1.f / DrawScale;
	C3DVECT3 Scale( F*X, F*Y, F*Z );

	// Translation.
	C3DVECT3 V( -Actor->PrePivot.X - Actor->Location.X, -Actor->PrePivot.Y - Actor->Location.Y, -Actor->PrePivot.Z - Actor->Location.Z );
	C3DTRMATRIX Translation = C3DTranslationMatrix( V );
	Matrix = Translation * Rotation * C3DScaleMatrix( Scale ) * FromUnreal;
}

//
// Coordinates as a matrix.
//
void C3DFromCoords( FCoords& Coords, C3DTRMATRIX& Matrix )
{
	Matrix.M[0][0] = Coords.XAxis.X;
	Matrix.M[0][1] = Coords.XAxis.Y;
	Matrix.M[0][2] = Coords.XAxis.Z;
	Matrix.M[1][0] = Coords.YAxis.X;
	Matrix.M[1][1] = Coords.YAxis.Y;
	Matrix.M[1][2] = Coords.YAxis.Z;
	Matrix.M[2][0] = Coords.ZAxis.X;
	Matrix.M[2][1] = Coords.ZAxis.Y;
	Matrix.M[2][2] = Coords.ZAxis.Z;
	Matrix.M[3][0] = Coords.Origin.X;
	Matrix.M[3][1] = Coords.Origin.Y;
	Matrix.M[3][2] = Coords.Origin.Z;
	Matrix.Flags = 0;
}

//
// A matrix as coordinates.
//
void C3DToCoords( C3DTRMATRIX& Matrix, FCoords& Coords )
{
	Coords.XAxis.X = Matrix.M[0][0];
	Coords.XAxis.Y = Matrix.M[0][1];
	Coords.XAxis.Z = Matrix.M[0][2];
	Coords.YAxis.X = Matrix.M[1][0];
	Coords.YAxis.Y = Matrix.M[1][1];
	Coords.YAxis.Z = Matrix.M[1][2];
	Coords.ZAxis.X = Matrix.M[2][0];
	Coords.ZAxis.Y = Matrix.M[2][1];
	Coords.ZAxis.Z = Matrix.M[2][2];
	Coords.Origin.X = Matrix.M[3][0];
	Coords.Origin.Y = Matrix.M[3][1];
	Coords.Origin.Z = Matrix.M[3][2];
}

//
// The rotation between an interpolation point's and the next one's.
//
ENGINE_API void C3DInterpolateRotation( FRotator& Rotation, ACTVE_InterpolationPoint* Point, FLOAT Alpha )
{
	FCoords Coords = GMath.UnitCoords / Point->Rotation;
	C3DTRMATRIX Matrix;
	C3DQUAT A, B;
	C3DFromCoords( Coords, Matrix );
	A = Matrix;
	Coords = GMath.UnitCoords / Point->Next->Rotation;
	C3DFromCoords( Coords, Matrix );
	B = Matrix;
	B.MakeClosest( A );
	C3DQUAT Q = C3DSlerp( A, B, Alpha );
	C3DTRMATRIX Result;
	Q.ToMatrix( Result );
	FCoords ResultCoords;
	C3DToCoords( Result, ResultCoords );
	Rotation = ResultCoords.OrthoRotation();
}

//
// The rotation between two.
//
ENGINE_API FRotator C3DInterpolateRotationX( FLOAT Alpha, FRotator A, FRotator B )
{
	C3DTRMATRIX Matrix;
	C3DQUAT QA, QB;
	FCoords Coords = GMath.UnitCoords / A;
	C3DFromCoords( Coords, Matrix );
	QA = Matrix;
	Coords = GMath.UnitCoords / B;
	C3DFromCoords( Coords, Matrix );
	QB = Matrix;
	QB.MakeClosest( QA );
	C3DQUAT Q = C3DSlerp( QA, QB, Alpha );
	Q.ToMatrix( Matrix );
	C3DToCoords( Matrix, Coords );
	return Coords.OrthoRotation();
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
