#ifndef IQ4_TEST_MODULE_H
#define IQ4_TEST_MODULE_H
/* In-process test interface for the host model. No loader or device bindings. */
#include <stdint.h>
#define FL_MAGIC UINT64_C(0x0031524c46345149)
#define FL_ABI 1u
#define SM_ABI 2u
/* Only the synthetic acknowledgement path used by the host tests. */
#define SM_ACK_NCM 0x534d0204u
enum sm_ncm_observation {
    SM_NCM_UNKNOWN, SM_NCM_VERIFIED_NETWORK_ACTIVE, SM_NCM_VERIFIED_STOCK
};
struct sm_ncm_ack_v2 {
    uint32_t abi,bytes;
    uint64_t generation,observation_sequence;
    uint32_t observation,reserved;
};
typedef uintptr_t (*fl_invoke)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,
                               uintptr_t,uintptr_t,uintptr_t,uintptr_t);
struct fl_api { uint64_t magic; uint32_t abi,bytes; fl_invoke invoke; };
enum sm_error {
    SM_OK=0,SM_ALREADY=1,SM_INVALID=-120,SM_BUSY=-121,SM_OWNER=-122,
    SM_GENERATION=-123,SM_NOT_ATTACHED=-124,SM_QUARANTINED=-125,
    SM_CREATE=-126,SM_UNAVAILABLE=-127,SM_PROFILE=-128,SM_OBSERVATION=-129
};
#endif
