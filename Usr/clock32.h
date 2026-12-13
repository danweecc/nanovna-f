#pragma once
/* Local civil date YYYYMMDD and time HHMMSS. Zero date means unset. */
typedef struct { unsigned date,time; } clock32_t;
int clock32_read(clock32_t *v);
int clock32_valid(unsigned date,unsigned time);
int clock32_set(unsigned date,unsigned time);
