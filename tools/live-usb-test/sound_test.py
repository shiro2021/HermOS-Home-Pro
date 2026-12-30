# sound_test.py ISO OUT DEVICE : plays the film with a sound card that the driver knows in QEMU and measures what comes out
import os, sys, wave, struct
dev = sys.argv[3]
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lyra_test.py')).read()
wav = sys.argv[2] + '.wav'; sys.argv = [sys.argv[0], sys.argv[1], sys.argv[2], '4']
src = src.replace("'-device', 'ich9-intel-hda', '-device', 'hda-output,audiodev=a'", "'-device', '" + dev + ",audiodev=a'").replace('range(4)', 'range(2)')
exec(compile(src, 'lyra', 'exec'))
print('driver:', *re.findall(r'.*\[audio\].*', log())[:30], sep='\n  ')
print('mixer:', *re.findall(r'.*mixer\].*(?:arning|rror).*', log())[:10], sep='\n  ')
try:
    raw = open(wav, 'rb').read(); i = raw.find(b'data') + 8; n = (len(raw) - i) // 4; rate = struct.unpack('<I', raw[24:28])[0]
    s = struct.unpack('<%dh' % (2 * n), raw[i:i + 4 * n])[::2]
    print('recorded %.1f s at %d Hz, highest %d' % (n / rate, rate, max(map(abs, s)) if s else 0))
    w = rate // 100; loud = [max(map(abs, s[k:k + w])) > 300 for k in range(0, n - w, w)]
    on = [k for k, v in enumerate(loud) if v]; print('loud: %.1f s' % (len(on) / 100))
    # gaps: exact zeros in the middle of loud sound
    gaps = []; k = 0
    while k < n:
        if s[k] == 0:
            j = k
            while j < n and s[j] == 0: j += 1
            if j - k > rate // 250 and k > w and max(map(abs, s[k - w:k])) > 300 and j + w < n and max(map(abs, s[j:j + w])) > 300: gaps.append((round(k / rate, 2), round((j - k) * 1000 / rate)))
            k = j
        else: k += 1
    print('gaps inside the sound (at s, ms):', len(gaps), gaps[:20])
except Exception as e: print('no recording:', e)
