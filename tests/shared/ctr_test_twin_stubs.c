#include <common.h>
#include <game/twin-turbo/TwinTurbo.h>

// Gameplay suites do not link the passenger camera, feedback or sound bank.
int Twin_Views(const struct GameTracker *game)
{
    return g_twin.split ? 2 : game->numPlyrCurrGame;
}

void Twin_Impact(struct Driver *victim, const struct Driver *attacker, bool gun, bool blocked)
{
    (void)victim;
    (void)attacker;
    (void)gun;
    (void)blocked;
}
