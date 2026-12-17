/* Synthetic hardware times and synthetic batches without sensor times. */
#include "clock.h"
#include "example.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    struct rc66_stream s={0};
    struct rc66_tick batch={.source=RC64_BACK,.kind=RC64_AP_BATCH};
    unsigned rejected=0;
    for(int i=0;i<24;i++){
        batch.counts[0]=i;
        assert(rc66_clock_push(&s,&batch)==RC64_SAMPLE_TIME);
        ++rejected;
    }
    assert(rejected==24 && !s.motion.count);
    struct rc64_calibration c;
    struct rc64_window w;
    struct rc64_prediction p;
    assert(!rc64_example(&s.motion,&w,&c));
    struct rc66_clock map={.session=1,.first_tick=8000,.last_tick=15000,
        .anchor_tick=11000,.anchor_ns=1000000000,.source=RC64_BACK,.origin=RC66_SENSOR_TICK,
        .tick_clock_id=9,.clock_id=1,.calibration_id=1,.verified=1,
        .ns_num=1000000,.tick_den=99,.offset_err_ns=40,.drift_ppb=12345};
    struct rc66_tick t={.session=1,.source=RC64_BACK,.origin=RC66_SENSOR_TICK,.tick_clock_id=9,
        .calibration_id=1,.kind=RC64_SENSOR_SAMPLE,.status=RC66_INTACT,.sample_err_ns=20,
        .counts={0,1000,0}};
    assert(!rc66_clock_init(&s,&map,&c) && !s.motion.count);
    uint32_t peak=0;
    for (unsigned i=0;i<23;i++) {
        t.sequence=i+1;
        t.raw_tick=10901+i*99;
        assert(!rc66_clock_push(&s,&t));
        const struct rc64_sample *a=&s.motion.ring[i];
        assert(a->sequence==t.sequence && a->raw_tick==t.raw_tick && a->clock_id==1);
        assert(a->at_ns==999000000+i*1000000);
        assert(a->at_err_ns==60+((i?i-1:1)*12345+999)/1000);
        if (a->at_err_ns>peak) peak=a->at_err_ns;
    }
    assert(!rc64_motion_predict(&s.motion,&w,&c,&p));
    assert(p.samples==23 && p.mean_rad[1]>.000099999 && p.mean_rad[1]<.000100001);
    assert(rc66_clock_push(&s,&t)==RC64_SAMPLE_TIME);
    t.sequence++; t.raw_tick+=99;
#define BAD(key,value,rc) do { struct rc66_tick bad=t; bad.key=(value); \
    assert(rc66_clock_push(&s,&bad)==(rc)); } while (0)
    BAD(kind,RC64_AP_BATCH,RC64_SAMPLE_TIME);
    BAD(kind,RC64_EXIF,RC64_SAMPLE_TIME);
    BAD(kind,RC64_SOFTWARE_IRQ,RC64_SAMPLE_TIME);
    BAD(origin,RC66_HARDWARE_LATCH,RC64_DOMAIN);
    BAD(source,RC64_XF,RC64_DOMAIN);
    BAD(session,2,RC64_DOMAIN);
    BAD(tick_clock_id,8,RC64_DOMAIN);
    BAD(calibration_id,7,RC64_DOMAIN);
    BAD(sequence,25,RC64_GAP);
    BAD(raw_tick,t.raw_tick-100,RC64_SAMPLE_TIME);
    BAD(raw_tick,t.raw_tick+99,RC64_GAP);
    BAD(raw_tick,15001,RC64_CALIBRATION);
    BAD(sample_err_ns,UINT32_MAX,RC64_UNCERTAIN);
    BAD(status,RC66_LOST,RC64_GAP);
    BAD(status,RC66_SATURATED,RC64_RANGE);
    BAD(counts[0],32767,RC64_RANGE);
    BAD(counts[1],-32768,RC64_RANGE);
    assert(s.motion.count==23 && !rc66_clock_push(&s,&t));
    assert(!rc66_clock_init(&s,&map,&c));
    t.raw_tick=11001;
    assert(!rc66_clock_push(&s,&t));
    assert(s.motion.ring[0].at_ns==1000010101 && s.motion.ring[0].at_err_ns==62);
    uint32_t fraction=s.motion.ring[0].at_err_ns;
    map.verified=0;
    assert(rc66_clock_init(&s,&map,&c)==RC64_CALIBRATION && s.motion.count==0);
    assert(rc66_clock_push(&s,&t)==RC64_CALIBRATION);
    printf("{\"batch_rejected\":%u,\"synthetic\":{\"samples\":%u,"
           "\"max_bound_ns\":%u,\"fractional_bound_ns\":%u,\"yaw_mean_rad\":%.12g}}\n",
           rejected,p.samples,peak,fraction,p.mean_rad[1]);
}
