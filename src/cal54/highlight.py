"""Single CFA-frame diagnostic. No source positions or pixel arrays in output."""
import numpy as np

PHASES=('EE','EO','OE','OO')

def phase_stats(x,black,white,step):
    span=white-black
    low=black+span//100
    high=white-span//100
    hist=np.zeros(65536,np.int64)
    pair=square=0
    isolated=supported=saturated_supported=0
    near=0
    for i in range(0,len(x),step):
        block=x[i:i+step]
        hist+=np.bincount(block.ravel(),minlength=65536)
        # Each adjacent pair belongs to its first row. Include one halo row.
        a=x[i:i+step+1]
        pair=max(pair,int(np.minimum(a[:,:-1],a[:,1:]).max()))
        if len(a)>1:
            along=np.minimum(a[:-1],a[1:])
            pair=max(pair,int(along.max()),int(np.minimum(a[1:,1:],a[:-1,:-1]).max()),
                     int(np.minimum(a[1:,:-1],a[:-1,1:]).max()))
            square=max(square,int(np.minimum(along[:,1:],along[:,:-1]).max()))
        r,c=np.nonzero(block>=high)
        if len(r):
            r+=i
            best=np.zeros(len(r),np.uint16)
            for dy in (-1,0,1):
                for dx in (-1,0,1):
                    if dy or dx:
                        y,x0=r+dy,c+dx
                        good=(y>=0)&(x0>=0)&(y<len(x))&(x0<x.shape[1])
                        best[good]=np.maximum(best[good],x[y[good],x0[good]])
            isolated+=int((best<high).sum())
            supported+=int((best>=high).sum())
            near+=int((best>=black+(span+1)//2).sum())
            saturated_supported+=int(((x[r,c]>=white)&(best>=white)).sum())
    total=hist.cumsum()
    assert total[-1]==x.size and isolated+supported==hist[high:].sum()
    q=lambda n:int(np.searchsorted(total,(n*x.size+99999)//100000))
    data=dict(n=x.size,below_black=int(total[black-1]),equal_black=int(hist[black]),
              below_or_equal_one=int(total[low]),exact_low_boundary=int(hist[low]),
              above_or_equal_99=int(hist[high:].sum()),at_or_above_white=int(hist[white:].sum()),
              exactly_white=int(hist[white]),above_white=int(hist[white+1:].sum()),
              full_code=int(hist[-1]),isolated99=isolated,supported99=supported,
              high_with_half_neighbor=near,white_with_white_neighbor=saturated_supported,
              maximum=q(100000),p99999=q(99999),adjacent_pair_peak=pair,block_2x2_peak=square)
    return data,hist

def diagnose(raw,active,black,white,step=64):
    if raw.ndim!=2 or raw.dtype!=np.dtype('<u2'):raise ValueError('CFA16LE required')
    x,y,w,h=active
    if (not all(type(n)==int for n in (x,y,w,h,step,black,white)) or step<=0
        or min(x,y)<0 or min(w,h)<4 or x+w>raw.shape[1] or y+h>raw.shape[0]
        or not 0<black<white<=65535 or white-black<100):
        raise ValueError('bad geometry or range')
    totals=np.zeros(65536,np.int64)
    phases={}
    for i,key in enumerate(PHASES):
        plane=raw[y+(i//2-y)%2:y+h:2,x+(i%2-x)%2:x+w:2]
        phases[key],hist=phase_stats(plane,black,white,step)
        totals+=hist
    span=white-black
    low=black+span//100
    high=white-span//100
    n=w*h
    assert totals.sum()==n
    add={k:sum(v[k] for v in phases.values()) for k in phases['EE']
         if k not in ('maximum','p99999','adjacent_pair_peak','block_2x2_peak')}
    add.update(percent_le_one=100*add['below_or_equal_one']/n,
               percent_lt_truncated=100*int(totals[:low].sum())/n)
    return dict(active_xywh=active,tag=black,nominal_white=white,span=span,
                low_code=low,high_code=high,summary=add,phases=phases,
                exposure_advice=None,physical_clip_verified=False)
