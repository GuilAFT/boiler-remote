#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <sys/time.h>

#include "dht11.h"

#define HISTORY_INVALID_TEMP INT8_MIN

typedef struct {
  int64_t newest_us;
  uint32_t count;
  dht11_reading_t *readings; // caller frees
} history_snapshot_t;

static inline int64_t clock_now_us(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

void history_init(void);

bool history_sample_due(int64_t now_us);
int64_t history_next_due_us(void);
// NULL reading = failed
void history_record(int64_t now_us, const dht11_reading_t *reading);

bool history_snapshot(history_snapshot_t *out);
