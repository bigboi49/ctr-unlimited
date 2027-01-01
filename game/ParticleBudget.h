#ifndef CTR_PARTICLE_BUDGET_H
#define CTR_PARTICLE_BUDGET_H

enum ParticlePriority
{
	PARTICLE_PRIORITY_NORMAL = 0,
	PARTICLE_PRIORITY_HAZARD = 1,
};

// The level budget and actual emitters share these durations in simulation ticks.
enum ParticleBudget
{
	PARTICLE_RACE_CAPACITY = 128,
	PARTICLE_FLAME_LIFE = 7,
	PARTICLE_HEAT_LIFE = 6,
	PARTICLE_FIREBALL_LIFE = 4,
};

#endif
