#pragma once
#include <stdio.h>
#define ESP_LOGI(t, fmt, ...) printf("    [%s] " fmt "\n", t, ##__VA_ARGS__)
#define ESP_LOGW(t, fmt, ...) printf("    [%s] " fmt "\n", t, ##__VA_ARGS__)
