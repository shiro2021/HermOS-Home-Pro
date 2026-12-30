# lyra_test.py ISO OUT SMP [DISK] : V11.17 on the N97 laptop: Lyra stayed at "Starting..." and the mouse froze. Same number of processors, sound chip, full HD.
import os, sys
smp = sys.argv[3]; disk = sys.argv[4] if len(sys.argv) > 4 else None
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
extra = "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-audiodev', 'wav,id=a,path=" + sys.argv[2] + ".wav', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', "
if disk: extra += "'-drive', 'file=" + disk + ",format=raw,if=none,id=d,snapshot=on', '-device', 'ide-hd,drive=d,model=G537N,bus=ide.1', "
src = src.replace("'-smp', '2'", f"'-smp', '{smp}'").replace("'-display', 'none'", extra + "'-display', 'none'")
iso = sys.argv[1]; data = open(iso, 'rb').read(); a, b = b'gfxpayload=1536x1024x32,', b'gfxpayload=1920x1080x32,'      # the first mode the boot menu asks for
iso_hd = sys.argv[2] + '.iso'; open(iso_hd, 'wb').write(data.replace(a, b)); print('full HD entries:', data.count(a)); del data; sys.argv[1] = iso_hd
exec(src)
def play():               # the one solid orange button in the lower left of Lyra
    im = shot(); W, H = im.size; px = im.load(); pts = [(x, y) for y in range(int(H * .7), int(H * .95), 3) for x in range(int(W * .05), int(W * .5), 3) if px[x, y][0] > 195 and 70 < px[x, y][1] < 160 and px[x, y][2] < 80]
    ys = sorted(p[1] for p in pts); mid = ys[len(ys) // 2] if ys else 0; pts = [p for p in pts if abs(p[1] - mid) < 25]
    if len(pts) < 40: print('no Play button', len(pts)); return
    xs = sorted(p[0] for p in pts); goto(xs[len(xs) // 4], mid); mon('mouse_button 1', 'mouse_button 0', wait=2)
def alive(what):          # does the pointer still move, and does the log still grow?
    a = shot(); mon('mouse_move 90 40', wait=1.0); b = shot(); mon('mouse_move -90 -40', wait=1.0)
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox(); return result(d is not None, f'the mouse moves {what}')
try:
    result(wait('topics known', 300), f'the live system starts, {smp} processors'); time.sleep(20); SIZE = shot().size; W, H = SIZE; print('screen', SIZE); pic('0'); goto(300, 700)
    alive('before')
    k = min(W / 1536, H / 1024); X0 = (W - 1536 * k) / 2; Y0 = (H - 1024 * k) / 2
    for turn in range(4):
        c = count('hermos_app: lyra ready'); goto(X0 + (649 + 74 * 2) * k, 40 * k + Y0); mon('mouse_button 1', 'mouse_button 0', wait=3)
        result(wait(r'hermos_app: lyra ready', 30, c), 'Lyra ready'); time.sleep(3); play(); pic(f'{turn}a'); alive('while the film plays')
        c = count('played to the end'); time.sleep(4); pic(f'{turn}b'); result(wait('played to the end', 20, c - 1 if turn else 0), 'played to the end'); alive('after the film')
        mon('sendkey meta_l-k', wait=3)      # the desktop's own shortcut
    goto(300, 700); mon('sendkey ctrl-alt-delete', wait=6); t = time.time()
    while q.poll() is None and time.time() - t < 20: time.sleep(1)
    result(q.poll() is not None, 'Ctrl+Alt+Del restarts the computer')
    print('threads / played:', *re.findall(r'.*(?:lyra: |hermos_media|lyra\d+ -> media).*', log())[-30:], sep='\n  ')
    print('tail:', *log().splitlines()[-40:], sep='\n  ')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
