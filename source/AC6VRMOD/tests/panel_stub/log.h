#pragma once
#include <cstdio>
#define LOGI(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) std::fprintf(stderr,__VA_ARGS__)
