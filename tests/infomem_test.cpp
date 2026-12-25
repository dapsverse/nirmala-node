// Host test of esp32-kiosk/src/info_mem.h: the Info page stops building / updating before LVGL's pool runs out.
#include <stdio.h>
#include "info_mem.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  CHECK(infoMemRowFits(INFO_ROW_NEED_B));
  CHECK(!infoMemRowFits(INFO_ROW_NEED_B - 1));
  CHECK(!infoMemRowFits(0));
  CHECK(infoMemTextFits(INFO_TEXT_NEED_B));
  CHECK(!infoMemTextFits(INFO_TEXT_NEED_B - 1));
  CHECK(!infoMemTextFits(0));
  CHECK(INFO_TEXT_NEED_B < INFO_ROW_NEED_B);       // a page that was built can still update its texts when it cannot grow
  CHECK(INFO_TEXT_NEED_B >= 2 * 100);              // old + new text of the longest label
  printf(fails ? "infomem: %d FAILED\n" : "infomem: all checks passed\n", fails);
  return fails ? 1 : 0;
}
