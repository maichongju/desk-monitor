/* The storage contract on the in-memory store the simulator and the tests use. The board runs the same check on NVS. */
#include <stdio.h>

#include "hal_sim.h"
#include "kv_contract.h"

int main(void)
{
    static hal_sim_kv_t kv;
    hal_sim_kv_open(&kv, nullptr);
    int failures = kv_contract_check(&kv.kv);
    printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
