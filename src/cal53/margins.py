"""Single-image diagnostic. No corrected image, CFA colour assumption or profile."""
import numpy as np

PHASES=('EE','EO','OE','OO')

def spans(ok):
    return np.flatnonzero(np.diff(np.r_[False,ok,False])).reshape(-1,2).tolist()

def choose(strip,tag):
    # Short dimension is normal to the edge. Use a spatial pilot subset
    # balanced for long-axis parity. Retain complete CFA cells.
    n=strip.shape[0]//2
    if n<16:return dict(reason='too_narrow')
    p=strip[:2*n,:strip.shape[1]//8*8].reshape(n,2,-1,8)[:,:,:,:2]
    low,mid,high=np.percentile(p,[10,50,90],axis=2)
    spread=high-low
    ref=np.median(spread,axis=0)
    stable=(spread>=.8*ref)&(spread<=1.25*ref)&(spread>0)
    centered=abs(mid-tag)<=np.maximum(8.,ref*.5)
    # If most of the strip is scene-like, decline it entirely.
    ok=(stable&centered).all((1,2))
    good=spans(ok)
    info=dict(reference_span_dn=ref.tolist(),stable_runs=[[2*a,2*b] for a,b in good],
              pilot_rejected_location=int((~centered.all((1,2))).sum()),
              pilot_rejected_spread=int((~stable.all((1,2))).sum()))
    if not good or min(ref.ravel())<=0:return dict(info,reason='no_stationary_cells')
    a,b=max(good,key=lambda ab:ab[1]-ab[0])
    if b-a<max(14,.5*n):return dict(info,reason='no_dominant_band')
    return dict(info,use=[2*a+2,2*b-2])

def model(x):
    # In the plane x[sample, physical line], estimate line offsets with
    # finite sample variance removed from observed between-line variance.
    lo,md,hi=np.percentile(x,[10,50,90])
    limit=2*(hi-lo)
    if limit<=0:raise ValueError('degenerate band')
    z=np.clip(x.astype(float),md-limit,md+limit)
    mu=z.mean(axis=0)
    baseline=float(mu.mean())
    var=float(mu.var(ddof=1))
    sampling=float(z.var(axis=0,ddof=1).mean()/len(z))
    w=max(0.,1-sampling/var) if var else 0.
    return mu-baseline,dict(center_dn=baseline,within_line_sd_dn=float(np.sqrt(sampling*len(z))),
        observed_line_sd_dn=float(np.sqrt(var)),sampling_var_dn2=sampling,
        weight=w,limited=int(np.count_nonzero(z!=x)),samples_per_line=len(z))

def rms(x):return float(np.sqrt(np.mean(x*x)))
def mean_error(v):return dict(rms_dn=rms(v),mae_dn=float(np.mean(abs(v))))

def validate(x,tag):
    # Exclude pilot coordinates used by choose(). Hold out contiguous
    # halves independently. Only the training half learns the scale.
    x=x[:,np.arange(x.shape[1])%4!=0]
    folds=[]
    for train,test in (np.array_split(x,2),np.array_split(x,2)[::-1]):
        a,stat=model(train)
        b,peer=model(test)
        folds.append(dict(train=stat,test_center_dn=peer['center_dn'],
            tag=mean_error(b+peer['center_dn']-tag),
            center_only=mean_error(b+peer['center_dn']-stat['center_dn']),
            centered_null=mean_error(b),unshrunk=mean_error(b-a),
            shrunk=mean_error(b-stat['weight']*a),
            cross_cov_dn2=float(np.mean(a*b))))
    return folds

def activity(x,offset):
    # Four spatially disjoint probes. Same-phase second differences suppress
    # ramps, not scene detail. No offset or gain is fitted on these probes.
    answer=[]
    for band in np.array_split(x,4):
        n=min(128,len(band))
        k=(len(band)-n)//2
        raw=band[k:k+n].astype(float)
        line=raw.mean(0)
        baseline=np.diff(line,n=2)/np.sqrt(6.)
        trial=np.diff(line-offset,n=2)/np.sqrt(6.)
        def score(v):
            return dict(median_abs_dn=float(np.median(abs(v))),
                        capped_rms_dn=rms(np.clip(v,-8,8)))
        answer.append(dict(plane_rows=n,baseline=score(baseline),candidate=score(trial)))
    return answer

def inspect(raw,active,tag):
    if raw.ndim!=2 or raw.dtype!=np.dtype('<u2') or type(tag)!=int or not 0<tag<65535:
        raise ValueError('expected raw CFA16LE and integer tag')
    x,y,w,h=active
    if not all(type(v)==int for v in active) or min(x,y)<0 or min(w,h)<256 or x+w>raw.shape[1] or y+h>raw.shape[0]:
        raise ValueError('bad active coordinates')
    scene=raw[y:y+h,x:x+w]
    sides={}
    for name,strip,view,normal,along in [
        ('top',raw[:y,x:x+w],scene,0,x),('left',raw[y:y+h,:x].T,scene.T,0,y),
        ('bottom',raw[y+h:,x:x+w],scene,y+h,x),('right',raw[y:y+h,x+w:].T,scene.T,x+w,y)]:
        s=sides[name]=dict(size=list(strip.shape),axis='column' if name in ('top','bottom') else 'row')
        if not strip.size:
            s['reason']='empty'
            continue
        flat=np.flatnonzero(np.ptp(strip,axis=1)==0)
        s.update(mean_all_dn=float(strip.mean()),median_all_dn=float(np.median(strip)),
                 constant_lines=int(len(flat)),constant_codes=np.unique(strip[flat,0]).tolist(),
                 **choose(strip,tag))
        if 'use' not in s:continue
        a,b=s['use']
        s['phases']={}
        for i,key in enumerate(PHASES):
            sy,sx=divmod(i,2)
            if s['axis']=='row':sy,sx=sx,sy
            j=(sx-along)%2
            z=strip[a+(sy-a-normal)%2:b:2,j::2]
            offsets,stat=model(z)
            fitted=stat['weight']*offsets
            s['phases'][key]=dict(full=stat,folds=validate(z,tag),
                probes=activity(view[(sy-(y if s['axis']=='column' else x))%2::2,j::2],fitted))
    return sides
