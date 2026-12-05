// UnRenderIterator.h

class ENGINE_API URenderIterator : public UObject
{
    DECLARE_CLASS(URenderIterator,UObject,0,Engine)

	// Constructor
	URenderIterator();

    INT MaxItems GCC_BASE(UObject);
    INT Index;
    APlayerPawn* Observer;

	// URenderIterator interface
	virtual void Init( APlayerPawn* Camera );	//override to initialize subclass data (call Super required)
	virtual void First();
	virtual void Next();
	virtual bool IsDone();						//override to adjust iteration termination criteria (call Super recommended)
	virtual AActor* CurrentItem();				//override to adjust actor render properties based on Index (call Super recommended)
};
