/* SPDX-License-Identifier: GPL-2.0-only */
#include "clock.h"

int rc66_clock_init(struct rc66_stream *s,const struct rc66_clock *m,
                    const struct rc64_calibration *c)
{
    if (!s) return RC64_INVALID;
    s->motion.session=0;
    s->motion.head=s->motion.count=0;
    if (!m || !c) return RC64_INVALID;
    if (!m->session || !m->tick_clock_id || !m->clock_id || !m->calibration_id ||
        m->source!=c->source || m->session!=c->session ||
        m->clock_id!=c->clock_id || m->calibration_id!=c->calibration_id)
        return RC64_DOMAIN;
    if (m->origin!=RC66_SENSOR_TICK && m->origin!=RC66_HARDWARE_LATCH)
        return RC64_SAMPLE_TIME;
    if (m->verified!=1 || c->verified!=1 || !m->ns_num || !m->tick_den ||
        m->first_tick>=m->last_tick || m->anchor_tick<m->first_tick ||
        m->anchor_tick>m->last_tick || m->drift_ppb>=1000000000u ||
        c->valid_from_ns>=c->valid_to_ns || !c->count_limit || !c->max_gap_ns ||
        c->max_err_ns==UINT32_MAX || m->offset_err_ns>c->max_err_ns)
        return RC64_CALIBRATION;
    int status=rc64_motion_init(&s->motion,m->source,m->session);
    if (status) return status;
    s->map=*m;
    s->cal=*c;
    return RC64_OK;
}

/* Integer nearest ns, splitting the products so a long unwrapped timestamp
 * never needs a 128-bit division helper. The residual below one whole tick
 * denominator is at most UINT32_MAX-1. */
static int convert(const struct rc66_stream *s,const struct rc66_tick *t,
                   struct rc64_sample *out)
{
    const struct rc66_clock *m=&s->map;
    if (t->raw_tick<m->first_tick || t->raw_tick>m->last_tick)
        return RC64_CALIBRATION;
    int early=t->raw_tick<m->anchor_tick;
    uint64_t ticks=early ? m->anchor_tick-t->raw_tick : t->raw_tick-m->anchor_tick;
    uint64_t whole=ticks/m->tick_den;
    uint64_t part=(ticks%m->tick_den)*m->ns_num;
    uint64_t tail=(part+m->tick_den/2)/m->tick_den;
    if (whole>(UINT64_MAX-tail)/m->ns_num) return RC64_RANGE;
    uint64_t dt=whole*m->ns_num+tail;
    if (early ? dt>m->anchor_ns : dt>UINT64_MAX-m->anchor_ns) return RC64_RANGE;
    uint64_t at=early ? m->anchor_ns-dt : m->anchor_ns+dt;

    /* At most 0.5 ns rounding plus its fractional drift (<1 ns total).
     * Sum absolute bounds, never assume their errors cancel. */
    const uint64_t billion=1000000000;
    uint64_t error=(uint64_t)m->offset_err_ns+t->sample_err_ns+(part%m->tick_den!=0);
    error+=(dt/billion)*m->drift_ppb;
    error+=((dt%billion)*m->drift_ppb+billion-1)/billion;
    if (error>s->cal.max_err_ns) return RC64_UNCERTAIN;
    if (at<error || at>UINT64_MAX-error) return RC64_RANGE;
    if (at-error<s->cal.valid_from_ns || at+error>s->cal.valid_to_ns)
        return RC64_CALIBRATION;
    out->at_ns=at;
    out->at_err_ns=(uint32_t)error;
    return RC64_OK;
}

int rc66_clock_push(struct rc66_stream *s,const struct rc66_tick *t)
{
    if (!s || !t) return RC64_INVALID;
    if (t->kind!=RC64_SENSOR_SAMPLE) return RC64_SAMPLE_TIME;
    const struct rc66_clock *m=&s->map;
    struct rc64_motion *motion=&s->motion;
    if (!motion->session) return RC64_CALIBRATION;
    if (t->session!=m->session || t->source!=m->source || t->origin!=m->origin ||
        t->tick_clock_id!=m->tick_clock_id || t->calibration_id!=m->calibration_id)
        return RC64_DOMAIN;
    if (t->status&RC66_SATURATED) return RC64_RANGE;
    if (t->status!=RC66_INTACT) return RC64_GAP;
    for (unsigned i=0;i<3;i++) {
        int64_t n=t->counts[i], limit=s->cal.count_limit;
        /* Positive signed 16-bit full scale is one count below +32768. */
        if (n<=-limit || n>=limit || (limit==32768 && n==INT16_MAX)) return RC64_RANGE;
    }
    struct rc64_sample a={.session=t->session,.sequence=t->sequence,.raw_tick=t->raw_tick,
        .source=t->source,.kind=t->kind,.clock_id=m->clock_id,.calibration_id=m->calibration_id,
        .counts={t->counts[0],t->counts[1],t->counts[2]}};
    int status=convert(s,t,&a);
    if (status) return status;
    if (motion->count) {
        const struct rc64_sample *p=&motion->ring[(motion->head+RC64_RING-1)%RC64_RING];
        if (a.sequence<=p->sequence || a.raw_tick<=p->raw_tick || a.at_ns<=p->at_ns)
            return RC64_SAMPLE_TIME;
        uint64_t gap=a.at_ns-p->at_ns, err=(uint64_t)a.at_err_ns+p->at_err_ns;
        if (a.sequence-p->sequence!=1 || gap>s->cal.max_gap_ns || gap+err>s->cal.max_gap_ns)
            return RC64_GAP;
        if (gap<=err) return RC64_UNCERTAIN;
    }
    return rc64_motion_push(motion,&a);
}
