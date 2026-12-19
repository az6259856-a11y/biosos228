// ppm.h — минимальный просмотрщик PPM (P5 grayscale / P6 RGB, maxval 255).
#pragma once
#include <stdint.h>
#include "fat32.h"

// Нарисовать файл на активном framebuffer. Возврат: 0 — OK, -1 — ошибка.
int ppm_show(struct fat32_fs* fs, const char* name);
