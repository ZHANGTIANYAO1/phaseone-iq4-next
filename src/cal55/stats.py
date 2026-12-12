"""Decode pair55 reports. This numerical adapter confers no capture eligibility."""
import ctypes as c
import numpy as np

def unpack(words):
    r,w,a,b,ca,cb,q,*tail=map(int,words)
    t,row,col,res,hx,hy=[lo+(hi<<64) for lo,hi in zip(tail[::2],tail[1::2])]
    n=r*w
    if min(r,w)<2 or min(t,row,col,res)<0 or t!=row+col+res or t!=n*q-(a-b)**2:
        raise ValueError('invalid moments')
    corr=None if not t else max(abs(hx)/((n-r)*t),abs(hy)/((n-w)*t))
    return dict(rows=r,cols=w,n=n,mean=(a+b)/(2*n),delta=(a-b)/n,
        clip_a=ca,clip_b=cb,variance=t/(2*n*(n-1)),corr=corr,
        row_component=row/(2*n*(n-1)),column_component=col/(2*n*(n-1)),
        residual_component=res/(2*n*(n-1)),
        detrended_variance=res/(2*n*(r-1)*(w-1)))

def original(report):
    if report['clip_a'] or report['clip_b'] or report['corr'] is None or min(report['rows'],report['cols'])<16:
        raise ValueError('ineligible phase')
    return tuple(report[k] for k in ('n','mean','delta','variance','corr'))

def kernel(path):
    fn=c.CDLL(str(path)).pair55
    p,n,u=c.c_void_p,c.c_size_t,c.c_uint32
    fn.argtypes=[p,n,p,n]+[u]*7+[p,u,p,n,p,n]
    fn.restype=c.c_int
    return fn

def scan(fn,a,b,roi,limits,neon):
    if any(type(t) not in (np.ndarray,np.memmap) or t.ndim!=2 or
           t.dtype!=np.dtype('<u2') or not t.flags.c_contiguous for t in (a,b)) or a.shape!=b.shape:
        raise ValueError('CFA16 layout')
    if len(roi)!=4 or len(limits)!=4 or any(type(k)!=int or not 0<=k<=65536 for k in (*roi,*a.shape)) or any(
           type(k)!=int or not 2<=k<=65535 for k in limits) or type(neon)!=int or neon not in (0,1):
        raise ValueError('arguments')
    h,w=a.shape
    clip=np.array(limits,dtype='<u2')
    work=np.empty(roi[2]*2,dtype='<i4')
    out=np.empty((4,19),dtype='<u8')
    if fn(a.ctypes.data,a.size,b.ctypes.data,b.size,w,w,h,*roi,clip.ctypes.data,neon,
          work.ctypes.data,work.size,out.ctypes.data,4):
        raise ValueError('invalid pair')
    def signed(row):
        return tuple(int(v)-(1<<64 if i>=8 and i%2==0 and int(v)>=1<<63 else 0) for i,v in enumerate(row))
    return [signed(z) for z in out]
