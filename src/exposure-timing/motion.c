#include "motion.h"

#define FINITE(x) __builtin_isfinite(x)
#define ABS(x) __builtin_fabs(x)
#define NS 1e-9

static uint64_t later(uint64_t a,uint64_t b) { return a>b ? a:b; }
static uint64_t earlier(uint64_t a,uint64_t b) { return a<b ? a:b; }
static int positive(double x) { return FINITE(x) && x>0; }
static int source_ok(uint32_t source) { return source==RC64_BACK || source==RC64_XF; }

static const struct rc64_sample *sample(const struct rc64_motion *m,unsigned i) {
    return &m->ring[(m->head+RC64_RING-m->count+i)%RC64_RING];
}

int rc64_motion_init(struct rc64_motion *m,uint32_t source,uint64_t session) {
    if (!m || !source_ok(source) || !session) return RC64_INVALID;
    m->session=session;
    m->source=source;
    m->head=m->count=0;
    return RC64_OK;
}

int rc64_motion_push(struct rc64_motion *m,const struct rc64_sample *s) {
    if (!m || !s || !source_ok(m->source) || !m->session) return RC64_INVALID;
    if (s->source!=m->source || s->session!=m->session) return RC64_DOMAIN;
    if (s->kind!=RC64_SENSOR_SAMPLE || !s->clock_id || !s->calibration_id ||
        s->at_err_ns==UINT32_MAX || s->at_ns<s->at_err_ns ||
        s->at_ns>UINT64_MAX-s->at_err_ns) return RC64_SAMPLE_TIME;
    if (m->count) {
        const struct rc64_sample *p=sample(m,m->count-1);
        if (p->clock_id!=s->clock_id || p->calibration_id!=s->calibration_id)
            return RC64_DOMAIN;
        if (s->at_ns<=p->at_ns || s->raw_tick<=p->raw_tick || s->sequence<=p->sequence)
            return RC64_SAMPLE_TIME;
    }
    m->ring[m->head]=*s;
    m->head=(m->head+1)%RC64_RING;
    if (m->count<RC64_RING) ++m->count;
    return RC64_OK;
}

static int calibrated(const struct rc64_calibration *c) {
    if (c->verified!=1 || !c->calibration_id || !c->clock_id ||
        c->valid_from_ns>=c->valid_to_ns || !c->count_limit ||
        !c->max_gap_ns || c->max_err_ns==UINT32_MAX ||
        !positive(c->max_error_rad) || !positive(c->rate_error_rad_s) ||
        !positive(c->max_accel_rad_s2)) return 0;
    const double *r=c->camera_from_imu;
    for (int i=0;i<3;i++) {
        if (!positive(c->scale_rad_s[i]) || !FINITE(c->bias_rad_s[i])) return 0;
        for (int j=0;j<=i;j++) {
            double dot=0;
            for (int k=0;k<3;k++) dot+=r[3*i+k]*r[3*j+k];
            if (!FINITE(dot) || ABS(dot-(i==j))>1e-6) return 0;
        }
    }
    return r[0]*(r[4]*r[8]-r[5]*r[7])-r[1]*(r[3]*r[8]-r[5]*r[6])+
           r[2]*(r[3]*r[7]-r[4]*r[6])>0;
}

static double norm(const double v[3]) {
    return __builtin_sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
}

static int rate(const struct rc64_calibration *c,const struct rc64_sample *s,
                double out[3]) {
    if (s->calibration_id!=c->calibration_id || s->clock_id!=c->clock_id)
        return RC64_DOMAIN;
    if (s->at_err_ns>c->max_err_ns) return RC64_UNCERTAIN;
    if (s->at_ns-s->at_err_ns<c->valid_from_ns ||
        s->at_ns+s->at_err_ns>c->valid_to_ns) return RC64_CALIBRATION;
    double v[3];
    for (int i=0;i<3;i++) {
        if (ABS((double)s->counts[i])>=c->count_limit) return RC64_RANGE;
        v[i]=s->counts[i]*c->scale_rad_s[i]-c->bias_rad_s[i];
    }
    for (int i=0;i<3;i++) {
        const double *r=c->camera_from_imu+3*i;
        out[i]=r[0]*v[0]+r[1]*v[1]+r[2]*v[2];
        if (!FINITE(out[i])) return RC64_RANGE;
    }
    return RC64_OK;
}

/* On one joint gyro/light interval the attitude is quadratic, light linear.
 * Three Gauss points exactly integrate all moments through degree five.
 * Weighted Welford avoids subtracting almost equal raw second moments. */
static void segment(struct rc64_prediction *p,double theta[3],
                    const double v[3],const double dv[3],double offset,double span,
                    double q,double dq,double dt) {
    static const double f[]={0.11270166537925831,0.5,0.88729833462074169};
    static const double w[]={5./18,8./18,5./18};
    for (int k=0;k<3;k++) {
        double mass=w[k]*dt*(q+f[k]*dq);
        if (mass<=0) continue;
        double frac=mass/(p->light_s+mass), d[3];
        for (int i=0;i<3;i++) {
            d[i]=theta[i]+dt*f[k]*(v[i]+(offset+0.5*span*f[k])*dv[i])-p->mean_rad[i];
            p->mean_rad[i]+=frac*d[i];
            for (int j=0;j<=i;j++) p->cov_rad2[3*i+j]+=p->light_s*frac*d[i]*d[j];
        }
        p->light_s+=mass;
    }
    for (int i=0;i<3;i++) theta[i]+=dt*(v[i]+(offset+0.5*span)*dv[i]);
}

int rc64_motion_predict(const struct rc64_motion *m,const struct rc64_window *w,
                        const struct rc64_calibration *c,struct rc64_prediction *out) {
    if (!out) return RC64_INVALID;
    *out=(struct rc64_prediction){0};
    if (!w || !m || !c || !w->capture_id || !m->session || !source_ok(m->source))
        return RC64_INVALID;
    if (w->kind!=RC64_ROW_OPTICAL || w->begin_ns>=w->end_ns ||
        w->knots<2 || w->knots>RC64_KNOTS) return RC64_WINDOW_TIME;
    if (m->source!=w->source || m->source!=c->source ||
        m->session!=w->session || m->session!=c->session ||
        w->clock_id!=c->clock_id || w->calibration_id!=c->calibration_id)
        return RC64_DOMAIN;
    if (!calibrated(c)) return RC64_CALIBRATION;

    const struct rc64_light *l=w->light;
    unsigned last=w->knots-1;
    double variation=l[0].level+l[last].level;
    for (unsigned k=0;k<=last;k++) {
        if (!FINITE(l[k].level) || l[k].level<0 || l[k].level>1) return RC64_WINDOW_TIME;
        if (k) {
            if (l[k].at_ns<=l[k-1].at_ns || !(l[k].level+l[k-1].level>0))
                return RC64_WINDOW_TIME;
            variation+=ABS(l[k].level-l[k-1].level);
        }
    }
    uint64_t a=later(w->begin_ns,l[0].at_ns), b=earlier(w->end_ns,l[last].at_ns);
    if (b<=a) return RC64_WINDOW_TIME;
    uint64_t e=later(w->light_err_ns,later(w->begin_err_ns,w->end_err_ns));
    if (e>c->max_err_ns || a<e || b>UINT64_MAX-e || b-a<=2*e) return RC64_UNCERTAIN;

    /* Only the closest robust brackets are relevant. Camera movement during
     * earlier AFr recomposition contributes no integrated angle or weight. */
    unsigned lo=m->count,hi=m->count,inside=0;
    for (unsigned i=0;i<m->count;i++) {
        const struct rc64_sample *s=sample(m,i);
        if (s->at_ns-s->at_err_ns>=a+e && s->at_ns+s->at_err_ns<=b-e) ++inside;
        if (s->at_ns+s->at_err_ns<=a-e) lo=i;
        if (s->at_ns-s->at_err_ns>=b+e) { hi=i; break; }
    }
    if (hi==m->count || lo>=hi || inside<2) return RC64_COVERAGE;
    const struct rc64_sample *left=sample(m,lo);
    double v[3], theta[3]={0};
    int rc=rate(c,left,v);
    if (rc) return rc;
    double peak=norm(v), step=0;
    struct rc64_prediction p={.session=m->session,.capture_id=w->capture_id,
        .begin_ns=a,.end_ns=b,.frame=RC64_CAMERA_X_RIGHT_Y_DOWN_Z_FORWARD,
        .source=m->source,.clock_id=c->clock_id,.calibration_id=c->calibration_id,
        .samples=hi-lo+1,.coverage_begin_ns=left->at_ns+left->at_err_ns};
    unsigned k=0;
    for (unsigned i=lo+1;i<=hi;i++) {
        const struct rc64_sample *right=sample(m,i);
        double next[3],dv[3];
        rc=rate(c,right,next);
        if (rc) return rc;
        uint64_t gap=right->at_ns-left->at_ns;
        uint64_t uncertainty=(uint64_t)left->at_err_ns+right->at_err_ns;
        if (right->sequence-left->sequence!=1 || gap>c->max_gap_ns ||
            gap+uncertainty>c->max_gap_ns) return RC64_GAP;
        if (gap<=uncertainty) return RC64_UNCERTAIN;
        for (int j=0;j<3;j++) dv[j]=next[j]-v[j];
        if (norm(dv)>c->max_accel_rad_s2*((gap+uncertainty)*NS)+2*c->rate_error_rad_s)
            return RC64_UNCERTAIN;
        double speed=norm(next), halfgap=(0.5*gap+later(left->at_err_ns,right->at_err_ns))*NS;
        if (speed>peak) peak=speed;
        if (halfgap>step) step=halfgap;

        uint64_t t=later(a,left->at_ns), stop=earlier(b,right->at_ns);
        while (t<stop) {
            while (k<last && l[k+1].at_ns<=t) ++k;
            uint64_t u=earlier(stop,l[k+1].at_ns);
            double slope=(l[k+1].level-l[k].level)/(l[k+1].at_ns-l[k].at_ns);
            segment(&p,theta,v,dv,(double)(t-left->at_ns)/gap,(double)(u-t)/gap,
                    l[k].level+slope*(t-l[k].at_ns),slope*(u-t),(u-t)*NS);
            t=u;
        }
        left=right;
        for (int j=0;j<3;j++) v[j]=next[j];
    }
    p.coverage_end_ns=left->at_ns-left->at_err_ns;

    /* Model error estimate, not an empirical confidence interval. Bound the
     * influence of curve offset by its total variation, including both edges. */
    double duration=(b-a)*NS, rate_err=c->rate_error_rad_s+c->max_accel_rad_s2*step;
    double angle=(duration+2*e*NS)*(peak+rate_err);
    double mass_err=((double)w->begin_err_ns+w->end_err_ns+variation*w->light_err_ns)*NS;
    if (!positive(p.light_s) || mass_err>=p.light_s || angle>0.05) return RC64_UNCERTAIN;
    p.error_rad=duration*rate_err+(peak+rate_err)*e*NS+angle*angle+
                2*angle*mass_err/(p.light_s-mass_err);
    if (!FINITE(p.error_rad) || p.error_rad>c->max_error_rad) return RC64_UNCERTAIN;
    for (int i=0;i<3;i++) {
        if (!FINITE(p.mean_rad[i])) return RC64_RANGE;
        for (int j=0;j<=i;j++) {
            double cov=p.cov_rad2[3*i+j]/p.light_s;
            if (!FINITE(cov)) return RC64_RANGE;
            p.cov_rad2[3*j+i]=p.cov_rad2[3*i+j]=cov;
        }
    }
    *out=p;
    return RC64_OK;
}
