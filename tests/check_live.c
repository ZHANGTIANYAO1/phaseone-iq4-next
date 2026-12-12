#include "iq4lv.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    static const uint8_t blank[1024*764*3]={0};
    struct iq4lv_frame frame={blank,sizeof blank,1024,764,3072};
    struct iq4af_review result={0};
    size_t bytes=iq4lv_workspace_bytes();
    void *base=malloc(bytes+15);
    if (!base || !bytes) return 1;
    void *work=(void *)(((uintptr_t)base+15)&~(uintptr_t)15);
    int status=iq4lv_hint(&frame,work,bytes,&result);
    int ok=(status==AF_NO_TARGET && result.inference_count==1);
    frame.bytes--;
    ok=ok && iq4lv_hint(&frame,work,bytes,&result)==AF_INVALID && !result.inference_count;
    free(base);
    if (!ok) return 1;
    printf("Synthetic RGB: no target on blank input, truncated frame rejected. Workspace %zu bytes.\n",bytes);
    return 0;
}
