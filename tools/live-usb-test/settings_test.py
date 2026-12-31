# settings_test.py ISO OUT : the rail's Devices and Settings (V11.18) on a wide screen, 1920x1080 as on the N97 laptop
import os, sys
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
exec(src.replace("'-display', 'none'", "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-audiodev', 'none,id=a', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', '-display', 'none'"))
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(25); SIZE = shot().size; W, H = SIZE; print('screen', SIZE)
    k = min(W / 1536, H / 1024); pic('0')
    def rail(i): goto(W - (1536 - 1128) * k, (115 + i * 70.8) * k); mon('mouse_button 1', 'mouse_button 0', wait=2.5)
    goto(300, 600); rail(4); pic('1-devices')
    rail(5); pic('2-settings'); m = None
    if result(wait(r'Settings open, first row at', 6), 'Settings opens'):
        m = [int(v) for v in re.findall(r'first row at (\d+),(\d+) height (\d+)/10', log())[-1]]; print('first row', m)
        def row(i): goto(m[0] + 260, m[1] + m[2] / 10 * (i + .5)); mon('mouse_button 1', 'mouse_button 0', wait=2.5)
        # rows (V11.20): keyboard, time zone, volume, speakers, network, key, updates, devices, restart, off
        row(1); pic('2b-zone')
        row(2); result(wait('sound volume 0 %', 5), 'volume: off'); row(2); result(wait('sound volume 10 %', 5), 'volume: 10 %'); pic('3-volume')
        row(8); pic('4-restart-asked'); result(q.poll() is None and not count('power: '), 'one click does not restart')
        row(9); pic('5-off-asked'); result(q.poll() is None and not count('power: '), 'one click does not switch off')
        row(9); time.sleep(.5)
        try: pic('6-closing')
        except Exception: pass
        t = time.time()
        while q.poll() is None and time.time() - t < 40: time.sleep(1)
        result(q.poll() is not None and count('power: poweroff'), 'the second click switches the computer off')
    print('messages:', *re.findall(r'.*(?:mixer|audio|poweroff).*', log())[-14:], sep='\n  ')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
