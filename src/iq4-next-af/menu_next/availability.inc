/* Private to the candidate adapter. UI owns byte 1. The worker publishes
 * all other fields after storage completes. A single acquire must describe
 * a coherent capture decision even during capability withdrawal. */
enum { READY_FIELD = 0xff00u };
static unsigned visible_ready(const struct iq4d *menu) {
    return (atomic_load_explicit(&menu->state,memory_order_acquire)>>8)&IQ4N_ALL;
}
static void replace_fields(atomic_uint *state,unsigned mask,unsigned bits) {
    unsigned old=atomic_load_explicit(state,memory_order_relaxed);
    while (!atomic_compare_exchange_strong_explicit(state,&old,(old&~mask)|bits,
                memory_order_acq_rel,memory_order_relaxed)) {}
}
static void publish(struct iq4d *menu) {
    struct iq4_settings_view v=iq4_settings_snapshot(menu->settings);
    unsigned requests=(v.requested&FP_ALL)|(menu->nr_on?IQ4D_NR:0u);
    unsigned errors=(v.read_errors&FP_ALL)|(menu->nr_invalid?IQ4D_NR:0u);
    unsigned warn=v.durability_warning || fp_file_backend_warning(&menu->nr);
    replace_fields(&menu->state,~READY_FIELD,requests|(errors<<16)|(warn<<24));
}
struct iq4d_state iq4d_snapshot(const struct iq4d *menu) {
    if (!menu) return (struct iq4d_state){0};
    unsigned raw=atomic_load_explicit(&menu->state,memory_order_acquire);
    unsigned requests=raw&IQ4N_ALL,errors=(raw>>16)&IQ4N_ALL;
    return (struct iq4d_state){requests,requests&(raw>>8)&~errors,errors,(raw>>24)!=0};
}
int iq4d_ready(struct iq4d *menu,uint32_t mask) {
    if (!menu || (mask&~(IQ4N_ALL&~1u))) return FP_INVALID;
    if (!pthread_equal(menu->ui,pthread_self())) return IQ4D_WRONG_THREAD;
    replace_fields(&menu->state,READY_FIELD,mask<<8);
    return FP_OK;
}
