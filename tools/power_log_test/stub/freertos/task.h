#pragma once
void vTaskDelay(TickType_t); int xTaskCreate(void(*)(void*),const char*,int,void*,int,void*);
