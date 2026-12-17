/* SPDX-License-Identifier: GPL-2.0-only */
#include "batch.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

static struct rc76_key key(uint64_t us)
{
    return (struct rc76_key){1,us,RC64_BACK,9};
}

/* Separate contract controls. Never fed to the archive replay. */
static void controls(void)
{
    struct rc76_cache c={0};
    struct rc76_row r[]={{UINT32_MAX,1,2,3,33},{0,4,5,6,32}};
    struct rc66_tick t;
    struct rc76_key k=key(1),bad=k;
    assert(!rc76_begin(&c,1,9));
    bad.source=RC64_XF;
    assert(rc76_offer(&c,bad,RC76_ATTEMPT,0,0)==RC64_DOMAIN);
    bad=k; bad.ap_clock_id=8;
    assert(rc76_offer(&c,bad,0,r,2)==RC64_DOMAIN);
    assert(rc76_offer(&c,key(0),0,r,2)==RC64_DOMAIN);
    assert(rc76_offer(&c,k,RC76_READ_OK|RC76_READ_FAILED,0,0)==RC64_INVALID);
    assert(rc76_offer(&c,k,0,r,RC76_ROWS+1)==RC64_RANGE && c.oversized==1 && !c.used);
    r[1].kind=31;
    assert(rc76_offer(&c,k,0,r,2)==RC64_INVALID && !c.used);
    r[1].kind=32;
    assert(!rc76_offer(&c,k,RC76_READ_OK,r,2));
    assert(!rc76_offer(&c,k,RC76_ATTEMPT,0,0));
    assert(!rc76_offer(&c,k,0,r,2));
    assert(rc76_find(&c,k)->flags==(RC76_ATTEMPT|RC76_READ_OK) && c.used==1);
    assert(rc76_gyro(&c,k,1,&t)==RC64_INVALID);
    assert(rc76_gyro(&c,k,2,&t)==RC64_COVERAGE);
    assert(!rc76_gyro(&c,k,0,&t) && !t.status && t.sample_err_ns==UINT32_MAX);
    r[0].x=INT16_MIN;
    assert(rc76_offer(&c,k,0,r,2)==RC64_UNCERTAIN && rc76_find(&c,k)->rows[0].x==1);
    assert(rc76_gyro(&c,k,0,&t)==RC64_UNCERTAIN && !t.session);
    assert(!rc76_offer(&c,key(2),RC76_READ_FAILED,0,0));
    assert(rc76_offer(&c,key(2),RC76_READ_OK,0,0)==RC64_UNCERTAIN);
    r[1].receiver_id=1;
    assert(!rc76_offer(&c,key(3),0,r,2));
    assert(rc76_find(&c,key(3))->flags==(RC76_RAIL|RC76_RX_GAP));
    assert(!rc76_gyro(&c,key(3),0,&t) && !t.status);
    assert(!rc76_offer(&c,key(3),RC76_SENSOR_LOSS|RC76_CLIPPED,0,0));
    assert(!rc76_gyro(&c,key(3),0,&t) && t.status==(RC66_LOST|RC66_SATURATED));
    for (unsigned i=RC76_BATCHES;i>=4;i--) assert(!rc76_offer(&c,key(i),RC76_ATTEMPT,0,0));
    assert(c.used==RC76_BATCHES);
    assert(!rc76_offer(&c,key(RC76_BATCHES+1),RC76_ATTEMPT,0,0));
    assert(c.evicted==1 && !rc76_find(&c,k) && !rc76_find(&c,key(RC76_BATCHES+1))->count);
    assert(rc76_offer(&c,k,0,r,2)==RC64_COVERAGE && c.stale==1);
    assert(rc76_begin(&c,1,9)==RC64_DOMAIN && c.used==RC76_BATCHES);
    assert(!rc76_begin(&c,2,9) && !c.used && !rc76_find(&c,key(2)));
    assert(rc76_offer(&c,key(2),0,r,2)==RC64_DOMAIN);
}

int main(void)
{
    controls();
    struct rc76_cache cache={0};
    struct rc66_stream stream={0};
    assert(!rc76_begin(&cache,1,9));
    const struct rc76_row rows[]={
        {.receiver_id=11, .kind=RC76_ACCEL, .x=1, .y=2, .z=3},
        {.receiver_id=12, .kind=RC76_GYRO, .x=-3, .y=4, .z=-5},
        {.receiver_id=13, .kind=RC76_GYRO, .x=6, .y=-7, .z=8}
    };
    assert(!rc76_offer(&cache,key(7000),RC76_ATTEMPT,rows,3));
    assert(!cache.evicted && !cache.stale && !cache.oversized);
    unsigned rejected=0;
    for (unsigned i=0;i<cache.used;i++) {
        const struct rc76_batch *b=cache.group+i;
        const struct rc76_key k=key(b->ap_us);
        assert(b==rc76_find(&cache,k));
        printf("B %" PRIu64 " %u %u %u\n",b->ap_us,b->flags,b->count,b->gyro);
        for (unsigned j=0;j<b->count;j++) {
            const struct rc76_row *r=b->rows+j;
            printf("R %" PRIu32 " %u %d %d %d\n",r->receiver_id,r->kind,r->x,r->y,r->z);
            if (r->kind!=RC76_GYRO) continue;
            struct rc66_tick t;
            assert(rc76_gyro(&cache,k,j,&t)==RC64_OK);
            assert(t.session==k.session && t.source==RC64_BACK && !t.status &&
                   t.kind==RC64_AP_BATCH && t.sample_err_ns==UINT32_MAX &&
                   !t.sequence && !t.raw_tick && !t.tick_clock_id && !t.origin &&
                   t.counts[0]==r->x && t.counts[1]==r->y && t.counts[2]==r->z);
            assert(rc66_clock_push(&stream,&t)==RC64_SAMPLE_TIME);
            rejected++;
        }
    }
    assert(rejected==2 && !stream.motion.count);
    printf("S %u %u %zu %zu\n",cache.used,rejected,sizeof cache,sizeof(struct rc76_batch));
}
