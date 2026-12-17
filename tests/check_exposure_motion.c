#include "example.h"
#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

static void rejected(int reason,const struct rc64_motion *m,const struct rc64_window *w,
                     const struct rc64_calibration *c) {
    struct rc64_prediction p={.samples=99,.session=7,.light_s=1,.mean_rad={1,0,0}};
    assert(rc64_motion_predict(m,w,c,&p)==reason);
    assert(!p.samples && !p.session && !p.light_s && !p.mean_rad[0]);
}

int main(void) {
    struct rc64_motion m,r;
    struct rc64_window w;
    struct rc64_calibration c;
    struct rc64_prediction p;
    assert(rc64_example(&m,&w,&c)==RC64_OK);
    assert(rc64_motion_predict(&m,&w,&c,&p)==RC64_OK);
    assert(fabs(p.mean_rad[1]-1e-4)<1e-17 && fabs(p.cov_rad2[4]-1e-8/3)<1e-21);
    assert(fabs(p.light_s-.02)<1e-15 && p.samples==23 && p.error_rad>0);
    assert(p.coverage_begin_ns==999000100 && p.coverage_end_ns==1020999900);
    assert(p.frame==RC64_CAMERA_X_RIGHT_Y_DOWN_Z_FORWARD && p.capture_id==7);
    printf("{\"ring_bytes\":%zu,\"sample_bytes\":%zu,\"yaw\":{\"mean_rad\":%.17g,"
           "\"variance_rad2\":%.17g,\"error_rad\":%.17g,\"light_s\":%.17g},",
           sizeof(m),sizeof(m.ring[0]),p.mean_rad[1],p.cov_rad2[4],p.error_rad,p.light_s);

    /* 260 ms of earlier AFr motion, then the same 23 samples. */
    assert(!rc64_motion_init(&r,RC64_BACK,1));
    for (unsigned i=0;i<260+m.count;i++) {
        struct rc64_sample s=m.ring[i<260 ? 0:i-260];
        s.sequence=i+1;
        if (i<260) {
            s.raw_tick-=260-i;
            s.at_ns-=(260-i)*1000000;
            s.counts[1]=20000;
        }
        assert(!rc64_motion_push(&r,&s));
    }
    struct rc64_prediction z;
    assert(r.count==RC64_RING && !rc64_motion_predict(&r,&w,&c,&z));
    assert(z.mean_rad[1]==p.mean_rad[1] && z.cov_rad2[4]==p.cov_rad2[4] && z.samples==23);
    struct rc64_sample s=m.ring[0];
    s.source=RC64_XF;
    assert(rc64_motion_push(&r,&s)==RC64_DOMAIN);
    s.source=RC64_BACK;
    assert(rc64_motion_push(&r,&s)==RC64_SAMPLE_TIME);
    w.clock_id++;
    rejected(RC64_DOMAIN,&r,&w,&c);
    w.clock_id--;
    c.verified=0;
    rejected(RC64_CALIBRATION,&r,&w,&c);
    c.verified=1;
    c.camera_from_imu[8]=-1;
    rejected(RC64_CALIBRATION,&r,&w,&c);
    c.camera_from_imu[8]=1;
    struct rc64_window t=w;
    t.begin_ns+=5250000;
    t.end_ns-=4750000;
    assert(!rc64_motion_predict(&m,&t,&c,&z));
    assert(z.begin_ns==t.begin_ns && z.end_ns==t.end_ns && fabs(z.mean_rad[1]-5e-5)<1e-17);
    t=w;
    t.begin_ns+=100000;
    t.end_ns=t.begin_ns+500000; /* Two outside samples. */
    rejected(RC64_COVERAGE,&m,&t,&c);
    t.end_ns+=1000000;          /* Just one guaranteed interior sample. */
    rejected(RC64_COVERAGE,&m,&t,&c);
    t=w;
    t.begin_err_ns=c.max_err_ns+1;
    rejected(RC64_UNCERTAIN,&m,&t,&c);
    t=w;
    t.kind=RC64_SOFTWARE_IRQ;
    rejected(RC64_WINDOW_TIME,&m,&t,&c);
    t.kind=RC64_EXIF;
    rejected(RC64_WINDOW_TIME,&m,&t,&c);
    t.kind=RC64_FPGA_DURATION;
    rejected(RC64_WINDOW_TIME,&m,&t,&c);
    c.max_error_rad=1e-10;
    rejected(RC64_UNCERTAIN,&m,&w,&c);

    /* A missing sequence number, then a valid linear rate and closing leaf.
     * theta_y=t^2/2; q=1-t/T. Moments are T^2/12 and 7 T^4/720. */
    assert(!rc64_example(&m,&w,&c));
    for (unsigned hole=1;;hole--) {
        assert(!rc64_motion_init(&r,RC64_BACK,1));
        for (unsigned i=0;i<m.count;i++) {
            s=m.ring[i];
            if (i>5) s.sequence+=hole;
            if (!hole) s.counts[1]=100*((int)i-1);
            assert(!rc64_motion_push(&r,&s));
        }
        if (!hole) break;
        rejected(RC64_GAP,&r,&w,&c);
    }
    c.max_accel_rad_s2=1.001;
    c.max_error_rad=2e-5;
    w.light[1].level=0;
    assert(!rc64_motion_predict(&r,&w,&c,&z));
    assert(fabs(z.mean_rad[1]-4e-4/12)<1e-17 && fabs(z.cov_rad2[4]-7*1.6e-7/720)<1e-21);
    assert(fabs(z.light_s-.01)<1e-15);
    printf("\"closing_leaf\":{\"mean_rad\":%.17g,\"variance_rad2\":%.17g,\"light_s\":%.17g},",
           z.mean_rad[1],z.cov_rad2[4],z.light_s);

    /* Repeated batch receipt times are not conversion timestamps. */
    assert(!rc64_motion_init(&r,RC64_BACK,1));
    unsigned rows=0;
    s=(struct rc64_sample){.session=1,.source=RC64_BACK,.kind=RC64_AP_BATCH,
                            .at_err_ns=UINT32_MAX};
    for(unsigned i=0;i<24;i++){
        s.raw_tick=100+(i/8)*50;
        s.counts[0]=(int)i;
        assert(rc64_motion_push(&r,&s)==RC64_SAMPLE_TIME);
        ++rows;
    }
    assert(rows==24 && r.count==0);
    t=(struct rc64_window){.session=1,.capture_id=9,.source=RC64_BACK,
                           .kind=RC64_SOFTWARE_IRQ};
    c=(struct rc64_calibration){0};
    rejected(RC64_WINDOW_TIME,&r,&t,&c);
    printf("\"batch\":{\"rejected_batch_rows\":%u,\"accepted_samples\":0,"
           "\"software_irq_window_rejected\":true,\"prediction\":null}}\n",rows);
    return 0;
}
