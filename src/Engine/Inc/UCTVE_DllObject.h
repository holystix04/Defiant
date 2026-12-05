/*=============================================================================
	UCTVE_DllObject.h: Class functions residing in the UCTVE_DllObject class.
=============================================================================*/

	// Constructors.
	UCTVE_DllObject() {}

	// UCTVE_DllObject interface.
	class UCTVE_MultiMesh* NativeCreate( AActor* Owner );
	void MarkDeleted();

private:
	// The list.
	void AddToTail( UCTVE_DllObject* Object );
	void RemoveFromList();
	void NativeRemove();
	void NativeAddToHead( UCTVE_DllObject* Object );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
