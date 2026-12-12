#include "xf54.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"failed at %d\n",__LINE__); exit(1); } } while (0)

static struct x54_attempt trial(struct x54_ticket t,uint64_t start){
    return (struct x54_attempt){
        .ticket=t,.group={1,2,3,4},
        .half={start,start+1},.lock={start+2,start+3},
        .release={start+4,start+5},.light={start+6,start+7},
        .position={start-1,start+7},.terminal={start+8,start+9},
        .evidence=X54_HALF|X54_LOCK|X54_RELEASE|X54_LIGHT|X54_IMAGE|
                  X54_CALIBRATED|X54_BIDIRECTIONAL|X54_SETTLED
    };
}
static void expect(struct x54_gate *g,struct x54_attempt a,int code,unsigned mask){
    struct x54_result r={.eligible=15};
    CHECK(x54_admit(g,&a,&r)==code);
    CHECK(r.eligible==mask);
    for(unsigned i=0;i<X54_COUNT;i++)CHECK(r.group[i]==((mask&(1u<<i))?a.group[i]:0));
}
int main(void){
    struct x54_gate g={0};
    struct x54_observation o={1,1,7,{1,100},64,X54_YES,X54_NO,X54_YES,X54_YES,0};
    struct x54_ticket t,next;
    CHECK(x54_observe(&g,&o,&t)==X54_OK);
    expect(&g,trial(t,4),X54_FIRST,0);
    expect(&g,trial(t,14),X54_OK,15);
    expect(&g,trial(t,14),X54_ORDER,0);
    struct x54_attempt a=trial(t,24);
    a.evidence&=~X54_IMAGE;
    expect(&g,a,X54_OK,13);
    a=trial(t,34);
    a.group[X54_FOCUS]=0;
    a.position.hi--;
    expect(&g,a,X54_OK,10);
    a=trial(t,44);
    a.evidence=X54_HALF|X54_FAILURE;
    expect(&g,a,X54_OK,0);
    expect(&g,trial(t,97),X54_SPAN,0);
    o.coverage=(struct x54_span){101,120};
    CHECK(x54_observe(&g,&o,&next)==X54_OK&&next.generation==t.generation);
    expect(&g,trial(t,97),X54_OK,15);
    o.coverage=(struct x54_span){122,180};
    CHECK(x54_observe(&g,&o,&next)==X54_OK&&next.generation!=t.generation);
    expect(&g,trial(t,130),X54_STALE,0);
    expect(&g,trial(next,130),X54_FIRST,0);
    o.coverage=(struct x54_span){181,220};
    o.continuous=X54_UNKNOWN;
    CHECK(x54_observe(&g,&o,&t)==X54_DISCRETE&&!g.active);
    expect(&g,trial(next,145),X54_STALE,0);
    o.coverage=(struct x54_span){221,240};
    o.continuous=X54_YES;
    o.available=X54_UNKNOWN;
    CHECK(x54_observe(&g,&o,&t)==X54_IDENTITY&&!g.active);
    o.coverage=(struct x54_span){241,260};
    o.available=X54_YES;
    o.pip_sleep=X54_UNKNOWN;
    CHECK(x54_observe(&g,&o,&t)==X54_PIP&&!g.active);
    puts("xf54 synthetic checks passed");
    return 0;
}
