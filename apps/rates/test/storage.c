// SPDX-License-Identifier: MIT
#include "fixture.h"

static void upgrade_legacy_store(void)
{
    standin_reset();
    /* Version 2 used this key for a daily snapshot with a different layout. */
    int32_t old_state[194] = { 2 };
    assert(kv_set("state", 5, old_state, sizeof old_state) == HOST_OK);
    standin_set("codes", "JPY\nUSD");
    standin_set("requests", "obsolete");
    standin_set("status", "obsolete");
    int32_t enabled = 1;
    assert(kv_set("rotating", 8, &enabled, sizeof enabled) == HOST_OK);
    app_on_load();
    app_on_updated();
    assert(cache_ready && rotating && pair_count == 2);
    /* The rotation preference moved into the shared value; its old key is gone. */
    assert(!standin_value("rotating", NULL) && cooldown.rotating && !cooldown_dirty);
    assert(!standin_value("requests", NULL) && !standin_value("status", NULL));
    assert(!pairs[0].id && !pairs[1].id);
    refresh(0);
    assert(standin()->request_count == 0);
    standin_set("codes", "JPY/RUB");
    app_on_settings();
    assert(!find_quote(pairs[0].id));
    deliver(pairs[0].id, CSV_HEADER "2026-12-02,JPY,RUB,0.51", 200);
    app_on_load();
    assert(find_quote(pairs[0].id)->history.values[0] == 5100);
}

int main(void)
{
    upgrade_legacy_store();
    standin_reset();
    standin_set("codes", "USD/EUR");
    app_on_load();
    int id = pairs[0].id;
    standin()->refuse_writes = HOST_ERR_NO_SPACE;
    deliver(id, usd, 200);
    assert(dirty[0]);
    standin()->refuse_writes = HOST_OK;
    deliver(id, usd, 200);
    assert(!dirty[0]);
    standin()->refuse_restore_reads = HOST_ERR_FAILED;
    standin()->failed_read_bytes = 16;
    app_on_load();
    assert(!cache_ready && !rotating_ready);
    standin()->refuse_restore_reads = HOST_OK;
    int writes = standin()->store_writes;
    deliver(id, CSV_HEADER "2026-12-02,USD,EUR,0.12", 200);
    app_on_terminate();
    assert(standin()->store_writes == writes);
    app_on_load();
    assert(find_quote(id)->history.values[1] == 9212);

    /* Both groups, full settings, rotation, a server cooldown and the kept
     * leg of a two-leg crypto pair share 2 KiB. */
    char settings[256] = "USD/EUR\nJPY/CNY\nEUR/RUB\nCNY/RUB\nUSD/RUB\nCHF/JPY\nGBP/CHF\nETH/BTC";
    while (strlen(settings) < sizeof settings - 1) {
        size_t at = strlen(settings);
        settings[at] = at % 8 == 7 ? '\n' : 'A';
    }
    standin_set("codes", settings);
    standin_set("rotate", "10 min");
    standin_set("every", "1 d");
    app_on_settings();
    for (int i = 0; i < pair_count; i++) {
        deliver(pairs[i].id, "", 429);
    }
    app_on_button(BTN_OK_PRESSED);
    assert(pair_count == 8 && !dirty[0] && !dirty[1] && !cooldown_dirty);
    assert(rotating == saved_rotating && cooldown.rotating == rotating);
    assert(standin_store_bytes() <= HOST_KV_TOTAL_MAX);
    app_on_load();
    for (int i = 0; i < pair_count; i++) {
        assert(find_quote(pairs[i].id));
    }
}
