# files_test.py ISO OUT DISK : V11.20: a free song from Iris' own page, then Files, a double click, Lyra plays it
import os, sys
disk = sys.argv[3]
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
exec(src.replace("'-display', 'none'", "'-audiodev', 'wav,id=a,path=" + sys.argv[2] + ".wav', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', '-drive', 'file=" + disk + ",format=raw,if=none,id=d,snapshot=on', '-device', 'ide-hd,drive=d,model=G537N,bus=ide.1', '-display', 'none'"))
def keys(t): return ['sendkey ' + {' ': 'spc', ':': 'shift-semicolon', '.': 'dot'}.get(c, c) for c in t]
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(25); SIZE = shot().size; pic('0'); goto(300, 600)
    result(wait(r'data partition: ahci\d partition 8', 5), 'the data partition is there')
    click(871, 40, 14); mon('sendkey ctrl-l', 'sendkey ctrl-a', wait=1); mon(*keys('w1:free'), 'sendkey ret', wait=6); pic('1-free')
    def links():             # the lines of link text (255,158,72) in the page, top to bottom: (x, y)
        im = shot(); W, H = im.size; px = im.load(); rows = {}
        for y in range(int(H * .16), int(H * .93)):
            xs = [x for x in range(int(W * .02), int(W * .7), 2) if px[x, y][0] > 235 and abs(px[x, y][1] - 158) < 22 and abs(px[x, y][2] - 72) < 40]
            if len(xs) >= 6: rows[y] = xs[len(xs) // 4]
        out = []; last = -99
        for y in sorted(rows):
            if y - last > 6: out.append([rows[y], y, y])
            out[-1][2] = y; last = y
        return [(x, (a + b) // 2) for x, a, b in out if b - a > 5]
    l = links(); print('links', l); goto(300, 940)
    if result(len(l) >= 3, 'the page shows its films and songs'):
        click(*l[1], 30); pic('3-file'); l = links(); print('links', l); result('download started' not in log(), 'nothing is loaded without a click')
        if l: click(*l[0], 5)
    pic('4-loading')
    result(wait('w1_browser: download started', 10), 'a download starts'); ok = result(wait(r'file_fetch: ', 240, 1), 'and ends'); time.sleep(3); pic('5-done')
    print(*re.findall(r'.*(?:file_fetch|w1_browser: down).*', log())[-6:], sep='\n  ')
    mon('sendkey meta_l-k', wait=4)
    click(427, 40, 14); pic('6-files'); result(wait('hermos_app: files ready', 5), 'Files opens')
    # the picture decides where Music and the song are (first run: only pictures)
    if 'SONG' in os.environ:
        mx, my, sx, sy = map(float, os.environ['SONG'].split(',')); click(mx, my, 3); pic('7-music')
        goto(sx, sy); c = count('hermos_app: lyra ready'); mon('mouse_button 1', 'mouse_button 0', 'mouse_button 1', 'mouse_button 0', wait=14); pic('8-lyra')
        result(wait('hermos_app: lyra ready', 10, c), 'the double click opens Lyra'); time.sleep(8); pic('9-playing')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
