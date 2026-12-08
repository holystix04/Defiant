/*=============================================================================
	UnMeshRnLOD.h: drawing meshes that have levels of detail. Part of
	UnMeshRn.cpp.
=============================================================================*/

// A triangle DrawLodMesh found visible.
struct FMeshFaceSort
{
	FMeshFace* Face;
	INT Key;
};

// Farthest first.
QSORT_RETURN CDECL CompareFaces( const FMeshFaceSort* A, const FMeshFaceSort* B )
{
	return B->Key - A->Key;
}

// How much of its life an actor has lived.
inline DOUBLE GetAge( AActor* Owner )
{
	return (FLOAT)Clamp(1.0 - Owner->LifeSpan / Owner->GetClass()->GetDefaultActor()->LifeSpan, 0.0, 1.0);
}

//
// Draws an actor's mesh at the level of detail that suits its distance.
//
void URender::DrawLodMesh
(
	FDynamicSprite*	Sprite,
	FSceneNode*		Frame,
	AActor*			Owner,
	AActor*			LightSink,
	FSpanBuffer*	SpanBuffer,
	AZoneInfo*		Zone,
	const FCoords&	Coords,
	FVolActorLink*	LeafLights,
	FActorLink*		Volumetrics,
	DWORD			ExtraFlags
)
{
	guard(URender::DrawLodMesh);
	STAT(clock(GStat.MeshTime));
	FMemMark Mark(GMem);
	ExtraFlags |= PF_Flat;
	ULodMesh* Mesh = (ULodMesh*)Owner->Mesh;
	FVector Hack = FVector(0,-8,0);
	UBOOL NotWeaponHeuristic = 1;
	UBOOL SoftwareRendering = Frame->Viewport->RenDev->SpanBased;

	//
	// ShapeLODMode:
	//
	// 0    All of the detail, or ShapeLODFix of it.
	// 1    Normal.
	// 2    Without morphing.
	// 3    Ignores the field of view.
	// 4    Both.
	//
	VertexSubset = Mesh->ModelVerts;
	FLOAT TargetSubset   = Mesh->ModelVerts;
	INT   NonMorphSubset = 0;
	UBOOL DoMorph        = 0;
	UBOOL DoLOD          = *(DWORD*)&Mesh->LODStrength!=0 && Mesh->CollapsePointThus.Num()!=0 && !Owner->bForceFullLOD;
	if( DoLOD )
	{
		DoMorph = (ShapeLODMode & 1) && (Mesh->LODMorph > 0.f);

		FLOAT FOVRatio = appTan( Frame->Viewport->Actor->FovAngle * (PI/360.0) );
		if( ShapeLODMode >= 3 )
			FOVRatio = 1.f;
		FLOAT VertScale = 0.25f + 0.003f * Mesh->ModelVerts;
		FLOAT ResScale  = 0.3 + Frame->FX * (0.7/640.0);

		FLOAT ZDist = Max( 1.f, Owner->Location.TransformPointBy(Coords).Z - Mesh->LODZDisplace );
		FLOAT Divisor = GlobalShapeLODAdjust * GlobalShapeLOD * Mesh->LODStrength * ZDist * VertScale * FOVRatio;
		FLOAT BaseDist = Frame->Level->GetLevelInfo()->bHighDetailMode ? 900.f : 600.f;
		FLOAT LOD = BaseDist * (Mesh->MeshScaleMax * Owner->DrawScale) * ResScale / Divisor;
		if( ShapeLODMode == 0 )
		{
			LOD = 1.f;
			if( ShapeLODFix != 0.f )
				LOD = ShapeLODFix;
		}
		TargetSubset = Max( (FLOAT)Mesh->LODMinVerts, LOD * Mesh->ModelVerts );
		VertexSubset = Min( appRound(TargetSubset), Mesh->ModelVerts );
	}

	// Get the vertices, the special triangle's first.
	UBOOL bWire = Frame->Viewport->IsOrtho() || Frame->Viewport->Actor->RendMap==REN_Wire;
	FTransTexture* AllSamples = New<FTransTexture>(GMem, VertexSubset + Mesh->SpecialVerts);
	FTransTexture* Samples    = &AllSamples[Mesh->SpecialVerts];
	STAT(clock(GStat.MeshGetFrameTime));
	Mesh->GetFrame( &AllSamples->Point, sizeof(AllSamples[0]), bWire ? GMath.UnitCoords : Coords, Owner, VertexSubset );
	STAT(unclock(GStat.MeshGetFrameTime));

	// Morph the vertices that are about to go towards those they collapse into.
	if( DoMorph )
	{
		NonMorphSubset = appRound( TargetSubset * (1.f - Mesh->LODMorph) );
		if( NonMorphSubset >= VertexSubset )
		{
			DoMorph = 0;
		}
		else
		{
			FLOAT InvLODMorph = 1.f/( Mesh->LODMorph * TargetSubset );
			for( INT i=VertexSubset-1; i>NonMorphSubset; i-- )
			{
				FLOAT Alpha = Min( 1.f, (FLOAT)(i-NonMorphSubset) * InvLODMorph );
				INT Morph2 = Mesh->CollapsePointThus(i);
				if( Morph2 > 0 )
					Samples[i].Point += ( Samples[Morph2].Point - Samples[i].Point ) * Alpha;
				else
					Alpha = 0.f;

				// Until it's needed for the texture coordinate.
				Samples[i].U = Alpha;
			}
		}
	}
	if( !DoMorph )
		if( VertexSubset >= Mesh->ModelVerts )
			DoLOD = 0;

	// Where are they?
	DWORD MeshOutcode    = FVF_OutReject;
	DWORD SpecialOutcode = FVF_OutReject;
	INT i;
	for( i=0; i<Mesh->SpecialVerts; i++ )
	{
		AllSamples[i].Normal = FPlane(0.f,0.f,0.f,0.f);
		AllSamples[i].ComputeOutcode( Frame );
		SpecialOutcode &= AllSamples[i].Flags;
	}
	for( i=0; i<VertexSubset; i++ )
	{
		Samples[i].Light.X = 0;
		Samples[i].Normal = FPlane(0.f,0.f,0.f,0.f);
		Samples[i].ComputeOutcode( Frame );
		MeshOutcode &= Samples[i].Flags;
	}

	// The special coordinate system.
	HasSpecialCoords = 0;
	if( SpecialOutcode == 0 )
	{
		FMeshFace& Face = Mesh->SpecialFaces(0);
		FTransform& V0  = AllSamples[Face.iWedge[0]];
		FTransform& V1  = AllSamples[Face.iWedge[1]];
		FTransform& V2  = AllSamples[Face.iWedge[2]];
		if( !(V0.Flags & V1.Flags & V2.Flags) )
		{
			FCoords C;
			C.Origin      = FVector(0,0,0);
			C.XAxis	      = (V1.Point - V0.Point).SafeNormal();
			C.YAxis	      = (C.XAxis ^ (V0.Point - V2.Point)).SafeNormal();
			C.ZAxis	      = C.YAxis ^ C.XAxis;
			FVector Mid   = 0.5f*(V0.Point + V2.Point);
			SpecialCoords = GMath.UnitCoords * Mid * C;
			HasSpecialCoords = 1;
		}
	}

	// Wireframe.
	if( bWire )
	{
		guardSlow(RenderWire);
		FPlane Color = Owner->bSelected ? FPlane(.2f,.8f,.1f,0) : FPlane(.6f,.4f,.1f,0);
		for( i=0; i<Mesh->Faces.Num(); i++ )
		{
			if( Mesh->FaceLevel(i) <= VertexSubset )
			{
				FMeshFace& Face = Mesh->Faces(i);
				INT LVert[3];
				for( INT v=0; v<3; v++ )
				{
					INT WedgeIndex   = Face.iWedge[v];
					INT LODVertIndex = Mesh->Wedges(WedgeIndex).iVertex;
					while( LODVertIndex >= VertexSubset )
					{
						WedgeIndex   = Mesh->CollapseWedgeThus(WedgeIndex);
						LODVertIndex = Mesh->Wedges(WedgeIndex).iVertex;
					}
					LVert[v] = LODVertIndex;
				}
				FVector* P1 = &Samples[ LVert[2] ].Point;
				for( int j=0; j<3; j++ )
				{
					FVector* P2 = &Samples[ LVert[j] ].Point;
					Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, *P1, *P2 );
					P1 = P2;
				}
			}
		}

		// The special triangles.
		for( i=0; i<Mesh->SpecialFaces.Num(); i++ )
		{
			FMeshFace& Face = Mesh->SpecialFaces(i);
			INT LVert[3];
			LVert[0] = Face.iWedge[0];
			LVert[1] = Face.iWedge[1];
			LVert[2] = Face.iWedge[2];
			FVector* P1 = &AllSamples[ LVert[2] ].Point;
			for( int j=0; j<3; j++ )
			{
				FVector* P2 = &AllSamples[ LVert[j] ].Point;
				Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, *P1, *P2 );
				P1 = P2;
			}
		}
		STAT(unclock(GStat.MeshTime));
		Mark.Pop();
		unguardSlow;
		return;
	}

	// Color without lighting.
	FLOAT Unlit = Clamp( Owner->ScaleGlow*0.5f + Owner->AmbientGlow/256.f, 0.f, 1.f );
	GUnlitColor = Owner->ColorFilter * Unlit;
	if( GIsEditor && (ExtraFlags & PF_Selected) )
		GUnlitColor = GUnlitColor*0.4f + FVector(0.f,0.6f,0.f);

	// Particles: a sprite at each vertex.
	if( Owner->bParticles )
	{
		check(Owner->Texture);
		UTexture* Texture = Owner->Texture->Get( Frame->Viewport->CurrentTime );
		FTransform** SortedPts = New<FTransform*>(GMem,VertexSubset);
		INT Count=0;
		FPlane Color = GUnlitColor;
		if( Owner->ScaleGlow!=1.0 )
		{
			Color *= Owner->ScaleGlow;
			if( Color.X>1.0 )
				Color.X = 1.0;
			if( Color.Y>1.0 )
				Color.Y = 1.0;
			if( Color.Z>1.0 )
				Color.Z = 1.0;
		}
		for( i=0; i<VertexSubset; i++ )
		{
			if( !Samples[i].Flags && Samples[i].Point.Z>1.0 )
			{
				Samples[i].Project( Frame );
				SortedPts[Count++] = &Samples[i];
			}
		}
		if( SoftwareRendering )
			Sort( SortedPts, Count );
		for( i=0; i<Count; i++ )
		{
			if( !SortedPts[i]->Flags )
			{
				UTexture *SavedNext=NULL, *SavedCur=NULL;
				if( Owner->bRandomFrame )
				{
					// The frame follows the actor's age.
					Texture = Owner->MultiSkins[appCeil((SortedPts[i]-(FTransform*)Samples)/3.f) & 7];
					if( Texture )
					{
						INT Num=1;
						for( UTexture* Test=Texture->AnimNext; Test && Test!=Texture; Test=Test->AnimNext )
							Num++;
						DOUBLE Age = GetAge( Owner );
						INT Pos = Clamp( appFloor( (FLOAT)Num * Age ), 0, Num-1 );
						while( Pos-- > 0 )
							Texture = Texture->AnimNext;
						SavedNext         = Texture->AnimNext;
						SavedCur          = Texture->AnimCur;
						Texture->AnimNext = NULL;
						Texture->AnimCur  = NULL;
					}
				}
				if( Texture )
				{
					FLOAT XL = Texture->USize * SortedPts[i]->RZ * Owner->DrawScale;
					FLOAT YL = Texture->VSize * SortedPts[i]->RZ * Owner->DrawScale;
					Frame->Viewport->Canvas->DrawIcon
					(
						Texture,
						SortedPts[i]->ScreenX - XL*0.5f, SortedPts[i]->ScreenY - XL*0.5f,
						XL, YL,
						SpanBuffer,
						Samples[i].Point.Z,
						Color, FPlane(0,0,0,0),
						ExtraFlags | PF_TwoSided | Texture->PolyFlags
					);
					Texture->AnimNext = SavedNext;
					Texture->AnimCur  = SavedCur;
				}
			}
		}
		Mark.Pop();
		STAT(unclock(GStat.MeshTime));
		return;
	}

	// A device that traces shadows takes every triangle drawn at this level
	// of detail, seen or not, with each corner where it collapses to. The
	// special triangle is no part of the mesh.
	if( TracingMesh( Frame ) )
	{
		FTraceTri* Tris = New<FTraceTri>( GMem, Mesh->Faces.Num() );
		INT NumTris = 0;
		for( i=0; i<Mesh->Faces.Num(); i++ )
		{
			if( DoLOD && Mesh->FaceLevel(i) > VertexSubset )
				continue;
			FMeshFace& Face = Mesh->Faces(i);
			FTraceTri& Tri  = Tris[NumTris];
			for( INT v=0; v<3; v++ )
			{
				INT iWedge = Face.iWedge[v];
				while( Mesh->Wedges(iWedge).iVertex >= VertexSubset )
					iWedge = Mesh->CollapseWedgeThus(iWedge);
				Tri.iVertex[v] = Mesh->Wedges(iWedge).iVertex;
				Tri.U[v] = Mesh->Wedges(iWedge).TexUV.U / 256.f;
				Tri.V[v] = Mesh->Wedges(iWedge).TexUV.V / 256.f;
			}

			// One that collapsed into a line is gone. A masked one has the
			// texture it is drawn with, unless it is mapped from its
			// surroundings.
			if( Tri.iVertex[0]!=Tri.iVertex[1] && Tri.iVertex[1]!=Tri.iVertex[2] && Tri.iVertex[2]!=Tri.iVertex[0] )
			{
				const FMeshMaterial& Material = Mesh->Materials(Face.MaterialIndex);
				UTexture* Texture = TraceSkin( Frame, Owner, Mesh, Material.TextureIndex );
				Tri.PolyFlags = ExtraFlags | Material.PolyFlags;
				if( Owner->Style==STY_PartialMasked && Texture )
					Tri.PolyFlags |= Texture->PolyFlags;
				Tri.Texture = (Tri.PolyFlags & (PF_Masked|PF_Environment))==PF_Masked ? Texture : NULL;
				NumTris++;
			}
		}
		TraceMesh( Frame, Owner, Samples, VertexSubset, Tris, NumTris );
	}

	// Find the visible triangles. WedgePool holds each corner they use, at
	// this level of detail, once it's known.
	TArray<FMeshFaceSort> FacePool;
	TArray<FMeshWedge>    WedgePool;
	WedgePool.AddZeroed( Mesh->Wedges.Num() );
	INT MatIndex = -1;
	DWORD MatFlags = 0;
	if( MeshOutcode == 0 )
	{
		FTransTexture* V[3];
		if( DoLOD )
		{
			for( i=0; i<Mesh->Faces.Num(); i++ )
			{
				if( Mesh->FaceLevel(i) <= VertexSubset )
				{
					FMeshFace& Face = Mesh->Faces(i);
					if( MatIndex != Face.MaterialIndex )
					{
						MatIndex = Face.MaterialIndex;
						MatFlags = ExtraFlags | Mesh->Materials(MatIndex).PolyFlags;
					}
					for( INT w=0; w<3; w++ )
					{
						INT iStartWedge = Face.iWedge[w];
						FMeshWedge Wedge = Mesh->Wedges(iStartWedge);
						if( *(DWORD*)&WedgePool(iStartWedge) == 0 )
						{
							INT iWedge = iStartWedge;
							while( Wedge.iVertex >= VertexSubset )
							{
								iWedge = Mesh->CollapseWedgeThus( iWedge );
								Wedge  = Mesh->Wedges(iWedge);
							}

							// Morph the texture coordinates too.
							if( DoMorph && Wedge.iVertex > NonMorphSubset )
							{
								FLOAT Alpha = Samples[Wedge.iVertex].U;
								if( *(DWORD*)&Alpha != 0 )
								{
									INT iNext = Mesh->CollapseWedgeThus( iWedge );
									if( iWedge != iNext )
									{
										FMeshWedge Wedge2 = Mesh->Wedges(iNext);
										if( Wedge.TexUV.U!=Wedge2.TexUV.U || Wedge.TexUV.V!=Wedge2.TexUV.V )
										{
											Wedge.TexUV.U = appRound( (FLOAT)Wedge.TexUV.U + (FLOAT)((FLOAT)Wedge2.TexUV.U - (FLOAT)Wedge.TexUV.U) * Alpha );
											Wedge.TexUV.V = appRound( (FLOAT)Wedge.TexUV.V + (FLOAT)((FLOAT)Wedge2.TexUV.V - (FLOAT)Wedge.TexUV.V) * Alpha );
										}
									}
								}
							}
							WedgePool(iStartWedge) = Wedge;
						}
						else
						{
							Wedge = WedgePool(iStartWedge);
						}
						V[w] = &Samples[Wedge.iVertex];
					}

					// Its normal.
					FVector FaceNormal = (V[0]->Point-V[1]->Point) ^ (V[2]->Point-V[0]->Point);
					FaceNormal *= DivSqrtApprox(FaceNormal.SizeSquared()+0.001f);
					V[0]->Normal += FaceNormal;
					V[1]->Normal += FaceNormal;
					V[2]->Normal += FaceNormal;

					// Can it be seen?
					if( !(V[0]->Flags & V[1]->Flags & V[2]->Flags) )
					{
						if( (MatFlags & PF_TwoSided) || Frame->Mirror * (V[0]->Point | FaceNormal) < 0.0 )
						{
							V[0]->Light.X = -1;
							V[1]->Light.X = -1;
							V[2]->Light.X = -1;

							INT FaceTop = FacePool.Add();
							FacePool(FaceTop).Face = &Face;
							if( SoftwareRendering || Owner->Style==STY_PartialMasked )
							{
								FacePool(FaceTop).Key
								=	NotWeaponHeuristic
								?	appRound( V[0]->Point.Z + V[1]->Point.Z + V[2]->Point.Z )
								:	appRound( FDistSquared(V[0]->Point,Hack)*FDistSquared(V[1]->Point,Hack)*FDistSquared(V[2]->Point,Hack) );
							}
						}
					}
				}
			}
		}
		else
		{
			for( i=0; i<Mesh->Faces.Num(); i++ )
			{
				FMeshFace& Face = Mesh->Faces(i);
				if( MatIndex != Face.MaterialIndex )
				{
					MatIndex = Face.MaterialIndex;
					MatFlags = ExtraFlags | Mesh->Materials(MatIndex).PolyFlags;
				}
				INT iWedge0 = Face.iWedge[0];
				INT iWedge1 = Face.iWedge[1];
				INT iWedge2 = Face.iWedge[2];
				FMeshWedge Wedge0 = Mesh->Wedges(iWedge0);
				FMeshWedge Wedge1 = Mesh->Wedges(iWedge1);
				FMeshWedge Wedge2 = Mesh->Wedges(iWedge2);
				WedgePool(iWedge0) = Wedge0;
				WedgePool(iWedge1) = Wedge1;
				WedgePool(iWedge2) = Wedge2;
				V[0] = &Samples[Wedge0.iVertex];
				V[1] = &Samples[Wedge1.iVertex];
				V[2] = &Samples[Wedge2.iVertex];
				FTransTexture& V0 = Samples[Wedge0.iVertex];
				FTransTexture& V1 = *V[1];
				FTransTexture& V2 = *V[2];

				// Its normal.
				FVector FaceNormal = (V0.Point-V1.Point) ^ (V2.Point-V0.Point);
				FaceNormal *= DivSqrtApprox(FaceNormal.SizeSquared()+0.001f);
				V0.Normal += FaceNormal;
				V1.Normal += FaceNormal;
				V2.Normal += FaceNormal;

				// Can it be seen?
				FTransTexture& F0 = *V[0]; // the first corner as the array holds it: only so the three flags are tested in the original's order
				if( !(F0.Flags & V1.Flags & V2.Flags) )
				{
					if( (MatFlags & PF_TwoSided) || Frame->Mirror * (V0.Point | FaceNormal) < 0.f )
					{
						V0.Light.X = -1;
						V1.Light.X = -1;
						V2.Light.X = -1;

						INT FaceTop = FacePool.Add();
						FacePool(FaceTop).Face = &Face;
						if( SoftwareRendering || Owner->Style==STY_PartialMasked )
						{
							FacePool(FaceTop).Key
							=	NotWeaponHeuristic
							?	appRound( V1.Point.Z + (V0.Point.Z + V2.Point.Z) )
							:	appRound( FDistSquared(V0.Point,Hack)*FDistSquared(V1.Point,Hack)*FDistSquared(V2.Point,Hack) );
						}
					}
				}
			}
		}
	}

	// Draw them.
	if( FacePool.Num() )
	{
		// Fatness.
		UBOOL Fatten  = Owner->Fatness!=128;
		FLOAT Fatness = (Owner->Fatness/16.0)-8.0;

		// Span renderers want the farthest first.
		if( SoftwareRendering || Owner->Style==STY_PartialMasked )
			appQsort( &FacePool(0), FacePool.Num(), sizeof(FMeshFaceSort), (QSORT_COMPARE)CompareFaces );

		// Get the textures ready.
		UTexture* EnvironmentMap = NULL;
		check(Mesh->Textures.Num()<=ARRAY_COUNT(TextureInfo));
		for( i=0; i<Mesh->Textures.Num(); i++ )
		{
			if( i<8 && Owner->MultiSkins[i] && Owner->MultiSkins[i]!=Mesh->GetTexture( i, Owner ) )
				Textures[i] = Owner->MultiSkins[i];
			else
				Textures[i] = Mesh->GetTexture( i, Owner );
			if( Textures[i] )
			{
				Textures[i] = Textures[i]->Get( Frame->Viewport->CurrentTime );
				Textures[i]->Lock( TextureInfo[i], Frame->Viewport->CurrentTime, -1, Frame->Viewport->RenDev );
				EnvironmentMap = Textures[i];
			}
		}
		if( Owner->bMultiTextureOn )
		{
			if( Owner->MultiTextureTwo )
				EnvironmentMap = Owner->MultiTextureTwo;
		}
		else if( Owner->Texture )
			EnvironmentMap = Owner->Texture;
		else if( Owner->Region.Zone && Owner->Region.Zone->EnvironmentMap )
			EnvironmentMap = Owner->Region.Zone->EnvironmentMap;
		else if( Owner->Level->EnvironmentMap )
			EnvironmentMap = Owner->Level->EnvironmentMap;
		if( EnvironmentMap==NULL )
		{
			Mark.Pop();
			return;
		}
		check(EnvironmentMap);
		EnvironmentMap->Lock( EnvironmentInfo, Frame->Viewport->CurrentTime, -1, Frame->Viewport->RenDev );

		// Find the lights that reach the mesh.
		STAT(clock(GStat.MeshLightSetupTime));
		ExtraFlags |= GLightManager->SetupForActor( Frame, LightSink, LeafLights, Volumetrics );
		STAT(unclock(GStat.MeshLightSetupTime));

		// A device that traces shadows takes them off the mesh, by its lights.
		if( TracingMesh( Frame ) )
			GLightManager->TraceActor( Owner );

		// Light the vertices.
		STAT(clock(GStat.MeshLightTime));
		for( i=0; i<VertexSubset; i++ )
		{
			FTransSample& Vert = Samples[i];
			if( Vert.Light.X == -1 )
			{
				// Its normal.
				FVector Norm = Vert.Normal * DivSqrtApprox(Vert.Normal.SizeSquared()+0.001f);
				Vert.Normal = FPlane( Vert.Point, Norm );

				// Fatten it.
				if( Fatten )
				{
					Vert.Point += Vert.Normal * Fatness;
					Vert.ComputeOutcode( Frame );
				}

				Vert.Light = GLightManager->Light( Vert, ExtraFlags );
				Vert.Fog   = GLightManager->Fog( Vert, ExtraFlags );

				if( !Vert.Flags )
					Vert.Project( Frame );
			}
		}
		STAT(unclock(GStat.MeshLightTime));

		// Draw the triangles, twice when two textures are blended together.
		STAT(GStat.MeshPolyCount+=FacePool.Num());
		MatIndex = -1;
		FTextureInfo* Info = NULL;
		bool UseSecond = 0;
		for( INT Pass=0; Pass<2; Pass++ )
		{
			if( Owner->bMultiTextureOn )
			{
				FLOAT GlowOne = Owner->MultiTextureOneScaleGlow;
				FLOAT GlowTwo = Owner->MultiTextureTwoScaleGlow;
				if( Pass==0 )
				{
					GetPolyFlags2( ExtraFlags, Owner->MultiTextureOneStyle );
					if( ExtraFlags & PF_Blended )
						if( !Frame->Viewport->RenDev->SetBlendRatio( GlowOne ) )
							ExtraFlags = (ExtraFlags & ~PF_Blended) | PF_Translucent;
					if( Owner->bMultiTextureOneUnlit )
					{
						GUnlitColor = Owner->ColorFilter * Clamp( GlowOne, 0.f, 1.f );
						ExtraFlags |= PF_Unlit;
					}
					else if( !(ExtraFlags & PF_Blended) && GlowOne<1.f )
					{
						FLOAT Scale = Max( GlowOne, 0.01f );
						for( i=0; i<VertexSubset; i++ )
							Samples[i].Light *= Scale;
					}
					if( ExtraFlags & (PF_Blended | PF_Translucent) )
						ExtraFlags |= PF_Occlude;
				}
				else
				{
					GetPolyFlags2( ExtraFlags, Owner->MultiTextureTwoStyle );
					MatIndex = -1;
					if( Owner->MultiTextureTwo )
						UseSecond = 1;
					if( Owner->bMultiTextureEnvMap )
						ExtraFlags |= PF_Environment;
					Fatten = Owner->MultiTextureTwoFatness!=128;
					if( ExtraFlags & PF_Blended )
						Frame->Viewport->RenDev->SetBlendRatio( GlowTwo );
					ExtraFlags &= ~PF_Unlit;
					if( Owner->bMultiTextureTwoUnlit )
					{
						GUnlitColor = Owner->ColorFilter * Clamp( GlowTwo, 0.f, 1.f );
						ExtraFlags |= PF_Unlit;
					}
					if( Fatten || (!Owner->bMultiTextureTwoUnlit && !(ExtraFlags & PF_Blended) && GlowTwo<1.f) )
					{
						FLOAT Scale = GlowTwo;
						Fatness = (Owner->MultiTextureTwoFatness/16.0)-8.0 - Fatness;
						bool DoScale = 1;
						if( GlowTwo>=1.f )
							DoScale = 0;
						for( i=0; i<VertexSubset; i++ )
						{
							FTransTexture& Vert = Samples[i];
							if( DoScale )
								Vert.Light *= Scale;
							if( Fatten )
							{
								Vert.Point += Vert.Normal * Fatness;
								Vert.ComputeOutcode( Frame );
								if( !Vert.Flags )
									Vert.Project( Frame );
							}
						}
					}
				}
			}
			else if( ExtraFlags & PF_Blended )
			{
				// Fill the depth buffer first.
				if( Pass==0 )
				{
					URenderDevice* RenDev = Frame->Viewport->RenDev;
					if( RenDev->SetBlendRatio( 0.f ) )
					{
						if( RenDev->SpanBased || Owner->bMultiMeshRenderInitial )
						{
							RenDev->SetBlendRatio( Owner->ScaleGlow );
							Pass = 1;
						}
						else ExtraFlags |= PF_Occlude;
					}
					else
					{
						Pass = 1;
						ExtraFlags = (ExtraFlags & ~PF_Blended) | PF_Translucent;
					}
				}
				else
				{
					Frame->Viewport->RenDev->SetBlendRatio( Owner->ScaleGlow );
					ExtraFlags &= ~PF_Occlude;
				}
			}
			else Pass++;

			for( i=0; i<FacePool.Num(); i++ )
			{
				FMeshFace& Face = *FacePool(i).Face;
				if( MatIndex != Face.MaterialIndex )
				{
					// Its texture.
					MatIndex = Face.MaterialIndex;
					MatFlags = Mesh->Materials(MatIndex).PolyFlags | ExtraFlags;
					INT TexIndex = Mesh->Materials(MatIndex).TextureIndex;
					if( Owner->Style==STY_PartialMasked && Textures[TexIndex] )
						MatFlags |= Textures[TexIndex]->PolyFlags;
					Info = (Textures[TexIndex] && !(MatFlags & PF_Environment) && !UseSecond) ? &TextureInfo[TexIndex] : &EnvironmentInfo;
					UScale = Info->UScale * Info->USize/256.f;
					VScale = Info->VScale * Info->VSize/256.f;
				}

				// Its corners.
				FMeshWedge Wedge0 = WedgePool(Face.iWedge[0]);
				FMeshWedge Wedge1 = WedgePool(Face.iWedge[1]);
				FMeshWedge Wedge2 = WedgePool(Face.iWedge[2]);
				FTransTexture* Pts[6];
				Pts[0] = &Samples[Wedge0.iVertex];
				Pts[1] = &Samples[Wedge1.iVertex];
				Pts[2] = &Samples[Wedge2.iVertex];
				Pts[0]->U = Wedge0.TexUV.U * UScale;
				Pts[1]->U = Wedge1.TexUV.U * UScale;
				Pts[2]->U = Wedge2.TexUV.U * UScale;
				Pts[0]->V = Wedge0.TexUV.V * VScale;
				Pts[1]->V = Wedge1.TexUV.V * VScale;
				Pts[2]->V = Wedge2.TexUV.V * VScale;
				if( Frame->Mirror == -1 )
					Exchange( Pts[2], Pts[0] );
				RenderSubsurface( Frame, *Info, SpanBuffer, Pts, MatFlags, 0 );
			}

			// Its shadow.
			if( Owner->bProjectsShadows && ((!Owner->bMultiTextureOn && Pass==1) || (Owner->bMultiTextureOn && Pass==0)) )
				PrepareProjectedShadow( Sprite, Frame, Samples, &WedgePool(0) );
		}
		GLightManager->FinishActor();

		for( i=0; i<Mesh->Textures.Num(); i++ )
			if( Textures[i] )
				Textures[i]->Unlock( TextureInfo[i] );
		EnvironmentMap->Unlock( EnvironmentInfo );
	}

	STAT(GStat.MeshCount++);
	STAT(unclock(GStat.MeshTime));
	Mark.Pop();
	unguardf(( TEXT("(%s)"), Owner->Mesh->GetFullName() ));
}

/*------------------------------------------------------------------------------
	The End.
------------------------------------------------------------------------------*/
