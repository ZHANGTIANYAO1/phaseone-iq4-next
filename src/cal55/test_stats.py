"""Synthetic integer cross-check; pass a compiled library and backend selector."""
from pathlib import Path
import sys
import hashlib
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from stats import kernel, scan, unpack, original

def oracle(a,b,roi,clip):
    x,y,w,h=roi
    for k in range(4):
        rows=range(y+((k//2-y)&1),y+h,2)
        cols=range(x+((k-x)&1),x+w,2)
        r,c=len(rows),len(cols)
        n=r*c
        u,v=([int(t[j,i]) for j in rows for i in cols] for t in (a,b))
        d=[i-j for i,j in zip(u,v)]
        s=sum(d)
        z=[n*i-s for i in d]
        rr=[sum(d[i:i+c])*r-s for i in range(0,n,c)]
        cc=[sum(d[i::c])*c-s for i in range(c)]
        e=[z[i]-rr[i//c]-cc[i%c] for i in range(n)]
        ss=lambda vals:sum(j*j for j in vals)
        cuts=lambda vals:sum(not j or j>=clip[k] for j in vals)
        values=[r,c,sum(u),sum(v),cuts(u),cuts(v),ss(d)]
        for term in (ss(z)//n,ss(rr)//r,ss(cc)//c,ss(e)//n,
                     sum(z[i]*z[i-1] for i in range(n) if i%c),
                     sum(z[i]*z[i-c] for i in range(c,n))):
            values.extend([term%2**64,term>>64])
        yield tuple(values)

def main():
    if not __debug__ or len(sys.argv)!=3 or sys.argv[2] not in ('0','1'):
        raise ValueError('expected library and backend 0 or 1, assertions enabled')
    fn=kernel(Path(sys.argv[1]).resolve())
    neon=int(sys.argv[2])
    limits=(137,4096,65532,65535)
    rng=np.random.default_rng(230)
    cases=0
    for w in (*range(4,19),23,32,39,64,65):
        for k in range(4):
            x,y=k%2,k//2
            h=7+(w+k)%19
            roi=x,y,w,h
            shape=y+h,x+w+3
            a,b=[rng.integers(0,65536,shape,dtype='<u2') for _ in range(2)]
            if k==1:
                a[:]=rng.choice([0,136,137,4095,4096,65531,65532,65534,65535],shape)
            if k==2:
                a.fill(65535)
                b.fill(0)
            if k==3:
                a[:]=b
            before=[hashlib.sha256(t).digest() for t in (a,b)]
            words=scan(fn,a,b,roi,limits,neon)
            assert words==list(oracle(a,b,roi,limits))
            assert [hashlib.sha256(t).digest() for t in (a,b)]==before
            if k in (2,3):
                assert all(unpack(v)['corr'] is None for v in words)
            cases+=1
    y,x=np.indices((96,96))
    a=np.full(x.shape,2000,dtype='<u2')
    roi=(0,0,96,96)
    limits=(65535,)*4
    for field,z in [('row_component',y//2),('column_component',x//2),
                    ('residual_component',x//2+y//2)]:
        b=(2000+((z%2)*2-1)*21).astype('<u2')
        raw=scan(fn,a,b,roi,limits,neon)
        assert raw==list(oracle(a,b,roi,limits))
        for record in map(unpack,raw):
            assert record[field]==record['variance'] and record['corr']==1
        cases+=1
    a=np.full((768,768),65534,dtype='<u2')
    b=np.ones_like(a)
    a[0,0]-=1
    roi=0,0,768,768
    result=list(map(unpack,scan(fn,a,b,roi,limits,neon)))
    assert result[0]['variance']==result[0]['detrended_variance']==1/(2*384*384)
    assert original(result[0])[0]==384*384
    for test in (lambda:original(result[1]),lambda:scan(fn,a,a,roi,limits,neon),
                 lambda:scan(fn,a,b,roi,(1,)*4,neon),lambda:scan(fn,a,b,(1,0,768,768),limits,neon),
                 lambda:scan(fn,a,b,roi,limits,2),lambda:scan(fn,a.T,b,roi,limits,neon)):
        try:
            test()
        except ValueError:
            continue
        raise AssertionError('invalid input accepted')
    print(f'oracle={cases} single_step=1 rejected=6 neon={neon}')

if __name__=='__main__':
    main()
