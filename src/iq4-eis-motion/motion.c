#include "motion.h"
#include <limits.h>
#include <math.h>

static int unit(const double in[4], double q[4]) {
    double largest=0;
    for (unsigned i=0;i<4;++i) {
        if (!isfinite(in[i])) return -1;
        if (fabs(in[i])>largest) largest=fabs(in[i]);
    }
    if (largest==0) return -1;
    double sum=0;
    for (unsigned i=0;i<4;++i) {q[i]=in[i]/largest;sum+=q[i]*q[i];}
    double norm=sqrt(sum);
    for (unsigned i=0;i<4;++i) q[i]/=norm;
    return 0;
}

int em_integrate_body_rate(double q[4], const double rate[3], double dt) {
    if (!q || !rate || !isfinite(dt) || dt<=0) return -1;
    double a[4];if (unit(q,a)) return -1;
    for (unsigned i=0;i<3;++i) if (!isfinite(rate[i])) return -1;
    double speed=hypot(rate[0],hypot(rate[1],rate[2]));
    double angle=speed*dt;
    if (!isfinite(angle)) return -1;
    if (speed==0) {for(unsigned i=0;i<4;++i)q[i]=a[i];return 0;}
    double s=sin(angle/2),b[4]={cos(angle/2),rate[0]/speed*s,
                             rate[1]/speed*s,rate[2]/speed*s};
    double r[4]={a[0]*b[0]-a[1]*b[1]-a[2]*b[2]-a[3]*b[3],
                 a[0]*b[1]+a[1]*b[0]+a[2]*b[3]-a[3]*b[2],
                 a[0]*b[2]-a[1]*b[3]+a[2]*b[0]+a[3]*b[1],
                 a[0]*b[3]+a[1]*b[2]-a[2]*b[1]+a[3]*b[0]},out[4];
    if (unit(r,out)) return -1;
    for (unsigned i=0;i<4;++i) q[i]=out[i];
    return 0;
}

int em_slerp(const double from[4], const double to[4],double t,double result[4]) {
    if (!from || !to || !result || !isfinite(t) || t<0 || t>1) return -1;
    double a[4],b[4],r[4],out[4];
    if (unit(from,a) || unit(to,b)) return -1;
    double dot=0;for(unsigned i=0;i<4;++i)dot+=a[i]*b[i];
    if (dot<0) {dot=-dot;for(unsigned i=0;i<4;++i)b[i]=-b[i];}
    if (dot>1)dot=1;
    double wa=1-t,wb=t;
    if (dot<0.9995) {
        double angle=acos(dot),den=sin(angle);
        wa=sin((1-t)*angle)/den;wb=sin(t*angle)/den;
    }
    for(unsigned i=0;i<4;++i)r[i]=wa*a[i]+wb*b[i];
    if(unit(r,out))return -1;
    for(unsigned i=0;i<4;++i)result[i]=out[i];
    return 0;
}

static void rotation(const double q[4],double r[9]) {
    double w=q[0],x=q[1],y=q[2],z=q[3];
    double m[9]={1-2*(y*y+z*z),2*(x*y-w*z),2*(x*z+w*y),
                 2*(x*y+w*z),1-2*(x*x+z*z),2*(y*z-w*x),
                 2*(x*z-w*y),2*(y*z+w*x),1-2*(x*x+y*y)};
    for(unsigned i=0;i<9;++i)r[i]=m[i];
}

static void multiply(const double a[9],const double b[9],double c[9]) {
    for(unsigned y=0;y<3;++y)for(unsigned x=0;x<3;++x) {
        double v=0;for(unsigned k=0;k<3;++k)v+=a[y*3+k]*b[k*3+x];
        c[y*3+x]=v;
    }
}

int em_inverse_homography(const double source[4],const double target[4],
                          double fx,double fy,double cx,double cy,double zoom,
                          double result[9]) {
    if(!source || !target || !result || !isfinite(fx) || !isfinite(fy) ||
       !isfinite(cx) || !isfinite(cy) || !isfinite(zoom) ||
       fx<=0 || fy<=0 || zoom<=0)return -1;
    double s[4],t[4],rs[9],rt[9],transpose[9],relative[9],temp[9],out[9];
    if(unit(source,s) || unit(target,t))return -1;
    rotation(s,rs);rotation(t,rt);
    for(unsigned y=0;y<3;++y)for(unsigned x=0;x<3;++x)transpose[y*3+x]=rs[x*3+y];
    multiply(transpose,rt,relative);
    double zfx=fx*zoom,zfy=fy*zoom;
    if(!isfinite(zfx) || !isfinite(zfy) || zfx<=0 || zfy<=0)return -1;
    double k[9]={fx,0,cx,0,fy,cy,0,0,1};
    double ki[9]={1/zfx,0,-cx/zfx,0,1/zfy,-cy/zfy,0,0,1};
    multiply(relative,ki,temp);multiply(k,temp,out);
    for(unsigned i=0;i<9;++i)if(!isfinite(out[i]))return -1;
    for(unsigned i=0;i<9;++i)result[i]=out[i];
    return 0;
}

int em_pack_homography(const double h[9],int32_t packed[9],double *scale) {
    if(!h || !packed || !scale || !isfinite(h[8]) || h[8]<=0)return -1;
    double m[9],largest=0;
    for(unsigned i=0;i<9;++i) {
        m[i]=h[i]/h[8];if(!isfinite(m[i]))return -1;
        if(fabs(m[i])>largest)largest=fabs(m[i]);
    }
    double factor=(m[6]==0 && m[7]==0 && largest*65536<=INT32_MAX-1.0)?
                   65536:floor((INT32_MAX-1.0)/largest);
    if(factor<1 || !isfinite(factor))return -1;
    int32_t out[9];
    for(unsigned i=0;i<9;++i) {
        double value=round(m[i]*factor);
        if(!isfinite(value) || value<INT32_MIN || value>INT32_MAX)return -1;
        out[i]=(int32_t)value;
    }
    if(out[8]<=0)return -1;
    for(unsigned i=0;i<9;++i)packed[i]=out[i];
    *scale=factor;return 0;
}

static int covers(const double source[4],const double target[4],
                  double fx,double fy,double cx,double cy,uint32_t w,uint32_t h,
                  double margin,double zoom) {
    double m[9];
    if(em_inverse_homography(source,target,fx,fy,cx,cy,zoom,m))return -1;
    for(unsigned corner=0;corner<4;++corner) {
        double x=(corner&1)?w-1:0,y=(corner&2)?h-1:0;
        double den=m[6]*x+m[7]*y+m[8];
        if(den<=0)return 0;
        double u=(m[0]*x+m[1]*y+m[2])/den;
        double v=(m[3]*x+m[4]*y+m[5])/den;
        if(!isfinite(u) || !isfinite(v) || u<margin || v<margin ||
           u>w-1-margin || v>h-1-margin)return 0;
    }
    return 1;
}

int em_fit_zoom(const double source[4],const double target[4],
                double fx,double fy,double cx,double cy,uint32_t w,uint32_t h,
                double margin,double maximum,double *zoom) {
    if(!zoom || !w || !h || w>16384 || h>16384 ||
       !isfinite(margin) || !isfinite(maximum) || margin<0 || maximum<1 ||
       2*margin>w-1 || 2*margin>h-1 || cx<0 || cy<0 || cx>w-1 || cy>h-1)return -1;
    int c=covers(source,target,fx,fy,cx,cy,w,h,margin,maximum);
    if(c<0)return -1;if(c==0)return -2;
    c=covers(source,target,fx,fy,cx,cy,w,h,margin,1);
    if(c<0)return -1;if(c==1){*zoom=1;return 0;}
    double lo=1,hi=maximum;
    for(unsigned i=0;i<48;++i) {
        double mid=(lo+hi)/2;
        c=covers(source,target,fx,fy,cx,cy,w,h,margin,mid);
        if(c<0)return -1;
        if(c)hi=mid;else lo=mid;
    }
    *zoom=hi;return 0;
}
