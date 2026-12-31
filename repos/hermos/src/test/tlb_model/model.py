# Host test of the cross-CPU flush in base-hw (tools/genode/hw-stale-directories.patch): python3 model.py
# model of base-hw's cross-CPU TLB invalidation: every order in which up to 2 interrupts per CPU arrive
import itertools
def run(order,n,new):
    cnt=n-1; out=set(range(1,n)); flushed={0}; done=False      # CPU 0 gives the order and has flushed itself
    for c in order:
        if done: continue                                      # the item is off the list: nothing to execute
        if new and c not in out: continue
        out.discard(c); flushed.add(c); cnt-=1
        if cnt==0: done=True
    return done,flushed==set(range(n))
for n in (2,3,4):
    for new in (False,True):
        tot=lost=0
        for order in set(itertools.permutations([c for c in range(n) for _ in range(2)])):
            tot+=1; d,all_=run(order,n,new)
            if d and not all_: lost+=1
            assert d or not new
        print(n,'CPUs','new' if new else 'old',f'{lost} of {tot} orders leave a CPU with the old address')
