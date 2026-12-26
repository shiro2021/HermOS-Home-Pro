# usage: t.py iso outprefix : boots with only USB input, types into the ask bar over USB, takes screenshots
import sys,socket,subprocess,time,os,re
iso,o=sys.argv[1:3]; M=o+'.sock'; L=o+'.log'
for f in (M,L):
    if os.path.exists(f): os.unlink(f)
q=subprocess.Popen(['qemu-system-x86_64','-machine','q35,i8042=off','-m','4096','-smp','2','-cpu','host','-accel','kvm',
 '-drive','if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd','-nic','user,model=e1000',*(['-drive','file='+os.environ['DISK']+',if=none,id=d0,format=raw','-device','ide-hd,drive=d0,bus=ide.0,model=G537N'] if 'DISK' in os.environ else []),
 '-device','qemu-xhci,id=x','-device','usb-kbd,bus=x.0','-device','usb-mouse,bus=x.0',
 '-audiodev','wav,id=snd0,path='+o+'.wav','-device','ich9-intel-hda','-device','hda-duplex,audiodev=snd0','-monitor','unix:'+M+',server,nowait','-cdrom',iso,'-display','none','-serial','file:'+L,'-no-reboot'])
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
    # the icon row (V11.05): every program opens with a click, then Meta+K closes it
    from PIL import Image, ImageChops
    n=[0]
    def shot():
        n[0]+=1; f=f'{o}-p{n[0]}.ppm'; mon('screendump '+f,wait=1); im=Image.open(f).convert('RGB'); im.load(); os.unlink(f); return im
    def boxes(a,b,old):          # where the pointer is now: changed pixels away from its old place
        d=ImageChops.difference(a,b).convert('L').point(lambda v:255 if v>40 else 0)
        d.paste(0,(0,d.height-30,d.width,d.height))
        if old: d.paste(0,(int(old[0])-4,int(old[1])-4,int(old[0])+30,int(old[1])+34))
        return d.getbbox()
    pos=[None]
    def goto(x,y):
        a=shot()
        if pos[0] is None:
            mon('mouse_move 60 60',wait=1); b=shot(); r=boxes(a,b,None)      # both places, the new one is the lower right
            pos[0]=(r[2]-22,r[3]-28); a=b
        for _ in range(14):
            dx,dy=x-pos[0][0],y-pos[0][1]
            if abs(dx)<14 and abs(dy)<12: return True
            c=lambda v:max(-100,min(100,int(v*0.9) or (1 if v>0 else -1)))
            mon(f'mouse_move {c(dx)} {c(dy)}',wait=.6); b=shot(); r=boxes(a,b,pos[0]); a=b
            if r and r[2]-r[0]<90 and r[3]-r[1]<90: pos[0]=(r[0],r[1])
            else: pos[0]=(pos[0][0]+c(dx),pos[0][1]+c(dy))
        return False
    W,H=shot().size; k=min(W/1536,H/1024); ox=(W-1536*k)/2; oy=(H-1024*k)/2
    keys={'notes':'h e r m o s spc n o t e ret minus spc o n e ret t w o'.split()+['ctrl-p'],'calendar':'c o f f e e ret'.split(),'calculator':'1 2 asterisk 1 2 ret'.split(),'lyra':['ret'],'terminal':'e c h o spc h e r m o s minus s h e l l spc shift-dot spc slash d e v slash l o g ret'.split()}
    for i,name in enumerate(['files','notes','calendar','clock','calculator','lyra','iris','terminal']):
        ok=goto(ox+(427+74*i)*k, oy+40*k); mon('mouse_button 1','mouse_button 0',wait=14)
        mon(*['sendkey '+x for x in keys.get(name,[])],wait=3)
        mon(f'screendump {o}-{3+i}.ppm'); print('icon',name,'pointer at',pos[0],'reached' if ok else 'NOT reached')
        if name=='lyra': time.sleep(3); mon(f'screendump {o}-8.ppm',wait=1); time.sleep(12)
        if name=='iris':
            mon('sendkey ctrl-l','sendkey ctrl-a',wait=1)
            mon(*['sendkey '+x for x in 'w w w dot w o l f r a m a l p h a dot c o m'.split()],'sendkey ret',wait=60); mon(f'screendump {o}-iris.ppm')
        mon('sendkey meta_l-k',wait=4)
    # the internet search: ask, then click the button in Shiro's answer (400 wide, at the bottom centre)
    goto(ox+560*k,oy+322*k); mon('mouse_button 1','mouse_button 0',wait=2)
    mon(*['sendkey '+x for x in 'h o w spc h i g h spc i s spc m u s a l a ret'.split()],wait=20); mon(f'screendump {o}-ask.ppm')
    goto(W/2,H-20-29); mon('mouse_button 1','mouse_button 0',wait=80); mon(f'screendump {o}-search.ppm')
    log=open(L,errors='replace').read()
    print('PASS' if re.search(r'^\[init -> apps -> vfs\d\] .*hermos-shell',log,re.M) or re.search(r'\] hermos-shell',log) else 'FAIL','terminal: the shell answers'); print('PASS' if not re.search(r'child "bash\d" exited',log) else 'FAIL','terminal: the shell keeps running')
    m=re.search(r'search \d+: done, (\d+) pages, (\d+) sentences',log); print('PASS' if m and int(m[2]) else 'FAIL','internet search:',m[0] if m else 'no result')
    print('PASS' if "hermos_files: scanned '/Home'" in log else 'FAIL','files'); print('PASS' if "Cell 2 hosting 'apps -> wbcell2" in log or 'w1_script: ok' in log else 'FAIL','iris')
    if 'DISK' in os.environ: print('PASS' if 'HermOS data partition: ahci0 partition 8' in log and 'hermos_folders: created Calendar' in log else 'FAIL','data partition in use')
    for x in ['notes','calendar','clock','calculator','lyra']: print('PASS' if f'hermos_app: {x} ready' in log and f"Cell 2 hosting 'apps -> {x}2" in log else 'FAIL',x)
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill()
import wave,audioop
try:
    w=wave.open(o+'.wav','rb'); d=w.readframes(w.getnframes()); n=w.getframerate()*w.getnchannels()*w.getsampwidth()
    loud=[audioop.rms(d[i:i+n],w.getsampwidth()) for i in range(0,len(d),n)]; hit=[i for i,v in enumerate(loud) if v>100]
    print('sound recorded:',len(loud),'s, loud in',len(hit),'s, highest level',max(loud or [0]))
except Exception as e: print('sound: no recording',e)
