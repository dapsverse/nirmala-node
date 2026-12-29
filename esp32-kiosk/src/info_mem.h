#pragma once
/*
 * LVGL's memory pool (LV_MEM_SIZE in platformio.ini) is small and fixed. LVGL is built with LV_USE_ASSERT_MALLOC=0 and
 * LV_USE_ASSERT_NULL=0, so a failed allocation is not reported: the next write goes through a NULL pointer, or the page
 * is left half built. The Info page is the biggest page (about 45 rows, two labels each), so it is built row by row and
 * stops while there is still room, and its refresh does nothing when the pool is nearly full.
 * Pure logic, no platform code (tested in tests/infomem_test.cpp).
 */
#include <stddef.h>

#define INFO_ROW_NEED_B   1024      // the largest free block needed before one more row (card box + two labels + their texts) is built
#define INFO_TEXT_NEED_B  384       // the largest free block needed before a label's text is replaced (the longest text is about 100 bytes, realloc may need old + new)

inline bool infoMemRowFits(size_t biggestFree) { return biggestFree >= INFO_ROW_NEED_B; }
inline bool infoMemTextFits(size_t biggestFree) { return biggestFree >= INFO_TEXT_NEED_B; }
