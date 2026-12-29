#include <shared/ctr_test.h>
#include <text/content_text.h>

struct sData sdata_static;
static int s_measurements;

s32 DecalFont_GetLineWidth(char *text, s16 font)
{
	(void)font;
	s_measurements++;
	int width = 0;
	while (*text) { width += *text++ == 'W' ? 3 : 1; }
	return width;
}

int main(void)
{
	CTR_TEST_SECTION("Track metadata text");
	char text[32];
	ContentText_Copy(text, sizeof(text), "A\xc3\xa9 ~@[^*\nZ");
	CTR_TEST_CHECK(strcmp(text, "A? ??????Z") == 0, "unsupported glyphs are replaced and UTF-8 continuation bytes skipped");
	ContentText_Trim(text, 4, FONT_SMALL);
	CTR_TEST_CHECK(strcmp(text, "A? ?") == 0, "text is truncated to the available font width");
	char shortText[4];
	ContentText_Copy(shortText, sizeof(shortText), "hello");
	CTR_TEST_CHECK(strcmp(shortText, "hel") == 0, "copy leaves room for the terminator");
	char untouched = 'x';
	ContentText_Copy(&untouched, 0, "hello");
	CTR_TEST_CHECK(untouched == 'x', "zero capacity does not write to the destination");
	char scrolling[32];
	strcpy(scrolling, "1234567890123456");
	ContentText_Scroll(scrolling, 14, FONT_SMALL, 0);
	CTR_TEST_CHECK(strcmp(scrolling, "12345678901234") == 0, "long names start clipped at fourteen visible characters");
	strcpy(scrolling, "1234567890123456");
	ContentText_Scroll(scrolling, 14, FONT_SMALL, CONTENT_TEXT_SCROLL_PAUSE_FRAMES + 2 * CONTENT_TEXT_SCROLL_STEP_FRAMES);
	CTR_TEST_CHECK(strcmp(scrolling, "34567890123456") == 0, "long names scroll to reveal the end");
	strcpy(scrolling, "short");
	ContentText_Scroll(scrolling, 14, FONT_SMALL, 100);
	CTR_TEST_CHECK(strcmp(scrolling, "short") == 0, "short names do not scroll");
	strcpy(scrolling, "WabWcd");
	ContentText_Scroll(scrolling, 4, FONT_SMALL, 0);
	CTR_TEST_CHECK(!strcmp(scrolling, "Wa"), "a wide glyph fits exactly with one narrow glyph");
	strcpy(scrolling, "WabWcd");
	ContentText_Scroll(scrolling, 4, FONT_SMALL, CONTENT_TEXT_SCROLL_PAUSE_FRAMES + 4 * CONTENT_TEXT_SCROLL_STEP_FRAMES);
	CTR_TEST_CHECK(!strcmp(scrolling, "cd"), "the end pause shows the longest fitting suffix");
	char author[256];
	memset(author, 'a', sizeof(author) - 1);
	author[sizeof(author) - 1] = 0;
	s_measurements = 0;
	ContentText_Scroll(author, 30, FONT_SMALL, 0);
	CTR_TEST_CHECK(strlen(author) == 30 && s_measurements <= 18, "two bounded searches fit a long author during the initial pause");
	ContentText_Trim(author, 0, FONT_SMALL);
	CTR_TEST_CHECK(!author[0], "no glyph fits a zero-width column");
	return CtrTest_Summary();
}
