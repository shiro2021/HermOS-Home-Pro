# Host test of the pause logic in base-hw (tools/genode/hw-stale-directories.patch): python3 model.py
# model of Kernel::Thread: every order of pause / resume / fault / fault resolved, old and new resume
import itertools
def run(seq,new):
    st,paused,exc,sched='ACTIVE',False,False,True
    def active():
        nonlocal st,sched
        if st!='ACTIVE' and not paused: sched=True
        st='ACTIVE'
    def restart():
        nonlocal exc
        if st=='ACTIVE' and not exc: return
        exc=False; active()
    for op in seq:
        if op in('fault','fault_help'):
            if not sched or exc: return None
            exc=True
            if op=='fault':
                if st=='ACTIVE' and not paused: sched=False
                st='AWAITS'
        elif op=='pause':
            if st=='ACTIVE' and not paused: sched=False
            paused=True
        elif op=='resume':
            if new:
                if st=='ACTIVE' and paused: sched=True
                paused=False
                if exc: restart()
            else:
                if exc: restart(); continue
                if st=='ACTIVE' and paused: sched=True
                paused=False
        elif op=='resolved': restart()
    return st,paused,exc,sched
for new in(False,True):
    bad=[]
    for n in range(1,7):
        for seq in itertools.product(('fault','fault_help','pause','resume','resolved'),repeat=n):
            s=run(seq+('resolved',),new)
            if s is None: continue
            # not on hold by the last pause/resume: the thread must run
            last=[o for o in seq if o in('pause','resume')]
            held=bool(last) and last[-1]=='pause'
            if s[3]==held: bad.append(seq)
    print('new' if new else 'old','resume: wrong in',len(bad),'orders; shortest:',bad[:2])
