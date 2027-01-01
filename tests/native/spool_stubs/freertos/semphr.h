#pragma once
struct StaticSemaphore_t {bool held=false;};
using SemaphoreHandle_t=StaticSemaphore_t*;
inline SemaphoreHandle_t lastFsMutex=nullptr;
constexpr int pdTRUE=1;
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *p){lastFsMutex=p;return p;}
inline int xSemaphoreTake(SemaphoreHandle_t p,int){if(p->held)return 0;p->held=true;return 1;}
inline void xSemaphoreGive(SemaphoreHandle_t p){p->held=false;}
