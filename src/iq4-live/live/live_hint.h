int iq4lv_hint(const struct iq4lv_frame *frame,void *work,size_t size,struct iq4af_review *out) {
    if (!out) return AF_INVALID;
    *out=(struct iq4af_review){0};
    struct iq4af_result r;
    int rc=iq4lv_process(frame,1,-1,-1,NULL,work,size,&r);
    if (rc<0) return AF_INVALID;
    out->inference_count=1;
    if (!rc) return AF_NO_TARGET;
    out->selected=r.target.side;
    out->radius=r.target.radius;
    out->x=r.sample.x;
    out->y=r.sample.y;
    out->score=r.sample.score;
    out->level=r.sample.mean;
    return AF_MORE;
}
