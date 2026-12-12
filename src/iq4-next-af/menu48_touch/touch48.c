#include "touch48.h"

int t48_bind(struct t48 *s,uint64_t gen,unsigned slop,unsigned limit){
    if(!s||s->generation||!gen||!limit)return 0;
    s->generation=gen;s->slop=slop;s->limit_ms=limit;
    return 1;
}
int t48_settled(const struct t48 *s){
    return s&&s->generation&&!s->ended&&!s->contacts&&!s->keys&&!s->active&&!s->blocked;
}
static int near_start(const struct t48 *s,const struct t48_event *e){
    int64_t dx=(int64_t)e->x-s->x,dy=(int64_t)e->y-s->y,r=s->slop;
    return dx>=-r&&dx<=r&&dy>=-r&&dy<=r;
}
int t48_step(struct t48 *s,const struct t48_event *e){
    if(!s||!e||!s->generation||s->ended||e->generation!=s->generation)return T48_NONE;
    if(e->seq&&e->seq<=s->seq)return T48_NONE;
    if(!e->seq||e->seq!=s->seq+1||e->ms<s->ms||e->kind==T48_BACK||
       e->kind==T48_LEAVE||e->kind<T48_DOWN||e->kind>T48_IDLE){
        s->ended=1;s->active=0;
        return T48_NONE;
    }
    int free_before=t48_settled(s);
    s->seq=e->seq;s->ms=e->ms;s->contacts=e->contacts;s->keys=e->keys;
    if(e->kind==T48_DOWN && free_before && !e->keys && e->bit && !(e->bit&(e->bit-1)) &&
       e->contacts==e->bit && (e->hit==T48_PHOTO||e->hit==T48_NR)){
        s->active=e->bit;s->hit=e->hit;s->start=e->ms;
        s->x=e->x;s->y=e->y;
        return T48_NONE;
    }
    int result=T48_NONE;
    if(s->active&&!e->keys&&e->ms-s->start<=s->limit_ms){
        if(e->kind==T48_IDLE&&e->contacts==s->active)return T48_NONE;
        if(e->bit==s->active&&e->hit==s->hit&&near_start(s,e)){
            if(e->kind==T48_MOVE&&e->contacts==s->active)return T48_NONE;
            if(e->kind==T48_UP&&!e->contacts)result=(int)s->hit;
        }
    }
    s->active=0;
    s->blocked=!!(s->contacts||s->keys);
    return result;
}
