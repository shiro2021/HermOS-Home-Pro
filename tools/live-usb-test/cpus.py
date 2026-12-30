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

def frozen_state(smp):
    print('last lines:', *log().splitlines()[-25:], sep='\n  ')
    a = shot(); mon('mouse_move 90 40', wait=2); b = shot(); print('mouse:', ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox())
    for i in range(6): print('--- sample', i); print(ask_mon('info registers -a')); time.sleep(.7)
    for cpu in range(int(smp)): print(f'=== cpu {cpu}'); print(ask_mon(f'cpu {cpu}', 'x /24i $eip', 'x /60gx $esp', 'info lapic'))
