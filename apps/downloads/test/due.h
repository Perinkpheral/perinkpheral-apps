/* SPDX-License-Identifier: MIT */
#pragma once
/* The refresh poll is due: Perinkpheral OS says when - at the pace of the "every" setting, at
 * once after the settings are saved, on reconnection and after a failure. */
static inline void due(void)
{
    app_on_data(REFRESH_POLL, NULL, 0, HOST_DATA_FIRST | HOST_DATA_LAST, 0);
}
