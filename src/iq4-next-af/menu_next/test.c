/* Independent host assertions against the original list and proxy boundary. */
#include "menu.h"
#include "shooting_files.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "fixture.inc"

enum { ALL=61, RUN=60 };
static struct iq4n *menu;
static struct fixture f;
static unsigned char nav[0x360];
static unsigned depth,cam,net,refused,fail,fail_alloc,count_alloc,armed;
static struct fm_bool *target;
static int want;
static struct iq4n_view view(void) {
    struct iq4n_view v;
    assert(!iq4n_view(menu,&v));
    return v;
}
static int on_allocate(void *p,size_t bytes,void **o) {
    if (++count_alloc==fail_alloc) return -1;
    return allocate(p,bytes,o);
}
static int on_event(void *p,void *event) {
    assert(p==&f && !depth);
    unsigned group=event==f.camera+0x60?1:event==f.network+0x60?2:0;
    assert(group);
    if (!armed) return 0;
    ++depth;
    if (group==1) ++cam; else ++net;
    struct iq4n_result nested={.bit=19};
    if (target) {
        target->vtable->set(target,!want);
        assert(target->last_status==FMI_BUSY);
        assert(target->vtable->get(target)==want);
    }
    assert(iq4n_pump(menu,&nested)==FMI_BUSY && !nested.bit);
    assert(iq4n_observe_ncm(menu,0)==FMI_BUSY && iq4n_ready(menu,0)==FMI_BUSY);
    assert(iq4n_language(menu,0)==FMI_BUSY && iq4n_detach(menu,nav)==FMI_BUSY);
    assert(iq4n_close(&menu)==FMI_BUSY && iq4n_attach(menu,f.root,&f)==FMI_BUSY);
    ++refused;
    --depth;
    return group==fail?-1:0;
}
static struct iq4n_result pump(int status,unsigned groups) {
    struct iq4n_result r={.bit=98,.sequence=99};
    unsigned a=cam,b=net,h=refused;
    assert(iq4n_pump(menu,&r)==status);
    assert(r.notified==groups);
    if (status==FMI_ALREADY || status==IQ4D_EMPTY) assert(!r.bit && !r.sequence);
    assert(cam-a==!!(groups&1)+(fail==1) && net-b==!!(groups&2)+(fail==2));
    assert(refused-h==cam-a+net-b);
    return r;
}
static void *worker(void *p) {
    struct iq4n_result r;
    struct iq4n_view v;
    assert(iq4n_pump(p,&r)==FMI_OWNER && iq4n_view(p,&v)==FMI_OWNER);
    assert(iq4n_ready(p,0)==FMI_OWNER && iq4n_detach(p,nav)==FMI_OWNER);
    assert(!iq4n_drain(p) && iq4n_drain(p)==IQ4D_EMPTY);
    return NULL;
}
static void drain(void) {
    pthread_t t;
    assert(iq4n_drain(menu)==IQ4D_WRONG_THREAD);
    assert(!pthread_create(&t,NULL,worker,menu) && !pthread_join(t,NULL));
}
static void submit(unsigned id,int on) {
    struct iq4n_view v=view();
    assert(!v.pending_bit);
    struct fm_bool *b=v.proxies[id];
    assert(b && iq4n_row_enabled(v.items[id]));
    assert(getword(v.items[id],0x20)==(uintptr_t)b);
    unsigned events=cam+net;
    b->vtable->set(b,-1);
    assert(b->last_status && !view().pending_bit);
    b->vtable->set(b,on);
    assert(!b->last_status && view().pending_bit==FP_BIT(id));
    assert(!iq4n_row_enabled(v.items[id]) && view().requested==v.requested);
    char buf[128];
    assert(strstr(iq4n_row_label(v.items[id],buf,sizeof buf),"待生效"));
    b->vtable->set(b,!on);
    assert(b->last_status==FMI_BUSY && view().sequence==v.sequence+1);
    assert(iq4n_detach(menu,nav)==FMI_BUSY && iq4n_close(&menu)==FMI_BUSY);
    pump(IQ4D_EMPTY,0);
    assert(cam+net==events);
    target=b;want=on;
}
static void change(unsigned id,int on,unsigned stage) {
    unsigned bit=FP_BIT(id);
    struct iq4n_view v=view();
    if(stage) assert(!iq4n_fail_once(menu,bit,stage));
    submit(id,on);
    drain();
    int saved=!stage || stage==FP_FILE_TEST_DIRECTORY_SYNC;
    if (!saved) want=!on;
    unsigned expected=saved?((v.requested&~bit)|(on?bit:0)):v.requested;
    struct iq4n_result r=pump(0,(id?1:2)|v.dirty);
    target=NULL;
    assert(!r.notify_result && r.bit==bit && r.sequence==v.sequence+1);
    assert((!r.store_result)==saved && r.before==v.requested && r.after==expected);
    struct iq4n_view w=view();
    assert(!w.pending_bit && !w.dirty && w.requested==expected);
    assert(w.admitted==(w.requested&w.ready&~w.read_errors));
    assert(!!(w.warning_mask&bit)==(stage==FP_FILE_TEST_DIRECTORY_SYNC));
    if (stage) {
        char buf[128];
        assert(strstr(iq4n_row_label(w.items[id],buf,sizeof buf),saved?"同步警告":"保存失败"));
    }
    pump(FMI_ALREADY,0);
}
static void names(int lang) {
    const char *cn[]={"USB-C 以太网","","预览防抖","快门音效","照片防抖","高感降噪"};
    const char *en[]={"USB-C Ethernet","","Preview Stabilization","Shutter Sound","Photo Stabilization","High ISO Noise Reduction"};
    assert(!iq4n_language(menu,lang));
    pump(0,3);
    struct iq4n_view v=view();
    assert(!v.items[1] && !v.proxies[1]);
    for(unsigned id=0;id<6;id++) if(id!=1) {
        void *item=v.items[id];
        const char *label=lang?cn[id]:en[id];
        char full[128],buf[130];
        assert(iq4n_row_enabled(item));
        iq4n_row_label(item,full,sizeof full);
        assert(!strncmp(full,label,strlen(label)));
        if(id) assert(!strcmp(full,label));
        else assert(strstr(full,lang?"（状态未知）":" (state unknown)"));
        for(unsigned n=1;n<=strlen(full)+2;n++) {
            memset(buf,0x55,sizeof buf);
            iq4n_row_label(item,buf,n);
            assert(buf[n]==0x55 && memchr(buf,0,n));
            assert(!strcmp(buf,n>strlen(full)?full:n>strlen(label)?label:""));
        }
    }
}
static unsigned ratio(void) {return 1;}
static struct iq4d_job capture(unsigned expected) {
    const struct iq4d *s=iq4n_store(menu);
    struct iq4d_job j;
    assert(iq4d_capture(s,4853,ratio,&j));
    assert(j.token.captured_mask==expected && iq4d_dispatch(s,&j,4853)==expected);
    assert(!iq4d_dispatch(s,&j,4851));
    return j;
}
static void finish(void) {
    armed=0;
    putword(nav,0x350,(uintptr_t)view().items[4]);
    assert(iq4n_detach(menu,nav)==FMI_BUSY);
    putword(nav,0x350,0);
    assert(!iq4n_detach(menu,nav) && !view().admitted && !view().ready);
    assert(!iq4n_close(&menu) && !menu && f.allocated==f.freed);
}
static void attach(void) {
    assert(!iq4n_attach(menu,f.root,&f));
    assert(iq4n_attach(menu,f.root,&f)==FMI_ALREADY);
    assert(f.allocated-f.freed==10);
    f.owner=2;
    assert(iq4n_ready(menu,0)==FMI_OWNER);
    f.owner=1;
    armed=1;
}
int main(int argc,char **argv) {
    assert(argc==6);
    const char *cmd=argv[3];
    unsigned id=atoi(argv[4]),stage=atoi(argv[5]);
    struct fmi_native api=native_api(&f);
    api.notify=on_event;
    api.allocate=on_allocate;
    assert(!iq4n_open(argv[1],argv[2],&api,2));
    unsigned cfg=!strcmp(cmd,"locked")?1u:ALL;
    menu=iq4n_open(argv[1],argv[2],&api,cfg);
    assert(menu);
    if(!strcmp(cmd,"read")) {
        assert(view().requested==id && !view().admitted && view().read_errors==stage);
        assert(!iq4n_close(&menu));
        return 0;
    }
    if(!strcmp(cmd,"allocation")) {
        fail_alloc=id;
        assert(iq4n_attach(menu,f.root,&f)==FMI_NOMEM && f.freed==f.allocated);
    }
    attach();
    assert(iq4n_ready(menu,1)==FMI_INVALID && iq4n_ready(menu,2)==FMI_INVALID);
    assert(iq4n_language(menu,2)==FMI_INVALID && iq4n_observe_ncm(menu,3)==FMI_INVALID);
    char label[128];
    if (!strcmp(cmd,"matrix")) {
        names(0);names(1);
        assert(!iq4n_ready(menu,RUN));
        pump(0,1);
        for(unsigned i=2;i<=5;i++) if(id&FP_BIT(i)) change(i,1,0);
        assert(view().requested==(id|1u) && view().admitted==id);
        capture(id&48u);
    } else if(!strcmp(cmd,"fault")) {
        if(stage>5) {change(id,id!=0,0);stage-=5;}
        change(id,!(view().requested&FP_BIT(id)),stage);
    } else if(!strcmp(cmd,"invalid") || !strcmp(cmd,"locked")) {
        struct iq4n_view v=view();
        assert(v.read_errors==stage && !iq4n_row_enabled(v.items[id]));
        v.proxies[id]->vtable->set(v.proxies[id],1);
        assert(v.proxies[id]->last_status==FP_UNAVAILABLE && !view().pending_bit);
        assert(strstr(iq4n_row_label(v.items[id],label,sizeof label),stage?"设置无效":"不可用"));
        if(stage) {
            assert(!iq4n_ready(menu,RUN));
            pump(0,1);
            capture(0);
        } else assert(iq4n_ready(menu,RUN)==FMI_INVALID);
    } else if(!strcmp(cmd,"events")) {
        change(4,1,0);
        assert(strstr(iq4n_row_label(view().items[4],label,sizeof label),"（未就绪）"));
        assert(!iq4n_ready(menu,16) && !iq4n_observe_ncm(menu,id));
        pump(0,id?3:1);
        assert(cam==2 && net==!!id);
        struct iq4d_job j=capture(16);
        submit(3,1);
        assert(!iq4n_ready(menu,0) && !iq4d_dispatch(iq4n_store(menu),&j,4853));
        struct iq4d_job off=capture(0);
        drain();
        capture(0);
        assert(!iq4n_ready(menu,16) && !iq4d_dispatch(iq4n_store(menu),&off,4853));
        assert(!iq4n_ready(menu,0));
        assert(!pump(0,1).store_result);
        target=NULL;
        capture(0);
        assert(!iq4n_ready(menu,16));
        pump(0,1);
        struct iq4d_job stale=capture(16);
        finish();
        menu=iq4n_open(argv[1],argv[2],&api,ALL);
        assert(menu);
        attach();
        assert(!iq4n_ready(menu,RUN));
        pump(0,1);
        assert(!iq4d_dispatch(iq4n_store(menu),&stale,4853));
        capture(16);
    } else if(!strcmp(cmd,"quarantine")) {
        change(4,1,0);
        assert(!iq4n_ready(menu,RUN));
        pump(0,1);
        struct iq4d_job old=capture(16);
        if(id==1) {submit(5,1);drain();}
        else assert(!iq4n_observe_ncm(menu,1));
        fail=id;
        struct iq4n_result result=pump(FMI_NATIVE,0);
        assert(!result.store_result && result.notify_result==FMI_NATIVE);
        assert(view().quarantined && !view().ready && !view().admitted);
        assert(!iq4d_dispatch(iq4n_store(menu),&old,4853));
        capture(0);
        assert(iq4n_ready(menu,0)==FMI_FAULT && iq4n_close(&menu)==FMI_FAULT);
        assert(iq4n_detach(menu,nav)==FMI_FAULT && !view().proxies[4]);
        /* Fixture owner is faulted. No teardown contract. Child exits here. */
    } else assert(!strcmp(cmd,"allocation"));
    struct iq4n_view v=view();
    if(!v.quarantined) finish();
    printf("{\"requested\":%u,\"admitted\":%u,\"errors\":%u,\"warnings\":%u,"
           "\"submissions_checked\":%llu,\"camera\":%u,\"network\":%u,\"reentry_checks\":%u,"
           "\"quarantined\":%u}\n",v.requested,v.admitted,v.read_errors,v.warning_mask,
           (unsigned long long)v.sequence,cam,net,refused,v.quarantined);
}
