#include <shared/ctr_test.h>
#include <platform/custom-tracks/native_track_hazards.c>

int main(void)
{
	struct { struct NativeTrackHazards header; struct NativeHazardZone zones[4]; struct NativeHazardActor actor; } fixture = {0};
	memcpy(fixture.header.magic, "CTRHZ002", 8);
	fixture.header.bytes = sizeof(fixture);
	fixture.header.zoneCount = 4;
	fixture.header.actorCount = 1;
	fixture.header.instanceCount = 10;
	fixture.actor = (struct NativeHazardActor){9, NATIVE_HAZARD_ERUPTION, 0, 600};
	for (int i = 0; i < 4; i++)
	{
		fixture.zones[i] = (struct NativeHazardZone){.pointCount=4, .sectorIndex=i, .sectorCount=4,
		    .delayMs=8000, .warningMs=1200, .activeMs=1400, .restMs=800, .minY=-40, .maxY=160,
		    .lastPulse=-1, .points={{-100,-100},{100,-100},{100,100},{-100,100}}};
	}
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&fixture,sizeof(fixture),10), "valid encounter");
	struct NativeHazardActor sentinel = {1, NATIVE_HAZARD_IDLE, NATIVE_HAZARD_HOLD_BEFORE_LAP | 3u, 6100};
	CTR_TEST_CHECK(NativeTrackHazards_Dormant(&sentinel,1) && NativeTrackHazards_Dormant(&sentinel,2)
	               && !NativeTrackHazards_Dormant(&sentinel,3), "a dormant sentinel wakes with the race leader");
	CTR_TEST_CHECK(!NativeTrackHazards_OnStage(&sentinel, 2) && NativeTrackHazards_OnStage(&sentinel, 3), "hold flag does not set a last lap");
	struct NativeHazardActor sequence[3] = {0};
	for (unsigned i = 0; i < 3; ++i)
	{
		unsigned stage = i + 1;
		sequence[i].zone = stage | (stage << NATIVE_HAZARD_LAST_LAP_SHIFT);
	}
	for (unsigned lap = 1; lap <= 3; ++lap)
	{
		int visible = 0;
		for (unsigned i = 0; i < 3; ++i)
		{
			visible += NativeTrackHazards_OnStage(&sequence[i], lap);
		}
		CTR_TEST_CHECK(visible == 1 && NativeTrackHazards_OnStage(&sequence[lap-1], lap), "one visible actor per stage");
	}
	struct NativeHazardActor decoration = {0};
	CTR_TEST_CHECK(NativeTrackHazards_OnStage(&decoration, 1) && NativeTrackHazards_OnStage(&decoration, 3), "unbounded stage range");
	sentinel.zone = 3;
	CTR_TEST_CHECK(!NativeTrackHazards_Dormant(&sentinel,1), "existing lap decorations still hide until their lap");
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&fixture,sizeof(fixture)-1,10), "truncated actor rejected");
	fixture.actor.instance=10;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&fixture,sizeof(fixture),10), "invalid instance rejected");
	fixture.actor.instance=9;
	fixture.actor.opacityFrames=1;
	fixture.actor.opacityOffset=sizeof(fixture);
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&fixture,sizeof(fixture),10), "truncated opacity curve rejected");
	fixture.actor.opacityFrames=0;
	fixture.zones[0].sectorCount=0;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&fixture,sizeof(fixture),10), "zero cycle rejected");
	fixture.zones[0].sectorCount=4;
	fixture.zones[0].points[2][0]=INT32_MAX;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&fixture,sizeof(fixture),10), "oversized polygon coordinates rejected before geometry arithmetic");
	fixture.zones[0].points[2][0]=100;
	for (int tick=0; tick<40000; tick+=32)
	{
		int active=0, warning=0;
		for (int i=0; i<4; i++)
		{
			int pulse;
			int phase=NativeTrackHazards_Phase(&fixture.zones[i],tick,&pulse);
			active += phase == NATIVE_HAZARD_ERUPTION;
			warning += phase == NATIVE_HAZARD_WARNING;
		}
		CTR_TEST_CHECK(active <= 1 && warning <= 1 && active+warning <= 1, "only one sector threatens at a time");
	}
	for (int i=0; i<4; i++)
	{
		int pulse;
		CTR_TEST_CHECK(NativeTrackHazards_Phase(&fixture.zones[i],8000+i*3400,&pulse)==NATIVE_HAZARD_WARNING, "sector begins with warning");
		CTR_TEST_CHECK(NativeTrackHazards_Phase(&fixture.zones[i],9200+i*3400,&pulse)==NATIVE_HAZARD_ERUPTION, "warning precedes eruption in 1-2-3-4 order");
		CTR_TEST_CHECK(NativeTrackHazards_Phase(&fixture.zones[i],10600+i*3400,&pulse)==NATIVE_HAZARD_IDLE, "rest follows eruption");
	}
	CTR_TEST_CHECK(NativeTrackHazards_Contains(&fixture.zones[0],0,8,0), "grounded kart is inside");
	CTR_TEST_CHECK(!NativeTrackHazards_Contains(&fixture.zones[0],0,170,0), "kart above eruption is safe");
	CTR_TEST_CHECK(!NativeTrackHazards_Contains(&fixture.zones[0],101,8,0), "kart outside footprint is safe");
	CTR_TEST_CHECK(!NativeTrackHazards_Contains(&fixture.zones[0],INT32_MIN,8,INT32_MAX), "extreme query coordinates remain outside");
	struct { struct NativeTrackHazards header; struct NativeHazardZone zone; struct NativeHazardActor actor; struct NativeHazardBehavior behavior; } moving = {0};
	memcpy(moving.header.magic,"CTRHZ003",8);
	moving.header.bytes=sizeof(moving);moving.header.zoneCount=1;moving.header.actorCount=1;moving.header.instanceCount=1;
	moving.zone=fixture.zones[0];moving.zone.sectorCount=1;moving.zone.delayMs=0;
	moving.zone.behaviorOffset=sizeof(moving.header)+sizeof(moving.zone)+sizeof(moving.actor);
	moving.actor=(struct NativeHazardActor){0,NATIVE_HAZARD_BODY,0,1000};
	moving.behavior=(struct NativeHazardBehavior){.kind=NATIVE_HAZARD_SLIME,.travelMs=10000,.speedPercent=55,.cooldownMs=2500,.movement={1000,0,0}};
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"moving obstacle with owned cooldown state is valid");
	int offset[3];
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,0,offset);
	CTR_TEST_CHECK(offset[0]==0,"patrol begins at authored origin");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,5000,offset);
	CTR_TEST_CHECK(offset[0]==1000,"patrol reaches its second endpoint halfway through the round trip");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,10000,offset);
	CTR_TEST_CHECK(offset[0]==0,"patrol loops without cumulative position drift");
	const int left[3]={700,8,0},right[3]={1300,8,0},above[3]={1000,170,0},old[3]={0,8,0};
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(&moving.header,&moving.zone,left,right,5000),"a fast kart crossing the moving slime cannot tunnel through");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,5000),"collision leaves the original location with the slime");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,above,above,5000),"jumping above a slime avoids its hitbox");
	int pulse;
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,7000,&pulse)==NATIVE_HAZARD_ERUPTION,"slimes remain collidable throughout their patrol");
	struct NativeHazardZone savedZone=moving.zone;
	struct NativeHazardBehavior savedBehavior=moving.behavior;
	moving.behavior.kind = NATIVE_HAZARD_ICE_WALL;
	memset(moving.behavior.movement,0,sizeof(moving.behavior.movement));
	moving.zone.delayMs = 0;
	moving.zone.sectorIndex = 1;
	moving.zone.sectorCount = 3;
	moving.zone.warningMs = 1500;
	moving.zone.activeMs = 3500;
	moving.zone.restMs = 1000;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"valid breakable gate");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,7400) &&
	               NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,7600),"warning is harmless until ice rises");
	moving.zone.lastPulse = 1;
	moving.zone.hitMask = 1;
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,7700) &&
	               !NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,13700) &&
	               NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,25700),"broken half stays open until its next pattern");
	moving.zone=savedZone;
	moving.behavior=savedBehavior;
	moving.behavior.kind = NATIVE_HAZARD_ORBIT;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"orbital patrol uses the same zone layout");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,2500,offset);
	CTR_TEST_CHECK(offset[0]==-1000 && offset[2]==1000,"quarter revolution holds the authored radius");
	const int orbitStart[3]={-1200,8,1000}, orbitEnd[3]={-800,8,1000};
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(&moving.header,&moving.zone,orbitStart,orbitEnd,2500),"moving soul collides at the displayed location");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,orbitStart,orbitEnd,7500),"opposite side of orbit is clear");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,10000,offset);
	CTR_TEST_CHECK(!offset[0] && !offset[2],"full revolution closes");
	moving.behavior.kind=NATIVE_HAZARD_CROSSING;
	moving.zone.activeMs=8000; moving.zone.restMs=2000;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"one-way crossing with reset is valid");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,4000,offset);
	CTR_TEST_CHECK(offset[0]==500,"crossing has constant forward speed");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,8500,&pulse)==NATIVE_HAZARD_IDLE,"crossing disappears during reset");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,left,right,8500),"hidden crossing cannot cause a spinout");
	NativeTrackHazards_Movement(&moving.behavior,&moving.zone,10000,offset);
	CTR_TEST_CHECK(offset[0]==0 && NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,10000,&pulse)==NATIVE_HAZARD_ERUPTION,"next obstacle respawns at its origin");
	moving.zone.restMs=3000;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&moving,sizeof(moving),1),"inconsistent reset timing rejected");
	moving.zone=savedZone;
	moving.behavior.kind=NATIVE_HAZARD_GLASS;
	moving.behavior.movement[0]=0;
	moving.zone.delayMs=0;
	moving.zone.warningMs=700;
	moving.zone.hitMask=0;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"breakable pane loads");
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,5000),"pane starts intact");
	moving.zone.lastPulse=5000;
	moving.zone.hitMask=1;
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,5300,&pulse)==NATIVE_HAZARD_WARNING && pulse==5000,"glass shards on impact");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,5300),"following racer passes through shards");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,90000,&pulse)==NATIVE_HAZARD_IDLE && pulse==5000,"no pane respawn");
	moving.zone=savedZone;
	moving.behavior.kind=NATIVE_HAZARD_CRITTER;
	moving.behavior.movement[0]=0;
	moving.zone.delayMs=0;
	moving.zone.warningMs=1000;
	moving.zone.hitMask=0;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"stationary run-over hazard is valid");
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,5000),"live snake has contact");
	moving.zone.lastPulse=5000;
	moving.zone.hitMask=1;
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,5500,&pulse)==NATIVE_HAZARD_WARNING && pulse==5000,"death animation begins at the hit");
	CTR_TEST_CHECK(!NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,5500),"second kart passes over the dying snake");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,6000,&pulse)==NATIVE_HAZARD_IDLE,"snake stays hidden");
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(&moving.header,&moving.zone,old,old,15000),"contact returns after respawn");
	moving.zone=savedZone;
	moving.behavior.kind=NATIVE_HAZARD_SPORES;
	moving.behavior.movement[0]=1000;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&moving,sizeof(moving),1),"stationary clouds reject patrol offsets");
	moving.behavior.movement[0]=0;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"stationary mushroom is valid");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,0,&pulse)==NATIVE_HAZARD_WARNING,"spores warn before becoming active");
	moving.behavior.kind=NATIVE_HAZARD_POISON_AURA;moving.zone.delayMs=3000;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"persistent poison uses the validated obstacle record");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,2999,&pulse)==NATIVE_HAZARD_IDLE,"persistent poison respects its start delay");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,3000,&pulse)==NATIVE_HAZARD_ERUPTION,"poison starts at its authored delay");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,600000,&pulse)==NATIVE_HAZARD_ERUPTION,"persistent poison stays active through repeated laps");
	moving.behavior.movement[0]=1;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&moving,sizeof(moving),1),"poison auras cannot drift away from their room mushrooms");
	moving.behavior.movement[0]=0;
	moving.behavior.kind=NATIVE_HAZARD_SPORE_BURST;
	CTR_TEST_CHECK(NativeTrackHazards_Validate(&moving,sizeof(moving),1),"spin bursts preserve the v3 extension layout");
	int activeAt=moving.zone.delayMs+moving.zone.warningMs;
	int cycle=moving.zone.warningMs+moving.zone.activeMs+moving.zone.restMs;
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,activeAt-1,&pulse)==NATIVE_HAZARD_WARNING,"burst warning remains harmless until activation");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,activeAt,&pulse)==NATIVE_HAZARD_ERUPTION && pulse==0,"burst activates after warning");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,activeAt+moving.zone.activeMs,&pulse)==NATIVE_HAZARD_IDLE,"burst leaves a safe rest window");
	CTR_TEST_CHECK(NativeTrackHazards_ZonePhase(&moving.header,&moving.zone,activeAt+cycle,&pulse)==NATIVE_HAZARD_ERUPTION && pulse==1,"next burst has a new per-racer hit mask");
	moving.behavior.kind=NATIVE_HAZARD_SPORE_BURST+1;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&moving,sizeof(moving),1),"unknown obstacle behavior is rejected");
	moving.behavior.kind=NATIVE_HAZARD_SPORE_BURST;
	moving.zone.behaviorOffset=sizeof(moving)-4;
	CTR_TEST_CHECK(!NativeTrackHazards_Validate(&moving,sizeof(moving),1),"truncated behavior is rejected before dereference");
	CTR_TEST_SECTION("Shuffled circular floor sectors");
	struct NativeHazardZone disk = {
	    .pointCount=8, .sectorCount=NATIVE_HAZARD_RANDOM_CIRCLE|16,
	    .warningMs=2000, .activeMs=1000, .restMs=1000, .minY=-12, .maxY=100,
	    .points={{100,0},{71,71},{0,100},{-71,71},{-100,0},{-71,-71},{0,-100},{71,-71}}};
	CTR_TEST_CHECK(NativeTrackHazards_Contains(&disk,91,20,40) && !NativeTrackHazards_Contains(&disk,92,20,40),
	               "the rounded edge matches the visible radius");
	const int inAir[3]={0,140,0}, outsideWest[3]={-155,0,0}, outsideEast[3]={155,0,0};
	CTR_TEST_CHECK(NativeTrackHazards_Intersects(NULL,&disk,outsideWest,outsideEast,0) &&
	               !NativeTrackHazards_Intersects(NULL,&disk,inAir,inAir,0), "fast sweeps intersect but high jumps clear the disk");
	for (int block=0; block<12; ++block)
	{
		unsigned seen=0;
		for (int beat=0; beat<4; ++beat)
		{
			unsigned active=0;
			for (unsigned slot=0; slot<16; ++slot)
			{
				int p;
				disk.sectorIndex=slot;
				int startTime=(block*4+beat)*4000;
				if (NativeTrackHazards_Phase(&disk,startTime,&p)==NATIVE_HAZARD_WARNING)
				{
					active++;
					seen|=1u<<slot;
					CTR_TEST_CHECK(NativeTrackHazards_Phase(&disk,startTime+2032,&p)==NATIVE_HAZARD_ERUPTION &&
					               NativeTrackHazards_Phase(&disk,startTime+3000,&p)==NATIVE_HAZARD_IDLE,
					               "the same four circles progress from warning through contact and rest");
				}
			}
			CTR_TEST_CHECK(active==4,"one circle per room region");
		}
		CTR_TEST_CHECK(seen==65535u,"every site selected once per shuffle");
	}
	struct NativeHazardZone gate = {.sectorCount=NATIVE_HAZARD_ICE_SHUFFLE | 3u,
	    .delayMs=1270,.warningMs=1550,.activeMs=3100,.restMs=500};
	unsigned previous = 4, mask = 0;
	for (unsigned cast=0; cast<180; ++cast)
	{
		unsigned active = 0;
		for (unsigned slot=0; slot<3; ++slot)
		{
			gate.sectorIndex = slot;
			const int time = 1270 + 5150 * cast;
			if (NativeTrackHazards_Phase(&gate,time,&pulse) == NATIVE_HAZARD_WARNING)
			{
				CTR_TEST_CHECK(NativeTrackHazards_Phase(&gate,time+1550,&pulse)==NATIVE_HAZARD_ERUPTION,
				               "ice warning matches the active gap");
				CTR_TEST_CHECK(slot != previous,"no consecutive repeat at a bag boundary");
				previous = slot;
				mask |= 1u << slot;
				active++;
			}
		}
		CTR_TEST_CHECK(active == 1,"one pair of ice halves per cast");
		if (cast % 3 == 2)
		{
			CTR_TEST_CHECK(mask == 7,"all gap positions used");
			mask=0;
		}
	}
	return CtrTest_Summary();
}
