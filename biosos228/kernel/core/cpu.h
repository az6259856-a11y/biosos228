#pragma once
#include <stdint.h>

// Число физических ядер, сообщённое CPUID. На CPU без CPUID — 1.
uint32_t cpu_core_count(void);
