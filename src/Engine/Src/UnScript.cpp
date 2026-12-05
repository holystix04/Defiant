/*=============================================================================
	UnScript.cpp: The natives of actors, and running their script code.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include "UnNet.h"
#include <math.h>


// C3DEngine.cpp.
void C3DActorInit( AActor* Actor );
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation );
void C3DToUnreal( C3DTRMATRIX& Matrix, FVector& Location, FRotator& Rotation, UMesh* Mesh, AActor* Actor );
void C3DFromUnreal( FVector& Location, FRotator& Rotation, C3DTRMATRIX& Matrix );
void C3DToCoords( C3DTRMATRIX& Matrix, FCoords& Coords );

// Latent action of C3DFinishAnim.
#define EPOLL_C3DFinishAnim 400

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
	Physics modes that follow paths.
-----------------------------------------------------------------------------*/

// Weight of a point at distance F along a spline.
FLOAT Splerp( FLOAT F )
{
	FLOAT S = Square(F);
	return (1.0/16.0)*S*S - (1.0/2.0)*S + 1.0;
}

// Interpolates along a path.
void AActor::physPathing( FLOAT DeltaTime )
{
	guard(AActor::physPathing);
	while( PhysRate!=0.0 && bInterpolating && DeltaTime>0.0 )
	{
		AInterpolationPoint* Dest = Cast<AInterpolationPoint>( Target );

		// Speed, of the actor and of the level.
		FLOAT RateModifier = 1.0;
		if( Dest && Dest->Next )
			RateModifier = Dest->RateModifier * (1.0 - PhysAlpha) + Dest->Next->RateModifier * PhysAlpha;
		Level->TimeDilation = Dest->GameSpeedModifier * (1.0 - PhysAlpha) + Dest->Next->GameSpeedModifier * PhysAlpha;

		// Screen flash and field of view.
		if( IsA(APlayerPawn::StaticClass()) )
		{
			((APlayerPawn*)this)->FlashScale = FVector(1,1,1)*(((APlayerPawn*)this)->DesiredFlashScale = (Dest->ScreenFlashScale * (1.0 - PhysAlpha) + Dest->Next->ScreenFlashScale * PhysAlpha));
			((APlayerPawn*)this)->FlashFog   = ((APlayerPawn*)this)->DesiredFlashFog   = (Dest->ScreenFlashFog   * (1.0 - PhysAlpha) + Dest->Next->ScreenFlashFog   * PhysAlpha);
			((APlayerPawn*)this)->FovAngle                                             = (Dest->FovModifier      * (1.0 - PhysAlpha) + Dest->Next->FovModifier      * PhysAlpha) * ((APlayerPawn*)GetClass()->GetDefaultObject())->FovAngle;
		}

		// Advance.
		FLOAT OldAlpha  = PhysAlpha;
		FLOAT DestAlpha = PhysAlpha + PhysRate * RateModifier * DeltaTime;
		PhysAlpha       = Clamp( DestAlpha, 0.f, 1.f );

		// To the new place and orientation.
		if( Dest && Dest->Next )
		{
			FCheckResult Hit;
			FVector NewLocation;
			FRotator NewRotation;
			if( Dest->Prev && Dest->Next->Next )
			{
				// Cubic spline.
				FLOAT W0 = Splerp(PhysAlpha+1.0);
				FLOAT W1 = Splerp(PhysAlpha+0.0);
				FLOAT W2 = Splerp(PhysAlpha-1.0);
				FLOAT W3 = Splerp(PhysAlpha-2.0);
				FLOAT RW = 1.0 / (W0 + W1 + W2 + W3);
				NewLocation = (W0*Dest->Prev->Location + W1*Dest->Location + W2*Dest->Next->Location + W3*Dest->Next->Next->Location)*RW;
				NewRotation = (W0*Dest->Prev->Rotation + W1*Dest->Rotation + W2*Dest->Next->Rotation + W3*Dest->Next->Next->Rotation)*RW;
			}
			else
			{
				// Linear.
				FLOAT W0 = 1.0 - PhysAlpha;
				FLOAT W1 = PhysAlpha;
				NewLocation = W0*Dest->Location + W1*Dest->Next->Location;
				NewRotation = W0*Dest->Rotation + W1*Dest->Next->Rotation;
			}
			GetLevel()->MoveActor( this, NewLocation - Location, NewRotation, Hit );
			if( IsA(APawn::StaticClass()) )
				((APawn*)this)->ViewRotation = Rotation;
		}

		// Past an end: tell both, and go on with the next point.
		if( PhysRate>0.0 && DestAlpha>1.0 )
		{
			PhysAlpha = 0.0;
			DeltaTime *= (DestAlpha - 1.0) / (DestAlpha - OldAlpha);
			if( Target )
			{
				Target->eventInterpolateEnd(this);
				eventInterpolateEnd(Target);
				if( Dest )
				{
					do
					{
						Target = Dest->Next;
						Dest = Cast<AInterpolationPoint>( Target );
					} while( Dest && Dest->bSkipNextPath );
				}
			}
		}
		else if( PhysRate<0.0 && DestAlpha<0.0 )
		{
			PhysAlpha = 1.0;
			DeltaTime *= (0.0 - DestAlpha) / (OldAlpha - DestAlpha);
			if( Target )
			{
				Target->eventInterpolateEnd(this);
				eventInterpolateEnd(Target);
				if( Dest )
				{
					do
					{
						Target = Dest->Prev;
						Dest = Cast<AInterpolationPoint>( Target );
					} while( Dest && Dest->bSkipNextPath );
				}
			}
			eventInterpolateEnd(NULL);
		}
		else DeltaTime=0.0;
	};
	unguard;
}

// Interpolates along one of The Collective's paths.
void AActor::CTVE_physPathing( FLOAT DeltaTime )
{
	guard(AActor::CTVE_physPathing);
	while( PhysRate!=0.0 && bInterpolating && DeltaTime>0.0 )
	{
		ACTVE_InterpolationPoint* Dest = Cast<ACTVE_InterpolationPoint>( Target );

		// Speed, of the actor and of the level.
		FLOAT RateModifier = 1.0;
		if( Dest && Dest->Next )
			RateModifier = Dest->RateModifier * (1.0 - PhysAlpha) + Dest->Next->RateModifier * PhysAlpha;
		Level->TimeDilation = Dest->GameSpeedModifier * (1.0 - PhysAlpha) + Dest->Next->GameSpeedModifier * PhysAlpha;

		// Screen flash and field of view.
		if( IsA(APlayerPawn::StaticClass()) )
		{
			((APlayerPawn*)this)->FlashScale = FVector(1,1,1)*(((APlayerPawn*)this)->DesiredFlashScale = (Dest->ScreenFlashScale * (1.0 - PhysAlpha) + Dest->Next->ScreenFlashScale * PhysAlpha));
			((APlayerPawn*)this)->FlashFog   = ((APlayerPawn*)this)->DesiredFlashFog   = (Dest->ScreenFlashFog   * (1.0 - PhysAlpha) + Dest->Next->ScreenFlashFog   * PhysAlpha);
			((APlayerPawn*)this)->FovAngle                                             = (Dest->FovModifier      * (1.0 - PhysAlpha) + Dest->Next->FovModifier      * PhysAlpha) * ((APlayerPawn*)GetClass()->GetDefaultObject())->FovAngle;
		}

		// Advance.
		FLOAT OldAlpha  = PhysAlpha;
		FLOAT DestAlpha = PhysAlpha + PhysRate * RateModifier * DeltaTime;
		PhysAlpha       = Clamp( DestAlpha, 0.f, 1.f );

		// To the new place and orientation.
		if( Dest && Dest->Next )
		{
			FCheckResult Hit;
			FVector NewLocation;
			FRotator NewRotation;
			if( Dest->Prev && Dest->Next->Next )
			{
				// Cubic spline.
				FLOAT W0 = Splerp(PhysAlpha+1.0);
				FLOAT W1 = Splerp(PhysAlpha+0.0);
				FLOAT W2 = Splerp(PhysAlpha-1.0);
				FLOAT W3 = Splerp(PhysAlpha-2.0);
				FLOAT RW = 1.0 / (W0 + W1 + W2 + W3);
				NewLocation = (W0*Dest->Prev->Location + W1*Dest->Location + W2*Dest->Next->Location + W3*Dest->Next->Next->Location)*RW;
				C3DInterpolateRotation( NewRotation, Dest, PhysAlpha );
			}
			else
			{
				// Linear.
				FLOAT W0 = 1.0 - PhysAlpha;
				FLOAT W1 = PhysAlpha;
				NewLocation = W0*Dest->Location + W1*Dest->Next->Location;
				NewRotation = W0*Dest->Rotation + W1*Dest->Next->Rotation;
			}
			GetLevel()->MoveActor( this, NewLocation - Location, NewRotation, Hit );
			if( IsA(APawn::StaticClass()) )
				((APawn*)this)->ViewRotation = Rotation;
		}

		// Past an end: tell both, and go on with the next point.
		if( PhysRate>0.0 && DestAlpha>1.0 )
		{
			PhysAlpha = 0.0;
			DeltaTime *= (DestAlpha - 1.0) / (DestAlpha - OldAlpha);
			if( Target )
			{
				Target->eventInterpolateEnd(this);
				if( Target )
				{
					eventInterpolateEnd(Target);
					if( Dest )
					{
						do
						{
							Target = Dest->Next;
							Dest = Cast<ACTVE_InterpolationPoint>( Target );
						} while( Dest && Dest->bSkipNextPath );
					}
				}
			}
		}
		else if( PhysRate<0.0 && DestAlpha<0.0 )
		{
			PhysAlpha = 1.0;
			DeltaTime *= (0.0 - DestAlpha) / (OldAlpha - DestAlpha);
			if( Target )
			{
				Target->eventInterpolateEnd(this);
				if( Target )
				{
					eventInterpolateEnd(Target);
					if( Dest )
					{
						do
						{
							Target = Dest->Prev;
							Dest = Cast<ACTVE_InterpolationPoint>( Target );
						} while( Dest && Dest->bSkipNextPath );
					}
				}
			}
			eventInterpolateEnd(NULL);
		}
		else DeltaTime=0.0;
	};
	unguard;
}

// Moves a mover between its keys.
void AActor::physMovingBrush( FLOAT DeltaTime )
{
	guard(physMovingBrush);
	if( IsA(AMover::StaticClass()) )
	{
		AMover* Mover = (AMover*)this;
		INT KeyNum    = Clamp( (INT)Mover->KeyNum, (INT)0, (INT)ARRAY_COUNT(Mover->KeyPos) );
		while( Mover->bInterpolating && DeltaTime>0.0 )
		{
			// Advance.
			FLOAT NewAlpha = Mover->PhysAlpha + DeltaTime * Mover->PhysRate;
			if( NewAlpha > 1.0 )
			{
				DeltaTime *= (NewAlpha - 1.0) / (NewAlpha - Mover->PhysAlpha);
				NewAlpha   = 1.0;
			}
			else DeltaTime = 0.0;

			// Ease in and out: f(0)=0, f(1)=1, f'(0)=f'(1)=0.
			FLOAT RenderAlpha;
			if( Mover->MoverGlideType == MV_GlideByTime )
				RenderAlpha = 3.0*NewAlpha*NewAlpha - 2.0*NewAlpha*NewAlpha*NewAlpha;
			else
				RenderAlpha = NewAlpha;

			// Move.
			FCheckResult Hit(1.0);
			if( GetLevel()->MoveActor
			(
				Mover,
				Mover->OldPos + ((Mover->BasePos + Mover->KeyPos[KeyNum]) - Mover->OldPos) * RenderAlpha - Mover->Location,
				Mover->OldRot + ((Mover->BaseRot + Mover->KeyRot[KeyNum]) - Mover->OldRot) * RenderAlpha,
				Hit
			) )
			{
				// Moved.
				Mover->PhysAlpha = NewAlpha;
				if( NewAlpha == 1.0 )
				{
					// Arrived.
					Mover->bInterpolating = 0;
					Mover->eventInterpolateEnd( NULL );
				}
			}
		}
	}
	unguard;
}

void AActor::InitExecution()
{
	guard(AActor::InitExecution);
	UObject::InitExecution();
	check(GetStateFrame());
	check(GetStateFrame()->Object==this);
	check(GetLevel()!=NULL);
	check(GetLevel()->Actors(0)!=NULL);
	check(GetLevel()->Actors(0)==Level);
	check(Level!=NULL);
	unguardobj;
}

/*-----------------------------------------------------------------------------
	Console, log, clipboard and network natives.
-----------------------------------------------------------------------------*/

void AActor::execConsoleCommand( FFrame& Stack, RESULT_DECL )
{
	guard(UObject::execConsoleCommand);
	P_GET_STR(Command);
	P_FINISH;
	FStringOutputDevice StrOut;
	GetLevel()->Engine->Exec( *Command, StrOut );
	*(FString*)Result = *StrOut;
	unguard;
}

void AActor::execError( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execError);
	P_GET_STR(S);
	P_FINISH;
	Stack.Log( *S );
	GetLevel()->DestroyActor( this );
	unguardexecSlow;
}

void APlayerPawn::execClientTravel( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APlayerPawn::execClientTravel);
	P_GET_STR(URL);
	P_GET_BYTE(TravelType);
	P_GET_UBOOL(bItems);
	P_FINISH;
	if( Player )
	{
		eventPreClientTravel();

		// Sign the URL with the player's secret.
		BYTE Digest[16];
		FMD5Context Context;
		appMD5Init( &Context );
		appMD5Update( &Context, (BYTE*)*PlayerReplicationInfo->PlayerName, PlayerReplicationInfo->PlayerName.Len() );
		appMD5Update( &Context, (BYTE*)*ngWorldSecret, ngWorldSecret.Len() );
		appMD5Final( Digest, &Context );
		URL += FString::Printf( TEXT("?Checksum=") );
		for( INT i=0; i<16; i++ )
			URL += FString::Printf( TEXT("%02x"), Digest[i] );

		GetLevel()->Engine->SetClientTravel( Player, *URL, bItems, (ETravelType)TravelType );
	}
	unguardexecSlow;
}

void APlayerPawn::execGetPlayerNetworkAddress( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execGetPlayerNetworkAddress);
	P_FINISH;
	if( Player && Player->IsA(UNetConnection::StaticClass()) )
		*(FString*)Result = Cast<UNetConnection>(Player)->LowLevelGetRemoteAddress();
	else
		*(FString*)Result = TEXT("");
	unguard;
}

void APlayerPawn::execCopyToClipboard( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execCopyToClipboard);
	P_GET_STR(Text);
	P_FINISH;
	appClipboardCopy( *Text );
	unguard;
}

void APlayerPawn::execPasteFromClipboard( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execCopyToClipboard);
	P_GET_STR(Text);
	P_FINISH;
	*(FString*)Result = appClipboardPaste();
	unguard;
}

void ALevelInfo::execGetLocalURL( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ALevelInfo::execGetLocalURL);
	P_FINISH;
	*(FString*)Result = GetLevel()->URL.String();
	unguardexecSlow;
}

void ALevelInfo::execGetAddressURL( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ALevelInfo::execGetAddressURL);
	P_FINISH;
	*(FString*)Result = FString::Printf( TEXT("%s:%i"), *GetLevel()->URL.Host, GetLevel()->URL.Port );
	unguardexecSlow;
}

void APawn::execClientHearSound( FFrame& Stack, RESULT_DECL )
{
	guard(APawn::execClientHearSound);
	P_GET_OBJECT(AActor,Actor);
	P_GET_INT(Id);
	P_GET_OBJECT(USound,Sound);
	P_GET_VECTOR(SoundLocation);
	P_GET_VECTOR(Parameters);
	P_FINISH;
	FLOAT Volume = 0.01 * Parameters.X;
	FLOAT Radius = Parameters.Y;
	FLOAT Pitch  = 0.01 * Parameters.Z;
	if
	(	IsA(APlayerPawn::StaticClass())
	&&	((APlayerPawn*)this)->Player
	&&	((APlayerPawn*)this)->Player->IsA(UViewport::StaticClass())
	&&	GetLevel()->Engine->Audio )
	{
		if( Actor && Actor->bDeleteMe )
			Actor = NULL;
		GetLevel()->Engine->Audio->PlaySound( Actor, Id, Sound, SoundLocation, Volume, Radius ? Radius : 1600.f, Pitch, -1.f );
	}
	DEBUG_EXEC(execClientHearSound,TEXT("0"));
	unguardexec;
}

/*-----------------------------------------------------------------------------
	Latent natives.
-----------------------------------------------------------------------------*/

void AActor::execSleep( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSleep);
	P_GET_FLOAT(Seconds);
	P_FINISH;
	GetStateFrame()->LatentAction = EPOLL_Sleep;
	LatentFloat = Seconds;
	DEBUG_EXEC(execSleep,TEXT("0"));
	unguardexecSlow;
}

void AActor::execFinishAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execFinishAnim);
	P_FINISH;

	// A looping one ends with the sequence.
	if( bAnimLoop )
	{
		bAnimLoop     = 0;
		bAnimFinished = 0;
	}

	// Wait for it to end.
	if( IsAnimating() && AnimFrame<1.0 )
		GetStateFrame()->LatentAction = EPOLL_FinishAnim;
	DEBUG_EXEC(execFinishAnim,TEXT("0"));
	unguardexecSlow;
}

void AActor::execFinishInterpolation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execFinishInterpolation);
	P_FINISH;
	GetStateFrame()->LatentAction = EPOLL_FinishInterpolation;
	unguardexecSlow;
}

void AActor::execPollSleep( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPollSleep);
	FLOAT DeltaSeconds = *(FLOAT*)Result;
	if( (LatentFloat-=DeltaSeconds) < 0.5 * DeltaSeconds )
		GetStateFrame()->LatentAction = 0;
	unguardexecSlow;
}
IMPLEMENT_FUNCTION( AActor, EPOLL_Sleep, execPollSleep );

void AActor::execPollFinishAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPollFinishAnim);
	if( bAnimFinished )
		GetStateFrame()->LatentAction = 0;
	unguardexecSlow;
}
IMPLEMENT_FUNCTION( AActor, EPOLL_FinishAnim, execPollFinishAnim );

void AActor::execPollFinishInterpolation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPollFinishInterpolation);
	if( !bInterpolating )
		GetStateFrame()->LatentAction = 0;
	unguardexecSlow;
}
IMPLEMENT_FUNCTION( AActor, EPOLL_FinishInterpolation, execPollFinishInterpolation );

/*-----------------------------------------------------------------------------
	Vertex animation natives.
-----------------------------------------------------------------------------*/

void AActor::execPlayAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPlayAnim);
	P_GET_NAME(SequenceName);
	P_GET_FLOAT_OPTX(PlayAnimRate,1.0);
	P_GET_FLOAT_OPTX(TweenTime,-1.0);
	P_FINISH;
	if( Mesh )
	{
		const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( SequenceName );
		if( Seq )
		{
			// Play it once.
			if( AnimSequence == NAME_None )
				TweenTime = 0.0;
			AnimSequence   = SequenceName;
			AnimRate       = PlayAnimRate * Seq->Rate / Seq->NumFrames;
			AnimLast       = 1.0 - 1.0 / Seq->NumFrames;
			bAnimNotify    = Seq->Notifys.Num()!=0;
			bAnimFinished  = 0;
			bAnimLoop      = 0;
			bAnimReversed  = 0;
			TweenAnimFrame = 0.0;
			if( AnimLast == 0.0 )
			{
				// A pose.
				AnimMinRate = 0.0;
				bAnimNotify = 0;
				OldAnimRate = 0;
				if( TweenTime > 0.0 )
					TweenRate = 1.0 / TweenTime;
				else
					TweenRate = 10.0;
				AnimFrame = -1.0 / Seq->NumFrames;
				AnimRate  = 0;
			}
			else if( TweenTime > 0.0 )
			{
				TweenRate = 1.0 / (TweenTime * Seq->NumFrames);
				AnimFrame = -1.0 / Seq->NumFrames;
			}
			else if( TweenTime == -1.0 )
			{
				// Tween at the pace of the last animation.
				AnimFrame = -1.0 / Seq->NumFrames;
				if( OldAnimRate > 0 )
					TweenRate = OldAnimRate;
				else if( OldAnimRate < 0 )
					TweenRate = ::Max( 0.5f * AnimRate, -1 * Velocity.Size() * OldAnimRate );
				else
					TweenRate = 1.0 / (0.025 * Seq->NumFrames);
			}
			else
			{
				TweenRate = 0.0;
				AnimFrame = 0.001;
			}

			// What clients see.
			FPlane OldSimAnim = SimAnim;
			SimAnim.X = 10000 * AnimFrame;
			SimAnim.Y = 5000 * AnimRate;
			if( SimAnim.Y > 32767 )
				SimAnim.Y = 32767;
			SimAnim.Z = 1000 * TweenRate;
			SimAnim.W = 10000 * AnimLast;
			if( OldSimAnim == SimAnim )
				SimAnim.W = SimAnim.W + 1;
			OldAnimRate = AnimRate;
		}
		else Stack.Logf( TEXT("PlayAnim: Sequence '%s' not found in Mesh '%s'"), *SequenceName, Mesh->GetName() );
	} else Stack.Logf( TEXT("PlayAnim: No mesh") );
	DEBUG_EXEC(execPlayAnim,*SequenceName);
	unguardexecSlow;
}

void AActor::execLoopAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execLoopAnim);
	P_GET_NAME(SequenceName);
	P_GET_FLOAT_OPTX(PlayAnimRate,1.0);
	P_GET_FLOAT_OPTX(TweenTime,-1.0);
	P_GET_FLOAT_OPTX(MinRate,0.0);
	P_FINISH;
	if( Mesh )
	{
		const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( SequenceName );
		if( Seq )
		{
			if( AnimSequence==SequenceName && bAnimLoop && IsAnimating() )
			{
				// Already looping: only the speed changes.
				AnimRate      = PlayAnimRate * Seq->Rate / Seq->NumFrames;
				bAnimFinished = 0;
				AnimMinRate   = MinRate!=0.0 ? MinRate * (Seq->Rate / Seq->NumFrames) : 0.0;
				FPlane OldSimAnim = SimAnim;
				OldAnimRate   = AnimRate;
				SimAnim.Y = 5000 * AnimRate;
				SimAnim.W = -10000 * (1.0 - 1.0 / Seq->NumFrames);
				if( OldSimAnim == SimAnim )
					SimAnim.W = SimAnim.W + 1;
				return;
			}
			if( AnimSequence == NAME_None )
				TweenTime = 0.0;
			AnimSequence   = SequenceName;
			AnimRate       = PlayAnimRate * Seq->Rate / Seq->NumFrames;
			AnimLast       = 1.0 - 1.0 / Seq->NumFrames;
			AnimMinRate    = MinRate!=0.0 ? MinRate * (Seq->Rate / Seq->NumFrames) : 0.0;
			bAnimNotify    = Seq->Notifys.Num()!=0;
			bAnimFinished  = 0;
			bAnimLoop      = 1;
			bAnimReversed  = 0;
			TweenAnimFrame = 0.0;
			if( AnimLast == 0.0 )
			{
				// A pose.
				AnimMinRate = 0.0;
				bAnimNotify = 0;
				OldAnimRate = 0;
				if( TweenTime > 0.0 )
					TweenRate = 1.0 / TweenTime;
				else
					TweenRate = 10.0;
				AnimFrame = -1.0 / Seq->NumFrames;
				AnimRate  = 0;
			}
			else if( TweenTime > 0.0 )
			{
				TweenRate = 1.0 / (TweenTime * Seq->NumFrames);
				AnimFrame = -1.0 / Seq->NumFrames;
			}
			else if( TweenTime == -1.0 )
			{
				// Tween at the pace of the last animation.
				AnimFrame = -1.0 / Seq->NumFrames;
				if( OldAnimRate > 0 )
					TweenRate = OldAnimRate;
				else if( OldAnimRate < 0 )
					TweenRate = ::Max( 0.5f * AnimRate, -1 * Velocity.Size() * OldAnimRate );
				else
					TweenRate = 1.0 / (0.025 * Seq->NumFrames);
			}
			else
			{
				TweenRate = 0.0;
				AnimFrame = 0.0001;
			}

			// What clients see.
			OldAnimRate = AnimRate;
			SimAnim.X = 10000 * AnimFrame;
			SimAnim.Y = 5000 * AnimRate;
			if( SimAnim.Y > 32767 )
				SimAnim.Y = 32767;
			SimAnim.Z = 1000 * TweenRate;
			SimAnim.W = -10000 * AnimLast;
		}
		else Stack.Logf( TEXT("LoopAnim: Sequence '%s' not found in Mesh '%s'"), *SequenceName, Mesh->GetName() );
	} else Stack.Logf( TEXT("LoopAnim: No mesh") );
	DEBUG_EXEC(execLoopAnim,*SequenceName);
	unguardexecSlow;
}

void AActor::execTweenAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTweenAnim);
	P_GET_NAME(SequenceName);
	P_GET_FLOAT(TweenTime);
	P_FINISH;
	if( Mesh )
	{
		const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( SequenceName );
		if( Seq )
		{
			// Tween to its first frame.
			AnimSequence   = SequenceName;
			AnimLast       = 0.0;
			AnimMinRate    = 0.0;
			bAnimNotify    = 0;
			bAnimFinished  = 0;
			bAnimLoop      = 0;
			AnimRate       = 0;
			OldAnimRate    = 0;
			TweenAnimFrame = 0.0;
			if( TweenTime > 0.0 )
			{
				TweenRate = 1.0 / (TweenTime * Seq->NumFrames);
				AnimFrame = -1.0 / Seq->NumFrames;
			}
			else
			{
				TweenRate = 0.0;
				AnimFrame = 0.0;
			}

			// What clients see.
			SimAnim.X = 10000 * AnimFrame;
			SimAnim.Y = 0;
			SimAnim.Z = 1000 * TweenRate;
			SimAnim.W = 0;
		}
		else Stack.Logf( TEXT("TweenAnim: Sequence '%s' not found in Mesh '%s'"), *SequenceName, Mesh->GetName() );
	} else Stack.Logf( TEXT("TweenAnim: No mesh") );
	DEBUG_EXEC(execTweenAnim,*SequenceName);
	unguardexecSlow;
}

void AActor::execIsAnimating( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execIsAnimating);
	P_FINISH;
	*(DWORD*)Result = IsAnimating();
	DEBUG_EXEC(execIsAnimating,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execGetAnimGroup( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execGetAnimGroup);
	P_GET_NAME(SequenceName);
	P_FINISH;
	*(FName*)Result = NAME_None;
	if( Mesh )
	{
		if( SequenceName == NAME_None )
			return;
		const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( SequenceName );
		if( Seq )
		{
			*(FName*)Result = Seq->Group;
		}
		else Stack.Logf( TEXT("GetAnimGroup: Sequence '%s' not found in Mesh '%s' or any of its alternative meshes."), *SequenceName, Mesh->GetName() );
	} else Stack.Logf( TEXT("GetAnimGroup: No mesh") );
	DEBUG_EXEC(execGetAnimGroup,**(FName*)Result);
	unguardexecSlow;
}

void AActor::execHasAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execHasAnim);
	P_GET_NAME(SequenceName);
	P_FINISH;
	if( Mesh )
	{
		*(DWORD*)Result = Mesh->GetAnimSeq( SequenceName ) != NULL;
	} else Stack.Logf( TEXT("HasAnim: No mesh") );
	unguardexecSlow;
}

void AActor::execPerformPhysics( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPerformPhysics);
	P_GET_FLOAT(DeltaSeconds);
	P_FINISH;
	if( Physics!=PHYS_None && Role!=ROLE_AutonomousProxy )
		performPhysics( DeltaSeconds );
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	C3D animation natives.
-----------------------------------------------------------------------------*/

void AActor::execC3DActorInit( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DActorInit);
	P_FINISH;
	C3DActorInit( this );
	unguardexecSlow;
}

// Plays an animation once on a group.
void AActor::execC3DPlayAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DPlayAnim);
	P_GET_NAME(AnimGroupName);
	P_GET_NAME(Sequence);
	P_GET_UBOOL(bBoned);
	P_GET_FLOAT_OPTX(Rate,1.0);
	P_GET_FLOAT_OPTX(TweenTime,0.2);
	P_GET_NAME_OPTX(InheritBone,NAME_None);
	P_GET_UBOOL_OPTX(bClearYaw,0);
	P_GET_UBOOL_OPTX(bClearPitch,0);
	P_GET_UBOOL_OPTX(bClearRoll,0);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroupName));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				C3DSTRING AnimName(appToAnsi(*Sequence));
				INT Anim, Alt;
				UMesh* AnimMesh = NULL;
				if( C3DFindAnimation( Mesh, AnimName, Anim, Alt, AnimMesh ) )
				{
					C3DOurMeshState->Groups[i].Alt = Alt;
					C3DOurMeshState->Groups[i].Name = AnimMesh->C3DMesh->AnimInfos[Anim].Name;
					C3DOurMeshState->Groups[i].Anim = Anim;
					C3DOurMeshState->Groups[i].Frame = 0;
					C3DOurMeshState->Groups[i].BlendFrame = 0;
					if( !bBoned )
						C3DOurMeshState->Groups[i].Type = 2;
					else
						C3DOurMeshState->Groups[i].Type = 1;
					C3DOurMeshState->Groups[i].Mode = C3DGROUP_BlendPlay;
					C3DOurMeshState->Groups[i].Rate = Rate;
					C3DOurMeshState->Groups[i].BlendEnd = TweenTime;
					if( InheritBone != NAME_None )
					{
						C3DSTRING BoneName(appToAnsi(*InheritBone));
						C3DBONESTATE* Bone = C3DOurMeshState->Root.FindBone( BoneName );
						if( Bone == NULL )
							Stack.Logf( TEXT("C3DPlayAnim: Inherit bone cannot be found.") );
						else
						{
							C3DOurMeshState->Groups[i].Target = Bone;
							C3DOurMeshState->Groups[i].Unknown5C = Bone->Bone->Name;
							if( bClearYaw )
								C3DOurMeshState->Groups[i].TargetX = 1;
							else
								C3DOurMeshState->Groups[i].TargetX = 0;
							if( bClearPitch )
								C3DOurMeshState->Groups[i].TargetY = 1;
							else
								C3DOurMeshState->Groups[i].TargetY = 0;
							if( bClearRoll )
								C3DOurMeshState->Groups[i].TargetZ = 1;
							else
								C3DOurMeshState->Groups[i].TargetZ = 0;
						}
					}
				}
				else Stack.Logf( TEXT("C3DPlayAnim: No such animation") );
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DPlayAnim: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DPlayAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DPlayAnim,*Sequence);
	unguardexecSlow;
}

// The same, round and round.
void AActor::execC3DLoopAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DLoopAnim);
	P_GET_NAME(AnimGroupName);
	P_GET_NAME(Sequence);
	P_GET_UBOOL(bBoned);
	P_GET_FLOAT_OPTX(Rate,1.0);
	P_GET_FLOAT_OPTX(TweenTime,0.2);
	P_GET_FLOAT_OPTX(MinRate,0.0);
	P_GET_NAME_OPTX(InheritBone,NAME_None);
	P_GET_UBOOL_OPTX(bClearYaw,0);
	P_GET_UBOOL_OPTX(bClearPitch,0);
	P_GET_UBOOL_OPTX(bClearRoll,0);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroupName));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				C3DSTRING AnimName(appToAnsi(*Sequence));
				INT Anim, Alt;
				UMesh* AnimMesh = NULL;
				if( C3DFindAnimation( Mesh, AnimName, Anim, Alt, AnimMesh ) )
				{
					C3DOurMeshState->Groups[i].Alt = Alt;
					if( C3DOurMeshState->Groups[i].Anim != Anim )
					{
						C3DOurMeshState->Groups[i].Name = AnimMesh->C3DMesh->AnimInfos[Anim].Name;
						C3DOurMeshState->Groups[i].Anim = Anim;
						C3DOurMeshState->Groups[i].Frame = 0;
						C3DOurMeshState->Groups[i].BlendFrame = 0;
					}
					if( !bBoned )
						C3DOurMeshState->Groups[i].Type = 2;
					else
						C3DOurMeshState->Groups[i].Type = 1;
					C3DOurMeshState->Groups[i].Mode = C3DGROUP_BlendLoop;
					C3DOurMeshState->Groups[i].Rate = Rate;
					C3DOurMeshState->Groups[i].BlendEnd = TweenTime;
					if( InheritBone != NAME_None )
					{
						C3DSTRING BoneName(appToAnsi(*InheritBone));
						C3DBONESTATE* Bone = C3DOurMeshState->Root.FindBone( BoneName );
						if( Bone == NULL )
							Stack.Logf( TEXT("C3DLoopAnim: Inherit bone cannot be found.") );
						else
						{
							C3DOurMeshState->Groups[i].Target = Bone;
							C3DOurMeshState->Groups[i].Unknown5C = Bone->Bone->Name;
							if( bClearYaw )
								C3DOurMeshState->Groups[i].TargetX = 1;
							else
								C3DOurMeshState->Groups[i].TargetX = 0;
							if( bClearPitch )
								C3DOurMeshState->Groups[i].TargetY = 1;
							else
								C3DOurMeshState->Groups[i].TargetY = 0;
							if( bClearRoll )
								C3DOurMeshState->Groups[i].TargetZ = 1;
							else
								C3DOurMeshState->Groups[i].TargetZ = 0;
						}
					}
				}
				else Stack.Logf( TEXT("C3DLoopAnim: No such animation") );
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DLoopAnim: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DLoopAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DLoopAnim,*Sequence);
	unguardexecSlow;
}

// Blends to an animation's first frame and holds it.
void AActor::execC3DTweenAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DTweenAnim);
	P_GET_NAME(AnimGroupName);
	P_GET_NAME(Sequence);
	P_GET_UBOOL(bBoned);
	P_GET_FLOAT(TweenTime);
	P_GET_NAME_OPTX(InheritBone,NAME_None);
	P_GET_UBOOL_OPTX(bClearYaw,0);
	P_GET_UBOOL_OPTX(bClearPitch,0);
	P_GET_UBOOL_OPTX(bClearRoll,0);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroupName));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				C3DSTRING AnimName(appToAnsi(*Sequence));
				INT Anim, Alt;
				UMesh* AnimMesh = NULL;
				if( C3DFindAnimation( Mesh, AnimName, Anim, Alt, AnimMesh ) )
				{
					C3DOurMeshState->Groups[i].Alt = Alt;
					if( C3DOurMeshState->Groups[i].Anim != Anim )
					{
						C3DOurMeshState->Groups[i].Name = AnimMesh->C3DMesh->AnimInfos[Anim].Name;
						C3DOurMeshState->Groups[i].Anim = Anim;
						C3DOurMeshState->Groups[i].BlendFrame = 0;
					}
					if( !bBoned )
						C3DOurMeshState->Groups[i].Type = 2;
					else
						C3DOurMeshState->Groups[i].Type = 1;
					C3DOurMeshState->Groups[i].Mode = C3DGROUP_BlendHold;
					C3DOurMeshState->Groups[i].Frame = 0;
					C3DOurMeshState->Groups[i].Rate = 1.0;
					C3DOurMeshState->Groups[i].BlendEnd = TweenTime;
					if( InheritBone != NAME_None )
					{
						C3DSTRING BoneName(appToAnsi(*InheritBone));
						C3DBONESTATE* Bone = C3DOurMeshState->Root.FindBone( BoneName );
						if( Bone == NULL )
							Stack.Logf( TEXT("C3DTweenAnim: Inherit bone cannot be found.") );
						else
						{
							C3DOurMeshState->Groups[i].Target = Bone;
							C3DOurMeshState->Groups[i].Unknown5C = Bone->Bone->Name;
							if( bClearYaw )
								C3DOurMeshState->Groups[i].TargetX = 1;
							else
								C3DOurMeshState->Groups[i].TargetX = 0;
							if( bClearPitch )
								C3DOurMeshState->Groups[i].TargetY = 1;
							else
								C3DOurMeshState->Groups[i].TargetY = 0;
							if( bClearRoll )
								C3DOurMeshState->Groups[i].TargetZ = 1;
							else
								C3DOurMeshState->Groups[i].TargetZ = 0;
						}
					}
				}
				else Stack.Logf( TEXT("C3DTweenAnim: No such animation") );
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DTweenAnim: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DTweenAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DTweenAnim,*Sequence);
	unguardexecSlow;
}

// Blends a group out.
void AActor::execC3DTweenOutAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DTweenOutAnim);
	P_GET_NAME(AnimGroup);
	P_GET_FLOAT(Time);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroup));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				C3DOurMeshState->Groups[i].Mode = C3DGROUP_FadeOut;
				C3DOurMeshState->Groups[i].BlendFrame = 0;
				C3DOurMeshState->Groups[i].BlendStart = 0;
				C3DOurMeshState->Groups[i].BlendEnd = Time;
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DTweenOutAnim: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DTweenOutAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DTweenOutAnim,*AnimGroup);
	unguardexecSlow;
}

void AActor::execC3DIsAnimating( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DIsAnimating);
	P_GET_NAME(AnimGroup);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroup));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				*(DWORD*)Result = C3DOurMeshState->Groups[i].Mode != C3DGROUP_Stopped;
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DIsAnimating: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DIsAnimating: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	unguardexecSlow;
}

// Adds a group for skin animations. Returns its tag.
void AActor::execC3DPlaySkinAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DPlaySkinAnim);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT Index = C3DOurMeshState->Groups.Add();
		C3DANIMGROUPSTATE& Group = C3DOurMeshState->Groups[Index];

		// Find a tag no other such group has.
		bool Unique = false;
		while( !Unique )
		{
			Group.GroupName = C3DSTRING( (char*)"sk%d", Index );
			Index++;
			Unique = true;
			for( INT i=Mesh->C3DMesh->Groups.Num; i<C3DOurMeshState->Groups.Num-1; i++ )
				if( Group.GroupName == C3DOurMeshState->Groups[i].GroupName )
					Unique = false;
		}
		{
			FName Tag( *Group.GroupName );
			*(FName*)Result = Tag;
		}
	}
	else Stack.Logf( TEXT("C3DPlaySkinAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DPlaySkinAnim,TEXT("0"));
	unguardexecSlow;
}

// Sets a skin animation group's pose.
void AActor::execC3DSetSkinAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetSkinAnim);
	P_GET_NAME(Tag);
	P_GET_NAME(Sequence);
	P_GET_FLOAT(FrameTime);
	P_GET_FLOAT(Weight);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=Mesh->C3DMesh->Groups.Num; i<C3DOurMeshState->Groups.Num; i++ )
			if( C3DOurMeshState->Groups[i].GroupName == appToAnsi(*Tag) )
				break;
		if( i < C3DOurMeshState->Groups.Num )
		{
			C3DANIMGROUPSTATE& Group = C3DOurMeshState->Groups[i];
			INT Anim = Mesh->C3DMesh->FindAnimNoCase( C3DSTRING(appToAnsi(*Sequence)) );
			if( Anim != -1 )
			{
				Group.Name = Mesh->C3DMesh->AnimInfos[Anim].Name;
				Group.Anim = Anim;
				Group.Frame = FrameTime;
				Group.Type = 4;
				Group.Unknown28 = Weight;
				Group.Unknown30 = 0;
				Group.Unknown2C = 0;
				Group.Mode = C3DGROUP_Stopped;
			}
			else Stack.Logf( TEXT("C3DSetSkinAnim: Couldn't find an animation with this name") );
		}
		else Stack.Logf( TEXT("C3DSetSkinAnim: Couldn't find AnimGroupState with this tag") );
	}
	else Stack.Logf( TEXT("C3DSetSkinAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DSetSkinAnim,*Sequence);
	unguardexecSlow;
}

// Blends a skin animation group to a pose.
void AActor::execC3DTweenSkinAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DTweenSkinAnim);
	P_GET_NAME(Tag);
	P_GET_NAME(Sequence);
	P_GET_FLOAT(FrameTime);
	P_GET_FLOAT(Weight);
	P_GET_FLOAT(TweenTime);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=Mesh->C3DMesh->Groups.Num; i<C3DOurMeshState->Groups.Num; i++ )
			if( C3DOurMeshState->Groups[i].GroupName == appToAnsi(*Tag) )
				break;
		if( i < C3DOurMeshState->Groups.Num )
		{
			C3DANIMGROUPSTATE& Group = C3DOurMeshState->Groups[i];
			INT Anim = Mesh->C3DMesh->FindAnimNoCase( C3DSTRING(appToAnsi(*Sequence)) );
			if( Anim != -1 )
			{
				Group.Name = Mesh->C3DMesh->AnimInfos[Anim].Name;
				Group.Anim = Anim;
				Group.Unknown30 = Group.Frame;
				Group.Unknown2C = Group.Unknown28;
				Group.Frame = FrameTime;
				Group.Type = 4;
				Group.Unknown28 = Weight;
				Group.BlendEnd = TweenTime;
				Group.Mode = C3DGROUP_BlendHold;
				Group.BlendFrame = 0;
			}
			else Stack.Logf( TEXT("C3DTweenSkinAnim: Couldn't find an animation with this name") );
		}
		else Stack.Logf( TEXT("C3DTweenSkinAnim: Couldn't find AnimGroupState with this tag") );
	}
	else Stack.Logf( TEXT("C3DTweenSkinAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DTweenSkinAnim,*Sequence);
	unguardexecSlow;
}

// The same, once it is done with the last one.
void AActor::execC3DTweenSkinAnimDelay( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DTweenSkinAnimDelay);
	P_GET_NAME(Tag);
	P_GET_NAME(Sequence);
	P_GET_FLOAT(FrameTime);
	P_GET_FLOAT(Weight);
	P_GET_FLOAT(TweenTime);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=Mesh->C3DMesh->Groups.Num; i<C3DOurMeshState->Groups.Num; i++ )
			if( C3DOurMeshState->Groups[i].GroupName == appToAnsi(*Tag) )
				break;
		if( i < C3DOurMeshState->Groups.Num )
		{
			C3DANIMGROUPSTATE& Group = C3DOurMeshState->Groups[i];
			INT Anim = Mesh->C3DMesh->FindAnimNoCase( C3DSTRING(appToAnsi(*Sequence)) );
			if( Anim != -1 )
			{
				Group.NextName = Mesh->C3DMesh->AnimInfos[Anim].Name;
				Group.NextAnim = Anim;
				Group.NextFrame = FrameTime;
				Group.NextUnknown28 = Weight;
				Group.NextBlendEnd = TweenTime;
			}
			else Stack.Logf( TEXT("C3DTweenSkinAnimDelay: Couldn't find an animation with this name: %s"), *Sequence );
		}
		else Stack.Logf( TEXT("C3DTweenSkinAnimDelay: Couldn't find AnimGroupState with this tag: %s"), *Tag );
	}
	else Stack.Logf( TEXT("C3DTweenSkinAnimDelay: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execTweenSkinAnimDelay,*Sequence);
	unguardexecSlow;
}

// Removes a skin animation group.
void AActor::execC3DClearSkinAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DClearSkinAnim);
	P_GET_NAME(Tag);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=Mesh->C3DMesh->Groups.Num; i<C3DOurMeshState->Groups.Num; i++ )
			if( C3DOurMeshState->Groups[i].GroupName == appToAnsi(*Tag) )
				break;
		if( i < C3DOurMeshState->Groups.Num )
			C3DOurMeshState->Groups.Remove( i );
		else Stack.Logf( TEXT("C3DClearSkinAnim: Couldn't find an AnimGroupState with this tag") );
	}
	else Stack.Logf( TEXT("C3DClearSkinAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DClearSkinAnim,*Tag);
	unguardexecSlow;
}

void AActor::execC3DSetFullBodyAnimType( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetFullBodyAnimType);
	P_GET_INT(InAnimType);
	P_FINISH;
	if( C3DOurMeshState )
		AnimType = InAnimType;
	else Stack.Logf( TEXT("C3DSetFullBodyAnimType: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	unguardexecSlow;
}

void AActor::execC3DGetAnimName( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAnimName);
	P_GET_INT(AnimIndex);
	P_FINISH;
	*(FName*)Result = FName(TEXT(""));
	if( AnimIndex < Mesh->AnimSeqs.Num() )
		*(FName*)Result = Mesh->AnimSeqs(AnimIndex).Name;
	unguardexecSlow;
}

// The mesh, ours or an alternative one, that has an animation.
void AActor::execC3DGetAnimSource( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAnimSource);
	P_GET_INT(AnimIndex);
	P_FINISH;
	INT Anim, Alt;
	UMesh* AnimMesh = NULL;
	*(FName*)Result = FName(TEXT(""));
	if( Mesh && Mesh->C3DMesh )
	{
		if( AnimIndex < Mesh->AnimSeqs.Num() )
		{
			C3DSTRING AnimName(appToAnsi(*Mesh->AnimSeqs(AnimIndex).Name));
			if( C3DFindAnimation( Mesh, AnimName, Anim, Alt, AnimMesh ) )
				*(FName*)Result = AnimMesh->GetFName();
		}
	}
	unguardexecSlow;
}

void AActor::execC3DGetAnimSourceFromName( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAnimSourceFromName);
	P_GET_NAME(Sequence);
	P_FINISH;
	INT Anim, Alt;
	UMesh* AnimMesh = NULL;
	*(FName*)Result = FName(TEXT(""));
	if( Mesh && Mesh->C3DMesh )
	{
		C3DSTRING AnimName(appToAnsi(*Sequence));
		if( C3DFindAnimation( Mesh, AnimName, Anim, Alt, AnimMesh ) )
			*(FName*)Result = AnimMesh->GetFName();
	}
	unguardexecSlow;
}

void AActor::execC3DInitAltMeshes( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DInitAltMeshes);
	P_GET_OBJECT(UMesh,Ptr);
	P_FINISH;
	if( Ptr && Ptr->C3DMesh )
	{
		C3DSetupAltMeshPointers( *Ptr->C3DMesh );
		C3DReinitialiseIfNecessary( this );
	}
	DEBUG_EXEC(execC3DInitAltMeshes,TEXT("0"));
	unguardexecSlow;
}

// Waits for a group's animation to end.
void AActor::execC3DFinishAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DFinishAnim);
	P_GET_NAME(AnimGroup);
	P_FINISH;
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<Mesh->C3DMesh->Groups.Num; i++ )
		{
			C3DSTRING GroupName(appToAnsi(*AnimGroup));
			if( Mesh->C3DMesh->Groups[i].Name.EqualsNoCase(GroupName) )
			{
				// A looping one ends with the sequence.
				if( C3DOurMeshState->Groups[i].Mode == C3DGROUP_Looping )
					C3DOurMeshState->Groups[i].Mode = C3DGROUP_Playing;
				else if( C3DOurMeshState->Groups[i].Mode == C3DGROUP_BlendLoop )
					C3DOurMeshState->Groups[i].Mode = C3DGROUP_BlendPlay;
				if( C3DOurMeshState->Groups[i].Mode != C3DGROUP_Stopped )
				{
					C3DOurMeshState->Unknown1A4 = i;
					GetStateFrame()->LatentAction = EPOLL_C3DFinishAnim;
				}
				break;
			}
		}
		if( i == Mesh->C3DMesh->Groups.Num )
			Stack.Logf( TEXT("C3DFinishAnim: No such anim group name") );
	}
	else Stack.Logf( TEXT("C3DFinishAnim: No unreal mesh or C3D mesh, or C3DOurMeshState not initialised properly") );
	DEBUG_EXEC(execC3DFinishAnim,*AnimGroup);
	unguardexecSlow;
}

void AActor::execPollC3DFinishAnim( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPollC3DFinishAnim);
	if( C3DOurMeshState->Groups[C3DOurMeshState->Unknown1A4].Mode == C3DGROUP_Stopped )
		GetStateFrame()->LatentAction = 0;
	unguardexecSlow;
}
IMPLEMENT_FUNCTION( AActor, EPOLL_C3DFinishAnim, execPollC3DFinishAnim );

/*-----------------------------------------------------------------------------
	C3D inverse kinematics natives.
-----------------------------------------------------------------------------*/

// Makes a chain reach for a point near an actor.
void AActor::execC3DSetIkTargetPosition( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetIkTargetPosition);
	P_GET_NAME(IkChain);
	P_GET_ACTOR(Target);
	P_GET_VECTOR(Offset);
	P_GET_FLOAT(BlendFactor);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		// Find the chain.
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
				break;
		if( i == C3DOurMeshState->IKTargets.Num )
		{
			Stack.Logf( TEXT("C3DSetIkTargetPosition: No such Ik chain name.") );
			return;
		}

		// Replace its target.
		INT j;
		for( j=0; j<C3DOurMeshState->IKUnreal.Num; j++ )
			if( C3DOurMeshState->IKUnreal[j].Chain.EqualsNoCase(ChainName) )
				break;
		if( j == C3DOurMeshState->IKUnreal.Num )
			C3DOurMeshState->IKUnreal.Add();
		C3DOurMeshState->IKUnreal[j].Mode = 1;
		C3DOurMeshState->IKUnreal[j].Chain = ChainName;
		C3DOurMeshState->IKUnreal[j].Index = i;
		C3DOurMeshState->IKUnreal[j].TargetActor = (AActor*)Target;
		C3DOurMeshState->IKUnreal[j].Target = appToAnsi(Target->GetName());
		C3DOurMeshState->IKUnreal[j].Location = Offset;
		C3DOurMeshState->IKTargets[i].Active = 1;
		C3DOurMeshState->IKTargets[i].Mode = 0;
		C3DOurMeshState->IKTargets[i].Weight = BlendFactor;
	}
	else Stack.Logf( TEXT("C3DSetIkTargetPosition: Actor is not a C3D mesh.") );
	DEBUG_EXEC(execC3DSetIkTargetPosition,*IkChain);
	unguardexecSlow;
}

// Turns a chain the way an actor is turned.
void AActor::execC3DSetIkTargetOrientation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetIkTargetOrientation);
	P_GET_NAME(IkChain);
	P_GET_ACTOR(Target);
	P_GET_ROTATOR(RelRotation);
	P_GET_FLOAT(BlendFactor);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		// Find the chain.
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
				break;
		if( i == C3DOurMeshState->IKTargets.Num )
		{
			Stack.Logf( TEXT("C3DSetIkTargetOrientation: No such Ik chain name.") );
			return;
		}

		// Replace its target.
		INT j;
		for( j=0; j<C3DOurMeshState->IKUnreal.Num; j++ )
			if( C3DOurMeshState->IKUnreal[j].Chain.EqualsNoCase(ChainName) )
				break;
		if( j == C3DOurMeshState->IKUnreal.Num )
			C3DOurMeshState->IKUnreal.Add();
		C3DOurMeshState->IKUnreal[j].Mode = 1;
		C3DOurMeshState->IKUnreal[j].Chain = ChainName;
		C3DOurMeshState->IKUnreal[j].Index = i;
		C3DOurMeshState->IKUnreal[j].TargetActor = (AActor*)Target;
		C3DOurMeshState->IKUnreal[j].Target = appToAnsi(Target->GetName());
		C3DOurMeshState->IKUnreal[j].Rotation = RelRotation;
		C3DOurMeshState->IKTargets[i].Active = 1;
		C3DOurMeshState->IKTargets[i].Mode = 1;
		C3DOurMeshState->IKTargets[i].Weight = BlendFactor;
	}
	else Stack.Logf( TEXT("C3DSetIkTargetOrientation: Actor is not a C3D mesh.") );
	DEBUG_EXEC(execC3DSetIkTargetOrientation,*IkChain);
	unguardexecSlow;
}

// Makes a chain reach for a place.
void AActor::execC3DSetIkTargetPositionAbs( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetIkTargetPositionAbs);
	P_GET_NAME(IkChain);
	P_GET_VECTOR(Location);
	P_GET_FLOAT(BlendFactor);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		// Find the chain.
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
				break;
		if( i == C3DOurMeshState->IKTargets.Num )
		{
			Stack.Logf( TEXT("C3DSetIkTargetPositionAbs: No such Ik chain name.") );
			return;
		}

		// Replace its target.
		INT j;
		for( j=0; j<C3DOurMeshState->IKUnreal.Num; j++ )
			if( C3DOurMeshState->IKUnreal[j].Chain.EqualsNoCase(ChainName) )
				break;
		if( j == C3DOurMeshState->IKUnreal.Num )
			C3DOurMeshState->IKUnreal.Add();
		C3DOurMeshState->IKUnreal[j].Mode = 0;
		C3DOurMeshState->IKUnreal[j].Chain = ChainName;
		C3DOurMeshState->IKUnreal[j].Index = i;
		C3DOurMeshState->IKUnreal[j].TargetActor = NULL;
		C3DOurMeshState->IKUnreal[j].Target = "";
		C3DOurMeshState->IKUnreal[j].Location = Location;
		C3DOurMeshState->IKTargets[i].Active = 1;
		C3DOurMeshState->IKTargets[i].Mode = 0;
		C3DOurMeshState->IKTargets[i].Weight = BlendFactor;
	}
	else Stack.Logf( TEXT("C3DSetIkTargetPositionAbs: Actor is not a C3D mesh.") );
	DEBUG_EXEC(execC3DSetIkTargetPositionAbs,*IkChain);
	unguardexecSlow;
}

// Turns a chain.
void AActor::execC3DSetIkTargetOrientationAbs( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DSetIkTargetOrientationAbs);
	P_GET_NAME(IkChain);
	P_GET_ROTATOR(Rotation);
	P_GET_FLOAT(BlendFactor);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		// Find the chain.
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
				break;
		if( i == C3DOurMeshState->IKTargets.Num )
		{
			Stack.Logf( TEXT("C3DSetIkTargetOrientationAbs: No such Ik chain name.") );
			return;
		}

		// Replace its target.
		INT j;
		for( j=0; j<C3DOurMeshState->IKUnreal.Num; j++ )
			if( C3DOurMeshState->IKUnreal[j].Chain.EqualsNoCase(ChainName) )
				break;
		if( j == C3DOurMeshState->IKUnreal.Num )
			C3DOurMeshState->IKUnreal.Add();
		C3DOurMeshState->IKUnreal[j].Mode = 0;
		C3DOurMeshState->IKUnreal[j].Chain = ChainName;
		C3DOurMeshState->IKUnreal[j].Index = i;
		C3DOurMeshState->IKUnreal[j].TargetActor = NULL;
		C3DOurMeshState->IKUnreal[j].Target = "";
		C3DOurMeshState->IKUnreal[j].Rotation = Rotation;
		C3DOurMeshState->IKTargets[i].Active = 1;
		C3DOurMeshState->IKTargets[i].Mode = 1;
		C3DOurMeshState->IKTargets[i].Weight = BlendFactor;
	}
	else Stack.Logf( TEXT("C3DSetIkTargetOrientationAbs: Actor is not a C3D mesh.") );
	DEBUG_EXEC(execC3DSetIkTargetOrientationAbs,*IkChain);
	unguardexecSlow;
}

void AActor::execC3DClearIkTarget( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DClearIkTarget);
	P_GET_NAME(IkChain);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
			{
				C3DOurMeshState->IKTargets[i].Active = 0;
				C3DOurMeshState->IKTargets[i].Mode = 0;
				break;
			}
		if( i == C3DOurMeshState->IKTargets.Num )
			Stack.Logf( TEXT("C3DClearIkTarget: No such Ik chain name.") );
		UBOOL Found = 0;
		INT j;
		for( j=0; j<C3DOurMeshState->IKUnreal.Num; j++ )
			if( C3DOurMeshState->IKUnreal[j].Chain.EqualsNoCase(ChainName) )
			{
				Found = 1;
				break;
			}
		if( Found )
			C3DOurMeshState->IKUnreal.Remove( j );
		else
		{
			C3DSTRING Message( (char*)"C3DClearIkTarget: Ik Chain '%s' not active.", *ChainName );
			Stack.Logf( appFromAnsi(*Message) );
		}
	}
	else Stack.Logf( TEXT("C3DClearIkTarget: Actor is not a C3D mesh.") );
	DEBUG_EXEC(execC3DClearIkTarget,*IkChain);
	unguardexecSlow;
}

void AActor::execC3DApplyIKOnBasePose( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DApplyIKOnBasePose);
	P_GET_NAME(IkChain);
	P_GET_INT(Val);
	P_FINISH;
	C3DSTRING ChainName(appToAnsi(*IkChain));
	if( C3DOurMeshState )
	{
		INT i;
		for( i=0; i<C3DOurMeshState->IKTargets.Num; i++ )
			if( C3DOurMeshState->IKTargets[i].Name.EqualsNoCase(ChainName) )
				break;
		if( i == C3DOurMeshState->IKTargets.Num )
		{
			Stack.Logf( TEXT("C3DApplyIKOnBasePose: No such Ik chain name.") );
			return;
		}
		C3DOurMeshState->IKTargets[i].Reset = Val;
	}
	else Stack.Logf( TEXT("C3DApplyIKOnBasePose: Actor is not a C3D mesh.") );
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Other C3D natives.
-----------------------------------------------------------------------------*/

// Not implemented.
void AActor::execC3DBonedTrace( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DBonedTrace);
	P_GET_ACTOR(Target);
	P_GET_VECTOR_REF(HitLocation);
	P_GET_VECTOR(TraceStart);
	P_GET_VECTOR(TraceEnd);
	P_FINISH;
	unguardexecSlow;
}

void AActor::execC3DUsesC3DMesh( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DUsesC3DMesh);
	P_FINISH;
	if( Mesh && Mesh->bC3D )
		*(DWORD*)Result = 1;
	else
		*(DWORD*)Result = 0;
	DEBUG_EXEC(execC3DUsesC3DMesh,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

// Not implemented.
void AActor::execC3DDrawHelpObjects( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execC3DDrawHelpObjects);
	P_GET_OBJECT(UCanvas,Canvas);
	P_GET_OBJECT(UTexture,Tex1);
	P_GET_OBJECT(UTexture,Tex2);
	P_GET_OBJECT(UTexture,Tex3);
	P_GET_OBJECT(UTexture,Tex4);
	P_GET_OBJECT(UTexture,Tex5);
	P_GET_OBJECT(UTexture,Tex6);
	P_GET_OBJECT(UTexture,Tex7);
	P_FINISH;
	unguardexec;
}

// Where a bone is, in the world.
void AActor::execC3DGetJointWorldPos( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetJointWorldPos);
	P_GET_NAME(Bone);
	P_GET_VECTOR_REF(Location);
	P_GET_ROTATOR_REF(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetJointWorldPos: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DGetJointWorldPos: Bone doesn't exist.") );
		return;
	}
	C3DTRMATRIX M;
	State->GetWorld( M );
	C3DToUnreal( M, *Location, *Rotation, Mesh, this );
	DEBUG_EXEC(execC3DGetJointWorldPos,TEXT("0"));
	unguardexecSlow;
}

// Where a bone is, in the mesh.
void AActor::execC3DGetJointLocalPos( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetJointLocalPos);
	P_GET_NAME(Bone);
	P_GET_VECTOR_REF(Location);
	P_GET_ROTATOR_REF(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetJointLocalPos: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DGetJointLocalPos: Bone doesn't exist.") );
		return;
	}
	C3DTRMATRIX M;
	State->GetWorld( M );
	C3DToUnreal( M, *Location, *Rotation );
	DEBUG_EXEC(execC3DGetJointLocalPos,TEXT("0"));
	unguardexecSlow;
}

// The same, turned relative to the bone's base pose.
void AActor::execC3DGetJointLocalPosRel( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetJointLocalPosRel);
	P_GET_NAME(Bone);
	P_GET_VECTOR_REF(Location);
	P_GET_ROTATOR_REF(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetJointLocalPosRel: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DGetJointLocalPosRel: Bone doesn't exist.") );
		return;
	}
	C3DTRMATRIX Base;
	State->Bone->GetWorld( Base );
	C3DTRMATRIX World;
	State->GetWorld( World );
	Base.ClearTranslation();
	C3DTRMATRIX M = C3DInverse(Base) * World;
	C3DToUnreal( M, *Location, *Rotation );
	DEBUG_EXEC(execC3DGetJointLocalPosRel,TEXT("0"));
	unguardexecSlow;
}

// Where a bone is in the world, turned relative to its base pose.
void AActor::execC3DGetJointWorldPosRel( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetJointWorldPosRel);
	P_GET_NAME(Bone);
	P_GET_VECTOR_REF(Location);
	P_GET_ROTATOR_REF(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetJointWorldPosRel: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DGetJointWorldPosRel: Bone doesn't exist.") );
		return;
	}
	C3DTRMATRIX Base;
	State->Bone->GetWorld( Base );
	C3DTRMATRIX World;
	State->GetWorld( World );
	Base.ClearTranslation();
	C3DTRMATRIX M = C3DInverse(Base) * World;
	C3DToUnreal( M, *Location, *Rotation, Mesh, this );
	DEBUG_EXEC(execC3DGetJointWorldPosRel,TEXT("0"));
	unguardexecSlow;
}

// Attaches another actor's mesh to this one's.
void AActor::execC3DAttach( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DAttach);
	P_GET_ACTOR(Obj);
	P_GET_NAME_OPTX(ObjAttachPt,NAME_None);
	P_GET_NAME_OPTX(ThisAttachPt,NAME_None);
	P_FINISH;
	if( !Obj->C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DAttach: Actor is not a C3D mesh") );
		return;
	}

	// Find what it is attached with, or add one.
	C3DATTACHSTATE* Attach = NULL;
	INT i;
	for( i=0; i<Obj->C3DOurMeshState->Attachments.Num; i++ )
		if( Obj->C3DOurMeshState->Attachments[i].Other == C3DOurMeshState )
		{
			Attach = &Obj->C3DOurMeshState->Attachments[i];
			break;
		}
	if( i == Obj->C3DOurMeshState->Attachments.Num )
		Attach = &Obj->C3DOurMeshState->Attachments[Obj->C3DOurMeshState->Attachments.Add()];
	Attach->Name = appToAnsi(GetName());
	Attach->Other = C3DOurMeshState;

	// The point on the other mesh.
	if( ObjAttachPt == NAME_None )
	{
		if( Obj->Mesh->C3DMesh->AttachPts.Num < 1 )
		{
			Obj->C3DOurMeshState->Attachments.Remove( Obj->C3DOurMeshState->Attachments.Num-1 );
			Stack.Logf( TEXT("C3DAttach: Object being attached 'to' %s has no attachment points."), Obj->GetName() );
			return;
		}
		Attach->Point = Obj->Mesh->C3DMesh->AttachPts[0].Name;
	}
	else
	{
		for( i=0; i<Obj->Mesh->C3DMesh->AttachPts.Num; i++ )
		{
			C3DSTRING PointName(appToAnsi(*ObjAttachPt));
			if( Obj->Mesh->C3DMesh->AttachPts[i].Name.EqualsNoCase(PointName) )
			{
				Attach->Point = Obj->Mesh->C3DMesh->AttachPts[i].Name;
				break;
			}
		}
		if( i == Obj->Mesh->C3DMesh->AttachPts.Num )
		{
			Obj->C3DOurMeshState->Attachments.Remove( Obj->C3DOurMeshState->Attachments.Num-1 );
			Stack.Logf( TEXT("C3DAttach: Attach to point %s doesn't exist on object %s"), *ObjAttachPt, Obj->GetName() );
			return;
		}
	}

	// The point on this one.
	if( ThisAttachPt == NAME_None )
	{
		if( Mesh->C3DMesh->AttachPts.Num < 1 )
		{
			Obj->C3DOurMeshState->Attachments.Remove( Obj->C3DOurMeshState->Attachments.Num-1 );
			Stack.Logf( TEXT("C3DAttach: Object being attached %s has no attachment points."), GetName() );
			return;
		}
		Attach->OtherPoint = Mesh->C3DMesh->AttachPts[0].Name;
	}
	else
	{
		for( i=0; i<Mesh->C3DMesh->AttachPts.Num; i++ )
		{
			C3DSTRING PointName(appToAnsi(*ThisAttachPt));
			if( Mesh->C3DMesh->AttachPts[i].Name.EqualsNoCase(PointName) )
			{
				Attach->OtherPoint = Mesh->C3DMesh->AttachPts[i].Name;
				break;
			}
		}
		if( i == Mesh->C3DMesh->AttachPts.Num )
		{
			Obj->C3DOurMeshState->Attachments.Remove( Obj->C3DOurMeshState->Attachments.Num-1 );
			Stack.Logf( TEXT("C3DAttach: Attach from point %s doesn't exist on object %s"), *ThisAttachPt, GetName() );
			return;
		}
	}
	DEBUG_EXEC(execC3DAttach,Obj->GetName());
	unguardexecSlow;
}

void AActor::execC3DDetach( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DDetach);
	P_GET_ACTOR(Obj);
	P_FINISH;
	if( !Obj->C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DDetach: Actor is not a C3D mesh") );
		return;
	}
	for( INT i=0; i<Obj->C3DOurMeshState->Attachments.Num; i++ )
	{
		C3DSTRING OurName(appToAnsi(GetName()));
		if( Obj->C3DOurMeshState->Attachments[i].Name.EqualsNoCase(OurName) )
		{
			Obj->C3DOurMeshState->Attachments.Remove( i );
			break;
		}
	}
	DEBUG_EXEC(execC3Detach,Obj->GetName());
	unguardexecSlow;
}

// Poses an actor's mesh, if it hasn't been yet this tick.
void AActor::execC3DUpdateAnimationState( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DUpdateAnimationState);
	P_GET_ACTOR(TheActor);
	P_FINISH;
	if( !TheActor->C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DUpdateAnimationState: Actor '%s' is not a C3D mesh"), TheActor->GetName() );
		return;
	}
	if( TheActor->C3DOurMeshState->LastUpdate < GetLevel()->AnimTime )
	{
		if( TheActor->IsA(ACTVE_PlayerPawn::StaticClass()) )
			C3DGetAnimState( TheActor );
		else
			TheActor->C3DGetActorAnimState();
	}
	unguardexecSlow;
}

// Copies another actor's skin animations.
void AActor::execC3DCopySkinAnimState( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DCopySkinAnimState);
	P_GET_ACTOR(OtherActor);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DCopySkinAnimState: This Actor doesn't use a C3D mesh") );
		return;
	}
	if( !OtherActor->C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DCopySkinAnimState: Source Actor doesn't use a C3D mesh") );
		return;
	}
	for( INT i=0; i<C3DOurMeshState->Groups.Num; i++ )
	{
		if( C3DOurMeshState->Groups[i].GroupName.InStr( C3DSTRING("sk") ) != -1 )
		{
			for( INT j=0; j<OtherActor->C3DOurMeshState->Groups.Num; j++ )
			{
				if( C3DOurMeshState->Groups[i].GroupName == OtherActor->C3DOurMeshState->Groups[j].GroupName )
				{
					C3DANIMGROUPSTATE& Dest = C3DOurMeshState->Groups[i];
					C3DANIMGROUPSTATE& Src = OtherActor->C3DOurMeshState->Groups[j];
					INT Anim = C3DOurMeshState->Mesh->FindAnimNoCase( Src.Name );
					if( Anim != -1 )
					{
						Dest.Name = C3DOurMeshState->Mesh->AnimInfos[Anim].Name;
						Dest.Alt = 0;
						Dest.Anim = Anim;
						Dest.Frame = Src.Frame;
						Dest.Type = Src.Type;
						Dest.Mode = Src.Mode;
						Dest.Rate = Src.Rate;
						Dest.Unknown28 = Src.Unknown28;
						Dest.Unknown2C = Src.Unknown2C;
						Dest.Unknown30 = Src.Unknown30;
						Dest.BlendFrame = Src.BlendFrame;
						Dest.BlendStart = Src.BlendStart;
						Dest.BlendEnd = Src.BlendEnd;
						Dest.Unknown40 = Src.Unknown40;
						Dest.NextName = Src.NextName;
						Dest.NextAnim = C3DOurMeshState->Mesh->FindAnimNoCase( Dest.NextName );
						Dest.NextFrame = Src.NextFrame;
						Dest.NextUnknown28 = Src.NextUnknown28;
						Dest.NextBlendEnd = Src.NextBlendEnd;
						Dest.Unknown5C = "";
						Dest.Target = NULL;
					}
					break;
				}
			}
		}
	}
	unguardexecSlow;
}

void AActor::execC3DGetNumAttachPts( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetNumAttachPts);
	P_GET_INT_REF(Res);
	P_FINISH;
	*Res = 0;
	if( Mesh && Mesh->C3DMesh )
		*Res = Mesh->C3DMesh->AttachPts.Num;
	else Stack.Logf( TEXT("C3DGetNumAttachPts: This Actor %s is not a C3D mesh"), GetName() );
	unguardexecSlow;
}

void AActor::execC3DGetNumAnims( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetNumAnims);
	P_GET_INT_REF(Res);
	P_FINISH;
	*Res = 0;
	if( Mesh )
		*Res = Mesh->AnimSeqs.Num();
	else Stack.Logf( TEXT("C3DGetNumAnims: This Actor %s is not a C3D mesh"), GetName() );
	unguardexecSlow;
}

// Where an attachment point is, in the world.
void AActor::execC3DGetAttachPtCoords( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAttachPtCoords);
	P_GET_NAME(AttachPtName);
	P_GET_VECTOR_REF(Pos);
	P_GET_ROTATOR_REF(Orientation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetAttachPtCoords: This %s Actor is not a C3D mesh"), GetName() );
		return;
	}
	C3DSTRING PointName(appToAnsi(*AttachPtName));
	INT i;
	for( i=0; i<Mesh->C3DMesh->AttachPts.Num; i++ )
		if( Mesh->C3DMesh->AttachPts[i].Name.EqualsNoCase(PointName) )
		{
			C3DTRMATRIX M;
			Mesh->C3DMesh->AttachPts[i].GetMatrix( *Mesh->C3DMesh, *(C3DMESHSTATE*)C3DOurMeshState, M );
			C3DToUnreal( M, *Pos, *Orientation, Mesh, this );
			break;
		}
	if( i == Mesh->C3DMesh->AttachPts.Num )
	{
		Stack.Logf( TEXT("C3DGetAttachPtCoords: Attachment point '%s' doesn't exist on object %s"), *AttachPtName, GetName() );
		return;
	}
	DEBUG_EXEC(execC3DGetAttachPtCoords,*AttachPtName);
	unguardexecSlow;
}

// Where an attachment point is, relative to the actor.
void AActor::execC3DGetAttachPtOffset( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAttachPtOffset);
	P_GET_NAME(AttachPtName);
	P_GET_VECTOR_REF(Location);
	P_GET_ROTATOR_REF(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetAttachPtOffset: This Actor %s is not a C3D mesh"), GetName() );
		return;
	}
	C3DSTRING PointName(appToAnsi(*AttachPtName));
	INT i;
	for( i=0; i<Mesh->C3DMesh->AttachPts.Num; i++ )
		if( Mesh->C3DMesh->AttachPts[i].Name.EqualsNoCase(PointName) )
		{
			C3DTRMATRIX M;
			Mesh->C3DMesh->AttachPts[i].GetMatrix( *Mesh->C3DMesh, *(C3DMESHSTATE*)C3DOurMeshState, M );
			FCoords Coords;
			C3DToCoords( M, Coords );
			Location->X = -Coords.Origin.Z;
			Location->Y = -Coords.Origin.X;
			Location->Z = Coords.Origin.Y;
			*Rotation = Coords.OrthoRotation();
			break;
		}
	if( i == Mesh->C3DMesh->AttachPts.Num )
	{
		Stack.Logf( TEXT("C3DGetAttachPtOffset: Attachment point '%s' doesn't exist on object %s"), *AttachPtName, GetName() );
		return;
	}
	DEBUG_EXEC(execC3DGetAttachPtOffset,*AttachPtName);
	unguardexecSlow;
}

// Where one of the mesh's precomputed points is, in the world.
void AActor::execC3DGetAttachPtCoordsPrecomputed( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DGetAttachPtCoordsPrecomputed);
	P_GET_NAME(EntryName);
	P_GET_VECTOR_REF(Pos);
	P_GET_ROTATOR_REF(Orientation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DGetAttachPtCoordsPrecomputed: This Actor %s is not a C3D mesh"), GetName() );
		return;
	}
	C3DSTRING PointName(appToAnsi(*EntryName));
	INT i;
	for( i=0; i<Mesh->C3DMesh->AttachPres.Num; i++ )
		if( Mesh->C3DMesh->AttachPres[i].Name.EqualsNoCase(PointName) )
		{
			C3DToUnreal( Mesh->C3DMesh->AttachPres[i].Matrix, *Pos, *Orientation, Mesh, this );
			break;
		}
	if( i == Mesh->C3DMesh->AttachPres.Num )
	{
		Stack.Logf( TEXT("C3DGetAttachPtCoordsPrecomputed: Entry '%s' doesn't exist in object %s"), *EntryName, GetName() );
		return;
	}
	DEBUG_EXEC(execC3DGetAttachPtCoordsPreComputed,*EntryName);
	unguardexecSlow;
}

// Turns a bone about one of its axes.
void AActor::execC3DApplyRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DApplyRotation);
	P_GET_NAME(Bone);
	P_GET_NAME(Axis);
	P_GET_FLOAT(Angle);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DApplyRotation: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DSTRING AxisName(appToAnsi(*Axis));
	AxisName.ToLower();
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DApplyRotation: Bone doesn't exist.") );
		return;
	}
	C3DTRMATRIX M;
	if( AxisName == "yaw" )
		M = C3DRotationY( Angle * (FLOAT)(PI/180.0) );
	else if( AxisName == "pitch" )
		M = C3DRotationX( Angle * (FLOAT)(PI/180.0) );
	else if( AxisName == "roll" )
		M = C3DRotationZ( Angle * (FLOAT)(PI/180.0) );
	else
	{
		Stack.Logf( TEXT("C3DApplyRotation: Invalid axis.") );
		return;
	}
	State->Local = M * State->Local;
	C3DOurMeshState->IKSolved = 1;
	DEBUG_EXEC(execC3DApplyRotation,*Bone);
	unguardexecSlow;
}

// Turns a bone about the axes of the mesh.
void AActor::execC3DApplyWorldRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DApplyWorldRotation);
	P_GET_NAME(Bone);
	P_GET_ROTATOR(Rotation);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DApplyWorldRotation: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DApplyWorldRotation: Bone doesn't exist.") );
		return;
	}
	FVector Location(0,0,0);
	C3DTRMATRIX M;
	C3DFromUnreal( Location, Rotation, M );
	C3DTRMATRIX World;
	State->GetWorld( World );
	World.ClearTranslation();
	State->Local = World * M * C3DInverse(World) * State->Local;
	C3DOurMeshState->IKSolved = 1;
	DEBUG_EXEC(execC3DApplyWorldRotation,*Bone);
	unguardexecSlow;
}

// Takes a bone's rotation out, about some of its axes.
void AActor::execC3DRemoveRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execC3DRemoveRotation);
	P_GET_NAME(Bone);
	P_GET_UBOOL(bYawAxis);
	P_GET_UBOOL(bPitchAxis);
	P_GET_UBOOL(bRollAxis);
	P_FINISH;
	if( !C3DOurMeshState )
	{
		Stack.Logf( TEXT("C3DRemoveRotation: This Actor is not a C3D mesh") );
		return;
	}
	C3DSTRING BoneName(appToAnsi(*Bone));
	C3DBONESTATE* State = C3DOurMeshState->Root.FindBone( BoneName );
	if( !State )
	{
		Stack.Logf( TEXT("C3DRemoveRotation: Bone doesn't exist.") );
		return;
	}
	INT iYaw   = bYawAxis != 0;
	INT iPitch = bPitchAxis != 0;
	INT iRoll  = bRollAxis != 0;
	State->LockAngles( iYaw, iPitch, iRoll );
	C3DOurMeshState->IKSolved = 1;
	DEBUG_EXEC(execC3DRemoveRotation,*Bone);
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Math and collision natives.
-----------------------------------------------------------------------------*/

void AActor::execPower( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPower);
	P_GET_FLOAT(X);
	P_GET_FLOAT(Y);
	P_FINISH;
	*(FLOAT*)Result = pow( X, Y );
	unguardexecSlow;
}

void AActor::execSetCollision( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetCollision);
	P_GET_UBOOL_OPTX(NewCollideActors,bCollideActors);
	P_GET_UBOOL_OPTX(NewBlockActors,  bBlockActors  );
	P_GET_UBOOL_OPTX(NewBlockPlayers, bBlockPlayers );
	P_FINISH;
	SetCollision( NewCollideActors, NewBlockActors, NewBlockPlayers );
	DEBUG_EXEC(execSetCollision,TEXT("0"));
	unguardexecSlow;
}

void AActor::execSetCollisionSize( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetCollisionSize);
	P_GET_FLOAT(NewRadius);
	P_GET_FLOAT(NewHeight);
	P_FINISH;
	SetCollisionSize( NewRadius, NewHeight );
	*(DWORD*)Result = 1;
	DEBUG_EXEC(execSetCollisionSize,TEXT("1"));
	unguardexecSlow;
}

void AActor::execSetBase( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetBase);
	P_GET_OBJECT(AActor,NewBase);
	P_FINISH;
	SetBase( NewBase, 1 );
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Sound natives.
-----------------------------------------------------------------------------*/

// Lets a pawn hear a sound this actor makes, if it is near enough. What
// isn't seen from here is muffled, for the player only in some cases.
void AActor::CheckHearSound( APawn* Hearer, INT Id, USound* Sound, FVector Parameters, FLOAT RadiusSquared )
{
	guardSlow(AActor::CheckHearSound);

	// Where the hearer hears from.
	FVector ViewLocation;
	ACTVE_PlayerPawn* Player = Cast<ACTVE_PlayerPawn>( Hearer );
	if( Player && Player->ViewTarget )
		ViewLocation = Player->ViewTarget->Location;
	else if( Player && Player->Camera && GetLevel()->Engine->Audio && !GetLevel()->Engine->Audio->MaxSoundMem )
		ViewLocation = Player->Camera->Location;
	else
		ViewLocation = Hearer->Location;

	RadiusSquared *= 1.f/1.3f;
	FLOAT DistSquared = (ViewLocation - Location).SizeSquared();
	if( DistSquared < RadiusSquared )
	{
		if( !Player || IsA(ASpecialEvent::StaticClass()) || IsA(AKeypoint::StaticClass()) )
		{
			if( !GetLevel()->Model->FastLineCheck( ViewLocation, Location ) )
			{
				if( Instigator != Hearer )
					RadiusSquared *= 0.6f;
				Parameters.X *= 0.35f;
				if( DistSquared > RadiusSquared )
					return;
			}
		}
		Hearer->eventClientHearSound( this, Id, Sound, Location, Parameters );
	}
	unguardSlow;
}

void AActor::execDemoPlaySound( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execDemoPlaySound);
	P_GET_OBJECT(USound,Sound);
	P_GET_BYTE_OPTX(Slot,SLOT_Misc);
	P_GET_FLOAT_OPTX(Volume,TransientSoundVolume);
	P_GET_UBOOL_OPTX(bNoOverride,0);
	P_GET_FLOAT_OPTX(Radius,TransientSoundRadius);
	P_GET_FLOAT_OPTX(Pitch,TransientSoundPitch);
	P_FINISH;
	if( !Sound )
		return;

	// To the local players only.
	INT Id = GetIndex()*16 + Slot*2 + bNoOverride;
	FLOAT RadiusSquared = Square( Radius ? Radius : 1600.f );
	FVector Parameters = FVector( 100 * Volume, Radius, 100 * Pitch );
	UClient* Client = GetLevel()->Engine->Client;
	if( Client )
	{
		for( INT i=0; i<Client->Viewports.Num(); i++ )
		{
			APlayerPawn* Hearer = Client->Viewports(i)->Actor;
			if( Hearer && Hearer->GetLevel()==GetLevel() )
				CheckHearSound( Hearer, Id, Sound, Parameters, RadiusSquared );
		}
	}
	unguardexecSlow;
}

void AActor::execPlaySound( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPlaySound);
	P_GET_OBJECT(USound,Sound);
	P_GET_BYTE_OPTX(Slot,SLOT_Misc);
	P_GET_FLOAT_OPTX(Volume,TransientSoundVolume);
	P_GET_UBOOL_OPTX(bNoOverride,0);
	P_GET_FLOAT_OPTX(Radius,TransientSoundRadius);
	P_GET_FLOAT_OPTX(Pitch,TransientSoundPitch);
	P_GET_UBOOL_OPTX(bNoHearNoise,0);
	P_FINISH;
	if( !Sound )
		return;

	// A server's demo plays it through the demo spectator.
	if
	(	GetLevel() && GetLevel()->DemoRecDriver
	&&	!GetLevel()->DemoRecDriver->ServerConnection
	&&	GetLevel()->GetLevelInfo()->NetMode!=NM_Client )
		eventDemoPlaySound( Sound, Slot, Volume, bNoOverride, Radius, Pitch );

	INT Id = GetIndex()*16 + Slot*2 + bNoOverride;
	FLOAT RadiusSquared = Square( Radius ? Radius : 1600.f );
	FVector Parameters = FVector( 100 * Volume, Radius, 100 * Pitch );
	UFunction* Caller = Cast<UFunction>( Stack.Node );
	if( GetLevel()->GetLevelInfo()->NetMode==NM_Client || (Caller && (Caller->FunctionFlags & FUNC_Simulated)) )
	{
		// The other machines play it themselves.
		UClient* Client = GetLevel()->Engine->Client;
		if( Client )
		{
			for( INT i=0; i<Client->Viewports.Num(); i++ )
			{
				APlayerPawn* Hearer = Client->Viewports(i)->Actor;
				if( Hearer && Hearer->GetLevel()==GetLevel() )
					CheckHearSound( Hearer, Id, Sound, Parameters, RadiusSquared );
			}
		}
	}
	else
	{
		for( APawn* Hearer=Level->PawnList; Hearer; Hearer=Hearer->nextPawn )
		{
			if( Hearer->bIsPlayer )
				CheckHearSound( Hearer, Id, Sound, Parameters, RadiusSquared );
			else if
			(	this!=Hearer
			&&	Owner && Owner!=Hearer
			&&	Hearer->IsProbing(NAME_HearNoise)
			&&	(	IsA(APlayerPawn::StaticClass()) || Owner->IsA(APlayerPawn::StaticClass())
				||	IsA(AWeapon::StaticClass()) || Owner->IsA(AWeapon::StaticClass())
				||	IsA(AProjectile::StaticClass()) || Owner->IsA(AProjectile::StaticClass()) )
			&&	!bNoHearNoise )
			{
				// Others hear what players and their weapons do.
				FLOAT Dist = (Location - Hearer->Location).SizeSquared();
				if( Dist < RadiusSquared )
				{
					Dist = Dist / RadiusSquared;
					if( Hearer->HearingThreshold > Dist )
					{
						if( !GetLevel()->Model->FastLineCheck( Hearer->Location, Location ) )
							Dist += 0.65;
						if( Dist < 1.0 )
						{
							if( Hearer->IsA(ACTVE_Pawn::StaticClass()) && Hearer->Enemy!=this )
								Cast<ACTVE_Pawn>(Hearer)->DLG_Command = FString(TEXT("FHE"));
							Hearer->eventHearNoise( 1.0 - Dist, this );
						}
					}
				}
			}
		}
	}
	DEBUG_EXEC(execPlaySound,Sound->GetName());
	unguardexecSlow;
}

void AActor::execPlayOwnedSound( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execPlayOwnedSound);
	P_GET_OBJECT(USound,Sound);
	P_GET_BYTE_OPTX(Slot,SLOT_Misc);
	P_GET_FLOAT_OPTX(Volume,TransientSoundVolume);
	P_GET_UBOOL_OPTX(bNoOverride,0);
	P_GET_FLOAT_OPTX(Radius,TransientSoundRadius);
	P_GET_FLOAT_OPTX(Pitch,TransientSoundPitch);
	P_FINISH;
	if( !Sound )
		return;

	// A server's demo plays it through the demo spectator.
	if( GetLevel() && GetLevel()->DemoRecDriver && !GetLevel()->DemoRecDriver->ServerConnection )
		eventDemoPlaySound( Sound, Slot, Volume, bNoOverride, Radius, Pitch );

	INT Id = GetIndex()*16 + Slot*2 + bNoOverride;
	FLOAT RadiusSquared = Square( Radius ? Radius : 1600.f );
	FVector Parameters = FVector( 100 * Volume, Radius, 100 * Pitch );
	if( GetLevel()->GetLevelInfo()->NetMode == NM_Client )
	{
		UClient* Client = GetLevel()->Engine->Client;
		if( Client )
		{
			for( INT i=0; i<Client->Viewports.Num(); i++ )
			{
				APlayerPawn* Hearer = Client->Viewports(i)->Actor;
				if( Hearer && Hearer->GetLevel()==GetLevel() )
					CheckHearSound( Hearer, Id, Sound, Parameters, RadiusSquared );
			}
		}
	}
	else
	{
		// The owner's machine, if it isn't this one, plays it itself.
		AActor* RemoteOwner = NULL;
		if( GetLevel()->GetLevelInfo()->NetMode != NM_Standalone )
		{
			if( IsA(APlayerPawn::StaticClass()) )
			{
				if( ((APlayerPawn*)this)->Player && !((APlayerPawn*)this)->Player->IsA(UViewport::StaticClass()) )
					RemoteOwner = this;
			}
			else if
			(	Owner && Owner->IsA(APlayerPawn::StaticClass())
			&&	((APlayerPawn*)Owner)->Player
			&&	!((APlayerPawn*)Owner)->Player->IsA(UViewport::StaticClass()) )
				RemoteOwner = Owner;
		}
		for( APawn* Hearer=Level->PawnList; Hearer; Hearer=Hearer->nextPawn )
			if( Hearer->bIsPlayer && Hearer!=RemoteOwner )
				CheckHearSound( Hearer, Id, Sound, Parameters, RadiusSquared );
	}
	DEBUG_EXEC(execPlayOwnedSound,Sound->GetName());
	unguardexecSlow;
}

void AActor::execGetSoundDuration( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetSoundDuration);
	P_GET_OBJECT(USound,Sound);
	P_FINISH;
	*(FLOAT*)Result = Sound->GetDuration();
	DEBUG_EXEC(execGetSoundDuration,TEXT("0"));
	unguardexec;
}

/*-----------------------------------------------------------------------------
	Movement and tracing natives.
-----------------------------------------------------------------------------*/

void AActor::execMove( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execMove);
	P_GET_VECTOR(Delta);
	P_FINISH;
	FCheckResult Hit(1.0);
	*(DWORD*)Result = GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	DEBUG_EXEC(execMove,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execSetLocation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetLocation);
	P_GET_VECTOR(NewLocation);
	P_FINISH;
	*(DWORD*)Result = GetLevel()->FarMoveActor( this, NewLocation );
	DEBUG_EXEC(execSetLocation,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execSetRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetRotation);
	P_GET_ROTATOR(NewRotation);
	P_FINISH;
	FCheckResult Hit(1.0);
	*(DWORD*)Result = GetLevel()->MoveActor( this, FVector(0,0,0), NewRotation, Hit );
	DEBUG_EXEC(execSetRotation,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execSetOwner( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetOwner);
	P_GET_ACTOR(NewOwner);
	P_FINISH;
	SetOwner( NewOwner );
	unguardexecSlow;
}

void AActor::execTrace( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTrace);
	P_GET_VECTOR_REF(HitLocation);
	P_GET_VECTOR_REF(HitNormal);
	P_GET_VECTOR(TraceEnd);
	P_GET_VECTOR_OPTX(TraceStart,Location);
	P_GET_UBOOL_OPTX(bTraceActors,bCollideActors);
	P_GET_VECTOR_OPTX(TraceExtent,FVector(0,0,0));
	P_FINISH;
	FCheckResult Hit(1.0);
	DWORD TraceFlags;
	if( bTraceActors )
		TraceFlags = TRACE_ProjTargets;
	else
		TraceFlags = TRACE_VisBlocking;
	GetLevel()->SingleLineCheck( Hit, this, TraceEnd, TraceStart, TraceFlags, TraceExtent );

	// What the surface it hit looks like.
	HitTexture = NULL;
	HitSurface = INDEX_NONE;
	if( Hit.Actor )
	{
		if( Hit.Actor->IsA(ALevelInfo::StaticClass()) )
		{
			if( Hit.Item > 0 )
			{
				HitSurface = Hit.Item;
				FBspNode* Node = &GetLevel()->Model->Nodes(Hit.Item);
				if( Node )
					HitTexture = GetLevel()->Model->Surfs(Node->iSurf).Texture;
			}
		}
		else
		{
			HitTexture = Hit.Actor->Skin ? Hit.Actor->Skin : Hit.Actor->Texture;
		}
	}
	*(AActor**)Result = Hit.Actor;
	*HitLocation      = Hit.Location;
	*HitNormal        = Hit.Normal;
	DEBUG_EXEC(execTrace,Hit.Actor ? Hit.Actor->GetName() : TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Spawning and timing natives.
-----------------------------------------------------------------------------*/

void AActor::execSpawn( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSpawn);
	P_GET_OBJECT(UClass,SpawnClass);
	P_GET_OBJECT_OPTX(AActor,SpawnOwner,NULL);
	P_GET_NAME_OPTX(SpawnName,NAME_None);
	P_GET_VECTOR_OPTX(SpawnLocation,Location);
	P_GET_ROTATOR_OPTX(SpawnRotation,Rotation);
	P_GET_OBJECT_OPTX(AActor,SpawnTemplate,NULL);
	P_FINISH;
	AActor* Spawned = SpawnClass ? GetLevel()->SpawnActor
	(
		SpawnClass,
		NAME_None,
		SpawnOwner,
		Instigator,
		SpawnLocation,
		SpawnRotation,
		SpawnTemplate
	) : NULL;
	if( Spawned )
	{
		bScriptSpawned = 1;
		if( SpawnName != NAME_None )
			Spawned->Tag = SpawnName;
	}
	*(AActor**)Result = Spawned;
	DEBUG_EXEC(execSpawn,Spawned ? Spawned->GetName() : TEXT("0"));
	unguardexecSlow;
}

void AActor::execSpawnUsingString( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSpawnUsingString);
	P_GET_STR(ClassName);
	P_GET_OBJECT_OPTX(AActor,SpawnOwner,NULL);
	P_GET_NAME_OPTX(SpawnName,NAME_None);
	P_GET_VECTOR_OPTX(SpawnLocation,Location);
	P_GET_ROTATOR_OPTX(SpawnRotation,Rotation);
	P_GET_OBJECT_OPTX(AActor,SpawnTemplate,NULL);
	P_FINISH;
	UClass* SpawnClass = FindObject<UClass>( ANY_PACKAGE, *ClassName );
	if( !SpawnClass )
		SpawnClass = LoadClass<AActor>( NULL, *ClassName, NULL, LOAD_NoWarn, NULL );
	AActor* Spawned = SpawnClass ? GetLevel()->SpawnActor
	(
		SpawnClass,
		NAME_None,
		SpawnOwner,
		Instigator,
		SpawnLocation,
		SpawnRotation,
		SpawnTemplate
	) : NULL;
	if( Spawned )
	{
		bScriptSpawned = 1;
		if( SpawnName != NAME_None )
			Spawned->Tag = SpawnName;
	}
	*(AActor**)Result = Spawned;
	DEBUG_EXEC(execSpawnUsingString,Spawned ? Spawned->GetName() : TEXT("0"));
	unguardexecSlow;
}

void AActor::execDestroy( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execDestroy);
	P_FINISH;
	*(DWORD*)Result = GetLevel()->DestroyActor( this );
	DEBUG_EXEC(execDestroy,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardexecSlow;
}

void AActor::execSetTimer( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetTimer);
	P_GET_FLOAT(NewTimerRate);
	P_GET_UBOOL(bLoop);
	P_FINISH;
	TimerCounter = 0.0;
	TimerRate    = NewTimerRate;
	bTimerLoop   = bLoop;
	DEBUG_EXEC(execSetTimer,TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Warp zone natives.
-----------------------------------------------------------------------------*/

void AWarpZoneInfo::execWarp( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AWarpZoneInfo::execWarp);
	P_GET_VECTOR_REF(WarpLocation);
	P_GET_VECTOR_REF(WarpVelocity);
	P_GET_ROTATOR_REF(WarpRotation);
	P_FINISH;
	*WarpLocation = (*WarpLocation).TransformPointBy ( WarpCoords.Transpose() );
	*WarpVelocity = (*WarpVelocity).TransformVectorBy( WarpCoords.Transpose() );
	*WarpRotation = (GMath.UnitCoords / *WarpRotation * WarpCoords.Transpose()).OrthoRotation();
	unguardexecSlow;
}

void AWarpZoneInfo::execUnWarp( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AWarpZoneInfo::execUnWarp);
	P_GET_VECTOR_REF(WarpLocation);
	P_GET_VECTOR_REF(WarpVelocity);
	P_GET_ROTATOR_REF(WarpRotation);
	P_FINISH;
	*WarpLocation = (*WarpLocation).TransformPointBy ( WarpCoords );
	*WarpVelocity = (*WarpVelocity).TransformVectorBy( WarpCoords );
	*WarpRotation = (GMath.UnitCoords / *WarpRotation * WarpCoords).OrthoRotation();
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Iterator natives.
-----------------------------------------------------------------------------*/

void AActor::execAllActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execAllActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_NAME_OPTX(TagName,NAME_None);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	TestActor->IsA(BaseClass)
			&&	(TagName==NAME_None || TestActor->Tag==TagName) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execAllActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execChildActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execChildActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	TestActor->IsA(BaseClass)
			&&	TestActor->IsOwnedBy( this ) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execAllChildActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execBasedActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execBasedActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	TestActor->IsA(BaseClass)
			&&	TestActor->Base==this )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execBasedActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execTouchingActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTouchingActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iTouching=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		for( ; iTouching<ARRAY_COUNT(Touching) && *OutActor==NULL; iTouching++ )
		{
			AActor* TestActor = Touching[iTouching];
			if(	TestActor && TestActor->IsA(BaseClass) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execTouchingActors,TEXT("0"));
	unguardexecSlow;
}

// The actors another one remembers. The last entry ends the iteration.
void AActor::execListActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execListActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_STRUCT_REF(FActorListEntry,ListEntry);
	P_GET_ACTOR(InActor);
	P_FINISH;
	INT iEntry=0;
	PRE_ITERATOR;
		*OutActor  = InActor;
		*ListEntry = InActor->ActorList[iEntry];
		if( iEntry >= (INT)ARRAY_COUNT(ActorList)-1 )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
		iEntry++;
	POST_ITERATOR;
	DEBUG_EXEC(execListActors,TEXT("0"));
	unguardexecSlow;
}

// The same for enemies.
void AActor::execEnemyActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execEnemyActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_STRUCT_REF(FEnemyListEntry,ListEntry);
	P_GET_ACTOR(InActor);
	P_FINISH;
	INT iEntry=0;
	PRE_ITERATOR;
		*OutActor  = InActor;
		*ListEntry = InActor->EnemyList[iEntry];
		if( iEntry >= (INT)ARRAY_COUNT(EnemyList)-1 )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
		iEntry++;
	POST_ITERATOR;
	DEBUG_EXEC(execEnemyActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execTraceActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execTraceActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_VECTOR_REF(HitLocation);
	P_GET_VECTOR_REF(HitNormal);
	P_GET_VECTOR(End);
	P_GET_VECTOR_OPTX(Start,Location);
	P_GET_VECTOR_OPTX(TraceExtent,FVector(0,0,0));
	P_FINISH;
	FMemMark Mark(GMem);
	BaseClass         = BaseClass ? BaseClass : AActor::StaticClass();
	FCheckResult* Hit = GetLevel()->MultiLineCheck( GMem, End, Start, TraceExtent, 1, Level, 0 );
	PRE_ITERATOR;
		if( Hit )
		{
			*OutActor    = Hit->Actor;
			*HitLocation = Hit->Location;
			*HitNormal   = Hit->Normal;
			Hit          = Hit->GetNext();
		}
		else
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			*OutActor = NULL;
			break;
		}
	POST_ITERATOR;
	Mark.Pop();
	DEBUG_EXEC(execTraceActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execRadiusActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execRadiusActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT(Radius);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	TestActor->IsA(BaseClass)
			&&	(TestActor->Location - TraceLocation).SizeSquared() < Square(Radius + TestActor->CollisionRadius) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execRadiusActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execVisibleActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execVisibleActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT_OPTX(Radius,0.0);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	FCheckResult Hit;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	!TestActor->bHidden
			&&	TestActor->IsA(BaseClass)
			&&	(Radius==0.0 || (TestActor->Location-TraceLocation).SizeSquared() < Square(Radius))
			&&	TestActor->GetLevel()->SingleLineCheck( Hit, this, TestActor->Location, TraceLocation, TRACE_VisBlocking ) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execVisibleActors,TEXT("0"));
	unguardexecSlow;
}

void AActor::execVisibleCollidingActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execVisibleCollidingActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_GET_FLOAT_OPTX(Radius,0.0);
	P_GET_VECTOR_OPTX(TraceLocation,Location);
	P_GET_UBOOL_OPTX(bIgnoreHidden,0);
	P_FINISH;
	Radius = Radius ? Radius : 1000;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	FMemMark Mark(GMem);
	FCheckResult* Link=GetLevel()->Hash->ActorRadiusCheck( GMem, TraceLocation, Radius, 0 );
	FCheckResult Hit;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		if( Link )
		{
			while
			(	Link
			&&	(!Link->Actor
			||	!Link->Actor->IsA(BaseClass)
			||	(bIgnoreHidden && Link->Actor->bHidden)
			||	!GetLevel()->SingleLineCheck( Hit, this, Link->Actor->Location, TraceLocation, TRACE_VisBlocking )) )
				Link=Link->GetNext();
			if( Link )
			{
				*OutActor = Link->Actor;
				Link=Link->GetNext();
			}
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execVisibleCollidingActors,TEXT("0"));
	Mark.Pop();
	unguardexecSlow;
}

void AZoneInfo::execZoneActors( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AZoneInfo::execZoneActors);
	P_GET_OBJECT(UClass,BaseClass);
	P_GET_ACTOR_REF(OutActor);
	P_FINISH;
	BaseClass = BaseClass ? BaseClass : AActor::StaticClass();
	INT iActor=0;
	PRE_ITERATOR;
		// The next one.
		*OutActor = NULL;
		while( iActor<GetLevel()->Actors.Num() && *OutActor==NULL )
		{
			AActor* TestActor = GetLevel()->Actors(iActor++);
			if
			(	TestActor
			&&	TestActor->IsA(BaseClass)
			&&	TestActor->IsInZone(this) )
				*OutActor = TestActor;
		}
		if( *OutActor == NULL )
		{
			Stack.Code = &Stack.Node->Script(wEndOffset + 1);
			break;
		}
	POST_ITERATOR;
	DEBUG_EXEC(execZoneActors,TEXT("0"));
	unguardexecSlow;
}

/*-----------------------------------------------------------------------------
	Running state code.
-----------------------------------------------------------------------------*/

void AActor::ProcessState( FLOAT DeltaSeconds )
{
	if
	(	GetStateFrame()
	&&	GetStateFrame()->Code
	&&	(Role>=ROLE_Authority || (GetStateFrame()->StateNode->StateFlags & STATE_Simulated))
	&&	!IsPendingKill() )
	{
		UState* OldStateNode = GetStateFrame()->StateNode;
		guard(AActor::ProcessState);
		if( ++GScriptEntryTag==1 )
			clock(GScriptCycles);

		// Go on with a latent action.
		if( GetStateFrame()->LatentAction )
			(this->*GNatives[GetStateFrame()->LatentAction])( *GetStateFrame(), (BYTE*)&DeltaSeconds );

		// Run code up to the next one, or too many state changes.
		INT NumStates=0;
		while( !bDeleteMe && GetStateFrame()->Code && !GetStateFrame()->LatentAction )
		{
			BYTE Buffer[MAX_CONST_SIZE];
			GetStateFrame()->Step( this, Buffer );
			if( GetStateFrame()->StateNode!=OldStateNode )
			{
				OldStateNode = GetStateFrame()->StateNode;
				if( ++NumStates > 4 )
					break;
			}
		}
		if( --GScriptEntryTag==0 )
			unclock(GScriptCycles);
		unguardf(( TEXT("Object %s, Old State %s, New State %s"), GetFullName(), OldStateNode->GetFullName(), GetStateFrame()->StateNode->GetFullName() ));
	}
}

/*-----------------------------------------------------------------------------
	Calling functions across the network.
-----------------------------------------------------------------------------*/

// Sends a call on a connection.
static inline void InternalProcessRemoteFunction( AActor* Actor, UNetConnection* Connection, UFunction* Function, void* Parms, FFrame* Stack, UBOOL IsServer )
{
	guardSlow(InternalProcessRemoteFunction);
	Actor->GetLevel()->NumRPC++;

	// Both sides must know the function.
	FClassNetCache* ClassCache = Connection->PackageMap->GetClassNetCache( Actor->GetClass() );
	if( !ClassCache )
		return;
	FFieldNetCache* FieldCache = ClassCache->GetFromField( Function );
	if( !FieldCache )
		return;

	// Get the actor's channel.
	UActorChannel* Ch = Connection->ActorChannels.FindRef(Actor);
	if( !Ch )
	{
		if( IsServer )
			Ch = (UActorChannel*)Connection->CreateChannel( CHTYPE_Actor, 1 );
		if( !Ch )
			return;
		if( IsServer )
			Ch->SetChannelActor( Actor );
	}

	// Open it first.
	if( Ch->OpenPacketId==INDEX_NONE )
	{
		if( !IsServer )
			return;
		Ch->ReplicateActor();
	}

	// Which function.
	FOutBunch Bunch( Ch, 0 );
	Bunch.WriteInt( FieldCache->FieldNetIndex, ClassCache->GetMaxIndex() );

	// Its parameters.
	if( Stack )
	{
		appMemzero( Parms, Function->ParmsSize );
		for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags & (CPF_Parm|CPF_ReturnParm))==CPF_Parm; ++It )
			Stack->Step( Stack->Object, (BYTE*)Parms + It->Offset );
		checkSlow(*Stack->Code==EX_EndFunctionParms);
	}
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags & (CPF_Parm|CPF_ReturnParm))==CPF_Parm; ++It )
	{
		if( Connection->PackageMap->ObjectToIndex(*It)!=INDEX_NONE )
		{
			UBOOL Send = 1;
			if( !It->IsA(UBoolProperty::StaticClass()) )
			{
				Send = !It->Matches(Parms,NULL,0);
				Bunch.WriteBit( Send );
			}
			if( Send )
				It->NetSerializeItem( Bunch, Connection->PackageMap, (BYTE*)Parms + It->Offset );
		}
	}

	// Send it.
	if( Function->FunctionFlags & FUNC_NetReliable )
		Bunch.bReliable = 1;
	if( !Bunch.IsError() )
		Ch->SendBunch( &Bunch, 1 );
	else
		debugf( NAME_DevNet, TEXT("RPC bunch overflowed") );
	unguardSlow;
}

// Sends a call to the other side if that is where it runs. Returns whether
// it doesn't run here.
UBOOL AActor::ProcessRemoteFunction( UFunction* Function, void* Parms, FFrame* Stack )
{
	guard(AActor::ProcessRemoteFunction);
	if( (Function->FunctionFlags & FUNC_Static) || bDeleteMe )
		return 0;
	UBOOL Absorb = Role<=ROLE_SimulatedProxy && !(Function->FunctionFlags & FUNC_Simulated);
	if( GetLevel()->DemoRecDriver )
	{
		if( GetLevel()->DemoRecDriver->ServerConnection )
			return Absorb;
		ProcessDemoRecFunction( Function, Parms, Stack );
	}
	if( Level->NetMode==NM_Standalone )
		return 0;
	if( !(Function->FunctionFlags & FUNC_Net) )
		return Absorb;

	// Servers only send to the client that owns the actor.
	APlayerPawn*    Top              = Cast<APlayerPawn>(GetTopOwner());
	UNetConnection* ClientConnection = NULL;
	if
	(	(Role==ROLE_Authority)
	&&	(Top==NULL || (ClientConnection=Cast<UNetConnection>(Top->Player))==NULL) )
		return Absorb;

	// Evaluate the replication condition.
	while( Function->GetSuperFunction() )
		Function = Function->GetSuperFunction();
	UBOOL Val=0;
	FFrame( this, Function->GetOwnerClass(), Function->RepOffset, NULL ).Step( this, &Val );
	if( !Val )
		return Absorb;

	// Who it goes to.
	UBOOL           IsServer   = Level->NetMode==NM_DedicatedServer || Level->NetMode==NM_ListenServer;
	UNetConnection* Connection = IsServer ? ClientConnection : GetLevel()->NetDriver->ServerConnection;
	check(Connection);

	// Unreliable ones are dropped when it's busy.
	if( !(Function->FunctionFlags & FUNC_NetReliable) && !Connection->IsNetReady(0) )
		return 1;

	InternalProcessRemoteFunction( this, Connection, Function, Parms, Stack, IsServer );
	return 1;
	unguardf(( TEXT("(%s)"), Function->GetFullName() ));
}

// Records a call in the demo.
void AActor::ProcessDemoRecFunction( UFunction* Function, void* Parms, FFrame* Stack )
{
	guard(AActor::ProcessDemoRecFunction);
	if( (Function->FunctionFlags & (FUNC_Static|FUNC_Net))!=FUNC_Net || bNetTemporary )
		return;
	UBOOL IsNetClient = (GetLevel()->GetLevelInfo()->NetMode == NM_Client);

	// Actors only a client has aren't in its demo.
	if( IsNetClient && Role==ROLE_Authority )
		return;

	// Evaluate the replication condition.
	while( Function->GetSuperFunction() )
		Function = Function->GetSuperFunction();
	UBOOL Val=0;
	if( IsNetClient )
		Exchange(RemoteRole, Role);
	bDemoRecording = 1;
	bClientDemoRecording = IsNetClient;
	FFrame( this, Function->GetOwnerClass(), Function->RepOffset, NULL ).Step( this, &Val );
	bDemoRecording = 0;
	bClientDemoRecording = 0;
	if( IsNetClient )
		Exchange(RemoteRole, Role);
	bClientDemoNetFunc = 0;
	if( !Val )
		return;

	// Who it goes to.
	UNetConnection* Connection = GetLevel()->DemoRecDriver->ClientConnections(0);
	check(Connection);

	// The parameters are read again by whoever runs it.
	BYTE* SavedCode = Stack ? Stack->Code : NULL;
	InternalProcessRemoteFunction( this, Connection, Function, Parms, Stack, 1 );
	if( Stack )
		Stack->Code = SavedCode;
	unguardf(( TEXT("(%s/%s)"), GetName(), Function->GetFullName() ));
}

/*-----------------------------------------------------------------------------
	AGameInfo natives.
-----------------------------------------------------------------------------*/

void AGameInfo::execGetNetworkNumber( FFrame& Stack, RESULT_DECL )
{
	guard(AGameInfo::execNetworkNumber);
	P_FINISH;
	*(FString*)Result = XLevel->NetDriver ? XLevel->NetDriver->LowLevelGetNetworkNumber() : FString(TEXT(""));
	unguardexec;
}

// Fills in the names in a death message.
void AGameInfo::execParseKillMessage( FFrame& Stack, RESULT_DECL )
{
	guard(AGameInfo::execParseKillMessage);
	P_GET_STR(KillerName);
	P_GET_STR(VictimName);
	P_GET_STR(WeaponName);
	P_GET_STR(KillMessage);
	P_FINISH;
	FString Message, Temp;
	INT Offset;

	Temp = KillMessage;
	Offset = Temp.InStr(TEXT("%k"));
	if( Offset != -1 )
	{
		Message = Temp.Left(Offset);
		Message += KillerName;
		Message += Temp.Right(Temp.Len() - Offset - 2);
	}

	Temp = Message;
	Offset = Temp.InStr(TEXT("%o"));
	if( Offset != -1 )
	{
		Message = Temp.Left(Offset);
		Message += VictimName;
		Message += Temp.Right(Temp.Len() - Offset - 2);
	}

	Temp = Message;
	Offset = Temp.InStr(TEXT("%w"));
	if( Offset != -1 )
	{
		Message = Temp.Left(Offset);
		Message += WeaponName;
		Message += Temp.Right(Temp.Len() - Offset - 2);
	}
	*(FString*)Result = Message;
	unguardexec;
}

/*-----------------------------------------------------------------------------
	ATimeDemo natives.
-----------------------------------------------------------------------------*/

void ATimeDemo::execOpenFile( FFrame& Stack, RESULT_DECL )
{
	guard(ATimeDemo::execOpenFile);
	P_FINISH;
	FileAr = (UPTRINT)GFileManager->CreateFileWriter( TEXT("fps.txt"), FILEWRITE_EvenIfReadOnly );
	unguardexec;
}

void ATimeDemo::execCloseFile( FFrame& Stack, RESULT_DECL )
{
	guard(ATimeDemo::execCloseFile);
	P_FINISH;
	if( FileAr )
		delete (FArchive*)FileAr;
	FileAr = 0;
	unguardexec;
}

void ATimeDemo::execWriteToFile( FFrame& Stack, RESULT_DECL )
{
	guard(ATimeDemo::execWriteToFile);
	P_GET_STR(Text);
	P_FINISH;
	if( !FileAr )
		return;
	((FArchive*)FileAr)->Serialize( (ANSICHAR*)appToAnsi(*Text), Text.Len() );
	((FArchive*)FileAr)->Serialize( (ANSICHAR*)"\r\n", 2 );
	unguardexec;
}

/*-----------------------------------------------------------------------------
	ADecal natives.
-----------------------------------------------------------------------------*/

// The surface, of the coplanar ones at a node, that a point on its plane is
// in. INDEX_NONE if it's in none.
INT FindCoplanarSurface( UModel* Model, INT iNode, FVector IntersectionPoint, INT Depth )
{
	guard(FindCoplanarSurface);
	if( iNode == INDEX_NONE )
		return INDEX_NONE;
	FBspNode* Node = &Model->Nodes( iNode );
	if( Node->NumVertices > 0 )
	{
		// It must be on the same side of all edges.
		FVert* Verts = &Model->Verts( Node->iVertPool );
		FVector& SurfNormal = Model->Vectors( Model->Surfs( Node->iSurf).vNormal );
		FVector* PrevVertex = &Model->Points( Verts[Node->NumVertices - 1].pVertex );
		UBOOL Success = 1;
		FLOAT PrevDot = 0;
		for( INT i=0; i<Node->NumVertices; i++ )
		{
			FVector* Vertex = &Model->Points(Verts[i].pVertex);
			FVector ClipNorm = SurfNormal ^ (*Vertex - *PrevVertex);
			FPlane ClipPlane( *Vertex, ClipNorm );
			FLOAT Dot = ClipPlane.PlaneDot( IntersectionPoint );
			if( (Dot < 0.f && PrevDot > 0.f) || (Dot > 0.f && PrevDot < 0.f) )
			{
				Success = 0;
				break;
			}
			PrevDot = Dot;
			PrevVertex = Vertex;
		}
		if( Success )
			return Node->iSurf;
	}
	return FindCoplanarSurface( Model, Node->iPlane, IntersectionPoint, Depth + 1 );
	unguard;
}

// Lists the nodes of a surface that a decal touches.
static void CalcClippedNodes( UModel* Model, FBspSurf& Surf, FVector* DecalVerts, TArray<INT>& NodeArray )
{
	guard(CalcClippedNodes);
	for( INT n=0; n<Surf.Nodes.Num(); n++ )
	{
		FBspNode* Node = &Model->Nodes( Surf.Nodes(n) );
		if( Node->NumVertices > 0 )
		{
			static FVector	Pts[FBspNode::MAX_FINAL_VERTICES];
			static FLOAT	Dots[FBspNode::MAX_FINAL_VERTICES];
			int NumPts;
			INT i;
			for( i=0; i<4; i++ )
				Pts[i] = DecalVerts[i];
			NumPts = 4;

			// Clip the decal to the node.
			FVert* Verts = &Model->Verts( Node->iVertPool );
			FVector& SurfNormal = Model->Vectors( Surf.vNormal );
			FVector* PrevVertex = &Model->Points( Verts[Node->NumVertices - 1].pVertex );
			UBOOL Success = 1;
			for( i=0; i<Node->NumVertices; i++ )
			{
				FVector* Vertex = &Model->Points(Verts[i].pVertex);
				FVector ClipNorm = SurfNormal ^ (*Vertex - *PrevVertex);
				FPlane ClipPlane( *Vertex, ClipNorm );
				INT j;
				for( j=0; j<NumPts; j++ )
					Dots[j] = ClipPlane.PlaneDot( Pts[j] );
				for( j=0; j<NumPts; j++ )
				{
					if
					(	(Dots[j] > 0 && Dots[(j+1)%NumPts] < 0)
					||	(Dots[j] < 0 && Dots[(j+1)%NumPts] > 0) )
					{
						guard(InsertClippingPoint);
						FVector NewPoint = FLinePlaneIntersection( Pts[j], Pts[(j+1)%NumPts], ClipPlane );
						if( j < NumPts-1 )
						{
							appMemmove( &Dots[j+2], &Dots[j+1], sizeof(FLOAT) * (NumPts - j - 1) );
							appMemmove( &Pts[j+2], &Pts[j+1], sizeof(FVector) * (NumPts - j - 1) );
						}
						Pts[j+1] = NewPoint;
						Dots[j+1] = 0;
						NumPts++;
						j++;
						check(NumPts < FBspNode::MAX_FINAL_VERTICES);
						unguard;
					}
				}
				guard(DeleteClippedPoints);
				for( j=0; j<NumPts; j++ )
				{
					if( Dots[j] < 0 )
					{
						appMemmove( &Dots[j], &Dots[j+1], sizeof(FLOAT) * (NumPts - j - 1) );
						appMemmove( &Pts[j], &Pts[j+1], sizeof(FVector) * (NumPts - j - 1) );
						j--;
						NumPts--;
					}
				}
				unguard;
				if( NumPts == 0 )
				{
					Success = 0;
					break;
				}
				PrevVertex = Vertex;
			}
			if( Success )
				NodeArray.AddItem( Surf.Nodes(n) );
		}
	}
	unguard;
}

// Puts the decal on the surface behind it, and on the ones next to that.
void ADecal::execAttachDecal( FFrame& Stack, RESULT_DECL )
{
	guard(ADecal::execAttachDecal);
	P_GET_FLOAT(TraceDistance);
	P_GET_VECTOR_OPTX(DecalDir,FVector(0,0,0));
	P_FINISH;
	*(UTexture**)Result = NULL;
	if( !GetLevel()->Engine->Client || !GetLevel()->Engine->Client->Decals )
		return;
	if( !Texture )
	{
		debugf( TEXT("AttachDecal: No Texture") );
		return;
	}
	MultiDecalLevel = Min<INT>(MultiDecalLevel, 4);

	// Trace against the rotation, which points away from the surface.
	UModel* Model = Level->XLevel->Model;
	FCheckResult Hit(1.0f);
	FVector EndVect = -1 * Rotation.Vector();
	EndVect.Normalize();
	EndVect *= TraceDistance;
	INT RandDir = 0;
	if( DecalDir.IsZero() )
	{
		DecalDir = VRand();
		RandDir = 1;
	}
	if
	(	Model->LineCheck( Hit, NULL, Location + EndVect, Location, FVector(0,0,0), TRACE_VisBlocking ) != 0
	||	Hit.Item == INDEX_NONE )
	{
		return;
	}
	else
	{
		FBspSurf& Surf = Model->Surfs( Model->Nodes(Hit.Item).iSurf );
		FVector& SurfNormal = Model->Vectors(Surf.vNormal);
		FVector& SurfBase = Model->Points(Surf.pBase);
		FVector Intersection = FLinePlaneIntersection( Location, Location + EndVect, SurfBase, SurfNormal );
		INT SurfIndex = FindCoplanarSurface( Model, Hit.Item, Intersection, 0 );
		if( SurfIndex == INDEX_NONE )
			return;

		// The main surface.
		{
		FBspSurf& Surf = Model->Surfs(SurfIndex);
		FVector& SurfNormal = Model->Vectors(Surf.vNormal);
		FVector& SurfBase = Model->Points(Surf.pBase);
		FVector DecalCenter = FLinePlaneIntersection( Location, Location + EndVect, SurfBase, SurfNormal );
		FLOAT d = Rotation.Vector() | SurfNormal;
		if( !d )
		{
			return;
		}
		if( Abs(((SurfBase - DecalCenter) | SurfNormal)) > 0.001f )
		{
			return;
		}
		if( Surf.PolyFlags & (PF_AutoUPan|PF_AutoVPan) )
			return;

		// Keep the ones with the same texture together.
		FDecal* MainDecal = NULL;
		INT j;
		for( j=0; j<Surf.Decals.Num(); j++ )
			if( Surf.Decals(j).Actor->Texture == Texture )
			{
				Surf.Decals.InsertZeroed(j);
				MainDecal = &Surf.Decals(j);
				break;
			}
		if( !MainDecal )
			MainDecal = &Surf.Decals(Surf.Decals.AddZeroed());
		MainDecal->Actor = this;
		SurfList.AddItem(SurfIndex);

		// Its corners: a square about the center.
		{
		FLOAT diag = appSqrt( DrawScale * DrawScale * Texture->USize * Texture->USize / 2.f );
		if( !RandDir )
		{
			FVector MainAxis = DecalDir - (DecalDir | SurfNormal) * SurfNormal;
			if( MainAxis.IsNearlyZero() )
			{
				MainAxis = DecalDir = ( SurfBase - DecalCenter );
				RandDir = 1;
			}
			else
			{
				FVector OtherAxis = MainAxis ^ SurfNormal;
				MainAxis.Normalize();
				OtherAxis.Normalize();
				MainDecal->Vertices[0] = MainAxis + OtherAxis;
				MainDecal->Vertices[1] = MainAxis - OtherAxis;
			}
		}
		if( RandDir )
		{
			MainDecal->Vertices[0] = DecalDir - (DecalDir | SurfNormal) * SurfNormal;
			MainDecal->Vertices[1] = MainDecal->Vertices[0] ^ SurfNormal;
		}
		MainDecal->Vertices[0].Normalize();
		MainDecal->Vertices[1].Normalize();
		MainDecal->Vertices[0] *= diag;
		MainDecal->Vertices[1] *= diag;
		MainDecal->Vertices[2] = -MainDecal->Vertices[0];
		MainDecal->Vertices[3] = -MainDecal->Vertices[1];
		MainDecal->Vertices[0] += DecalCenter;
		MainDecal->Vertices[1] += DecalCenter;
		MainDecal->Vertices[2] += DecalCenter;
		MainDecal->Vertices[3] += DecalCenter;
		CalcClippedNodes( Model, Surf, MainDecal->Vertices, MainDecal->Nodes );
		}

		// The surfaces found by tracing at points spread over the decal.
		{
		FLOAT NormSize = SurfNormal.Size();
		FVector TraceVect = -50*(SurfNormal / NormSize);
		FVector XVect = MainDecal->Vertices[1] - MainDecal->Vertices[0];
		FVector YVect = MainDecal->Vertices[3] - MainDecal->Vertices[0];
		for( INT X=0; X < MultiDecalLevel; X++ )
		{
			for( INT Y=0; Y < MultiDecalLevel; Y++ )
			{
				FVector TracePoint = MainDecal->Vertices[0] + (((FLOAT)(X+1.))/MultiDecalLevel)*XVect + (((FLOAT)(Y+1.))/MultiDecalLevel)*YVect;
				if( Model->LineCheck( Hit, NULL, TracePoint + TraceVect, TracePoint - TraceVect, FVector(0,0,0), TRACE_VisBlocking ) == 0 && Hit.Item != INDEX_NONE )
				{
					FBspSurf& SecSurf = Model->Surfs( Model->Nodes(Hit.Item).iSurf );
					FVector& SecNormal = Model->Vectors(SecSurf.vNormal);
					FVector& SecBase = Model->Points(SecSurf.pBase);
					FVector SecInt = FLinePlaneIntersection( TracePoint - TraceVect, TracePoint + TraceVect, SecBase, SecNormal );
					SurfIndex = FindCoplanarSurface( Model, Hit.Item, SecInt, 0 );
				}
				else continue;
				if( SurfIndex == INDEX_NONE )
					continue;
				FBspSurf& SecSurf = Model->Surfs(SurfIndex);
				FVector& SecNormal = Model->Vectors(SecSurf.vNormal);
				FVector& SecBase = Model->Points(SecSurf.pBase);
				INT Found;
				if( SurfList.FindItem(SurfIndex, Found) )
					continue;
				if( SecSurf.PolyFlags & (PF_AutoUPan|PF_AutoVPan) )
					continue;

				// Not those that face elsewhere.
				FLOAT costheta = (SurfNormal | SecNormal) / (SurfNormal.Size() * SecNormal.Size());
				if( Abs(costheta) <= 0.7 )
					continue;
				FDecal* SecDecal = NULL;
				for( j=0; j<SecSurf.Decals.Num(); j++ )
					if( SecSurf.Decals(j).Actor->Texture == Texture )
					{
						SecSurf.Decals.InsertZeroed(j);
						SecDecal = &SecSurf.Decals(j);
						break;
					}
				if( !SecDecal )
					SecDecal = &SecSurf.Decals(SecSurf.Decals.AddZeroed());
				SecDecal->Actor = this;
				SurfList.AddItem(SurfIndex);

				// Wrap each corner onto it.
				for( j=0; j<4; j++ )
				{
					FVector A = FLinePlaneIntersection( MainDecal->Vertices[j]-SurfNormal, MainDecal->Vertices[j], SecBase, SecNormal );
					FVector B = FLinePlaneIntersection( MainDecal->Vertices[j]-SecNormal, MainDecal->Vertices[j], SecBase, SecNormal );
					FLOAT X = (MainDecal->Vertices[j] - B).Size() / costheta;
					FLOAT H = (MainDecal->Vertices[j] - A).Size() / costheta;
					FVector AB = B - A;
					AB.Normalize();
					SecDecal->Vertices[j] = B - (H-X)*AB;
				}
				CalcClippedNodes( Model, SecSurf, SecDecal->Vertices, SecDecal->Nodes );
				SecDecal->Vertices[0] -= SecBase;
				SecDecal->Vertices[1] -= SecBase;
				SecDecal->Vertices[2] -= SecBase;
				SecDecal->Vertices[3] -= SecBase;
			}
		}
		}
		MainDecal->Vertices[0] -= SurfBase;
		MainDecal->Vertices[1] -= SurfBase;
		MainDecal->Vertices[2] -= SurfBase;
		MainDecal->Vertices[3] -= SurfBase;
		*(UTexture**)Result = Surf.Texture;
		}
	}
	unguard;
}

// Takes the decal off all its surfaces.
void ADecal::execDetachDecal( FFrame& Stack, RESULT_DECL )
{
	guard(ADecal::execDetachDecal);
	P_FINISH;
	while( SurfList.Num() > 0 )
	{
		FBspSurf& Surf = Level->XLevel->Model->Surfs(SurfList(SurfList.Num()-1));
		for( INT i=0; i<Surf.Decals.Num(); i++ )
			if( Surf.Decals(i).Actor == this )
			{
				Surf.Decals.Remove(i);
				break;
			}
		SurfList.Remove(SurfList.Num()-1);
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
