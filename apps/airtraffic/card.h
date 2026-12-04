// SPDX-License-Identifier: MIT
#pragma once
#include "traffic.h"

typedef struct {
    packed_flight_t flight;
    flight_detail_t info;
    bool            ready, missing;
} flight_card_t;

void card_load_names(void);
void card_request_names(const flight_detail_t *info);
bool routes_request_names(const route_t *const *rows, int count);
void route_draw(const route_t *info, int left, int top, int width);
void card_draw(const flight_card_t *card, int pending_message);
void credit_draw(void);
