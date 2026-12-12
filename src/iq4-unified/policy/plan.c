#include "stock_storage_router_55/plan.h"
#include "capture_capacity_70/capacity.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned exhaustive(void) {
    unsigned decisions = 0;
    for (unsigned present = 0; present < 4; ++present) {
        for (unsigned raw = 0; raw <= 6; raw += 2) {
            for (unsigned mode = 0; mode < 6; ++mode) {
                for (unsigned format = 0; format < 3; ++format) {
                    struct Iq4StoragePlan55 output;
                    memset(&output, 0xA5, sizeof output);
                    const struct Iq4StoragePlan55 pristine = output;
                    int admitted = iq4_storage_plan_55(format, mode, present, raw, &output);
                    const unsigned usable = present & (((raw & 4) >> 2) | (raw & 2));
                    assert(admitted == !!usable);
                    if (!admitted) {
                        assert(!memcmp(&output, &pristine, sizeof output));
                    } else {
                        assert(output.source_card == 10 || output.source_card == 11);
                        assert(usable & (1u << (output.source_card - 10)));
                        assert((output.jpeg_mask & ~present) == 0);
                        assert(!!output.jpeg_mask == !!format);
                        assert(output.primary_card == output.source_card);
                    }
                    ++decisions;
                }
            }
        }
    }
    return decisions;
}

static void scenario(const char *name, unsigned present, unsigned mode, unsigned raw) {
    const uint64_t mib = UINT64_C(1024) * 1024;
    struct Iq4CapacityInput70 input = {
        1000, 2, mode, present, 0, {0, 0},
        {65536 * mib, 131072 * mib}, 180 * mib, 320 * mib, 16 * mib
    };
    struct Iq4StoragePlan55 plan;
    assert(iq4_storage_plan_55(2, mode, present, raw, &plan));
    uint32_t combined = 0, overlay = 0, jpeg = 0;
    assert(iq4_capacity_estimate_70(&input, &combined) && combined <= input.native_count);
    input.de_save = 1;
    assert(iq4_capacity_estimate_70(&input, &overlay) && overlay <= combined);
    input.de_save = 0;
    input.format = 1;
    assert(iq4_capacity_estimate_70(&input, &jpeg));
    input.format = 0;
    uint32_t retained = input.native_count;
    assert(!iq4_capacity_estimate_70(&input, &retained) && retained == input.native_count);
    printf("{\"name\":\"%s\",\"primary\":\"%s\",\"jpeg_mask\":%u,"
           "\"iiq_jpeg\":%u,\"iiq_jpeg_and_composite\":%u,\"jpeg_only\":%u}",
           name, plan.primary_card == 10 ? "SD" : "XQD", plan.jpeg_mask, combined, overlay, jpeg);
}

int main(void) {
    printf("{\"matrix_decisions\":%u,\"estimates\":[", exhaustive());
    scenario("sd", 1, 0, 4);
    putchar(',');
    scenario("xqd", 2, 0, 2);
    putchar(',');
    scenario("overflow", 3, 1, 2);
    putchar(',');
    scenario("mirror", 3, 3, 6);
    putchar(',');
    scenario("archive", 3, 4, 2);
    putchar(',');
    scenario("sd_primary", 3, 5, 4);
    puts("]}");
    return 0;
}
