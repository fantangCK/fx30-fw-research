#pragma once
#include <stdio.h>
#ifdef RAMFX_RELEASE
#define MENU_LOG(...) do { if (0) fprintf(stderr, __VA_ARGS__); } while (0)
#else
#define MENU_LOG(...) fprintf(stderr, __VA_ARGS__)
#endif
