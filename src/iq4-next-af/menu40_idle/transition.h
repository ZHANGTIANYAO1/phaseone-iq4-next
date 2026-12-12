/* Included inside the owner's translation unit. invoke holds its atomic gate.
 * The source proves key-up. No pointers, clocks or synthetic releases retained. */
static int turn40(const struct iq4_turn40 *r) {
    if(!r || r->abi!=SM_ABI || r->bytes!=sizeof(*r) || !r->generation ||
       !r->serial || r->reserved || (r->phase!=IQ4_PRESS40 && r->phase!=IQ4_RELEASE40))
        return SM_INVALID;
    if(!module.menu) return SM_NOT_ATTACHED;
    if(!owner_matches(&module.native,module.owner)) return SM_OWNER;
    if(r->generation!=module.generation) return SM_GENERATION;
    int pending=fmi_photo_pending(module.menu);
    if(pending==FMI_BUSY) return SM_BUSY;
    if(pending==FMI_FAULT) return SM_QUARANTINED;
    if(pending!=FMI_OK && pending!=FMI_ALREADY) return pending;
    if(r->serial<module.turn_serial) return SM_OBSERVATION;
    if(r->phase==IQ4_PRESS40) {
        if(r->serial==module.turn_serial) return SM_ALREADY;
        if(module.turn_held || pending==FMI_OK) return SM_BUSY;
        module.turn_serial=r->serial;
        module.turn_held=1;
        return SM_OK;
    }
    if(r->serial!=module.turn_serial) return SM_OBSERVATION;
    if(!module.turn_held) return SM_ALREADY;
    /* A no-change or failed save can still have a label to repaint. */
    int rc=pending==FMI_OK ? fmi_refresh_runtime(module.menu) : FMI_ALREADY;
    if(rc==FMI_BUSY) return SM_BUSY;
    module.turn_held=0;
    return rc==FMI_FAULT ? SM_QUARANTINED : rc;
}
