#pragma once

#include <stdbool.h>

void servo_init(void);

void servo_set_pos(int pos); // 0-100
void servo_set_us(int us);   // 500-2500

int servo_pos(void); // -1 = unknown
int servo_us(void);
bool servo_busy(void);
