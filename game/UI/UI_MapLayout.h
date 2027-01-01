#ifndef CTR_UI_MAP_LAYOUT_H
#define CTR_UI_MAP_LAYOUT_H

enum
{
	UI_MAP_RIGHT_EDGE = 500,
	UI_MAP_BOTTOM_EDGE = 195,
	UI_MAP_3P_OFFSET_X = 60,
	UI_MAP_3P_OFFSET_Y = 10,
};

static inline int UI_Map_Right(int players)
{
	return UI_MAP_RIGHT_EDGE - (players == 3 ? UI_MAP_3P_OFFSET_X : 0);
}

static inline int UI_Map_Bottom(int players)
{
	return UI_MAP_BOTTOM_EDGE + (players == 3 ? UI_MAP_3P_OFFSET_Y : 0);
}

#endif
