# film_test.py ISO OUT DISK : V11.21: a 720p film with six channels of sound from the data disk, small and on the full
# screen, 4 processors. Its sound is a clean tone of 1 kHz in every channel; the recording shows every gap and all dirt.
import os, sys, wave
import numpy as np
disk = sys.argv[3]; LOAD = os.environ.get('LOAD')
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'control_test.py')).read().split('\ntry:\n')[0]
extra = "'-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080', '-audiodev', 'wav,id=a,out.frequency=48000,path=" + sys.argv[2] + ".wav', '-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a', '-drive', 'file=" + disk + ",format=raw,if=none,id=d,snapshot=on', '-device', 'ide-hd,drive=d,model=G537N,bus=ide.1', "
src = src.replace("'-smp', '2'", "'-smp', '4'").replace("'-display', 'none'", extra + "'-display', 'none'")
data = open(sys.argv[1], 'rb').read(); hd = sys.argv[2] + '.iso'
open(hd, 'wb').write(data.replace(b'gfxpayload=1536x1024x32,', b'gfxpayload=1920x1080x32,')); del data; sys.argv[1] = hd
exec(src)
try:
    result(wait('topics known', 300), 'the live system starts'); time.sleep(25); SIZE = shot().size; pic('0'); goto(300, 700)
    click(427, 40, 14); result(wait('hermos_app: files ready', 10), 'Files opens'); pic('1-files')
    def at(x, y, w=1): goto(x, y); mon('mouse_button 1', 'mouse_button 0', wait=w)       # 1920x1080
    at(188, 584, 4); pic('2-videos'); goto(342, 545)
    m = socket.socket(socket.AF_UNIX); m.connect(M); time.sleep(.5)                      # quick enough for a double click
    for c in ('mouse_button 1', 'mouse_button 0') * 2: m.sendall((c + '\n').encode()); time.sleep(.07)
    time.sleep(1); m.close()
    result(wait('hermos_app: lyra ready', 25), 'the double click opens Lyra')
    time.sleep(12); im = shot().convert('L').crop((400, 200, 1200, 840)).resize((40, 32)); pic('3-double')
    plays = np.asarray(im, float).std() > 25; result(plays, 'the double click plays the film')
    if not plays: at(107, 330, 12)                                                        # from Lyra's own list
    pic('3-small'); mon('sendkey meta_l-f', wait=12); pic('4-full')
    result(wait('played to the end', 90), 'the film ends'); print(*re.findall(r'.*lyra: played.*', log())[-2:], sep='\n')
    print(*sorted(set(re.findall(r'.*(?:audio\].*|sound was late.*|jitter.*)', log())))[:25], sep='\n')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(2); q.kill()
w = open(sys.argv[2] + '.wav', 'rb').read(); x = np.frombuffer(w[44:len(w) // 4 * 4], '<i2').reshape(-1, 2)[:, 0].astype(float) / 32768
loud = np.flatnonzero(abs(x) > .02); print('recorded %.1f s, highest %.2f' % (len(x) / 48000, abs(x).max() if len(x) else 0))
if len(loud):
    x = x[loud[0]:loud[-1]]; gaps = hole = 0; run = 0
    for v in abs(x) < .003:
        run = run + 1 if v else 0
        if run == 48: gaps += 1
        if run >= 48: hole += 1
    print('film sound %.1f s, %d gaps, %.2f s of silence inside' % (len(x) / 48000, gaps, hole / 48000))
    bad = []
    for i in range(0, len(x) - 48000, 48000):
        y = x[i:i + 48000]; Y = abs(np.fft.rfft(y * np.hanning(48000))) ** 2; k = 990 + Y[990:1011].argmax(); s = Y[k - 6:k + 7].sum(); bad.append(100 * np.sqrt(max(Y[20:].sum() - s, 0) / max(s, 1e-9)))
    print('dirt beside the tone, second by second, %:', ' '.join('%.1f' % b for b in bad))
    result(gaps == 0 and len(bad) > 30 and sorted(bad)[len(bad) // 2] < 1, 'the sound is clean')
