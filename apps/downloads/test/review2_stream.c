/* SPDX-License-Identifier: MIT */
#include "support.h"

int main(void)
{
    setup(QB, false);
    standin_set("every", "1 min");
    app_on_focus();
    due(); /* Perinkpheral OS asks the refresh poll */
    assert(standin()->request_count == 1);
    standin()->request_count = 0;
    const char *begin = "[{\"hash\":\"0000000000000000000000000000000000000001\","
                        "\"name\":\"Slow\",\"amount_left\":1980000000,";
    app_on_data(request_tag(LIST), (const uint8_t *)begin, (int32_t)strlen(begin), HOST_DATA_FIRST, 200);
    assert(receiving);
    standin_pass(61000);
    due();
    assert(standin()->request_count == 0);
    const char *end = "\"size\":6000000000,\"dlspeed\":4200000,\"upspeed\":200000,\"eta\":240,"
                      "\"state\":\"downloading\"}]";
    app_on_data(request_tag(LIST), (const uint8_t *)end, (int32_t)strlen(end), HOST_DATA_LAST, 200);
    assert(connection.status == READY && connection.client == QB && count == 1);
    assert(record(0).percent == 6700 && record(0).size == 6000000000ULL);
    due();
    assert(standin()->request_count == 1);
    return 0;
}
