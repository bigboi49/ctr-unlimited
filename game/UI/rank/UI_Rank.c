#include "../../RenderBucket/ScreenElements.h"
#include <common.h>
#include <game/SplitScreen.h>
#include <character_icon.h>

enum UIRankConstants
{
	UI_RANK_DRIVER_COUNT = 8,
	UI_RANK_VISIBLE_ARCADE_COUNT = 4,
	UI_RANK_VISIBLE_BOSS_COUNT = 2,
	UI_RANK_DRIVER_COUNT_PLUS_ONE = 9,
	UI_RANK_TEXT_X = 0x34,
	UI_RANK_TEXT_START_Y = 0x38,
	UI_RANK_TEXT_SLOT_HEIGHT = 0x1b,
	UI_RANK_ICON_X = 0x14,
	UI_RANK_ICON_BASE_Y = 0x39,
	UI_RANK_ICON_OFFSCREEN_X = -100,
	UI_RANK_ICON_SCALE = FP(1),
	UI_RANK_TRANSITION_FRAMES = 5,
	UI_RANK_DAMAGE_TIMER_FRAMES = 30,
	UI_RANK_DAMAGE_COLOR_STEP = 4,
	UI_RANK_DAMAGE_COLOR_NEUTRAL = 0x808080,
	UI_RANK_DAMAGE_COLOR_MAX_CHANNEL = 0xff,
	UI_RANK_TRACK_DISTANCE_SCALE = 8,
	UI_RANK_TRACK_SCREEN_DIVISOR = 0x1d1,
	UI_RANK_TRACK_SMOOTH_DIVISOR = 0xe,
	UI_RANK_TRACK_SNAP_THRESHOLD = 400,
	UI_RANK_TRACK_ICON_POS_X_OFFSET = 5,
	UI_RANK_TRACK_ICON_POS_Y = 0x66,
	UI_RANK_TRACK_ICON_SCALE = 0x9d8,
	UI_RANK_TRACK_WARPBALL_ICON = 0xe,
	UI_RANK_TRACK_WARPBALL_SCALE = 0x8aa,
	UI_RANK_TRACK_WARPBALL_PROGRESS_SHIFT = 0xc,
	UI_RANK_TRACK_CHECKPOINT_COUNT_LIMIT = 0xff,
};


// UI_Rank_GetDamageColor factors the duplicated inline color-timer logic.

// Draw player icons on left side of screen
// in Arcade mode and Boss mode, and draws
// multiplayer portraits and the Warp Orb along the divider.

internal int UI_Rank_GetDamageColor(int driverIndex)
{
	struct GameTracker *gGT = sdata->gGT;
	struct Driver *d = gGT->drivers[driverIndex];

	int damageTimer = d->damageColorTimer;

	// make icon white
	Color color;
	ColorCode_SetPacked(&color, UI_RANK_DAMAGE_COLOR_NEUTRAL);

	// -30 to -1
	if (damageTimer < 0)
	{
		int strength = (damageTimer + UI_RANK_DAMAGE_TIMER_FRAMES) * UI_RANK_DAMAGE_COLOR_STEP;
		color.r = strength;
		color.g = UI_RANK_DAMAGE_COLOR_MAX_CHANNEL - strength;
		color.b = strength;

		// one frame closer to zero
		d->damageColorTimer += 1;
	}

	// 30 to 1
	if (damageTimer > 0)
	{
		int strength = (UI_RANK_DAMAGE_TIMER_FRAMES - damageTimer) * UI_RANK_DAMAGE_COLOR_STEP;
		color.r = UI_RANK_DAMAGE_COLOR_MAX_CHANNEL - strength;
		color.g = strength;
		color.b = strength;

		// one frame closer to zero
		d->damageColorTimer -= 1;
	}

	return color.r | ((u32)color.g << 8) | ((u32)color.b << 16);
}

#include "UI_RankList.c"

static int previousRankStyle;

void UI_ResetRankMotion(void)
{
	// Retail transitions belong to the checkpoint. Custom positions are transient.
	previousRankStyle = RANK_LIST_VANILLA;
}

static int UI_RankTrackProgress(int remaining, int length, bool vertical)
{
	if (!vertical)
	{
		// Preserve retail horizontal spacing, including its rounding.
		const int unit = length / UI_RANK_TRACK_SCREEN_DIVISOR;
		return remaining < length && unit ? (length - remaining) / unit : 0;
	}

	// VehLap can report a signed remainder on either side of the line.
	remaining %= length;
	const int distance = remaining > 0 ? length - remaining : -remaining;
	return distance * UI_RANK_TRACK_SCREEN_DIVISOR / length;
}

static int UI_RankTrackStep(int current, int target, bool vertical)
{
	const int period = UI_RANK_TRACK_SCREEN_DIVISOR;
	int delta = target - current;
	if (vertical)
	{
		// Cross the seam in either direction instead of travelling back down the strip.
		if (delta > period / 2)
		{
			delta -= period;
		}
		else if (delta < -period / 2)
		{
			delta += period;
		}
	}
	int step = delta / UI_RANK_TRACK_SMOOTH_DIVISOR;
	if (step == 0 && delta != 0)
	{
		step = delta > 0 ? 1 : -1;
	}
	if (vertical)
	{
		return (current + step + period) % period;
	}
	return abs(delta - step) > UI_RANK_TRACK_SNAP_THRESHOLD ? target : current + step;
}

static void UI_RankDrawTrackIcon(struct GameTracker *game, struct Icon *icon, int progress, const Color *color)
{
	if (!icon)
	{
		return;
	}

	const bool vertical = SplitScreen_IsVertical2P(game);
	int x = progress + UI_RANK_TRACK_ICON_POS_X_OFFSET;
	int y = UI_RANK_TRACK_ICON_POS_Y;
	if (vertical)
	{
		// The Warp Orb is drawn rotated, so its texture width becomes its height.
		const int height = color ? FP_Mult(icon->texLayout.v2 - icon->texLayout.v0, UI_RANK_TRACK_ICON_SCALE)
		                         : FP_Mult(icon->texLayout.u1 - icon->texLayout.u0, UI_RANK_TRACK_WARPBALL_SCALE);
		enum { ICON_HALF_WIDTH = 12 };
		x = SPLIT_WIDTH / 2 - ICON_HALF_WIDTH;
		y = SPLIT_HEIGHT - height - progress * SPLIT_HEIGHT / UI_RANK_TRACK_SCREEN_DIVISOR;
	}

	const uint64_t parent = screenElements.scope;
	struct PrimMem *memory = &game->backBuffer->primMem;
	// When an icon straddles the seam, clipping shows the remainder at the bottom.
	do
	{
		if (vertical)
		{
			// Never interpolate across the entire screen when wrapping.
			screenElements.scope = ScreenKey(parent, y < SPLIT_HEIGHT / 2);
		}
		if (color)
		{
			DecalHUD_DrawPolyGT4(icon, x, y, memory, game->pushBuffer_UI.ptrOT, *color, *color, *color, *color,
			                     TRANS_50_DECAL, UI_RANK_TRACK_ICON_SCALE);
		}
		else
		{
			DecalHUD_DrawWeapon(icon, x, y, memory, game->pushBuffer_UI.ptrOT, TRANS_50_DECAL, UI_RANK_TRACK_WARPBALL_SCALE, 1);
		}
		y += SPLIT_HEIGHT;
	} while (y < SPLIT_HEIGHT);
	screenElements.scope = parent;
}

void UI_DrawRankedDrivers(void)
{
	int driverIndex;
	u32 damageColor;

	struct GameTracker *gGT = sdata->gGT;
	int numPlyr = gGT->numPlyrCurrGame;

	if (numPlyr == 1)
	{
		// A layout selected during pause starts at the current standings.
		const int style = IS_BOSS_RACE(gGT->gameMode1) ? RANK_LIST_VANILLA : g_config.rankList;
		const bool changed = style != previousRankStyle;
		previousRankStyle = style;
		if (style != RANK_LIST_VANILLA)
		{
			UI_Rank_DrawList(gGT, style, changed || gGT->elapsedEventTime == 0);
			return;
		}
		if (numPlyr + gGT->numBotsNextGame > UI_RANK_DRIVER_COUNT)
		{
			// Read the live standings, not the eight-slot retail animation table.
			for (int rank = 0; rank < UI_RANK_VISIBLE_ARCADE_COUNT; rank++)
			{
				struct Driver *driver = gGT->driversInRaceOrder[rank];
				if (driver == NULL)
				{
					continue;
				}
				const int rowOffset = rank * UI_RANK_TEXT_SLOT_HEIGHT;
				char text[] = {(char)('1' + rank), '\0'};
				DecalFont_DrawLine(text, UI_RANK_TEXT_X, UI_RANK_TEXT_START_Y + rowOffset, FONT_SMALL,
				                   (driver->actionsFlagSet & ACTION_RACE_FINISHED) != 0 ? RED : WHITE);
				const int id = driver->driverID;
				uint64_t parent = screenElements.scope;
				screenElements.scope = ScreenKey(parent, id);
				UI_DrawDriverIcon(LOAD_GetCharacterIcon(Character_FromDriver(id)), UI_RANK_ICON_X,
				                  UI_RANK_ICON_BASE_Y + rowOffset, &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT, 1,
				                  UI_RANK_ICON_SCALE, UI_Rank_GetDamageColor(id));
				screenElements.scope = parent;
			}
			return;
		}
		int numRacers = 0;
		int numRacersFinished = 0;

		for (driverIndex = 0; driverIndex < UI_RANK_DRIVER_COUNT; driverIndex++)
		{
			struct Driver *driver = gGT->drivers[driverIndex];
			if (driver == NULL)
			{
				continue;
			}
			numRacers++;

			if (changed && gGT->elapsedEventTime != 0)
			{
				data.rankIconsTransitionTimer[driverIndex] = 0;
				data.rankIconsCurr[driverIndex] = driver->driverRank;
			}
			if (data.rankIconsTransitionTimer[driverIndex] == 0)
			{
				data.rankIconsDesired[driverIndex] = driver->driverRank;
			}

			if ((driver->actionsFlagSet & ACTION_RACE_FINISHED) != 0)
			{
				numRacersFinished++;
			}
		}

		// Default for Arcade: Show 4 racers
		int visibleRankCount = UI_RANK_VISIBLE_ARCADE_COUNT;

		if (IS_BOSS_RACE(gGT->gameMode1))
		{
			// Show 2 racers
			visibleRankCount = UI_RANK_VISIBLE_BOSS_COUNT;
		}
		if (numRacers < visibleRankCount)
		{
			visibleRankCount = numRacers;
		}

		// height to draw rank (this bitshifts later)
		int rankTextY = UI_RANK_TEXT_START_Y << 16;

		for (int rankLineIndex = 0; rankLineIndex < visibleRankCount; rankLineIndex++)
		{
			// make the text white by default
			s16 txtColor = WHITE;

			// if racer has finished the race
			if (rankLineIndex < numRacersFinished)
			{
				// make the text red
				txtColor = RED;
			}

			// draw rank number: '1', '2', '3', '4'
			sdata->s_spacebar[0] = (char)rankLineIndex + '1';
			DecalFont_DrawLine(&sdata->s_spacebar[0], UI_RANK_TEXT_X, rankTextY >> 0x10, FONT_SMALL, txtColor);

			// add to Y, which mekes it lower on screen
			rankTextY = rankTextY + (UI_RANK_TEXT_SLOT_HEIGHT << 16);
		}

		for (driverIndex = 0; driverIndex < UI_RANK_DRIVER_COUNT; driverIndex++)
		{
			s16 *curr = &data.rankIconsCurr[driverIndex];
			s16 *des = &data.rankIconsDesired[driverIndex];

			if (
			    // if player structure pointer is not nullptr
			    (gGT->drivers[driverIndex] != 0) &&

			    // if you haven't gotten to the last driver
			    ((*des + 1) < UI_RANK_DRIVER_COUNT_PLUS_ONE))
			{
				damageColor = UI_Rank_GetDamageColor(driverIndex);
				s16 *transitionTimer = &data.rankIconsTransitionTimer[driverIndex];

				// placeholder
				Point pos = {.x = UI_RANK_ICON_OFFSCREEN_X};

				// icon not transitioning
				if (*transitionTimer == 0)
				{
					// get absolute pos-rank of driver
					int desiredRank = *des;

					// if current == desired
					if (desiredRank == *curr)
					{
						// if top positions

						if (desiredRank < UI_RANK_VISIBLE_ARCADE_COUNT)
						{
							pos.x = UI_RANK_ICON_X;
							pos.y = desiredRank * UI_RANK_TEXT_SLOT_HEIGHT + UI_RANK_ICON_BASE_Y;
						}
						else
						{
							continue;
						}
					}
				}

				SVec2 iconPos = {.x = pos.x, .y = pos.y};
				s16 iconScale = UI_RANK_ICON_SCALE;

				int isTransitioning = (pos.x == UI_RANK_ICON_OFFSCREEN_X);

				// === Icon Transitioning ===
				if (isTransitioning)
				{
					UI_Lerp2D_Angular(&iconPos, *curr, *des, *transitionTimer);
					pos.x = iconPos.x;
					pos.y = iconPos.y;
				}

				uint64_t parent = screenElements.scope;
				screenElements.scope = ScreenKey(parent, driverIndex);
				UI_DrawDriverIcon(

				    LOAD_GetCharacterIcon(Character_FromDriver(driverIndex)),

				    pos.x, pos.y, &gGT->backBuffer->primMem,

				    gGT->pushBuffer_UI.ptrOT,

				    1, iconScale, damageColor);
				screenElements.scope = parent;

				if (isTransitioning)
				{
					transitionTimer[0]++;

					if (*transitionTimer >= UI_RANK_TRANSITION_FRAMES)
					{
						*transitionTimer = 0;
						*curr = *des;
					}
				}
			}
		}
	}

	// if this is multiplayer
	else
	{
		const int totalNumDrivers = numPlyr + gGT->numBotsNextGame;
		const int trackLength = gGT->level1->ptr_restart_points[0].distToFinish * UI_RANK_TRACK_DISTANCE_SCALE;
		if (trackLength <= 0)
		{
			return;
		}
		const bool vertical = SplitScreen_IsVertical2P(gGT);
		for (driverIndex = 0; driverIndex < totalNumDrivers; driverIndex++)
		{
			const struct Driver *driver = gGT->drivers[driverIndex];
			const bool onGrid = driver->lapIndex == 0 && (driver->actionsFlagSet & ACTION_BEHIND_START_LINE);
			int progress = onGrid ? 0 : UI_RankTrackProgress(driver->distanceToFinish_curr, trackLength, vertical);
			// The resident table is followed by the missile warning timers.
			if (driverIndex < UI_RANK_DRIVER_COUNT)
			{
				s16 *current = &data.rankIconsTransitionTimer[driverIndex];
				progress = UI_RankTrackStep(*current, progress, vertical);
				*current = progress;
			}

			Color color;
			ColorCode_SetPacked(&color, UI_Rank_GetDamageColor(driverIndex));
			const uint64_t parent = screenElements.scope;
			screenElements.scope = ScreenKey(parent, driverIndex);
			UI_RankDrawTrackIcon(gGT, LOAD_GetCharacterIcon(Character_FromDriver(driverIndex)), progress, &color);
			screenElements.scope = parent;
		}
		for (struct Thread *warpballThread = gGT->threadBuckets[TRACKING].thread; warpballThread != 0; warpballThread = warpballThread->siblingThread)
		{
			// Get Instance from Thread
			struct Instance *warpballInst = warpballThread->inst;

			// if not warpball, skip
			if (warpballInst->model->id != DYNAMIC_WARPBALL)
			{
				continue;
			}

			// pointer to path data
			struct CheckpointNode *cn = gGT->level1->ptr_restart_points;

			struct TrackerWeapon *tw = warpballInst->thread->object;

			int checkpointIndex = ((s32)tw->ptrNodeCurr - (s32)cn) / (s32)sizeof(struct CheckpointNode);

			if (((u32)(gGT->level1->cnt_restart_points - 1) >= UI_RANK_TRACK_CHECKPOINT_COUNT_LIMIT) || (checkpointIndex < 0))
			{
				continue;
			}

			const s32 *warpballPos = &warpballInst->matrix.t[0];

			struct CheckpointNode *cn0 = &cn[checkpointIndex];
			struct CheckpointNode *cn1 = &cn[cn0->nextIndex_forward];
			struct CheckpointNode *cn2 = &cn[cn1->nextIndex_forward];

			SVec3 trackDir = {
			    .x = cn1->pos.x - cn2->pos.x,
			    .y = cn1->pos.y - cn2->pos.y,
			    .z = cn1->pos.z - cn2->pos.z,
			};
			MATH_VectorNormalize(&trackDir);

			SVec3 warpDelta = {
			    .x = warpballPos[0] - cn1->pos.x,
			    .y = warpballPos[1] - cn1->pos.y,
			    .z = warpballPos[2] - cn1->pos.z,
			};

			CTR_GteLoadRotRow0SVec3(&trackDir);
			CTR_GteLoadSVec3V0(&warpDelta);
			gte_mvmva(0, 0, 0, 3, 0);
			int projectedDistance = CTR_GteReadMAC1();

			int trackProgress = cn1->distToFinish * UI_RANK_TRACK_DISTANCE_SCALE + (projectedDistance >> UI_RANK_TRACK_WARPBALL_PROGRESS_SHIFT);
			const int remaining = vertical ? trackProgress : trackProgress % trackLength;
			if (remaining != 0 || vertical)
			{
				const int progress = UI_RankTrackProgress(remaining, trackLength, vertical);
				UI_RankDrawTrackIcon(gGT, gGT->ptrIcons[UI_RANK_TRACK_WARPBALL_ICON], progress, NULL);
			}
		}
	}
}
