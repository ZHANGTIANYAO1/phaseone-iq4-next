#define main base_main
#include "check_menu_session.c"
#undef main
static void different(void *o,void *e){(void)o;(void)e;assert(0);}
static int new_idle(const void *o){(void)o;assert(0);return 0;}
int main(void){
    const struct fl_api clone=api;
    unsigned trials=0;
    for(int phase=0;phase<3;phase++)for(int field=0;field<8;field++){
        init();
        assert(ack(1)==SM_OK);
        level(4);
        if(phase){
            assert(change()==IQ4KO_SENT);
            level(0);
            if(phase==2){
                f->safe=0;
                assert(change()==IQ4KO_SENT && f->s.ui.dirty && !f->release);
                f->safe=1;
            }
        }
        struct iq42_binding b=f->b;
        struct iq42_source src=f->src;
        const struct fl_api *a=&api;
        volatile uint64_t word=f->word;
        switch(field){
            case 0:b.source=&src;break;
            case 1:b.owner=f->src.owner=&other;break;
            case 2:b.word=&word;break;
            case 3:b.key=&other;break;
            case 4:b.timer=&other;break;
            case 5:b.interpret=different;break;
            case 6:b.quiescent=new_idle;break;
            case 7:a=&clone;break;
        }
        struct iq42_session old;
        memcpy(&old,&f->s,sizeof old);
        assert(iq42_ack(&f->s,&b,a,1)==SM_OWNER);
        assert(iq42_turn(&f->s,&b,a,phase==2?IQ42_IDLE:IQ42_CHANGE,phase==2?0:f->src.stamp)==IQ4KO_BAD);
        assert(memcmp(&old,&f->s,sizeof old)==0 && !f->release && f->ack==1);
        f->src.owner=&id;
        if(!phase){assert(change()==IQ4KO_SENT);level(0);}
        if(phase==2)assert(tick()==IQ4KO_OLD);
        else assert(change()==IQ4KO_SENT);
        assert(f->up==1 && f->down==1 && f->notices==1 && !f->s.ui.dirty);
        trials++;
    }
    printf("PASS identity=%u session_bytes=%zu\n",trials,sizeof(struct iq42_session));
    return 0;
}
