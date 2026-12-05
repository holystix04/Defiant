/*=============================================================================
	C3DEngine.h: what the engine keeps of The Collective's C3D library
	(C3DEngine.cpp, CTVE_Spline.cpp).
=============================================================================*/

/*-----------------------------------------------------------------------------
	C3DIKUNREAL.
-----------------------------------------------------------------------------*/

//
// An inverse kinematics target the game set on one of a mesh's chains.
// Saved with the actor's mesh state.
//
class C3DIKUNREAL
{
public:
	INT			Version;		// 1 when saved.
	C3DSTRING	Chain;			// Name of the chain.
	INT			Index;			// Of the chain in the state's IKTargets.
	INT			Mode;			// 0: Location and Rotation are in the world, 1: the target's.
	C3DSTRING	Target;			// Name of what it reaches for.
	AActor*		TargetActor;
	FVector		Location;
	FRotator	Rotation;

	// Constructor.
	C3DIKUNREAL()
	{
		Version = 1;
		Mode = 0;
		Index = 0;
		TargetActor = NULL;
	}
};

/*-----------------------------------------------------------------------------
	UC3DMESHSTATE.
-----------------------------------------------------------------------------*/

//
// The posed state of an actor's C3D mesh, as an object the actor owns.
//
class ENGINE_API UC3DMESHSTATE : public UObject, public C3DMESHSTATE
{
	DECLARE_CLASS(UC3DMESHSTATE,UObject,0,Engine)

	// Variables.
	INT						Version GCC_BASE(UObject);		// Of the saved data.
	C3DSTRING				MeshName;
	INT						Unknown1A4;
	C3DSARRAY<C3DIKUNREAL>	IKUnreal;		// The game's IK targets.
	INT						Unknown1B8;
	FTime					LastUpdate;		// When the state was last posed.
	FTime					LastRender;
	BYTE					Unknown1CC;
	BYTE					Unknown1CD;
	class AActor*			Attached;		// The actor the state belongs to, while attached to another.

	// Constructor.
	UC3DMESHSTATE();

	// Forgets the mesh and everything set on it.
	void Clear()
	{
		MeshName = "";
		Unknown1A4 = 0;
		IKUnreal.Empty();
		Unknown1B8 = -1;
		Unknown1CD = 0;
		LastUpdate = -1000000.0;
		LastRender = -1000000.0;
	}

	// UObject interface.
	void Serialize( FArchive& Ar );
	void Destroy()
	{
		guard(UC3DMESHSTATE::Destroy);
		Super::Destroy();
		unguardf(( TEXT("(%s)"), **MeshName ));
	}
};

/*-----------------------------------------------------------------------------
	Functions.
-----------------------------------------------------------------------------*/

// C3DEngine.cpp.
ENGINE_API bool C3DFindAnimation( UMesh* Mesh, C3DSTRING& Name, INT& Anim, INT& Alt, UMesh*& AnimMesh );
ENGINE_API void C3DSetupAltMeshPointers( C3DMESH& Mesh );
ENGINE_API void C3DValidateMeshState( AActor* Actor );
ENGINE_API void C3DReinitialiseIfNecessary( AActor* Actor );
ENGINE_API void C3DGetAnimState( AActor* Actor );
ENGINE_API void C3DApplyIK( AActor* Actor );
ENGINE_API void C3DGetAttachmentsState( AActor* Actor );
ENGINE_API void C3DAnimEndCallBack( C3DMESHSTATE* State, C3DSTRING& Anim, C3DSTRING& Group );
ENGINE_API void C3DGetWldToC3DTM( C3DTRMATRIX& Matrix, UMesh* Mesh, AActor* Actor );
ENGINE_API void C3DInterpolateRotation( FRotator& Rotation, class ACTVE_InterpolationPoint* Point, FLOAT Alpha );
ENGINE_API FRotator C3DInterpolateRotationX( FLOAT Alpha, FRotator A, FRotator B );

// CTVE_Spline.cpp.
ENGINE_API void C3DCleanUpSplines( ULevel* Level );
ENGINE_API void C3DUpdateSplineVisuals( UViewport* Viewport, FSceneNode* Frame );
ENGINE_API void C3DFixupCommander( class ACTVE_Spline* Spline, class ACTVE_Commander* Commander, INT Unused );
ENGINE_API void C3DDraw3DArrow( FVector Start, FVector End, FPlane Color, UViewport* Viewport, FSceneNode* Frame );
ENGINE_API void C3DDrawSplinePaths( UViewport* Viewport, FSceneNode* Frame );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
