// bmp.h — минимальный просмотрщик BMP (24/32-bit, BI_RGB).
#pragma once
#include <stdint.h>
#include "fat32.h"

// Нарисовать BMP на активном framebuffer. Возврат: 0 — OK, -1 — ошибка.
int bmp_show(struct fat32_fs* fs, const char* name);
