#pragma once
#include <common.h>

static inline void VehTalkMask_PlayLine(struct Driver *driver, int hint)
{
	if (driver && !VehPickupItem_MaskBoolGoodGuy(driver)) { hint += ADV_MASK_HINT_UKA_UKA_XA_OFFSET; }
	CDSYS_XAPlay(CDSYS_XA_TYPE_EXTRA, hint);
}
