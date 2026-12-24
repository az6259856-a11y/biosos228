// avi.h — проигрыватель несжатого AVI (BI_RGB 24/32-bit).
#pragma once
#include <stdint.h>
#include "fat32.h"

// Воспроизвести AVI на активном framebuffer. ESC — прервать.
// Возврат: 0 — OK, -1 — не AVI/неподдерживаемый формат.
int avi_play(struct fat32_fs* fs, const char* name);
