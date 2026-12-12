"""Run the menu host test executable using isolated, temporary preferences."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def pinned(files):
    return {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}


def run_suite(exe, out):
    human=['before_temp','before_write','before_file_sync','before_rename','directory_sync']
    def wire(value):
        header=struct.pack('<8sIII',b'IQ4FPV1\0',1,14,value)
        return header+struct.pack('<I',zlib.crc32(header))
    runs=[]
    def run(name,arg,sub,expected,errors=0,broken=''):
        path=out/f'{len(runs):03}-{name}-{arg}-{sub}'
        path.mkdir()
        mode=path/'ncm/mode'
        state=path/'features/features.v1'
        mode.parent.mkdir()
        state.parent.mkdir()
        def put(p,data):
            p.write_bytes(data)
            p.chmod(0o600)
        put(mode,b'ncm\n')
        # ID 1 is retired. Seed the opaque legacy bit and require preservation.
        put(state,wire(2))
        if broken:put(state.parent/broken,b'invalid\n')
        args=[exe,mode,state]
        options=dict(env=dict(os.environ,ASAN_OPTIONS='halt_on_error=1:detect_leaks=0',
            UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1'),timeout=12,cwd=path)
        v=json.loads(subprocess.check_output([*args,name,str(arg),str(sub)],**options))
        check(v['requested']==expected and v['errors']==errors,(path,v))
        check(mode.read_bytes()==(b'ncm\n' if expected&1 else b'stock\n'),mode)
        check(state.read_bytes()==(b'invalid\n' if broken==state.name else wire(2|(expected&12))),state)
        for bit,leaf in [(16,'photo-stabilization.v1'),(32,'high-iso-nr.v1')]:
            p=state.parent/leaf
            if broken==leaf:check(p.read_bytes()==b'invalid\n',p)
            elif p.exists() or expected&bit:check(p.read_bytes()==(b'on\n' if expected&bit else b'off\n'),p)
        check(not list(path.rglob('.iq4fp-*')),path)
        before=pinned(list(state.parent.iterdir())+[mode])
        subprocess.run([*args,'read',str(expected),str(errors)],check=True,**options)
        check(pinned(list(state.parent.iterdir())+[mode])==before,path)
        runs.append(dict(case=path.name,files=before,reopen=True,**v))
    for mask in range(0,64,4):run('matrix',mask,0,mask|1)
    for n in [0,1,2]:run('events',n,0,25)
    for n in [1,2]:run('quarantine',n,0,49 if n==1 else 17)
    for n in range(1,11):run('allocation',n,0,1)
    for idx in [0,2,3,4,5]:
        for stage in range(1,11):
            prev=1^((1<<idx) if stage>5 else 0)
            expected=prev^((1<<idx) if stage%5==0 else 0)
            run('fault',idx,stage,expected)
    for idx,errors,broken in [(4,16,'photo-stabilization.v1'),(5,32,'high-iso-nr.v1'),
                              (2,12,'features.v1'),(3,12,'features.v1')]:
        run('invalid',idx,errors,1,errors,broken)
        run('locked',idx,0,1)
    check(len(runs)==89, "Unexpected test count")
    print(json.dumps(dict(hardware=False, case_count=len(runs), fresh_process_reads=len(runs),
        storage_fault_stages=human, submissions=sum(r["submissions_checked"] for r in runs),
        nested_notifications_blocked=sum(r["reentry_checks"] for r in runs),
        quarantines=sum(r["quarantined"] for r in runs)),indent=2))


if __name__ == "__main__":
    if len(sys.argv)!=2:
        raise SystemExit("Usage: verify.py PATH_TO_iq4_next_menu_test")
    exe=Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="iq4-next-menu-") as directory:
        run_suite(exe, Path(directory).resolve())
