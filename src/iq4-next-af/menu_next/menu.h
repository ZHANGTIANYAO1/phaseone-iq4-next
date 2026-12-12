#ifndef IQ4_NEXT_OWNER_MENU_H
#define IQ4_NEXT_OWNER_MENU_H
#include "ui_base.h"
#include "bool_proxy.h"
#include "adapter.h"

/* Offline caller contract. The UI owner opens/attaches/pumps/detaches.
 * The queue worker only calls iq4n_drain. Join workers and stop every
 * reader before detach and close. No caller may retain a dead row. */
enum { IQ4N_NR_ID=5, IQ4N_SOUND_BIT=8, IQ4N_CAMERA=1, IQ4N_NETWORK=2 };
struct iq4n;
struct iq4n_view {
    uint64_t sequence;
    uint32_t requested,admitted,read_errors,ready;
    unsigned pending_bit,dirty,warning_mask,quarantined;
    int last_store,last_refresh;
    struct fm_bool *proxies[6]; /* indexed by stable ID, 1 always NULL */
    void *items[6];
};
struct iq4n_result {
    uint64_t sequence;
    unsigned bit,before,after,notified;
    int store_result,notify_result;
};
#ifdef __cplusplus
extern "C" {
#endif
/* mode and features.v1 are independent files in separate existing directories.
 * One owner for the menu and capture service, configurable includes bit 5 for NR.
 * No USB, audio, motion or image effect is activated by saving a preference. */
struct iq4n *iq4n_open(const char *mode,const char *features,const struct fmi_native *api,
                       unsigned configurable);
int iq4n_attach(struct iq4n *,void *root,void *loader);
int iq4n_view(const struct iq4n *,struct iq4n_view *out);
/* Bits 2..5. Does not wait for storage. Withdraw before stopping a consumer. */
int iq4n_ready(struct iq4n *,unsigned mask);
int iq4n_observe_ncm(struct iq4n *,unsigned observation);
int iq4n_language(struct iq4n *,int chinese);
int iq4n_drain(struct iq4n *);
int iq4n_pump(struct iq4n *,struct iq4n_result *);
int iq4n_detach(struct iq4n *,const void *navigator);
int iq4n_close(struct iq4n **);
int iq4n_row_enabled(void *item);
const char *iq4n_row_label(void *item,char *out,unsigned capacity);
const struct iq4d *iq4n_store(const struct iq4n *);
#ifdef IQ4_SETTINGS_TESTING
int iq4n_fail_once(struct iq4n *,unsigned bit,unsigned stage);
#endif
#ifdef __cplusplus
}
#endif
#endif
