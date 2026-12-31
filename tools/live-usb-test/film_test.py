# film_test.py ISO OUT DISK : V11.21: a 720p film with six channels of sound from the data disk, small and on the full
# screen, 4 processors. Its sound is a clean tone, lossless, of 1 kHz in every channel; the recording shows every gap and all dirt.
import os, sys, wave
import numpy as np
disk = sys.argv[3]; LOAD = os.environ.get('LOAD'); SLOW = os.environ.get('SLOW', '')   # SLOW: the data disk is late, e.g. ',throttling.iops-total=60'
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
extra = "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-audiodev', 'wav,id=a,out.frequency=48000,path=" + sys.argv[2] + ".wav', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', '-drive', 'file=" + disk + ",format=raw,if=none,id=d,snapshot=on" + SLOW + "', '-device', 'ide-hd,drive=d,model=G537N,bus=ide.1', "
src = src.replace("'-smp', '2'", "'-smp', '4'").replace("'-display', 'none'", extra + "'-display', 'none'")
data = open(sys.argv[1], 'rb').read(); hd = sys.argv[2] + '.iso'
open(hd, 'wb').write(data.replace(b'gfxpayload=1536x1024x32,', b'gfxpayload=1920x1080x32,')); del data; sys.argv[1] = hd
exec(src)
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(25); SIZE = shot().size; pic('0'); goto(300, 700)
    click(427, 40, 14); result(wait('hermos_app: files ready', 10), 'Files opens'); pic('1-files')
    def rec(what):                                                                      # what I do, in seconds of the recording
        print('at %.2f s: %s' % (os.path.getsize(sys.argv[2] + '.wav') / 192000, what))
    def at(x, y, w=1): goto(x, y); mon('mouse_button 1', 'mouse_button 0', wait=w)       # 1920x1080
    at(188, 584, 4); pic('2-videos'); goto(342, 545)
    m = socket.socket(socket.AF_UNIX); m.connect(M); time.sleep(.5)                      # quick enough for a double click
    for c in ('mouse_button 1', 'mouse_button 0') * 2: m.sendall((c + '\n').encode()); time.sleep(.07)
    time.sleep(1); m.close()
    result(wait('hermos_app: lyra ready', 25), 'the double click opens Lyra')
    # no photo while the film plays: it halts the virtual machine
    def loud():
        time.sleep(1); b = open(sys.argv[2] + '.wav', 'rb'); b.seek(-96000, 2); return abs(np.frombuffer(b.read(), '<i2').astype(float)).max() > 600
    time.sleep(10); plays = loud(); result(plays, 'the double click plays the film')
    if not plays: at(107, 330, 12)                                                        # from Lyra's own list
    time.sleep(8); rec('full screen'); mon('sendkey meta_l-f', wait=25); rec('small again'); mon('sendkey meta_l-f', wait=1)
    result(wait('played to the end', 120), 'the film ends'); time.sleep(3)
    if SLOW: time.sleep(9); goto(107, 330); rec('second time'); at(107, 330, 5); mon('sendkey spc', wait=1) if not loud() else None; [time.sleep(2) for i in range(60) if log().count('lyra: played') < 2]; rec('second end'); time.sleep(3)
    pic('5-end'); mon('sendkey meta_l-d', wait=3); at(1490, 210, 6); pic('6-system'); at(731, 770, 5); pic('7-ai'); mon('sendkey spc', wait=2); mon('sendkey ret', wait=2); result(not loud(), 'click and keys in System do not reach Lyra behind it'); at(188, 584, 3); result(not loud(), 'a click on the empty desktop neither'); pic('8-desk'); mon('sendkey meta_l-d', wait=4); pic('9-back'); print(*re.findall(r'.*lyra: played.*', log())[-2:], sep='\n')
    print(*sorted(set(re.findall(r'.*(?:audio\].*|sound was late.*|jitter.*)', log())))[:25], sep='\n')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(2); q.kill()
w = open(sys.argv[2] + '.wav', 'rb').read(); x = np.frombuffer(w[44:len(w) // 4 * 4], '<i2').reshape(-1, 2)[:, 0].astype(float) / 32768
X = x; loud = np.flatnonzero(abs(x) > .02); print('recorded %.1f s, highest %.2f' % (len(x) / 48000, abs(x).max() if len(x) else 0))
def part(x, loud, name):
    print('---', name); t0 = loud[0] / 48000; q = np.flatnonzero(np.diff(loud) > 48000 * 8); x = x[loud[0]:loud[q[0]] if len(q) else loud[-1]]; n = len(x) // 480; b = x[:n * 480].reshape(n, 480)          # blocks of 10 ms
    t = np.arange(480) / 48000; c = (b * np.exp(-2j * np.pi * 1000 * t)).mean(1) * 2; am = abs(c)
    loudness = np.median(am); hole = am < loudness / 2; e = np.flatnonzero(np.diff(np.r_[0, hole.astype(int), 0])); holes = [(t0 + a / 100, (z - a) * 10) for a, z in zip(e[::2], e[1::2])]
    print('film sound from %.2f s, %.1f s long; %d holes: %s' % (t0, len(x) / 48000, len(holes), ', '.join('%.2f s (%d ms)' % h for h in holes)))
    fr = 1000 + np.diff(np.unwrap(np.angle(c))) * 100 / 2 / np.pi; ok = ~(hole[1:] | hole[:-1])
    print('pitch, Hz: middle %.2f, 98 of 100 between %.2f and %.2f, worst %.1f %.1f' % (np.median(fr[ok]), *np.percentile(fr[ok], [1, 99]), fr[ok].min(), fr[ok].max()))
    jump = [(t0 + (i + 1) / 100, fr[i]) for i in np.flatnonzero(ok & (abs(fr - np.median(fr[ok])) > 10))]; print('%d jumps: %s' % (len(jump), ', '.join('%.2f s (%.0f Hz)' % j for j in jump[:30])))
    fit = (c[:, None] * np.exp(2j * np.pi * 1000 * t)).real; bad = []
    for i in range(0, len(x) - 48000, 48000):
        y = x[i:i + 48000]; Y = abs(np.fft.rfft(y * np.hanning(48000))) ** 2; k = 980 + Y[980:1021].argmax(); s = Y[k - 6:k + 7].sum(); bad.append(100 * np.sqrt(max(Y[20:].sum() - s, 0) / max(s, 1e-9)))
    print('dirt beside the tone, second by second, %:', ' '.join('%.2f' % v for v in bad))
    result(not holes and not jump and len(bad) > 30 and sorted(bad)[len(bad) // 2] < .5, 'the sound is clean')
cut = [0, *(np.flatnonzero(np.diff(loud) > 48000 * 6) + 1), len(loud)]
for i, (a, b) in enumerate([(a, b) for a, b in zip(cut, cut[1:]) if b - a > 48000 * 3]): part(X, loud[a:b], 'time %d the film is played' % (i + 1))
