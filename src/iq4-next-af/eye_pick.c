#include "eye_pick.h"

static iq4_eye_pick_result result(int selected, iq4_eye_pick_basis basis,
                                  iq4_eye_pick_reason reason)
{
    iq4_eye_pick_result value;
    value.selected = selected;
    value.basis = basis;
    value.reason = reason;
    return value;
}

static iq4_eye_pick_result reject(iq4_eye_pick_reason reason)
{
    return result(-1, IQ4_EYE_BASIS_NONE, reason);
}

static int valid(const iq4_eye_quality *eye)
{
    if (eye->pixels_present > 1U || eye->confidence_present > 1U ||
        eye->usable > 1U) {
        return 0;
    }
    /* These ordered comparisons also reject NaN and both infinities. Do not
     * compile with finite-math-only/fast-math assumptions. */
    return !eye->confidence_present ||
        (eye->confidence >= 0.0 && eye->confidence <= 1.0);
}

static int available(const iq4_eye_quality *eye)
{
    return eye->usable && (!eye->pixels_present || eye->pixels > UINT64_C(0));
}

iq4_eye_pick_result iq4_eye_pick(const iq4_eye_quality eyes[2])
{
    int first_available;
    int second_available;
    if (eyes == 0 || !valid(&eyes[0]) || !valid(&eyes[1])) {
        return reject(IQ4_EYE_INVALID_EVIDENCE);
    }
    first_available = available(&eyes[0]);
    second_available = available(&eyes[1]);
    if (!first_available && !second_available) {
        return reject(IQ4_EYE_NO_USABLE);
    }
    if (first_available != second_available) {
        int index = first_available ? 0 : 1;
        const iq4_eye_quality *eye = &eyes[index];
        if ((eye->pixels_present && eye->pixels > UINT64_C(0)) ||
            (eye->confidence_present && eye->confidence > 0.0)) {
            return result(index, IQ4_EYE_BASIS_ONLY_USABLE, IQ4_EYE_ACCEPTED);
        }
        return reject(IQ4_EYE_NO_POSITIVE_USABLE_EVIDENCE);
    }
    if (eyes[0].pixels_present && eyes[1].pixels_present &&
        eyes[0].pixels > UINT64_C(0) && eyes[1].pixels > UINT64_C(0) &&
        eyes[0].pixels != eyes[1].pixels) {
        return result(eyes[0].pixels > eyes[1].pixels ? 0 : 1,
                      IQ4_EYE_BASIS_PIXELS, IQ4_EYE_ACCEPTED);
    }
    if (!eyes[0].confidence_present || !eyes[1].confidence_present) {
        return reject(IQ4_EYE_INSUFFICIENT_EVIDENCE);
    }
    if (eyes[0].confidence == eyes[1].confidence) {
        return reject(IQ4_EYE_AMBIGUOUS_EVIDENCE);
    }
    return result(eyes[0].confidence > eyes[1].confidence ? 0 : 1,
                  IQ4_EYE_BASIS_CONFIDENCE, IQ4_EYE_ACCEPTED);
}

const char *iq4_eye_pick_basis_name(iq4_eye_pick_basis basis)
{
    switch (basis) {
    case IQ4_EYE_BASIS_NONE: return "none";
    case IQ4_EYE_BASIS_PIXELS: return "pixels";
    case IQ4_EYE_BASIS_CONFIDENCE: return "confidence";
    case IQ4_EYE_BASIS_ONLY_USABLE: return "only_usable";
    default: return "invalid_basis";
    }
}

const char *iq4_eye_pick_reason_name(iq4_eye_pick_reason reason)
{
    switch (reason) {
    case IQ4_EYE_ACCEPTED: return "accepted";
    case IQ4_EYE_INVALID_EVIDENCE: return "invalid_eye_evidence";
    case IQ4_EYE_NO_USABLE: return "no_usable_eye";
    case IQ4_EYE_NO_POSITIVE_USABLE_EVIDENCE: return "no_positive_usable_evidence";
    case IQ4_EYE_INSUFFICIENT_EVIDENCE: return "insufficient_eye_evidence";
    case IQ4_EYE_AMBIGUOUS_EVIDENCE: return "ambiguous_eye_evidence";
    default: return "invalid_reason";
    }
}
