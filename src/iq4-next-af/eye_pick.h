#ifndef IQ4_NEXT_AF_EYE_PICK_H
#define IQ4_NEXT_AF_EYE_PICK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Independent measurements for one internal slot. No coordinates or detector.
 * All flags must be exactly 0 or 1. A present confidence must be finite 0..1.
 * Present pixels are an exact unsigned count; zero disables that slot.
 * Fields behind an absent flag are ignored. Validate signed/text/large inputs
 * before conversion: never wrap, truncate or saturate them into uint64_t.
 */
typedef struct iq4_eye_quality {
    uint64_t pixels;
    double confidence;
    unsigned int pixels_present;
    unsigned int confidence_present;
    unsigned int usable;
} iq4_eye_quality;

typedef enum iq4_eye_pick_basis {
    IQ4_EYE_BASIS_NONE = 0,
    IQ4_EYE_BASIS_PIXELS = 1,
    IQ4_EYE_BASIS_CONFIDENCE = 2,
    IQ4_EYE_BASIS_ONLY_USABLE = 3
} iq4_eye_pick_basis;

typedef enum iq4_eye_pick_reason {
    IQ4_EYE_ACCEPTED = 0,
    IQ4_EYE_INVALID_EVIDENCE = 1,
    IQ4_EYE_NO_USABLE = 2,
    IQ4_EYE_NO_POSITIVE_USABLE_EVIDENCE = 3,
    IQ4_EYE_INSUFFICIENT_EVIDENCE = 4,
    IQ4_EYE_AMBIGUOUS_EVIDENCE = 5
} iq4_eye_pick_reason;

typedef struct iq4_eye_pick_result {
    int selected; /* -1: abstain; 0/1: internal input slot, no spatial meaning */
    iq4_eye_pick_basis basis;
    iq4_eye_pick_reason reason;
} iq4_eye_pick_result;

/* Exactly two slots. NULL input returns invalid evidence. Swapping the slots
 * swaps any selected index and preserves the basis/reason. No index wins ties.
 * This function cannot establish the provenance of a confidence measurement.
 */
iq4_eye_pick_result iq4_eye_pick(const iq4_eye_quality eyes[2]);
const char *iq4_eye_pick_basis_name(iq4_eye_pick_basis basis);
const char *iq4_eye_pick_reason_name(iq4_eye_pick_reason reason);

#ifdef __cplusplus
}
#endif
#endif
