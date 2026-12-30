# small_freeze.py ISO OUT SECONDS : boots the small start-and-stop scenario; when its heartbeat stops, says where every processor is
import os, re, socket, subprocess, sys, time
iso, o, sec = sys.argv[1], sys.argv[2], int(sys.argv[3]); M = o + '.sock'; L = o + '.log'
q = subprocess.Popen(['qemu-system-x86_64', '-machine', 'q35', '-m', '1024', '-smp', '4', '-cpu', 'host', '-accel', 'kvm', '-monitor', f'unix:{M},server,nowait', '-cdrom', iso, '-display', 'none', '-serial', 'file:' + L])
def ask_mon(*cmds):
    s = socket.socket(socket.AF_UNIX); s.connect(M); s.settimeout(3); time.sleep(.3); out = b''
    for c in cmds: s.sendall((c + '\n').encode()); time.sleep(.4)
    try:
        while True:
            d = s.recv(65536)
            if not d: break
            out += d
    except Exception: pass
    s.close(); return re.sub(r'\x1b\[[0-9;]*[A-Za-z]', '', out.decode(errors='replace'))
t0 = last = time.time(); n = -1
def ticks():
    try: return open(L, errors='replace').read().count('] tick ')
    except Exception: return 0
while time.time() - t0 < sec:
    c = ticks()
    if c != n: n = c; last = time.time()
    if time.time() - last > (60 if n else 90): break
    time.sleep(2)
else: print(f'no freeze in {sec} s, {n} ticks'); q.kill(); sys.exit()
print(f'FROZEN after {int(last - t0)} s, {n} ticks'); print(*open(L, errors='replace').read().splitlines()[-25:], sep='\n  ')
for i in range(5): print('--- sample', i); print(ask_mon('info registers -a')); time.sleep(.5)
for cpu in range(4): print('=== cpu', cpu); print(ask_mon(f'cpu {cpu}', 'x /24i $eip', 'x /80gx $esp', 'info lapic'))
print(ask_mon(f'dump-guest-memory -z {o}.dump')); time.sleep(20)
q.kill()
