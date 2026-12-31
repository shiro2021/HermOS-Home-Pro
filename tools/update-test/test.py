# test.py SYSTEM.img OUTDIR [LIVE.iso] : the installer (whole disk, over an older HermOS), then the online update on a real installation, in QEMU, with mouse clicks
# (needs a build with tools/update-test/build.env). Every line "PASS ..." or "FAIL ...".
import os, re, socket, subprocess, sys, time
import numpy as np
from PIL import Image
POINTER = np.asarray(Image.open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pointer.png'))).astype(np.int16)
POINTS = np.argwhere(POINTER[..., 3] > 0)[::3]
img, out = sys.argv[1:3]; iso = sys.argv[3] if len(sys.argv) > 3 else None; here = os.path.dirname(os.path.abspath(__file__)); repo = os.path.join(here, '../..')
os.makedirs(out, exist_ok=True); W = '/tmp/upd'; os.makedirs(W, exist_ok=True); D = W + '/disk.img'; R = W + '/www'
def sh(*a): subprocess.run(a, check=True)
bad = [0]
def result(ok, what): print('PASS' if ok else 'FAIL', what, flush=True); bad[0] += not ok; return ok

# an installation made with the installer's own code; with an ISO, the installer then erases it
sh('g++', '-O2', '-std=c++17', '-I', repo + '/repos/hermos/src/app/desktop_builder', repo + '/repos/hermos/tools/installer_test/installer_test.cc', '-o', W + '/inst')
if os.path.exists(D): os.unlink(D)
sh('truncate', '-s', '477G' if iso else '16G', D); sh(W + '/inst', img, D, '100')
part = W + '/old.part'; open(W + '/none', 'w').close(); sh('bash', here + '/make-update.sh', img, '11.0', 'p', W + '/none', W + '/old'); os.replace(W + '/old/p', part)
HERE = re.search(r'HERMOS_VERSION "([^"]+)"', open(repo + '/repos/hermos/src/app/desktop_builder/updates.h').read()).group(1)
def newer():                  # the next version: another build (env NEXT), or a copy with a name in the head of the partition
    if os.environ.get('NEXT'): return os.environ['NEXT']
    b = bytearray(open(img, 'rb').read()); at = b.find(open(part, 'rb').read(1 << 20)); n = os.path.getsize(part)
    b[at + 1024 + 136:at + 1024 + 144] = b'NEXT-ONE'; e = at + n - (3 << 20)
    if not any(b[e:at + n - 4096]): b[e:at + n - 4096] = os.urandom((3 << 20) - 4096)
    open(W + '/newer.img', 'wb').write(b); return W + '/newer.img'
def publish(ver, broken=False):
    open(W + '/news', 'w').write('First line of the news\nSecond line of the news\n')
    os.makedirs(R + '/latest/download', exist_ok=True)
    base = part
    if broken:                # changes against a system that this computer does not have
        base = W + '/other.part'; d = bytearray(open(part, 'rb').read()); i = len(d) // 3; d[i:i + 4096] = os.urandom(4096); open(base, 'wb').write(d)
    sh('bash', here + '/make-update.sh', newer(), ver, 'hermos-system.img', W + '/news', R + f'/download/HermOS-V{ver}', f'{HERE}={base}')
    p = R + f'/download/HermOS-V{ver}'
    if broken:        # a system whose kernel is garbage, with a right checksum
        d = bytearray(open(p + '/hermos-system.img', 'rb').read()); i = len(d) // 4; d[i:i + (len(d) // 2)] = os.urandom(len(d) // 2)
        open(p + '/hermos-system.img', 'wb').write(d); s = subprocess.check_output(['sha256sum', p + '/hermos-system.img']).split()[0].decode()
        t = re.sub('sha256=.*', 'sha256=' + s, open(p + '/hermos-update.txt').read()); open(p + '/hermos-update.txt', 'w').write(t)
    sh('mv', p + '/hermos-update.txt', R + '/latest/download/hermos-update.txt')
publish('11.98')
srv = subprocess.Popen([sys.executable, here + '/server.py', R, here + '/test-server.crt', here + '/test-server.key'], stderr=open(out + '/server.log', 'w'))

class Pc:
    n = 0
    def __init__(s, cd=None, slow=False):
        Pc.n += 1; s.o = f'{W}/pc{Pc.n}'; s.M = s.o + '.sock'; s.L = f'{out}/serial-{Pc.n}.log'; s.mark = 0
        s.q = subprocess.Popen(['qemu-system-x86_64', '-machine', 'q35,i8042=off', '-m', '6144', '-smp', '2', '-cpu', 'host', '-accel', 'kvm',
            '-drive', 'if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd', '-nic', 'user,model=e1000',
            '-drive', f'file={D},format=raw,if=none,id=d,cache={"writeback" if cd else "writethrough"}' + (',throttling.bps-write=80000000' if slow else ''), '-device', 'nvme,drive=d,serial=hermos,bootindex=2', *(['-drive', f'file={cd},format=raw,if=none,id=c,media=cdrom,readonly=on', '-device', 'ide-cd,drive=c,bootindex=1'] if cd else []),
            '-device', 'qemu-xhci,id=x', '-device', 'usb-kbd,bus=x.0', '-device', 'usb-mouse,bus=x.0',
            '-monitor', f'unix:{s.M},server,nowait', '-display', 'none', '-serial', 'file:' + s.L])
    def log(s): return open(s.L, errors='replace').read()[s.mark:] if os.path.exists(s.L) else ''
    def wait(s, pat, sec):
        t = time.time()
        while time.time() - t < sec:
            m = re.search(pat, s.log())
            if m: return m
            time.sleep(1)
    def mon(s, *c, wait=2):
        k = socket.socket(socket.AF_UNIX); k.connect(s.M); time.sleep(.3)
        for x in c: k.sendall((x + '\n').encode()); time.sleep(.5)
        time.sleep(wait); k.close()
    def shot(s):
        f = s.o + '.ppm'; s.mon('screendump ' + f, wait=1); im = Image.open(f).convert('RGB'); im.load(); return im
    def pic(s, name): s.shot().save(f'{out}/{name}.png')
    def find(s):                  # the tip of the pointer: its own pixels (pointer.png, 1536 wide) searched in the whole picture
        a = np.asarray(s.shot()).astype(np.int16); h, w = a.shape[0] - POINTER.shape[0], a.shape[1] - POINTER.shape[1]
        d = np.zeros((h, w), np.int32)
        for y, x in POINTS: d += np.abs(a[y:y + h, x:x + w] - POINTER[y, x, :3]).sum(2)
        y, x = np.unravel_index(d.argmin(), d.shape); return (int(x), int(y), int(d.min()) // len(POINTS))
    def goto(s, x, y):
        for _ in range(40):
            px, py, bad = s.find()
            if bad > 40: s.mon('mouse_move -60 -40', wait=1); continue         # hidden or at the edge
            dx, dy = int(x - px), int(y - py)
            if abs(dx) <= 2 and abs(dy) <= 2: return
            c = lambda v: max(-100, min(100, int(v * .9) or (v > 0) - (v < 0)))
            s.mon(f'mouse_move {c(dx)} {c(dy)}', wait=.6)
        print('the pointer did not reach', x, y, 'last seen', px, py, bad, flush=True)
    def click(s, x, y, w=3):
        W0, H0 = s.shot().size; k = min(W0 / 1536, H0 / 1024); X = (W0 - 1536 * k) / 2 + x * k; Y = (H0 - 1024 * k) / 2 + y * k
        s.goto(X, Y); s.mon('mouse_button 1', 'mouse_button 0', wait=w)
    def row(s, i): s.click(840, 629.5 + 13.68 * i)
    def up(s, sec=150):
        ok = s.wait(r'topics known', sec); time.sleep(20); return ok
    def page(s): s.click(1128, 190); s.click(601, 755)
    def off(s): s.q.kill(); s.q.wait()          # like pulling the plug
    def area(s): m = s.wait(r'HermOS update: running from area (.*)', 5); return m.group(1).strip() if m else 'unknown'
    def press(s, i, sign):    # a click beside the line is repeated
        for _ in range(4):
            s.row(i)
            if s.wait(sign, 10): return
            s.page()
    def look(s):
        for _ in range(4):        # the relative mouse sometimes ends on the neighbouring menu entry
            s.page(); s.row(1)
            if s.wait(r'HermOS update: step 1', 8): break
        return s.wait(r'update: ended (\S+)', 60)

try:
    if iso:
        p = Pc(iso); result(p.up(330), 'the live system starts'); p.pic('0-live'); result('HermOS update: running' not in p.log(), 'the stick leaves the start settings of the disk alone')
        p.click(1018, 45); time.sleep(3); p.pic('0-installer'); W0, H0 = p.shot().size
        def at(x, y): p.goto(x, y); p.mon('mouse_button 1', 'mouse_button 0', wait=2)
        at(W0 // 2 - 246, 396); p.pic('0-whole-disk'); at(W0 // 2, 672); p.pic('0-confirmed')
        iy = (H0 - H0 * 80 // 100) // 2; at(W0 // 2 + 330, iy + H0 * 80 // 100 - 96 + 18)
        result(p.wait(r'plan: whole disk', 20), 'the plan is the whole disk'); t = time.time()
        ok = p.wait(r'installed and verified|FAILED: .*|cannot start: .*', 1500); p.pic('0-installed')
        result(ok and 'verified' in ok.group(0), f'installed over an older HermOS in {int(time.time() - t)} s: ' + (ok.group(0) if ok else 'no end')); p.off()
    # slow writes: time to pull the plug
    p = Pc(slow=True); result(p.up(), 'the installed system starts'); result(p.area().startswith('a'), 'it runs from area a: ' + p.area())
    p.page(); p.pic('1-page'); m = p.look(); p.pic('2-available')
    result(m and m.group(1) == '11.98', 'it finds the new version')
    time.sleep(20); result('step 4' not in p.log(), 'nothing is downloaded without a click')
    
    for _ in range(3):            # the mouse of the test sometimes ends beside the line
        p.row(5)
        if p.wait(r'step 4', 8): break
        p.page()
    result(p.wait(r'step 4', 3), 'the click starts the download'); time.sleep(3); p.pic('3-download')
    result(p.wait(r'step 5', 900), 'the download is complete')
    sent = [os.path.getsize(os.path.join(a, f)) for a, _, c in os.walk(R) for f in c if f.endswith('.change')]; print('size of the small update:', sent, 'of', os.path.getsize(part), flush=True)
    p.wait(r'update_writer: write', 120); p.pic('4-install'); result('update_writer: write' in p.log() and 'update_writer: verify' not in p.log(), 'power cut in the middle of writing'); p.off()

    p = Pc(); result(p.up(), 'after the power cut HermOS starts'); result(p.area().startswith('a'), 'still from area a: ' + p.area())
    m = p.look(); result(m, 'it finds the new version again'); p.press(5, r'step 5')
    result(p.wait(r'step 5', 120), 'the finished download is used again')
    ok = p.wait(r'step 6', 900); result(ok, 'written and read back'); ok = p.wait(r'update: ended 11.98[\s\S]*update: ended 11.98', 60); p.pic('5-ready'); result(ok, 'ready to restart')
    p.mark = len(p.log()); p.pos = None; p.row(2); result(p.up(200), 'the new version starts'); result(p.area().startswith('b, the update came up'), 'from area b: ' + p.area()); p.pic('6-after')
    p.mon('quit'); p.q.wait()

    p = Pc(); result(p.up(), 'it starts again'); result(p.area() == 'b', 'and stays on area b: ' + p.area())
    p.off()
    # a system that breaks later: garbage over the kernel of area b, on the disk
    first = int(subprocess.check_output("sgdisk -p %s | awk '$NF==\"GENODE-B\"{print $2}'" % D, shell=True))
    with open(D, 'r+b') as f:
        for mb in range(60, 540, 20): f.seek(first * 512 + (mb << 20)); f.write(os.urandom(1 << 20))
    for i in (1, 2):
        p = Pc(); result(not p.wait(r'running from area', 45), f'a destroyed system does not start ({i})'); p.off()
    p = Pc(); result(p.up(), 'the third start takes the other area by itself'); result(p.area().startswith('a, the other area failed twice'), p.area())
    publish('11.99', broken=True)
    result(p.look(), 'it finds the next version'); p.press(5, r'step 4'); ok = p.wait(r'failed: other_system', 300); time.sleep(3); p.pic('7-does-not-fit'); result(ok, 'changes that do not fit are refused before anything is written'); result('update_writer: write' not in p.log(), 'nothing was written')
    p.mark += len(p.log()); p.press(2, r'step 4'); ok = p.wait(r'step 6', 1200); time.sleep(8); p.pic('7-broken-ready'); result(ok, 'a broken version with a right checksum is installed')
    # switched off during the restart: after a warm restart, the good system of before can still be in the memory
    p.row(2); result(p.wait(r'state: reset', 20), 'restart by click'); p.off()
    # the plug can come out before or after GRUB has used up the one try: then this start is the old version already
    p = Pc(); m = p.wait(r'running from area (.*)', 60); p.pic('8-broken')
    if not m: result(True, 'its desktop does not come up'); p.off(); p = Pc()
    result(p.up(), 'after switching off and on the old version is back'); result(p.area().startswith('a, the updated system did not come up'), p.area())
    p.page(); p.pic('9-message'); p.mon('quit'); p.q.wait()
finally:
    srv.kill()
    try: p.off()
    except Exception: pass
print('update test:', 'PASS' if not bad[0] else f'FAIL ({bad[0]})')
