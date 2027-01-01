#include <shared/ctr_test.h>
#include <game/233/CS_PodiumAnimation.h>
#include <limits.h>

int main(void)
{
	struct ModelAnim animation = {.name = "podium_loop", .numFrames = 30};
	struct ModelAnim *animations[] = {&animation};
	struct ModelHeader header = {.numAnimations = 1, .ptrAnimations = animations};
	struct Model model = {.numHeaders = 1, .headers = &header};
	struct Instance instance = {.model = &model};
	struct CutsceneObj cutscene = {0};
	CTR_TEST_SECTION("custom podium loop identification");
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(&model) == &animation, "explicit loop accepted");
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(NULL) == NULL, "missing model ignored");
	animation.name[0] = 'r';
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(&model) == NULL, "retail animation retains its script");
	animation.name[0] = 'p';
	animation.numFrames = 0x8002;
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(&model) == NULL, "interpolated frame encoding not admitted");
	animation.numFrames = 1;
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(&model) == NULL, "static pose not admitted");
	animation.numFrames = 30;
	header.numAnimations = 2;
	CTR_TEST_CHECK(CS_PodiumAnimation_Loop(&model) == NULL, "multi-clip script remains untouched");
	header.numAnimations = 1;
	CTR_TEST_SECTION("30 Hz playback, subframes and wrapping");
	CS_PodiumAnimation_Advance(&instance, &cutscene, &animation, 16);
	CTR_TEST_CHECK_EQ(instance.animFrame, 0, "half tick preserves remainder");
	CS_PodiumAnimation_Advance(&instance, &cutscene, &animation, 16);
	CTR_TEST_CHECK_EQ(instance.animFrame, 1, "two half ticks advance once");
	CS_PodiumAnimation_Advance(&instance, &cutscene, &animation, 0);
	CTR_TEST_CHECK_EQ(instance.animFrame, 1, "zero elapsed time freezes pose");
	CS_PodiumAnimation_Advance(&instance, &cutscene, &animation, 29 * 32);
	CTR_TEST_CHECK_EQ(instance.animFrame, 0, "end returns to first frame");
	CS_PodiumAnimation_Advance(&instance, &cutscene, &animation, INT_MAX);
	CTR_TEST_CHECK_EQ(instance.animFrame, (INT_MAX % 960) / 32, "large elapsed time remains bounded");
	CTR_TEST_CHECK_EQ(instance.animIndex, 0, "single source clip remains selected");
	return CtrTest_Summary();
}
