#include <shared/ctr_test.h>
#include <common.h>
struct sData sdata_static;
static int returnedInstances;
void LIST_AddFront(struct LinkedList *list, struct Item *item) { (void)list; (void)item; returnedInstances++; }
void PROC_CheckAllForDead(void) {}
#include "game/LevInstDef.c"

int main(void)
{
	CTR_TEST_SECTION("shared visibility lists survive load, repack and reload");
	struct GameTracker tracker = {0};
	struct Level level = {0};
	struct InstDef definitions[2] = {0};
	struct Instance firstInstance = {0}, secondInstance = {0};
	struct Instance *instances[] = {&firstInstance, &secondInstance};
	void *shared[] = {&definitions[0], &definitions[1], NULL};
	struct InstDef *all[] = {&definitions[0], &definitions[1], NULL};
	struct PVS pvs = {0};
	struct QuadBlock quads[2] = {0};
	struct mesh_info mesh = {0};
	sdata->gGT = &tracker; tracker.level1 = &level;
	level.numInstances = 2; level.ptrInstDefs = definitions; level.ptrInstDefPtrArray = all;
	pvs.visInstSrc = (struct Instance **)shared;
	for (int i = 0; i < 2; i++)
	{
		definitions[i].ptrInstance = instances[i]; instances[i]->instDef = &definitions[i]; quads[i].pvs = &pvs;
	}
	mesh.ptrQuadBlockArray = quads; mesh.numQuadBlock = 2;
	for (int cycle = 0; cycle < 3; cycle++)
	{
		LevInstDef_UnPack(&mesh);
		CTR_TEST_CHECK(shared[0] == instances[0] && shared[1] == instances[1], "an even number of references converts once");
		CTR_TEST_CHECK((void *)all[0] == instances[0], "the level-wide list also resolves instances");
		LevInstDef_RePack(&mesh, false);
		CTR_TEST_CHECK(shared[0] == &definitions[0] && shared[1] == &definitions[1], "repack restores definitions once");
		CTR_TEST_CHECK(all[0] == &definitions[0], "the level-wide list is restored");
	}
	CTR_TEST_SECTION("an aliased level-wide list retains adventure cleanup");
	level.ptrInstDefPtrArray = (struct InstDef **)shared;
	LevInstDef_UnPack(&mesh);
	LevInstDef_RePack(&mesh, true);
	CTR_TEST_CHECK_EQ(returnedInstances, 2, "each instance returns to the pool once");
	CTR_TEST_CHECK(shared[0] == &definitions[0] && shared[1] == &definitions[1], "aliased list remains packed");
	return CtrTest_Summary();
}
