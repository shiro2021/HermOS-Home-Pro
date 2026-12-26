# usage: t.py iso outprefix : boots with only USB input, types into the ask bar over USB, takes screenshots
import sys,socket,subprocess,time,os,re
iso,o=sys.argv[1:3]; M=o+'.sock'; L=o+'.log'
for f in (M,L):
    if os.path.exists(f): os.unlink(f)
q=subprocess.Popen(['qemu-system-x86_64','-machine','q35,i8042=off','-m','4096','-smp','2','-cpu','host','-accel','kvm',
 '-drive','if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd','-nic','user,model=e1000',
 '-device','qemu-xhci,id=x','-device','usb-kbd,bus=x.0','-device','usb-mouse,bus=x.0',
 '-monitor','unix:'+M+',server,nowait','-cdrom',iso,'-display','none','-serial','file:'+L,'-no-reboot'])
def mon(*c,wait=2):
    s=socket.socket(socket.AF_UNIX); s.connect(M); time.sleep(.3)
    for x in c: s.sendall((x+'\n').encode()); time.sleep(.6)
    time.sleep(wait); s.setblocking(False)
    try: r=s.recv(65536).decode(errors='replace')
    except BlockingIOError: r=''
    s.close(); return r
try:
    t0=time.time(); lim=float(sys.argv[3]) if len(sys.argv)>3 else 330
    while time.time()-t0<lim:
        time.sleep(5)
        if os.path.exists(L) and 'topics known' in open(L,errors='replace').read(): break
    print('desktop messages after',int(time.time()-t0),'s'); time.sleep(25)
    r=mon('info usb','info mice'); print(re.sub(r'\x1b\[[0-9;]*[A-Za-z]','',r)[-700:])
    mon('screendump '+o+'-0.ppm')
    mon('mouse_move -220 -190','mouse_move 5 5',wait=4); mon('screendump '+o+'-1.ppm')
    mon('mouse_button 1','mouse_button 0'); 
    mon(*['sendkey '+k for k in 'w h a t spc i s spc n i t p i c k e r'.split()],'sendkey ret',wait=12); mon('screendump '+o+'-2.ppm')
    # the web browser: its play button in the Agents panel (pointer is near 553,327), then an address
    mon(*['mouse_move 101 -4']*9, wait=3); mon('screendump '+o+'-3.ppm')
    mon('mouse_button 1','mouse_button 0',wait=15); mon('screendump '+o+'-4.ppm')
    mon('sendkey ctrl-l','sendkey ctrl-a',wait=1)
    mon(*['sendkey '+k for k in 'w w w dot w o l f r a m a l p h a dot c o m'.split()],'sendkey ret',wait=75); mon('screendump '+o+'-5.ppm')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
