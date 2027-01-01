import glob, os, subprocess, sys, tarfile
W, T = sys.argv[1:]; have = {os.path.basename(f): f for f in glob.glob(W + '/depot/cproc/*/**', recursive=True) if os.path.isfile(f)}; have['hermos_browser'] = T + '/hermos_browser'
need = lambda p: [l.split('[')[1].split(']')[0] for l in subprocess.run(['readelf', '-d', p], capture_output=True, text=True).stdout.splitlines() if 'NEEDED' in l]
todo = ['hermos_browser', 'vfs.lib.so', 'libqgenode.lib.so', 'nssckbi.lib.so', 'softokn3.lib.so', 'freebl3.lib.so', 'mesa_gpu-softpipe.lib.so'] + [n for n in have if n.startswith('vfs_') and n.endswith('.so')] + ['qt6_dejavusans.tar', 'qt6_libqgenode.tar', 'qt6_libqjpeg.tar', 'qt6_libqsqlite.tar', 'qt6_webengine_resources.tar', 'qt6_webengine_translations.tar']
got = {}; miss = set()
while todo:
    n = todo.pop()
    if n in got or n == 'ld.lib.so': continue
    if n not in have: miss.add(n); continue
    got[n] = have[n]; todo += need(have[n]) if '.so' in n or n == 'hermos_browser' else []
print('not in the depot:', sorted(miss))
with tarfile.open(W + '/mods/browser.tar', 'w', format=tarfile.USTAR_FORMAT) as t: [t.add(got[n], arcname=n) for n in sorted(got)]
print('browser.tar', len(got), 'files', os.path.getsize(W + '/mods/browser.tar') >> 20, 'MB')
