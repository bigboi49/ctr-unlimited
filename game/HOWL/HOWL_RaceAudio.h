#ifndef HOWL_RACE_AUDIO_H
#define HOWL_RACE_AUDIO_H

#include <spectator_race.h>

enum { HOWL_XA_VICTORY = 4, HOWL_XA_DEFEAT = 5 };

// The physics AI uses DYNAMIC_PLAYER too. Slot ownership also excludes
// replay ghosts, which can share a driver's numeric ID.
static inline bool HowlRace_LocalKart(const struct GameTracker *game, const struct Driver *driver)
{
	return game && driver && driver->driverID < game->numPlyrCurrGame && game->drivers[driver->driverID] == driver;
}

// Announce the final lap for the leading player. Wait to prepare the
// finish cue until the last local kart approaches so voices stay active.
// Spectator events follow the field and have their own completion rule.
static inline struct Driver *HowlRace_RankedKart(const struct GameTracker *game, bool last, int *rank)
{
	const bool spectator = SpectatorRace_Active(game);
	const int count = (int)len(game->driversInRaceOrder);
	for (int i = 0; i < count; i++)
	{
		const int index = last ? count - 1 - i : i;
		struct Driver *driver = game->driversInRaceOrder[index];
		if (driver && (spectator || HowlRace_LocalKart(game, driver)))
		{
			if (rank)
			{
				*rank = index;
			}
			return driver;
		}
	}
	return NULL;
}

// A finished kart can keep boosting on autopilot while a second player
// is still racing. Keep its place for the results and drop its input cues.
static inline bool HowlRace_LocalFeedback(const struct GameTracker *game, const struct Driver *driver)
{
	return HowlRace_LocalKart(game, driver) && !(driver->actionsFlagSet & ACTION_RACE_FINISHED);
}

static inline bool HowlRace_HasRoulette(const struct GameTracker *game)
{
	if (game->gameMode1 & END_OF_RACE)
	{
		return false;
	}
	for (int i = 0; i < game->numPlyrCurrGame; i++)
	{
		const struct Driver *driver = game->drivers[i];
		if (HowlRace_LocalFeedback(game, driver) && driver->heldItemID == HELD_ITEM_ROULETTE && driver->itemRollTimer > 0)
		{
			return true;
		}
	}
	return false;
}

// A packed grid can exhaust the native voice pool. For driver cues we
// can give up a quiet one-shot, but never a sustained effect, music,
// frozen audio or somebody else's boost.
static inline bool HowlRace_IsCue(u16 id)
{
	return id == HOWL_SFX_TURBO_BURST || id == HOWL_SFX_ITEM_ROULETTE;
}

static inline struct ChannelStats *HowlRace_QuietEffect(struct ChannelStats *first)
{
	struct ChannelStats *quiet = NULL;
	for (struct ChannelStats *fx = first; fx; fx = fx->link.links.next)
	{
		if (fx->type != HOWL_CHANNEL_TYPE_OTHER_FX || (fx->flags & HOWL_CHANNEL_SUSTAINED) ||
		    HowlRace_IsCue((u16)fx->soundID) || Chaos_ShouldFreezeAudioChannel(fx))
		{
			continue;
		}
		if (!quiet || HowlChannel_EffectiveVolume(fx) < HowlChannel_EffectiveVolume(quiet) ||
		    (HowlChannel_EffectiveVolume(fx) == HowlChannel_EffectiveVolume(quiet) && fx->timeLeft < quiet->timeLeft))
		{
			quiet = fx;
		}
	}
	return quiet;
}

#endif
