#pragma once

#include <stdint.h>

struct k_work_q;

/* Restart if q, which draws, stops doing its work; page is what it shows. */
void watch_start(struct k_work_q *q, const uint8_t *page);
