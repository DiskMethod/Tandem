#include "content/load_evidence.h"
#include <assert.h>
#include <stdio.h>

static void blocked(TDSelection result, TDProfileStatus expected) {
    TDContentStamp zero = {0};
    assert(result.status == expected && !tdp_ready(&result)
           && !memcmp(&result.trusted, &zero, sizeof zero));
}

int main(void) {
    TDAsset change[] = {{"event/test.emevd.dcx", {1}}, {"regulation.bin", {2}}};
    TDAsset probe[2];
    memcpy(probe, change, sizeof probe);
    TDView a = {.engine = {50},
                .native = {78},
                .first = 1,
                .last = 1,
                .complete = true,
                .foyer = true,
                .offline = true};
    TDView b = a;
    b.first = b.last = 7;
    TDRules catalog[3] = {{.content = td_content_stamp()}};
    TDRelease release = {.engine = {50}, .native = {78}, .rules = catalog, .count = 1};
    assert(tdv_reconcile(&release, &a, &b).status == TDP_MATCH);
    blocked(tdv_reconcile(&release, &a, NULL), TDP_UNAVAILABLE);
    blocked(tdv_reconcile(&release, &a, &a), TDP_UNAVAILABLE);
    b.complete = false;
    blocked(tdv_reconcile(&release, &a, &b), TDP_WAIT);
    b.complete = true;
    b.foyer = false;
    blocked(tdv_reconcile(&release, &a, &b), TDP_SAVE_CONFLICT);
    b.foyer = true;
    b.offline = false;
    blocked(tdv_reconcile(&release, &a, &b), TDP_MODE);
    b.offline = true;
    b.first++;
    blocked(tdv_reconcile(&release, &a, &b), TDP_CHANGED);
    b.first--;
    a.engine[3] = b.engine[3] = 1;
    blocked(tdv_reconcile(&release, &a, &b), TDP_VERSION);
    a.engine[3] = b.engine[3] = 0;
    a.assets = (TDInventory){change, 2};
    blocked(tdv_reconcile(&release, &a, &b), TDP_CHANGED);
    b.assets = (TDInventory){change, 2};
    blocked(tdv_reconcile(&release, &a, &b), TDP_UNAVAILABLE);
    b.assets = (TDInventory){probe, 2};
    blocked(tdv_reconcile(&release, &a, &b), TDP_MISSING_RULES);
    catalog[1] = (TDRules){.assets = {change, 2}, .content = {{32}, {7}}};
    release.count = 2;
    assert(tdv_reconcile(&release, &a, &b).trusted.registry[0] == 7);
    catalog[2] = catalog[1];
    release.count++;
    blocked(tdv_reconcile(&release, &a, &b), TDP_AMBIGUOUS);
    release.count--;
    probe[0].digest[31]++;
    blocked(tdv_reconcile(&release, &a, &b), TDP_CHANGED);
    probe[0] = probe[1];
    blocked(tdv_reconcile(&release, &a, &b), TDP_AMBIGUOUS);
    probe[0] = change[0];
    probe[0].key[0] = '/';
    blocked(tdv_reconcile(&release, &a, &b), TDP_AMBIGUOUS);
    probe[0] = change[0];
    memset(probe[0].key, 'a', sizeof probe[0].key);
    blocked(tdv_reconcile(&release, &a, &b), TDP_AMBIGUOUS);
    memcpy(probe, change, sizeof probe);
    release.count = 1;
    release.identical = (TDInventory){change + 1, 1};
    blocked(tdv_reconcile(&release, &a, &b), TDP_MISSING_RULES);
    a.assets = (TDInventory){change + 1, 1};
    b.assets = (TDInventory){probe + 1, 1};
    assert(tdv_reconcile(&release, &a, &b).status == TDP_MATCH);
    b.assets.count = 0;
    blocked(tdv_reconcile(&release, &a, &b), TDP_CHANGED);
    puts("Active data: missing observer, wrong mode, torn, duplicate and unreviewed inputs "
         "refused.");
}
