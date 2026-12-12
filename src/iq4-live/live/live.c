#define IQ4AF_CONSENSUS 1
#include "eye_consensus.h"
#include "portrait.h"
#include "../detector/detector.h"
#include "../eye/score.h"
#include <math.h>
#include <string.h>

enum { EDGE = 320, MAX_FACES = 64, MAX_WINDOW = 97 };
struct face { float x, y, w, h, probability, px[2], py[2]; };
struct storage {
    float output[IQ4U_OUTPUT_FLOATS];
    struct face faces[MAX_FACES];
};
#define HEAD ((sizeof(struct storage)+15u)&~(size_t)15)

#include "live_gate.h"
static unsigned min_u(unsigned a, unsigned b) { return a < b ? a : b; }
static unsigned max_u(unsigned a, unsigned b) { return a > b ? a : b; }

static float dist2(float x, float y) { return x*x+y*y; }
static int inside(float x, float y, unsigned r, unsigned w, unsigned h) {
    return x>=r && y>=r && x<(float)(w-r)-.5f && y<(float)(h-r)-.5f;
}
static float smaller(float a,float b) { return a < b ? a : b; }
static float larger(float a,float b) { return a > b ? a : b; }
static int overlaps(const struct face *a,const struct face *b) {
    float w=smaller(a->x+a->w,b->x+b->w)-larger(a->x,b->x);
    float h=smaller(a->y+a->h,b->y+b->h)-larger(a->y,b->y);
    return w>0 && h>0 && w*h>.30f*(a->w*a->h+b->w*b->h-w*h);
}

/* Select in confidence order. Saturated proposal capacity means ambiguity. */
static int eligible_vote(const struct face *a, unsigned r, unsigned w, unsigned h) {
    const float dx=a->px[0]-a->px[1], dy=a->py[0]-a->py[1], d2=dx*dx+dy*dy;
    const float near=.22f*a->w, far=.7f*a->w;
    if (!(d2>=18.f*18.f && d2>=near*near && d2<=far*far && dy*dy<=.45f*.45f*d2)) return 0;
    for (unsigned z=0;z<2;++z)
        if (!(inside(a->px[z],a->py[z],r,w,h) &&
              a->px[z]>a->x && a->px[z]<a->x+a->w &&
              a->py[z]>a->y+.08f*a->h && a->py[z]<a->y+.68f*a->h)) return 0;
    return 1;
}

static int select_eye(const struct iq4lv_frame *f, struct storage *s, unsigned ref,
                      unsigned mode, int tx, int ty, struct iq4u_target *target) {
    unsigned count=0;
    const float *p=s->output;
    for (unsigned stride=8;stride<=32;stride*=2) {
        unsigned side=EDGE/stride,n=side*side;
        float step=stride*(ref/(float)EDGE);
        for (unsigned j=0;j<n;++j) {
            #if defined(__aarch64__) && defined(__ARM_NEON)
            if (!(j&7) && j+8<=n && iq4af_empty8(p+j,n)) { j+=7; continue; }
            #endif
            float cls=p[j], obj=p[n+j];
            if (!(cls>=0 && cls<=1 && obj>=0 && obj<=1)) return 0;
            if (cls*obj<.86f*.86f) continue;
            const float *box=p+2*n+4*j,*k=p+6*n+10*j;
            for (unsigned z=0;z<4;++z)
                if (!(box[z]>=-64 && box[z]<=64 && k[z]>=-64 && k[z]<=64)) return 0;
            float x=j%side,y=j/side;
            if (box[2]>6 || box[3]>6) return 0;
            struct face a;
            a.w=expf(box[2])*step;
            a.h=expf(box[3])*step;
            if (smaller(a.w,a.h)<.1f*ref) continue;
            a.x=(x+box[0])*step-a.w*.5f;
            a.y=(y+box[1])*step-a.h*.5f;
            a.probability=sqrtf(cls*obj);
            unsigned swap=k[0]>k[2];
            for (unsigned z=0;z<2;++z) {
                a.px[z]=(x+k[2*(z^swap)])*step;
                a.py[z]=(y+k[2*(z^swap)+1])*step;
            }
            if (count==MAX_FACES) return 0;
            unsigned pos=count++;
            while (pos && s->faces[pos-1].probability<a.probability) {
                s->faces[pos]=s->faces[pos-1];
                --pos;
            }
            s->faces[pos]=a;
        }
        p+=16*n;
    }
    unsigned found=0,kept=0,owner=MAX_FACES;
    struct iq4af_evidence agreement = {0};
    struct iq4u_target out={0};
    for (unsigned i=0;i<count;++i) {
        struct face a=s->faces[i];
        unsigned n=0;
        while (n<kept && !overlaps(&a,&s->faces[n])) ++n;
        if (n!=kept) {
            if (n==owner) {
                /* No arbitrary primary on a tied maximum. An out-of-frame
                 * or anatomically inconsistent proposal cannot cast a vote. */
                if (a.probability==out.confidence) return 0;
                if (eligible_vote(&a,out.radius,f->width,f->height))
                    iq4af_add(&agreement,out.x,out.y,a.px,a.py);
            }
            continue;
        }
        s->faces[kept++]=a;
        if (tx>=0 && !(tx>=a.x && tx<a.x+a.w && ty>=a.y && ty<a.y+a.h)) continue;
        float d=sqrtf(dist2(a.px[0]-a.px[1],a.py[0]-a.py[1]));
        if (!(d>=18 && d>=.22f*a.w && d<=.7f*a.w &&
              fabsf(a.py[0]-a.py[1])<=.45f*d)) continue;
        unsigned r=min_u(48,max_u(6,(unsigned)(d*.21f+.5f)));
        int ok=1;
        for (unsigned z=0;z<2;++z)
            ok &= inside(a.px[z],a.py[z],r,f->width,f->height) && a.px[z]>a.x &&
                  a.px[z]<a.x+a.w && a.py[z]>a.y+.08f*a.h && a.py[z]<a.y+.68f*a.h;
        if (!ok) continue;
        if (found++) return 0;
        if (mode==IQ4U_EYE_AUTO) owner=kept-1;
        unsigned which=mode;
        out=(struct iq4u_target){{a.px[0],a.px[1]},{a.py[0],a.py[1]},a.probability,
                                which,r,f->width,f->height};
    }
    if (found && mode==IQ4U_EYE_AUTO) {
        out.side=iq4af_choose(&agreement,out.radius);
        if (!out.side) return 0;
        /* NMS finished. Reuse retired candidate memory for diagnostics. */
        memcpy(s->faces,&agreement,sizeof agreement);
    }
    if (found) *target=out;
    return (int)found;
}

size_t iq4lv_workspace_bytes(void) { return HEAD+iq4lv_network_bytes(); }

#include "eye_structure.h"
#include "motion_structure.h"
static int legal_input(const struct iq4lv_frame *f,unsigned mode,int tx,int ty,
                       void *workspace,size_t bytes) {
    if (mode>IQ4U_EYE_AUTO || !live_valid(f) || !workspace || ((uintptr_t)workspace&15) ||
        bytes<iq4lv_workspace_bytes() || bytes>UINTPTR_MAX-(uintptr_t)workspace ||
        ((uintptr_t)workspace<(uintptr_t)f->rgb+f->bytes &&
         (uintptr_t)f->rgb<(uintptr_t)workspace+bytes) ||
        !((tx==-1 && ty==-1) || ((unsigned)tx<f->width && (unsigned)ty<f->height))) return 0;
    return 1;
}

int iq4lv_locate(const struct iq4lv_frame *f, unsigned mode, int tx, int ty,
                void *workspace, size_t bytes, struct iq4u_target *target) {
    if (!target) return -1;
    *target=(struct iq4u_target){0};
    if (!mode) return 0;
    if (!legal_input(f,mode,tx,ty,workspace,bytes)) return -1;
    struct storage *s=workspace;
    unsigned ref=1024;
    if (!iq4lv_network(f,(uint8_t *)workspace+HEAD,bytes-HEAD,s->output)) return -1;
    return select_eye(f,s,ref,mode,tx,ty,target);
}

int iq4lv_measure(const struct iq4lv_frame *f, const struct iq4u_target *anchor,
                 const struct iq4u_target *current, struct iq4u_eye_sample *sample, struct eye_layout *layout,
                 unsigned *color,const struct eye_layout *seed,const struct eye_layout *peak,
                 unsigned anchor_color,int returning) {
    if (!sample) return -1;
    sample->score=0;
    if (!live_valid(f) || !anchor || !current || anchor->side!=current->side ||
        anchor->side<1 || anchor->side>2 || anchor->radius<6 || anchor->radius>48 ||
        f->width!=anchor->width || f->height!=anchor->height ||
        f->width!=current->width || f->height!=current->height) return -1;
    unsigned r=anchor->radius, d=2*r+1, slot=anchor->side-1;
    for (unsigned z=0;z<2;++z)
        if (!inside(anchor->x[z],anchor->y[z],r,f->width,f->height) ||
            !(dist2(current->x[z]-anchor->x[z],current->y[z]-anchor->y[z])<=.36f*r*r))
            return -1;
    unsigned left=(unsigned)(anchor->x[slot]+.5f)-r, top=(unsigned)(anchor->y[slot]+.5f)-r;
    if (left>f->width || top>f->height || d>f->width-left || d>f->height-top) return -1;
    *color=color_distance(f,left+r,top+r);
    if (seed && (*color>anchor_color+1536u || anchor_color>*color+1536u)) return -1;
    uint8_t gray[MAX_WINDOW*MAX_WINDOW];
    unsigned sum=0;
    for (unsigned y=0;y<d;++y) {
        const uint8_t *p=f->rgb+(size_t)(top+y)*f->stride+left*3;
        for (unsigned x=0;x<d;++x,p+=3)
            sum+=(gray[y*d+x]=(9798u*p[0]+19235u*p[1]+3735u*p[2]+16384u)>>15);
    }
    /* A uniform core can still have strong artificial border edges.
     * Reuse the selected gray samples. No second window or frame read. */
    const uint8_t *center=gray+r*d+r;
    const int line=(int)d;
    if (center[0]==center[-2] && center[0]==center[2] &&
        center[0]==center[-2*line] && center[0]==center[2*line]) return -1;
    eye_layout_read(layout,gray,d);
    if (seed && !unchanged(seed,peak,layout,returning)) {
        if (!returning || !unchanged(seed,peak,layout,0) ||
            !correlated(peak->wide,layout->wide,49) || !close_return(gray,d,peak)) return -1;
    }
    if (iq4u_eye_score(gray,d*d,d,d,d,r,r,r,&sample->score)) return -1;
    sample->x=current->x[slot];
    sample->y=current->y[slot];
    sample->radius=r;
    sample->side=anchor->side;
    sample->mean=(float)sum/(d*d);
    return 0;
}

/* Appended to a private copy of the existing portrait translation unit.
 * Controls are off or auto. An accepted target can anchor one static sweep.
 * Continue only on a fresh, qualified frame in the same view and session.
 */
#include "eye_consensus.h"

struct iq4af_result {
    struct iq4u_target target;
    struct iq4u_eye_sample sample;
    struct iq4af_evidence evidence;
    struct eye_layout layout;
    unsigned color;
};

int iq4lv_process(const struct iq4lv_frame *frame, unsigned enabled,
                int tx, int ty, const struct iq4u_target *anchor,
                void *work, size_t bytes, struct iq4af_result *out) {
    if (!out) return -1;
    *out = (struct iq4af_result){0};
    if (!enabled) return 0;
    if (enabled != 1 || (anchor && (anchor->side < 1 || anchor->side > 2))) return -1;
    struct iq4u_target target;
    int rc = iq4lv_locate(frame, anchor ? anchor->side : IQ4U_EYE_AUTO,
                          tx, ty, work, bytes, &target);
#ifdef IQ4AF_CONSENSUS
    if (rc == 1 && !anchor) memcpy(&out->evidence, ((struct storage *)work)->faces, sizeof out->evidence);
#endif
    if (rc != 1) return rc;
    struct iq4u_eye_sample sample = {0};
    if (iq4lv_measure(frame, anchor ? anchor : &target, &target, &sample, &out->layout,&out->color,NULL,NULL,0,0)) return 0;
    out->target = target;
    out->sample = sample;
    return 1;
}



/* Include after the pinned private single-inference portrait translation unit.
 * The IQ4U sweep remains the independent peak and return-score validator. */
#include "eye_series.h"
#include <string.h>

struct iq4lv_run {
    struct iq4u_sweep sweep;
    struct iq4u_target anchor;
    uint64_t clock,view,subject,age,last_submission,last_frame;
    unsigned inferences;
    struct eye_layout seed,peak;
    float best;
    unsigned color;
};

size_t iq4lv_state_bytes(void) { return sizeof(struct iq4lv_run); }

static int series_stop(struct iq4lv_run *r,struct iq4af_review *out,int why) {
    if (out) {
        *out=(struct iq4af_review){0};
        if (r) out->inference_count=r->inferences;
    }
    if (r) memset(r,0,sizeof *r);
    return why;
}

int iq4lv_abort(struct iq4lv_run *run,struct iq4af_review *out) {
    return series_stop(run,out,AF_ABORTED);
}

static int observed(const struct iq4af_observation *m) {
    return m && m->qualified==1 && m->session && m->clock && m->view && m->subject &&
           m->captured<m->exposed && m->exposed<=m->submitted && m->submitted<=INT64_MAX;
}

static uint64_t ceil_us(uint64_t ns) { return ns/1000u+(ns%1000u!=0); }

static void series_output(struct iq4lv_run *r,struct iq4af_review *out,
                          const struct iq4u_eye_sample *s,int state) {
    out->frame=r->last_frame;
    out->x=s->x;
    out->y=s->y;
    out->score=s->score;
    out->level=s->mean;
    out->used=r->sweep.used;
    out->selected=r->anchor.side;
    out->radius=r->anchor.radius;
    out->returned=state==AF_VERIFIED;
    out->peak_step=(state==AF_RETURN || state==AF_VERIFIED) ? r->sweep.peak_step : 0;
    out->inference_count=r->inferences;
}

int iq4lv_start(struct iq4lv_run *r,const struct iq4af_observation *m,
                 unsigned enabled,unsigned count,int direction,uint64_t age,
                 const struct iq4lv_frame *image,void *scratch,size_t size,
                 struct iq4af_review *out) {
    if (r) memset(r,0,sizeof *r);
    if (!r || !out) return series_stop(r,out,AF_INVALID);
    *out=(struct iq4af_review){0};
    if (!enabled) return AF_OFF;
    if (enabled!=1 || count<3 || count>15 || (direction!=1 && direction!=-1) ||
        age<1000 || age>INT64_MAX || !m || m->ordinal!=0)
        return series_stop(r,out,AF_INVALID);
    if (!observed(m) || m->submitted-m->captured>age)
        return series_stop(r,out,AF_TIME);
    struct iq4af_result result;
    int rc=iq4lv_process(image,1,-1,-1,NULL,scratch,size,&result);
    /* With this pinned locator a negative return is an input/layout
     * rejection. A valid frame with no target still ran the network. */
    if (rc>=0) ++r->inferences;
    if (rc!=1) return series_stop(r,out,rc<0?AF_INVALID:AF_NO_TARGET);
    r->anchor=result.target;
    r->seed=result.layout;
    r->color=result.color;
    r->clock=m->clock;
    r->view=m->view;
    r->subject=m->subject;
    r->age=age;
    r->last_submission=m->submitted;
    r->last_frame=m->frame;
    if (iq4u_sweep_begin(&r->sweep,m->session,r->anchor.side,r->anchor.radius,
                        count,direction,age/1000u)!=IQ4U_WAIT_SETTLE)
        return series_stop(r,out,AF_INVALID);
    series_output(r,out,&result.sample,AF_MORE);
    return AF_MORE;
}

int iq4lv_submit(struct iq4lv_run *r,const struct iq4af_observation *m,
                  const struct iq4lv_frame *image,void *scratch,size_t size,
                  struct iq4af_review *out) {
    if (!r || !out || !m || !r->sweep.series ||
        (r->sweep.state!=IQ4U_WAIT_SETTLE && r->sweep.state!=IQ4U_CHECK_PEAK))
        return series_stop(r,out,AF_INVALID);
    *out=(struct iq4af_review){0};
    if (m->session!=r->sweep.series || m->clock!=r->clock ||
        m->view!=r->view || m->subject!=r->subject)
        return series_stop(r,out,AF_BINDING);
    if (m->ordinal!=r->sweep.used+1 || m->floor_frame<r->last_frame ||
        m->floor_frame==UINT64_MAX || m->frame!=m->floor_frame+1)
        return series_stop(r,out,AF_ORDER);
    if (!observed(m) || !(r->last_submission<m->move && m->move<m->settled_lo &&
          m->settled_lo<=m->settled_hi && m->settled_hi<m->captured &&
          m->submitted-m->settled_lo<=r->age))
        return series_stop(r,out,AF_TIME);
    /* Use outer bounds for age, and require strict separation even after
     * conversion to the legacy integer microsecond interface. */
    const uint64_t settled=m->settled_lo/1000u, capture=m->captured/1000u,
                   submit=ceil_us(m->submitted);
    if (capture<=ceil_us(m->settled_hi) || settled<=ceil_us(r->last_submission) ||
        submit-settled>r->sweep.max_age_us) return series_stop(r,out,AF_TIME);
    const int returning=r->sweep.state==IQ4U_CHECK_PEAK;
    if (returning && m->position!=r->sweep.peak_step)
        return series_stop(r,out,AF_WRONG_RETURN);
    if (iq4u_sweep_settled(&r->sweep,m->session,m->position,settled,m->floor_frame)!=IQ4U_WAIT_SAMPLE)
        return series_stop(r,out,AF_ORDER);
    struct iq4af_result result={0};
    const struct iq4u_target *a=&r->anchor;
    if (!legal_input(image,a->side,-1,-1,scratch,size))
        return series_stop(r,out,AF_INVALID);
    if (iq4lv_measure(image,a,a,&result.sample,&result.layout,&result.color,
                      &r->seed,&r->peak,r->color,returning))
        return series_stop(r,out,AF_NO_TARGET);
    int rc=iq4lv_locate(image,a->side,-1,-1,scratch,size,&result.target);
    if (rc>=0) ++r->inferences;
    if (rc!=1) return series_stop(r,out,rc<0?AF_INVALID:AF_NO_TARGET);
    struct iq4u_eye_sample *s=&result.sample;
    const struct iq4u_target *t=&result.target;
    if (t->side!=a->side || t->width!=a->width || t->height!=a->height)
        return series_stop(r,out,AF_NO_TARGET);
    for (unsigned z=0;z<2;++z)
        if (!(dist2(t->x[z]-a->x[z],t->y[z]-a->y[z])<=.36f*a->radius*a->radius))
            return series_stop(r,out,AF_NO_TARGET);
    s->x=t->x[a->side-1];
    s->y=t->y[a->side-1];
    if (!returning && (!r->sweep.used || s->score>r->best)) {
        r->best=s->score;
        r->peak=result.layout;
    }
    s->series=m->session;
    s->frame=m->frame;
    s->step=m->position;
    s->captured_us=capture;
    int status=iq4u_sweep_push(&r->sweep,s,submit);
    int expected=returning?IQ4U_CONFIRMED:
        (m->ordinal==r->sweep.count?IQ4U_CHECK_PEAK:IQ4U_WAIT_SETTLE);
    if (status!=expected) return series_stop(r,out,AF_REJECTED);
    r->last_submission=m->submitted;
    r->last_frame=m->frame;
    series_output(r,out,s,status);
    if (status==IQ4U_CONFIRMED) memset(r,0,sizeof *r);
    return status;
}

#include "live_hint.h"
