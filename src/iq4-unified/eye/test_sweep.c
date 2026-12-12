#include "sweep.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static struct iq4u_eye_sample sample(unsigned index, float score) {
    return (struct iq4u_eye_sample){.series=22,.frame=10+index,.captured_us=120+100*index,
          .step=10+(int)index,.side=IQ4U_EYE_LEFT,.radius=10,.x=200,.y=120,.score=score,.mean=100};
}

static struct iq4u_sweep start(void) {
    struct iq4u_sweep run = {0};
    assert(iq4u_sweep_begin(&run,22,IQ4U_EYE_LEFT,10,3,1,50)==IQ4U_WAIT_SETTLE);
    assert(iq4u_sweep_settled(&run,22,10,100,9)==IQ4U_WAIT_SAMPLE);
    struct iq4u_eye_sample frame=sample(0,50);
    assert(iq4u_sweep_push(&run,&frame,130)==IQ4U_WAIT_SETTLE);
    return run;
}

static void failed(struct iq4u_sweep *run) {
    assert(run->state==IQ4U_FALLBACK && !run->series && run->peak_index==-1);
    assert(iq4u_sweep_settled(run,22,11,200,10)==IQ4U_FALLBACK);
}

static void reject(struct iq4u_eye_sample frame, uint64_t now) {
    struct iq4u_sweep run=start();
    assert(iq4u_sweep_settled(&run,22,11,200,10)==IQ4U_WAIT_SAMPLE);
    assert(iq4u_sweep_push(&run,&frame,now)==IQ4U_FALLBACK);
    failed(&run);
}

static struct iq4u_sweep candidate(void) {
    struct iq4u_sweep run=start();
    struct iq4u_eye_sample middle=sample(1,100), finish=sample(2,60);
    middle.x=206;
    middle.mean=115;
    finish.mean=85;
    assert(iq4u_sweep_settled(&run,22,11,200,10)==IQ4U_WAIT_SAMPLE);
    assert(iq4u_sweep_push(&run,&middle,250)==IQ4U_WAIT_SETTLE);
    assert(iq4u_sweep_settled(&run,22,12,300,11)==IQ4U_WAIT_SAMPLE);
    assert(iq4u_sweep_push(&run,&finish,330)==IQ4U_CHECK_PEAK);
    assert(run.peak_index==1 && run.peak_step==11);
    return run;
}

static void valid_sequences(void) {
    for (unsigned count=3; count<=15; ++count) {
        for (int direction=-1; direction<=1; direction+=2) {
            struct iq4u_sweep run={0};
            assert(iq4u_sweep_begin(&run,22,IQ4U_EYE_LEFT,10,count,direction,50)==IQ4U_WAIT_SETTLE);
            unsigned peak=count/2;
            for (unsigned index=0; index<=count; ++index) {
                unsigned position=index==count ? peak : index;
                int displacement=(int)position-(int)peak;
                struct iq4u_eye_sample frame=sample(index,100-10*abs(displacement));
                frame.step=direction*(int)(position*position)-17;
                frame.frame+=3*index;
                assert(iq4u_sweep_settled(&run,22,frame.step,100+100*index,frame.frame-1)==IQ4U_WAIT_SAMPLE);
                int result=iq4u_sweep_push(&run,&frame,130+100*index);
                if (index==count) assert(result==IQ4U_CONFIRMED);
                else if (index==count-1) assert(result==IQ4U_CHECK_PEAK);
                else assert(result==IQ4U_WAIT_SETTLE);
            }
            assert(run.peak_step==direction*(int)(peak*peak)-17);
        }
    }
}

int main(void) {
    valid_sequences();
    struct iq4u_sweep run={0};
    assert(iq4u_sweep_begin(&run,0,1,10,3,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,0,10,3,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,5,3,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,49,3,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,10,2,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,10,16,1,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,10,3,0,50)==-1);
    assert(iq4u_sweep_begin(&run,22,1,10,3,1,0)==-1);
    struct iq4u_eye_sample frame;
    frame=sample(1,100); frame.series=23; reject(frame,230);
    frame=sample(1,100); frame.side=2; reject(frame,230);
    frame=sample(1,100); frame.radius=11; reject(frame,230);
    frame=sample(1,100); frame.step=12; reject(frame,230);
    frame=sample(1,100); frame.frame=10; reject(frame,230);
    frame=sample(1,100); frame.frame=12; reject(frame,230);
    frame=sample(1,100); frame.captured_us=200; reject(frame,230);
    frame=sample(1,100); frame.captured_us=199; reject(frame,230);
    frame=sample(1,100); frame.captured_us=231; reject(frame,230);
    frame=sample(1,100); reject(frame,251);
    frame=sample(1,100); frame.x=206; frame.y=121; reject(frame,230);
    frame=sample(1,100); frame.mean=115.01f; reject(frame,230);
    frame=sample(1,100); frame.mean=84.99f; reject(frame,230);
    frame=sample(1,100); frame.mean=NAN; reject(frame,230);
    frame=sample(1,100); frame.y=INFINITY; reject(frame,230);
    reject(sample(1,1),230);
    reject(sample(1,NAN),230);
    reject(sample(1,INFINITY),230);
    run=start(); assert(iq4u_sweep_settled(&run,21,11,200,10)==-1);
    run=start(); assert(iq4u_sweep_settled(&run,22,11,200,9)==-1);
    run=start(); assert(iq4u_sweep_settled(&run,22,11,130,10)==-1);
    run=start(); assert(iq4u_sweep_settled(&run,22,11,200,UINT64_MAX)==-1);
    run=start(); assert(iq4u_sweep_settled(&run,22,10,200,10)==-1);
    run=start(); assert(iq4u_sweep_settled(&run,22,9,200,10)==-1);
    run=start(); assert(iq4u_sweep_push(&run,&frame,230)==-1);
    run=start(); assert(iq4u_sweep_cancel(&run)==-1); failed(&run);
    run=candidate(); assert(iq4u_sweep_cancel(&run)==-1); failed(&run);
    run=candidate(); assert(iq4u_sweep_settled(&run,22,12,400,12)==-1);
    run=candidate(); assert(iq4u_sweep_settled(&run,22,11,400,12)==2);
    assert(iq4u_sweep_cancel(&run)==-1); failed(&run);
    float scores[]={94.9f,95,125,125.1f};
    for (unsigned index=0; index<4; ++index) {
        run=candidate();
        assert(iq4u_sweep_settled(&run,22,11,400,12)==2);
        frame=sample(3,scores[index]); frame.step=11;
        int result=iq4u_sweep_push(&run,&frame,430);
        assert(result==(index==1 || index==2 ? IQ4U_CONFIRMED : IQ4U_FALLBACK));
        assert(iq4u_sweep_push(&run,&frame,430)==-1);
        failed(&run);
    }
    run=start();
    for (unsigned index=1; index<=2; ++index) {
        frame=sample(index,50);
        assert(iq4u_sweep_settled(&run,22,frame.step,100+100*index,frame.frame-1)==2);
        assert(iq4u_sweep_push(&run,&frame,130+100*index)==(index==1?1:-1));
    }
    failed(&run);
    puts("PASS");
    return 0;
}
