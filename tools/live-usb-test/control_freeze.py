# control_test.py ISO OUT : start, hold and stop with the buttons below the icons (V11.16), in QEMU with USB mouse and keyboard
import os, re, socket, subprocess, sys, time
from PIL import Image, ImageChops, ImageStat
iso, o = sys.argv[1:3]; M = o + '.sock'; L = o + '.log'
for f in (M, L):
    if os.path.exists(f): os.unlink(f)
q = subprocess.Popen(['qemu-system-x86_64', '-machine', 'q35,i8042=off', '-m', '4096', '-smp', sys.argv[3], '-cpu', 'host', '-accel', 'kvm',
    '-drive', 'if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd', '-nic', 'user,model=e1000', '-device', 'qemu-xhci,id=x',
    '-device', 'usb-kbd,bus=x.0', '-device', 'usb-mouse,bus=x.0', '-monitor', f'unix:{M},server,nowait', '-cdrom', iso, '-display', 'none', '-serial', 'file:' + L, '-no-reboot'])
pos = tip = None; n = 0
def result(ok, what): print('PASS' if ok else 'FAIL', what, flush=True); return ok
def log(): return open(L, errors='replace').read() if os.path.exists(L) else ''
def count(p): return len(re.findall(p, log()))
def wait(p, sec, more_than=0):
    t = time.time()
    while time.time() - t < sec:
        if count(p) > more_than: return True
        time.sleep(1)
    return False
def mon(*c, wait=1.5):
    s = socket.socket(socket.AF_UNIX); s.connect(M); time.sleep(.3)
    for x in c: s.sendall((x + '\n').encode()); time.sleep(.4)
    time.sleep(wait); s.close()
def shot():
    mon(f'screendump {o}.ppm', wait=.8); im = Image.open(o + '.ppm').convert('RGB'); im.load(); return im
def pic(name): shot().save(f'{o}-{name}.png')
def box(a, b, old):
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 40 else 0); d.paste(0, (0, d.height - 30, d.width, d.height))
    if old: d.paste(0, (int(old[0]) - 4, int(old[1]) - 4, int(old[0]) + 30, int(old[1]) + 34))
    return d.getbbox()
def goto(x, y):
    global pos, tip
    a = shot()
    if pos is None:
        mon('mouse_move -220 -190', 'mouse_move 5 5'); a = shot(); mon('mouse_move 60 60'); b = shot(); r = box(a, b, None); pos = (r[2] - 22, r[3] - 28); a = b
    for _ in range(14):
        dx, dy = x - pos[0], y - pos[1]
        if abs(dx) < 14 and abs(dy) < 12: break
        c = lambda v: max(-100, min(100, int(v * .9) or (1 if v > 0 else -1)))
        mon(f'mouse_move {c(dx)} {c(dy)}', wait=.6); b = shot(); r = box(a, b, pos); a = b
        pos = (r[0], r[1]) if r and r[2] - r[0] < 90 and r[3] - r[1] < 90 else (pos[0] + c(dx), pos[1] + c(dy))
    for _ in range(5):
        im = shot(); X, Y = int(pos[0]), int(pos[1])
        if tip is None: tip = im.crop((X + 4, Y + 4, X + 16, Y + 20)); return
        best = min((sum(ImageStat.Stat(ImageChops.difference(im.crop((xx + 4, yy + 4, xx + 16, yy + 20)), tip)).sum), xx, yy)
                   for yy in range(max(0, Y - 40), Y + 41) for xx in range(max(0, X - 40), X + 41))
        pos = best[1:]; dx, dy = x - pos[0], y - pos[1]
        if abs(dx) <= 3 and abs(dy) <= 3: return
        mon(f'mouse_move {int(dx)} {int(dy)}', wait=.8); pos = (x, y)
def click(x, y, w=2):
    W, H = SIZE; k = min(W / 1536, H / 1024); goto((W - 1536 * k) / 2 + x * k, (H - 1024 * k) / 2 + y * k); mon('mouse_button 1', 'mouse_button 0', wait=w)
def ask(text):
    click(560, 322); mon(*['sendkey ' + ('spc' if c == ' ' else c) for c in text], 'sendkey ret', wait=6)
def moving(sec=4):       # does the clock's window change by itself?
    W, H = SIZE; b = (int(W * .2), int(H * .3), int(W * .6), int(H * .75)); a = shot().crop(b); time.sleep(sec); return ImageChops.difference(a, shot().crop(b)).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox() is not None
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'cpus.py')).read())
class Frozen(Exception): pass
_sz = [0, time.time()]
_wait = wait
def wait(p, sec, more_than=0):
    t = time.time()
    while time.time() - t < sec:
        if count(p) > more_than: return True
        n = os.path.getsize(L) if os.path.exists(L) else 0
        if n != _sz[0]: _sz[:] = [n, time.time()]
        if sec > 200 and time.time() - max(_sz[1], t) > 100: raise Frozen()
        time.sleep(1)
    return False
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(25); SIZE = shot().size; pic('0'); goto(300, 600)
    # a program: the clock. On the live system the first row has nine icons, so the clock is at 649
    CX, HOLD, STOP, Y1, Y2 = 649, -14, 14, 92.5, 188.5
    click(CX, 40, 12); goto(100, 640); pic('1-clock'); result(moving(), 'the clock runs')
    click(CX + HOLD, Y1); result(wait(r'hold_cpu\] apps -> clock\d+: on hold', 5), 'hold: its threads are paused'); goto(100, 640); pic('2-hold'); result(not moving(), 'the clock stands still')
    click(CX + HOLD, Y1); result(wait(r'hold_cpu\] apps -> clock\d+: continues', 5), 'continue'); goto(100, 640); result(moving(), 'the clock runs again'); pic('3-continue')
    click(CX + HOLD, Y1); click(CX + STOP, Y1); time.sleep(3); pic('4-stopped'); c = count(r'hermos_app: clock ready')
    click(CX, 40, 12); result(wait('hermos_app: clock ready', 5, c), 'stopped while on hold, and started again'); click(CX + STOP, Y1)
    # the components: MyKee, Hermes, Web reader
    mk, he, wr = 639, 723, 807
    ask('tell me about bread'); result(wait(r'MyKee: response', 15), 'MyKee passes a question on')
    r = count('MyKee: request')
    click(mk + STOP, Y2); ask('tell me about cheese'); pic('5-mykee-stopped'); result(wait('no answer, MyKee is stopped', 12), 'MyKee stopped: the desktop says so')
    c = count('MyKee router ready'); click(mk, 140, 8); result(wait('MyKee router ready', 20, c), 'MyKee starts again')
    result(count('MyKee: request') == r, 'no old question is sent again')
    c = count('MyKee: response'); ask('tell me about milk'); result(wait('MyKee: response', 20, c), 'and works')
    click(he + HOLD, Y2); ask('what is nitpicker'); pic('6-hermes-hold'); result(wait('no answer, Hermes is on hold', 8), 'Hermes on hold: the desktop says so')
    click(he + HOLD, Y2); c = count('answered from the built-in knowledge'); ask('what is nitpicker'); result(wait('answered from the built-in knowledge', 15, c), 'Hermes continues')
    click(wr + STOP, Y2); result(wait('Web reader stopped', 5), 'the web reader stops')
    click(wr, 140, 8); result(wait('Web reader running', 5), 'the web reader starts again'); pic('7-end')
    click(560, 322); mon(*['sendkey ' + {' ': 'spc', '.': 'dot'}.get(ch, ch) for ch in 'example.com'], 'sendkey ret', wait=25); pic('8-web'); result(wait(r'web reader: answer \d+ shown', 20), 'and reads a page')
    # the Terminal's command: it tests all parts by itself
    click(945, 40, 15); mon(*['sendkey ' + ('spc' if c == ' ' else c) for c in 'hermos test'], 'sendkey ret', wait=5); pic('9-terminal')
    done = wait(r'Done: \d+ passed', 600); time.sleep(4); pic('10-terminal-test')
    lines = []
    for l in re.findall(r'\]\s+((?:PASS|FAIL|----|HermOS V|Done:)[^\r\n]*)', log()):
        if l not in lines: lines.append(l)
    print('  what "hermos test" says:', *lines, sep='\n    '); m = re.search(r'Done: (\d+) passed, (\d+) failed', log())
    result(m and int(m[1]) > 12, 'hermos test ran to its end'); result(m and not [l for l in lines if l.startswith('FAIL') and 'Hardware' not in l], 'and found no broken part')
    mon(*['sendkey ' + ('spc' if c == ' ' else c) for c in 'hermos status'], 'sendkey ret', wait=6); pic('11-status')
    bad = re.findall(r'.*(?:Error|error|Warning).*(?:hold_cpu|services).*', log()); print('messages:', *bad[:8], sep='\n  ')
except Frozen:
    print('FROZEN'); pic('end'); frozen_state(sys.argv[3])
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
