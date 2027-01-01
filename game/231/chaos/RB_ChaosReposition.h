#ifndef CTR_NATIVE_RB_CHAOS_REPOSITION_H
#define CTR_NATIVE_RB_CHAOS_REPOSITION_H

struct Driver;
struct NavFrame;
bool TrackPortal_Arrive(struct Driver *driver, const struct NavFrame *entry, int lateral);

void Chaos_DefectiveTeleportDriver(struct Driver *driver);
void Chaos_TeleportDriver(struct Driver *driver);
void Chaos_SkipBotTime(void);

#endif
