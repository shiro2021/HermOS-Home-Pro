# freeze_test.py ISO OUT SMP : opens and closes programs ("hermos test" again and again) until the system stands still, then says where every processor is
import os, sys
smp = sys.argv[3]
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
exec(src.replace("'-smp', '2'", f"'-smp', '{smp}'"))
def ask_mon(*cmds):
    s = socket.socket(socket.AF_UNIX); s.connect(M); s.settimeout(4); time.sleep(.3); out = b''
    for c in cmds:
        s.sendall((c + '\n').encode()); time.sleep(.5)
    try:
        while True:
            d = s.recv(65536)
            if not d: break
            out += d
    except Exception: pass
    s.close(); return re.sub(r'\x1b\[[0-9;]*[A-Za-z]', '', out.decode(errors='replace'))
def type_(t): mon(*['sendkey ' + ('spc' if c == ' ' else c) for c in t], 'sendkey ret', wait=3)
try:
    result(wait('topics known', 300), f'the live system starts, {smp} processors'); time.sleep(20); SIZE = shot().size
    click(945, 40, 15); t0 = time.time(); frozen = False; rounds = 0
    while time.time() - t0 < 2400 and not frozen:
        c = count(r'\]\s+Done: \d+ passed'); type_('hermos test'); rounds += 1; size = -1; last = time.time()
        while count(r'\]\s+Done: \d+ passed') <= c:
            n = os.path.getsize(L)
            if n != size: size = n; last = time.time()
            if time.time() - last > 100: frozen = True; break
            time.sleep(3)
    print('rounds', rounds, 'after', int(time.time() - t0), 's:', 'FROZEN' if frozen else 'no freeze'); pic('end')
    if frozen:
        print('last lines:', *log().splitlines()[-25:], sep='\n  ')
        a = shot(); mon('mouse_move 90 40', wait=2); b = shot(); print('mouse:', ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox())
        for i in range(6): print('--- sample', i); print(ask_mon('info registers -a')); time.sleep(.7)
        for cpu in range(int(smp)): print(f'=== cpu {cpu}'); print(ask_mon(f'cpu {cpu}', 'x /24i $eip', 'x /60gx $esp', 'info lapic'))
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
