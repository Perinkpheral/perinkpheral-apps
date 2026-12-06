// SPDX-License-Identifier: MIT
#pragma once
#include <assert.h>
#include <string.h>
#include "../rates.c"
#include "../history.c"
#include "../crypto.c"
#include "standin.h"

#define CSV_HEADER "date,base,quote,rate\n"
static const char usd[] = CSV_HEADER "2026-12-01,USD,EUR,0.91\n2026-12-02,USD,EUR,0.9212\n";

static void deliver(int id, const char *csv, int status)
{
    app_on_data(id, (const uint8_t *)csv, (int32_t)strlen(csv), HOST_DATA_FIRST | HOST_DATA_LAST, status);
}
