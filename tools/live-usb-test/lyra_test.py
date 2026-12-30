# lyra_test.py ISO OUT SMP [DISK] : V11.17 on the N97 laptop: Lyra stayed at "Starting..." and the mouse froze. Same number of processors, sound chip, full HD.
import os, sys
smp = sys.argv[3]; disk = sys.argv[4] if len(sys.argv) > 4 else None
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
extra = "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-audiodev', 'wav,id=a,path=" + sys.argv[2] + ".wav', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', "
if disk: extra += "'-drive', 'file=" + disk + ",format=raw,if=none,id=d,snapshot=on', '-device', 'ide-hd,drive=d,model=G537N,bus=ide.1', "
src = src.replace("'-smp', '2'", f"'-smp', '{smp}'").replace("'-display', 'none'", extra + "'-display', 'none'")
exec(src)
def alive(what):          # does the pointer still move, and does the log still grow?
    a = shot(); mon('mouse_move 90 40', wait=1.0); b = shot(); mon('mouse_move -90 -40', wait=1.0)
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox(); return result(d is not None, f'the mouse moves {what}')
try:
    result(wait('topics known', 300), f'the live system starts, {smp} processors'); time.sleep(20); SIZE = shot().size; W, H = SIZE; print('screen', SIZE); pic('0'); goto(300, 700)
    alive('before')
    n = 9 if not disk else 9
    k = min(W / 1536, H / 1024); X0 = (W - 1536 * k) / 2
    for turn in range(3):
        c = count('hermos_app: lyra ready'); goto(X0 + (649 + 74 * 2) * k, 40 * k + (H - 1024 * k) / 2); pic(f'{turn}a-pointer'); mon('mouse_button 1', 'mouse_button 0', wait=3)
        t = time.time(); ok = wait(r'hermos_app: lyra ready', 30, c); result(ok, f'Lyra ready after {time.time() - t:.0f} s'); pic(f'{turn}b-lyra')
        alive('while the film plays'); time.sleep(9); pic(f'{turn}c'); alive('after the film')
        goto(300, 700)
    print('threads / played:', *re.findall(r'.*(?:lyra: |hermos_media|lyra\d+ -> media).*', log())[-30:], sep='\n  ')
    print('tail:', *log().splitlines()[-40:], sep='\n  ')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
