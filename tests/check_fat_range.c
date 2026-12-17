#include "fat_range.h"
#include <assert.h>

static void put32(unsigned char *b, uint32_t n) {
    for (unsigned i=0;i<4;i++) b[i]=(unsigned char)(n>>(8*i));
}

static void volume(uint32_t count, unsigned spc, uint64_t expected) {
    unsigned char b[512]={0};
    struct fat89_window w={0};
    const unsigned reserved=26;
    uint32_t fat=(count+129)/128;
    uint32_t total=reserved+2*fat+count*spc;
    uint64_t bytes=(uint64_t)total*512;
    b[510]=0x55; b[511]=0xaa;
    b[12]=2; b[13]=(unsigned char)spc; b[14]=reserved; b[16]=2;
    put32(b+32,total); put32(b+36,fat); put32(b+44,2);
    assert(fat89_range(b,bytes,&w));
    assert(w.begin==reserved*512 && w.bytes==expected);
    assert(!fat89_range(b,bytes-512,&w));
    assert(!w.begin && !w.bytes);
    b[16]=1;
    assert(!fat89_range(b,bytes,&w));
    b[16]=2; b[13]=3;
    assert(!fat89_range(b,bytes,&w));
}

int main(void) {
    volume(7810351,32,31241728);
    volume(31240000,128,124960256);
    return 0;
}
