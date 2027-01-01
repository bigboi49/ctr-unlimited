#ifndef RB_TEETH_H
#define RB_TEETH_H
#include <common.h>

typedef struct
{
	bool available, opening, open;
	Vec3 position;
} RBTeethObservation;

// Read-only snapshot of the breakable door near an authored route portal.
RBTeethObservation RB_Teeth_Observe(Vec3 near);
#endif
