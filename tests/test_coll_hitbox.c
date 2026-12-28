#include <shared/ctr_test.h>
#include "../game/CollHitbox.h"

int main(void)
{
	CTR_TEST_SECTION("Collision distance");
	CTR_TEST_CHECK_EQ(Coll_DistanceSquared(16354, -122, 54010), INT32_MAX, "distant Cortex Vortex restart points stay out of range");
	CTR_TEST_CHECK_EQ(Coll_DistanceSquared(-46341, 0, 0), INT32_MAX, "the first overflowing square cannot become a nearby hit");
	CTR_TEST_CHECK_EQ(Coll_DistanceSquared(0, 16384, 0), INT32_MAX, "the first axis beyond the retail limit is rejected");
	CTR_TEST_CHECK_EQ(Coll_DistanceSquared(-16383, 16383, 16383), 805208067, "the largest allowed deltas still add exactly");
	CTR_TEST_CHECK_EQ(Coll_DistanceSquared(3, -4, 12), 169, "nearby objects keep their squared distance");

	CTR_TEST_SECTION("Hitbox identity");
	struct InstDef crates[2] = {0};
	struct BSP box = {0};
	box.flag = (BSP_HITBOX_CLASS_TOUCH << 8) | BSP_HITBOX_COLLIDABLE | BSP_HITBOX_USE_Y_AXIS;
	box.data.hitbox.instDef = &crates[0];
	struct BSP copy = box;
	CTR_TEST_CHECK(Coll_SameHitbox(&box, &copy), "same pickup copied into another leaf");
	copy.data.hitbox.instDef = &crates[1];
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "distinct pickups at the same position");
	copy = box;
	copy.data.hitbox.center.x++;
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "distinct shapes on one instance");
	box.flag = BSP_HITBOX_COLLIDABLE;
	copy = box;
	CTR_TEST_CHECK(!Coll_SameHitbox(&box, &copy), "separate solid hitboxes");
	CTR_TEST_CHECK(Coll_SameHitbox(&box, &box), "same solid hitbox");
	return CtrTest_Summary();
}
