#include <common.h>
#include <platform/custom-tracks/native_track_hazards.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/native_audio.h>
#include "Vehicle/VehPickState.h"
#include "CAM/CAM_Spectator.h"

CTR_STATIC_ASSERT(RACE_FIELD_CONFIG_MAX_RACERS <= 32);

static bool TrackHazards_CritterProtected(const struct Driver *driver)
{
	return driver->invincibleTimer || driver->instBubbleHold ||
	       ((driver->actionsFlagSet & ACTION_MASK_WEAPON) && g_config.maskProtectsFromDamage);
}

int TrackHazards_GripForDriver(const struct Driver *driver, int grip)
{
	const struct GameTracker *game = GAME_TRACKER;
	if (!game || game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !game->level1 || !game->level1->null1 ||
	    !driver || (unsigned)driver->driverID >= RACE_FIELD_CONFIG_MAX_RACERS || TrackHazards_CritterProtected(driver) ||
	    (game->gameMode1 & (LOADING | MAIN_MENU | START_OF_RACE | END_OF_RACE)) || game->trafficLightsTimer > 0 ||
	    driver->kartState == KS_MASK_GRABBED || (driver->actionsFlagSet & ACTION_RACE_FINISHED)) { return grip; }
	const struct NativeTrackHazards *header = game->level1->null1;
	const struct NativeHazardZone *zones = (const void *)(header + 1);
	int percent = 100;
	for (uint32_t i = 0; i < header->zoneCount; i++)
	{
		if (!(zones[i].hitMask & (UINT32_C(1) << driver->driverID))) { continue; }
		const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header, &zones[i]);
		if (behavior && behavior->kind == NATIVE_HAZARD_CRITTER &&
		    behavior->nextHitMs[driver->driverID] > (uint32_t)game->elapsedEventTime && (int)behavior->speedPercent < percent)
		{
			percent = (int)behavior->speedPercent;
		}
	}
	return percent == 100 ? grip : (int)((int64_t)grip * percent / 100);
}

int TrackHazards_SpeedForDriver(const struct Driver *driver, int speed)
{
	const struct GameTracker *game = GAME_TRACKER;
	if (driver == NULL || game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !game->level1 || !game->level1->null1 ||
	    (game->gameMode1 & (LOADING | MAIN_MENU | START_OF_RACE | END_OF_RACE)) || game->trafficLightsTimer > 0 ||
	    driver->kartState == KS_MASK_GRABBED || driver->invincibleTimer || driver->instBubbleHold ||
	    (driver->actionsFlagSet & ACTION_RACE_FINISHED) ||
	    ((driver->actionsFlagSet & ACTION_MASK_WEAPON) && g_config.maskProtectsFromDamage)) { return speed; }
	const struct NativeTrackHazards *header = game->level1->null1;
	const struct NativeHazardZone *zones = (const void *)(header+1);
	int percent = 100;
	for (uint32_t i=0; i<header->zoneCount; i++)
	{
		const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,&zones[i]);
		int pulse;
		if (behavior && (behavior->kind == NATIVE_HAZARD_SPORES || behavior->kind == NATIVE_HAZARD_POISON_AURA) &&
		    NativeTrackHazards_ZonePhase(header,&zones[i],game->elapsedEventTime,&pulse) == NATIVE_HAZARD_ERUPTION &&
		    NativeTrackHazards_Contains(&zones[i],driver->posCurr.x/256,driver->posCurr.y/256,driver->posCurr.z/256) &&
		    (int)behavior->speedPercent < percent) { percent = (int)behavior->speedPercent; }
	}
	return (int)((int64_t)speed*percent/100);
}

unsigned TrackHazards_Stage(const struct GameTracker *game)
{
	unsigned lap = 1;
	if (game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || (game->gameMode1 & (LOADING | MAIN_MENU | START_OF_RACE))) { return lap; }
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		const struct Driver *d = game->drivers[i];
		if (d && d->lapIndex > 0 && (unsigned)d->lapIndex + 1 > lap) { lap = (unsigned)d->lapIndex + 1; }
	}
	return lap > 3 ? 3 : lap;
}

static void TrackHazards_Impact(struct GameTracker *game, const struct NativeHazardZone *zone, unsigned event)
{
	if (!sdata->boolAudioEnabled || !sdata->vol_FX || game->trafficLightsTimer > 0 ||
	    (game->gameMode1 & (START_OF_RACE | END_OF_RACE))) { return; }
	int x=0,z=0;
	for (uint32_t i=0; i<zone->pointCount; ++i)
	{
		x+=zone->points[i][0];
		z+=zone->points[i][1];
	}
	x/=(int)zone->pointCount;
	z/=(int)zone->pointCount;
	const int y=(zone->minY+zone->maxY)/2;
	const int range = event==TRACK_IMPACT_ICE_WALL ? 3000 : 2250;
	const bool spectating = game->numPlyrCurrGame==1 && CAM_Spectator_Target()!=NULL;
	int gain=0;
	for (int i=0; i<game->numPlyrCurrGame; ++i)
	{
		const struct Driver *d=game->drivers[i];
		if (!d) { continue; }
		const SVec3 eye=game->pushBuffer[i].pos;
		const int dx=x-(spectating ? eye.x : d->posCurr.x/256);
		const int dy=y-(spectating ? eye.y : d->posCurr.y/256);
		const int dz=z-(spectating ? eye.z : d->posCurr.z/256);
		if (abs(dx)>=range || abs(dy)>=range || abs(dz)>=range) { continue; }
		const int distance=dx*dx+dy*dy+dz*dz;
		const int level=235-(int)((int64_t)distance*235/(range*range));
		if (level>gain) { gain=level; }
	}
	NativeAudio_PlayTrackImpact(event,gain,sdata->vol_FX);
}

void TrackHazards_Tick(struct GameTracker *game)
{
	if (game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || game->level1 == NULL ||
	    (game->gameMode1 & (LOADING | MAIN_MENU | PAUSE_ALL)) != 0 || Chaos_IsTimeStopped()) { return; }
	if ((game->gameMode1 & END_OF_RACE) != 0) { NativeAudio_StopTrackVoice(); }
	else if ((game->gameMode1 & START_OF_RACE) == 0 && game->trafficLightsTimer <= 0)
	{
		int gain = 0;
		const unsigned stage = TrackHazards_Stage(game);
		// A sweeping pack camera can pass a scene even when its anchor
		// driver changes. Listen at the eye in spectator mode only.
		const bool spectating = game->numPlyrCurrGame == 1 && CAM_Spectator_Target() != NULL;
		unsigned selected = 0;
		for (int player = 0; player < game->numPlyrCurrGame; player++)
		{
			const struct Driver *driver = game->drivers[player];
			if (driver == NULL) { continue; }
			unsigned source = 0;
			const SVec3 eye = game->pushBuffer[player].pos;
			int local = NativeAudio_StageEmitterGain(spectating ? eye.x : driver->posCurr.x / 256,
			                                         spectating ? eye.y : driver->posCurr.y / 256,
			                                         spectating ? eye.z : driver->posCurr.z / 256, stage, &source);
			if (local > gain) { gain = local; selected = source; }
		}
		NativeAudio_TickStageEmitter(game->elapsedEventTime, gain, sdata->boolAudioEnabled ? sdata->vol_Voice : 0,
		                             sdata->boolAudioEnabled ? sdata->vol_FX : 0, selected);
	}
	struct NativeTrackHazards *header = game->level1->null1;
	if (header == NULL) { return; }
	struct NativeHazardZone *zones = (void *)(header + 1);
	struct NativeHazardActor *actors = (void *)(zones + header->zoneCount);
	int phases[NATIVE_HAZARD_MAX_ZONES];
	for (uint32_t i = 0; i < header->zoneCount; i++)
	{
		int pulse;
		phases[i] = NativeTrackHazards_ZonePhase(header, &zones[i], game->elapsedEventTime, &pulse);
		struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,&zones[i]);
		if (behavior && ((game->gameMode1 & START_OF_RACE) || game->trafficLightsTimer > 0))
		{
			memset(behavior->nextHitMs,0,sizeof(behavior->nextHitMs));
			if (behavior->kind == NATIVE_HAZARD_ICE_WALL) { zones[i].hitMask = 0; }
			if (behavior->kind == NATIVE_HAZARD_CRITTER || behavior->kind == NATIVE_HAZARD_GLASS)
			{
				zones[i].hitMask = 0;
				pulse = -1;
				phases[i] = NATIVE_HAZARD_ERUPTION;
			}
		}
		if ((zones[i].sectorCount & NATIVE_HAZARD_ICICLE) && pulse >= 0)
		{
			// Mark the strike separately from the telegraph without extra timers.
			const bool impact = phases[i] == NATIVE_HAZARD_ERUPTION;
			pulse = pulse*2 + (impact ? 1 : 0);
			if (impact && zones[i].lastPulse != pulse) { TrackHazards_Impact(game,&zones[i],TRACK_IMPACT_ICICLE); }
		}
		if (zones[i].lastPulse != pulse)
		{
			zones[i].lastPulse = pulse;
			zones[i].hitMask = 0;
		}
	}
	const unsigned stage = TrackHazards_Stage(game);
	for (uint32_t i = 0; i < header->actorCount; i++)
	{
		const struct NativeHazardActor *actor = &actors[i];
		struct Instance *instance = game->level1->ptrInstDefs[actor->instance].ptrInstance;
		if (instance == NULL) { continue; }
		// Idle actors can wait offstage or hold their sculpted rest pose before their lap.
		bool dormant = NativeTrackHazards_Dormant(actor, stage);
		bool show = actor->phase == NATIVE_HAZARD_IDLE ? dormant || NativeTrackHazards_OnStage(actor, stage) :
		            actor->phase == NATIVE_HAZARD_BODY || phases[actor->zone] == (int)actor->phase;
		uint32_t burstAge = 0;
		if (actor->phase == NATIVE_HAZARD_BODY)
		{
			const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,&zones[actor->zone]);
			if (behavior->kind == NATIVE_HAZARD_ICE_WALL)
			{
				burstAge = (uint32_t)game->elapsedEventTime - behavior->nextHitMs[0];
				show = zones[actor->zone].hitMask && burstAge < actor->periodMs;
			}
			if (behavior->kind == NATIVE_HAZARD_CROSSING || behavior->kind == NATIVE_HAZARD_CRITTER) { show = phases[actor->zone] == NATIVE_HAZARD_ERUPTION; }
		}
		if (show) { instance->flags &= ~HIDE_MODEL; }
		else { instance->flags |= HIDE_MODEL; }
		if (!show) { continue; }
		uint32_t clock = dormant ? 0 : (uint32_t)game->elapsedEventTime;
		if (actor->phase == NATIVE_HAZARD_BODY)
		{
			const struct NativeHazardZone *zone = &zones[actor->zone];
			const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,zone);
			int offset[3];
			NativeTrackHazards_Movement(behavior,zone,game->elapsedEventTime,offset);
			const struct InstDef *definition = &game->level1->ptrInstDefs[actor->instance];
			instance->matrix.t[0] = definition->pos.x+offset[0];
			instance->matrix.t[1] = definition->pos.y+offset[1];
			instance->matrix.t[2] = definition->pos.z+offset[2];
			if (behavior->kind == NATIVE_HAZARD_SLIME || behavior->kind == NATIVE_HAZARD_CRITTER)
			{
				clock += behavior->phaseMs;
			}
			else if (behavior->kind == NATIVE_HAZARD_CROSSING)
			{
				clock = NativeTrackHazards_Clock(behavior,zone,game->elapsedEventTime);
			}
			if (behavior->kind == NATIVE_HAZARD_ICE_WALL) { clock = burstAge; }
			if (behavior->kind == NATIVE_HAZARD_SPORES)
			{
				clock = clock < zone->delayMs ? 0 : clock-zone->delayMs;
			}
		}
		else if (actor->phase != NATIVE_HAZARD_IDLE)
		{
			const struct NativeHazardZone *zone = &zones[actor->zone];
			const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,zone);
			clock -= zone->delayMs;
			if (behavior && (behavior->kind == NATIVE_HAZARD_CRITTER || behavior->kind == NATIVE_HAZARD_GLASS))
			{
				clock = (uint32_t)(game->elapsedEventTime - zone->lastPulse);
				if (clock >= actor->periodMs) { clock = actor->periodMs - 1; }
			}
			else if (!behavior || behavior->kind != NATIVE_HAZARD_POISON_AURA)
			{
				clock %= zone->warningMs+zone->activeMs+zone->restMs;
				if (actor->phase == NATIVE_HAZARD_ERUPTION) { clock -= zone->warningMs; }
			}
		}
		clock %= actor->periodMs;
		if (actor->opacityFrames != 0)
		{
			const uint8_t *opacity = (const uint8_t *)header + actor->opacityOffset;
			instance->alphaScale = (s16)(4096 - opacity[clock*actor->opacityFrames/actor->periodMs]*4096/255);
		}
		int frames = INSTANCE_GetNumAnimFrames(instance, 0);
		if (frames > 0)
		{
			instance->animIndex = 0;
			instance->animFrame = (s16)(clock * frames / actor->periodMs);
		}
	}
	if ((game->gameMode1 & (START_OF_RACE | END_OF_RACE)) != 0 || game->trafficLightsTimer > 0) { return; }
	for (uint32_t i = 0; i < header->zoneCount; i++)
	{
		struct NativeHazardZone *zone = &zones[i];
		if (phases[i] != NATIVE_HAZARD_ERUPTION) { continue; }
		struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,zone);
		const bool critter = behavior && behavior->kind == NATIVE_HAZARD_CRITTER;
		const bool ice = behavior && behavior->kind == NATIVE_HAZARD_ICE_WALL;
		const bool glass = behavior && behavior->kind == NATIVE_HAZARD_GLASS;
		if (behavior && !glass && !critter && !ice && behavior->kind != NATIVE_HAZARD_ORBIT && behavior->kind != NATIVE_HAZARD_SLIME && behavior->kind != NATIVE_HAZARD_SPORE_BURST && behavior->kind != NATIVE_HAZARD_CROSSING) { continue; }
		for (int racer = 0; racer < RACE_FIELD_CONFIG_MAX_RACERS; racer++)
		{
			struct Driver *driver = game->drivers[racer];
			uint32_t bit = UINT32_C(1) << racer;
			if (driver == NULL || ((!behavior || behavior->kind == NATIVE_HAZARD_SPORE_BURST) && (zone->hitMask & bit) != 0) || driver->kartState == KS_MASK_GRABBED ||
			    (driver->actionsFlagSet & ACTION_RACE_FINISHED) != 0) { continue; }
			if (behavior && behavior->nextHitMs[racer] > (uint32_t)game->elapsedEventTime) { continue; }
			const int start[3] = {driver->posPrev.x/256,driver->posPrev.y/256,driver->posPrev.z/256};
			const int end[3] = {driver->posCurr.x/256,driver->posCurr.y/256,driver->posCurr.z/256};
			const bool touching = (behavior || (zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE)) ? NativeTrackHazards_Intersects(header,zone,start,end,game->elapsedEventTime) :
			    NativeTrackHazards_Contains(zone,end[0],end[1],end[2]);
			if (touching && ice)
			{
				// Consume this half even for a shielded racer. The native blast
				// routine handles protection and the normal crash recovery.
				zone->hitMask = bit;
				behavior->nextHitMs[0] = (uint32_t)game->elapsedEventTime;
				TrackHazards_Impact(game,zone,TRACK_IMPACT_ICE_WALL);
				RB_Hazard_HurtDriver(driver, VEH_PICK_DAMAGE_BLAST, NULL, 0);
				break;
			}
			if (touching && (critter || glass))
			{
				zone->hitMask = bit;
				zone->lastPulse = game->elapsedEventTime;
				if (glass)
				{
					// Same positional shatter sound as a beaker. No damage or grip penalty.
					enum { GLASS_SHATTER_SFX = 0x3f };
					if (driver->instSelf) { PlaySound3D(GLASS_SHATTER_SFX, driver->instSelf); }
					break;
				}
				if (!TrackHazards_CritterProtected(driver))
				{
					behavior->nextHitMs[racer] = (uint32_t)game->elapsedEventTime + behavior->cooldownMs;
				}
				break;
			}
			if (touching &&
			    RB_Hazard_HurtDriver(driver, VEH_PICK_DAMAGE_SPIN, NULL, 0))
			{
				zone->hitMask |= bit;
				if (behavior) { behavior->nextHitMs[racer] = (uint32_t)game->elapsedEventTime+behavior->cooldownMs; }
			}
		}
	}
}
