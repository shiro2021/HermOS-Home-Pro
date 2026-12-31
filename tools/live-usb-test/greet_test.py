# greet_test.py ISO OUT : another AI is chosen, the greeting comes, bows and leaves; 1920x1080 (V11.22)
import os, sys
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
src = src.replace("'-smp', '2'", "'-smp', '4'").replace("'-display', 'none'", "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-display', 'none'")
data = open(sys.argv[1], 'rb').read(); hd = sys.argv[2] + '.iso'; open(hd, 'wb').write(data.replace(b'gfxpayload=1536x1024x32,', b'gfxpayload=1920x1080x32,')); del data; sys.argv[1] = hd
exec(src)
def diff(a, b): return ImageChops.difference(a.crop((1300, 640, 1860, 1036)), b.crop((1300, 640, 1860, 1036))).convert('L').point(lambda v: 255 if v > 40 else 0).getbbox()
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(20); shot(); goto(300, 700)
    def at(x, y, w=1): goto(x, y); mon('mouse_button 1', 'mouse_button 0', wait=w)
    at(1490, 210, 6); at(731, 770, 4); pic('0-ai')
    n = 0
    for name, y in (('chatgpt', 0), ('mistral', 4), ('deepseek', 2)):
        at(975, 677.5 + 14.6 * y, 2); old = shot(); c = count('HermOS: greeting ')
        mon(*['sendkey ' + ch for ch in 'wrongkey0123456789abcd'], 'sendkey ret', wait=.1)
        result(wait('HermOS: greeting ', 5, c), name + ': the greeting starts'); seen = 0
        for k in range(9):
            im = shot(); im.save(f'{o}-{name}-{k}.png'); time.sleep(.15)
        time.sleep(5); pic(name + '-end')
    # an open key field must not take the letters of Notes
    at(975, 677.5 + 14.6 * 1, 2); mon(*['sendkey ' + ch for ch in 'abc'], wait=1); pic('n0-field'); at(678, 45, 9); pic('n1-notes'); mon(*['sendkey ' + ch for ch in 'hello'], wait=3); pic('n2-typed')
    print(*re.findall(r'.*(?:greeting|no greetings).*', log()), sep='\n')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
