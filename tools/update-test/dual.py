# dual.py ELEVEN.img TWELVE.img OUTDIR : HermOS 12 next to HermOS 11 on one disk, in QEMU: put there by clicks, started when
# chosen, files written by 12 and read by 11, power cuts while 12 writes. Both builds need tools/update-test/build.env.
import os, sys, hashlib, random
img, twelve, out = sys.argv[1:4]; cuts = int(os.environ.get('CUTS', '6'))
here = os.path.dirname(os.path.abspath(__file__)); src = open(here + '/test.py').read()
sys.argv = [sys.argv[0], img, out]; head, rest = src.split("publish('11.98')\n"); exec(head.replace("__file__", "'%s/test.py'" % here).replace("'/tmp/upd'", "'/tmp/dual-%d'" % os.getpid()))
open(W + '/news', 'w').write('Genode\'s own kernel\nSecond line of the news\n')
sh('bash', here + '/make-update.sh', twelve, '12.0', 'hermos-system.img', W + '/news', R + '/download/HermOS-V12-first')
q = R + '/download/HermOS-V12-first/hermos-update.txt'; t = open(q).read().replace('HermOS-V12.0/', 'HermOS-V12-first/'); open(q, 'w').write(t)
# public files: Iris refuses local addresses, so the test's own server cannot give them
import urllib.request
KERNEL = 'https://cdn.kernel.org/pub/linux/kernel/'; SMALL, LARGE = 'v1.0/linux-1.0.tar.gz', 'v6.x/linux-6.6.tar.gz'
FILES = { 'linux-1.0.tar.gz': hashlib.sha256(urllib.request.urlopen(KERNEL + SMALL, timeout=120).read()).hexdigest() }
exec(rest.split('\ntry:\n')[0].split('srv = ', 1)[0]); exec('srv = ' + rest.split('\ntry:\n')[0].split('srv = ', 1)[1])
K = {' ': 'spc', '-': 'minus', '.': 'dot', ':': 'shift-semicolon', '/': 'slash'}
def typ(p, s): p.mon(*['sendkey ' + K.get(c, c) for c in s], 'sendkey ret', wait=3)
def iris(p):                  # menu: Files Notes Calendar Clock Calculator Lira Iris
    for n in (7, 6, 8):
        p.mon('sendkey meta_l'); p.mon(*['sendkey down'] * n, 'sendkey ret', wait=4)
        if p.wait(r'file_fetch: ready', 60): time.sleep(5); return True
def load(p, f):
    p.mon('sendkey ctrl-l', wait=1); typ(p, KERNEL + f); n = len(re.findall('download started', p.log())); p.mon('sendkey ctrl-s', wait=1)
    return len(re.findall('download started', p.log())) > n
def part_of(name): return [int(x) for x in subprocess.check_output("sgdisk -p %s | awk '$NF==\"%s\"{print $2, $3}'" % (D, name), shell=True).split()]
def fs_check(what, names):    # the data partition from outside: repaired like a start repairs it, then the files byte by byte
    a, b = part_of('HERMOS-DATA') if part_of('HERMOS-DATA') else part_of('DATA'); f = W + '/data.img'
    sh('dd', f'if={D}', f'of={f}', 'bs=1M', 'iflag=skip_bytes,count_bytes', f'skip={a * 512}', f'count={(b - a + 1) * 512}', 'conv=sparse', 'status=none')
    r = subprocess.run(['e2fsck', '-fy', f], capture_output=True, text=True); print('  e2fsck', r.returncode, ' | '.join(r.stdout.splitlines()[-6:])[:500], flush=True)
    result(r.returncode < 4, what + ': the file system is whole or can be repaired')
    for n in names:
        o = W + '/x'; open(o, 'wb').close(); subprocess.run(['debugfs', '-R', f'dump /Downloads/{n} {o}', f], capture_output=True)
        result(hashlib.sha256(open(o, 'rb').read()).hexdigest() == FILES[n], f'{what}: {n} is there, byte by byte')
def kernel(p): return 'own kernel' if re.search(r'kernel initialized|hw_platform|base-hw', p.log()) else 'nova' if 'NOVA' in p.log() else '?'
try:
    print(subprocess.check_output(['sgdisk', '-p', D], text=True)[-700:], flush=True)
    a, b = part_of('GENODE')
    def sha_a():
        h = hashlib.sha256(); f = open(D, 'rb'); f.seek(a * 512); n = (b - a + 1) * 512 - (1 << 20)      # without the settings at its end
        while n > 0: d = f.read(min(n, 1 << 22)); h.update(d); n -= len(d)
        return h.hexdigest()
    before = sha_a(); p = Pc(); result(p.up(), 'HermOS 11 starts'); result(p.area().startswith('a'), 'from area a: ' + p.area()); print('  kernel:', kernel(p), flush=True)
    p.page(); p.pic('d1-page'); p.press(2, r'step 1'); m = p.wait(r'update: ended (\S+)', 60); time.sleep(2); p.pic('d2-available'); result(m and m.group(1) == '12.0', 'it finds HermOS 12: ' + (m.group(1) if m else 'nothing'))
    p.press(5, r'step 4'); ok = p.wait(r'ended HermOS 12', 1500); time.sleep(3); p.pic('d3-there'); result(ok, 'downloaded, written, read back')
    result('step 6' not in p.log(), 'and nothing starts it by itself')
    p.press(2, r'step 6'); time.sleep(8); p.pic('d4-ready'); p.mark = len(p.log()); p.row(2); result(p.up(240), 'HermOS 12 starts'); result(p.area().startswith('b'), p.area()); print('  kernel:', kernel(p), flush=True)
    p.page(); p.pic('d5-twelve'); result(iris(p), 'Iris opens in HermOS 12'); p.pic('d6-iris'); result(load(p, SMALL), 'a download starts'); p.pic('d7-load')
    result(p.wait(r'file_fetch: ok', 600), 'HermOS 12 has written a file'); time.sleep(20); p.pic('d8-loaded')
    p.mark += len(p.log()); p.mon('system_reset', wait=1); result(p.up(200), 'after the restart a system starts'); result(p.area() == 'a', 'it is HermOS 11, without choosing: ' + p.area()); p.page(); time.sleep(2); p.pic('d9-eleven-again')
    result(iris(p), 'its programs work'); p.off(); fs_check('written by 12', ['linux-1.0.tar.gz']); result(sha_a() == before, 'HermOS 11 itself is unchanged, bit by bit')
    good = ['linux-1.0.tar.gz']
    for c in range(cuts):     # 12 writes, the plug comes out; then 11 starts and the older files are still right
        p = Pc(slow=True); p.up(); p.page(); p.press(2, r'step 6'); time.sleep(8); p.mark = len(p.log()); p.row(2)
        if not result(p.up(240) and p.area().startswith('b'), f'cut {c + 1}: HermOS 12 runs'): p.off(); continue
        iris(p); load(p, LARGE); time.sleep(random.uniform(1, 12)); p.pic(f'cut-{c + 1}'); done = 'file_fetch: ok' in p.log(); p.off()
        print('  the file was', 'complete' if done else 'being written', flush=True)
        p = Pc(); result(p.up() and p.area().startswith('a'), f'cut {c + 1}: HermOS 11 starts: ' + p.area()); time.sleep(5); p.off(); fs_check(f'cut {c + 1}', good)
    result(sha_a() == before, 'HermOS 11 itself is unchanged after all cuts')
finally:
    srv.kill()
    try: p.off()
    except Exception: pass
print('dual boot test:', 'PASS' if not bad[0] else f'FAIL ({bad[0]})')
