// Synchronized route stations in the shipped editor packages, inclusive.
// Fields are first separated station, last separated station, alternate, preferred, optional second alternate.
static const VehAILaneFork s_hallsBanks[] = {{264,330,1,0}, {340,411,1,0}, {549,617,2,0}, {652,710,2,0}};
static const VehAILaneFork s_cullingBanks[] = {{1142,1179,1,0}};
static const VehAILaneFork s_frozenBanks[] = {{972,1096,1,1}, {2068,2127,1,1}, {2194,2233,1,1}};
static const VehAILaneFork s_stratholmeBanks[] = {{637,741,1,0}};
static const VehAILaneFork s_nexusBanks[] = {{914,989,1,0}};
static const VehAILaneFork s_springfieldBanks[] = {{22,173,1,1}, {158,345,2,2}, {354,573,1,0,2}, {773,906,1,1}, {915,1099,1,0}, {1120,1233,1,0}, {1567,1673,1,0}, {2091,2253,1,0}, {2321,2457,1,1,2}};
static const VehAILaneCourse s_laneCourses[] = {
    {"local:springfield", 3489, s_springfieldBanks, len(s_springfieldBanks)},
    {"local:naxxramas-plague-circuit", 1987, NULL, 0, {-60,-60,20,0}},
    {"local:hundred-acre-wood-paths", 1325, NULL, 0, {0,20,60,0}},
    {"local:forge-of-souls", 895, NULL, 0, {-15,20,20,20}, true},
    {"local:stratholme", 960, s_stratholmeBanks, len(s_stratholmeBanks), {0,0,-60,20}},
    {"local:the-nexus", 1634, s_nexusBanks, len(s_nexusBanks)},
    {"local:halls-of-lightning", 1216, s_hallsBanks, len(s_hallsBanks)},
    {"local:culling-of-stratholme", 1404, s_cullingBanks, len(s_cullingBanks)},
    {"local:frozen-halls", 2885, s_frozenBanks, len(s_frozenBanks), {-15,20,-60,0}, true}
};
