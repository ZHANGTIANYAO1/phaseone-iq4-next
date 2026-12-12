#include "score.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    unsigned width = 97, height = 97, stride = 113;
    size_t bytes = (height-1)*stride + width;
    uint8_t *gray = malloc(bytes);
    assert(gray);
    for (size_t index = 0; index < bytes; ++index) gray[index] = 12 + index % 210;
    float output = -9;
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 48, &output) == 0);
    assert(output > 2);
    output = -9;
    assert(iq4u_eye_score(gray, bytes-1, width, height, stride, 48, 48, 48, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, 96, 48, 48, 48, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 47, 48, 48, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 49, 48, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 5, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 49, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 6, (float *)gray) == -1);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 6, NULL) == -1);
    assert(iq4u_eye_score(NULL, bytes, width, height, stride, 48, 48, 6, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, 0, 0, 0, 0, 0, 6, &output) == -1);
    assert(iq4u_eye_score(gray, bytes, width, UINT32_MAX, UINT32_MAX, 48, 48, 48, &output) == -1);
    memset(gray, 140, bytes);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 48, &output) == -1);
    memset(gray, 255, bytes/2);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 48, &output) == -1);
    for (unsigned row = 0; row < height; ++row)
        memset(gray+row*stride, 100+row, width);
    assert(iq4u_eye_score(gray, bytes, width, height, stride, 48, 48, 48, &output) == -1);
    assert(output == -9);
    free(gray);
    float frame[] = {50, 108, 100};
    assert(iq4u_eye_peak(NULL,3) == -1);
    assert(iq4u_eye_peak(frame,2) == -1);
    assert(iq4u_eye_peak(frame,16) == -1);
    assert(iq4u_eye_peak(frame,3) == 1);
    frame[1] = 107.99f;
    assert(iq4u_eye_peak(frame,3) == -1);
    frame[1] = NAN;
    assert(iq4u_eye_peak(frame,3) == -1);
    frame[1] = INFINITY;
    assert(iq4u_eye_peak(frame,3) == -1);
    frame[1] = 1;
    assert(iq4u_eye_peak(frame,3) == -1);
    float curve[] = {100, 95, 150, 100, 105};
    assert(iq4u_eye_peak(curve,5) == 2);
    curve[1] = 94;
    assert(iq4u_eye_peak(curve,5) == -1);
    curve[1] = 96;
    curve[4] = 106;
    assert(iq4u_eye_peak(curve,5) == -1);
    return 0;
}
