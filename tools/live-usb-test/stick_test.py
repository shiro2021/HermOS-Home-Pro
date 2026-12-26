# usage: stick.py iso outprefix seconds : the simulated Wi-Fi stick is the only network; joins it on System > Network
import sys,socket,subprocess,time,os,re
iso,o=sys.argv[1:3]; M=o+'.sock'; L=o+'.log'
for f in (M,L):
    if os.path.exists(f): os.unlink(f)
q=subprocess.Popen(['qemu-system-x86_64','-machine','q35,i8042=off','-m','4096','-smp','2',*(['-cpu','host','-accel','kvm'] if os.access('/dev/kvm',os.W_OK) else ['-cpu','max','-accel','tcg,thread=multi']),
 '-drive','if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd','-nic','none','-chardev','socket,path='+o+'.stick,server=on,wait=off,id=st',
 '-device','qemu-xhci,id=x','-device','usb-kbd,bus=x.0','-device','usb-mouse,bus=x.0','-device','usb-redir,chardev=st,bus=x.0',
 '-audiodev','wav,id=snd0,path='+o+'.wav','-device','ich9-intel-hda','-device','hda-duplex,audiodev=snd0','-monitor','unix:'+M+',server,nowait','-cdrom',iso,'-display','none','-serial','file:'+L,'-no-reboot'])
S=subprocess.Popen(['python3',os.environ['STICK'],o+'.stick','HermOS Test','geheim123'],stdout=open(o+'.stick.log','w'),stderr=subprocess.STDOUT)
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
    # the icon row (V11.05): every program opens with a click, then Meta+K closes it
    from PIL import Image, ImageChops, ImageStat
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
    # the page redraws while the pointer moves, so look for the pointer's picture around the place it should be at
    tip=[None]
    def exact(x,y):
        for _ in range(6):
            im=shot(); X0,Y0=int(pos[0][0]),int(pos[0][1])
            if tip[0] is None: tip[0]=im.crop((X0+4,Y0+4,X0+16,Y0+20)); return
            best=None
            for yy in range(max(0,Y0-60),Y0+61):
                for xx in range(max(0,X0-60),X0+61):
                    d=sum(ImageStat.Stat(ImageChops.difference(im.crop((xx+4,yy+4,xx+16,yy+20)),tip[0])).sum)
                    if best is None or d<best[0]: best=(d,xx,yy)
            pos[0]=best[1:]; dx,dy=x-pos[0][0],y-pos[0][1]; print('pointer at',pos[0],'wanted',(x,y))
            if abs(dx)<=4 and abs(dy)<=4: return
            mon(f'mouse_move {int(dx)} {int(dy)}',wait=1); pos[0]=(x,y)
    click=lambda x,y,w=6: (goto(ox+x*k,oy+y*k),exact(ox+x*k,oy+y*k),mon('mouse_button 1','mouse_button 0',wait=w))
    ROW=lambda i: tuple(map(float,os.environ.get('ROWS','0,0,0').split(',')))[1]+i*tuple(map(float,os.environ.get('ROWS','0,0,0').split(',')))[2]
    X=float(os.environ.get('ROWS','0,0,0').split(',')[0])
    click(1140,334,8); mon(f'screendump {o}-n0.ppm')
    if X:
        # wait until the stick's network is in the list, then join it with its password
        for _ in range(40):
            if 'accesspoint | ssid: HermOS Test' in open(L,errors='replace').read(): break
            time.sleep(5)
        time.sleep(5); mon(f'screendump {o}-n1.ppm'); click(X,ROW(4)); mon(f'screendump {o}-n2.ppm')
        mon(*['sendkey '+c for c in 'g e h e i m 1 2 3'.split()],wait=2); mon(f'screendump {o}-n3.ppm'); mon('sendkey ret',wait=45); mon(f'screendump {o}-n4.ppm')
        log=open(L,errors='replace').read()
        print('PASS' if '10.0.7.55' in log else 'FAIL','Wi-Fi stick: address over WPA2'); print('PASS' if 'geheim123' not in log else 'FAIL','password not in the log')
finally:
    try: mon('quit')
    except Exception: pass
    time.sleep(1); q.kill(); S.kill()
