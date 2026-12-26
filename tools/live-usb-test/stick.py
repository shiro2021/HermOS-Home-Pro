#!/usr/bin/env python3
"""
A simulated TP-Link TL-WN72xN (Realtek RTL8188EUS, USB 2357:010c) for QEMU's usb-redir device

  stick.py <socket of the usb-redir chardev> [ssid [WPA2 passphrase]]

It speaks the usbredir protocol, answers the register accesses that Linux' rtl8xxxu driver makes, takes its
firmware, and plays an open network with a DHCP server. It has no radio and accepts everything: it proves that
the driver and its connection to HermOS work, not that a real stick does.
"""
import hashlib, hmac, os, select, socket, struct, sys, time, zlib

sock = socket.socket(socket.AF_UNIX)
for _ in range(100):
    try: sock.connect(sys.argv[1]); break
    except OSError: time.sleep(.2)
SSID = (sys.argv[2] if len(sys.argv) > 2 else "HermOS Test").encode()
PSK = sys.argv[3] if len(sys.argv) > 3 else None
VID, PID = 0x2357, 0x010c
MAC, AP = bytes.fromhex("020000001234"), bytes.fromhex("0200000000aa")
t0 = time.time(); log = lambda *a: print(f"{time.time()-t0:7.2f}", *a, flush=True)
seen = set()
def once(k, *a):
    if k not in seen: seen.add(k); log(*a)

HDR = "<III"                      # after the hello, packet ids have 64 bits (xhci needs it)
def send(typ, payload, id=0): sock.sendall(struct.pack(HDR, typ, len(payload), id) + payload)

# --- descriptors
dev = struct.pack("<BBHBBBBHHHBBBB", 18, 1, 0x200, 0, 0, 0, 64, VID, PID, 0, 1, 2, 3, 1)
EPS = [(0x81, 2, 512), (0x02, 2, 512), (0x03, 2, 512)]
conf = struct.pack("<BBBBBBB", 9, 4, 0, 0, len(EPS), 255, 255) + b"\xff\x00"
conf += b"".join(struct.pack("<BBBBHB", 7, 5, a, t, m, 0) for a, t, m in EPS)
conf = struct.pack("<BBHBBBBB", 9, 2, 9 + len(conf), 1, 1, 0, 0x80, 250) + conf
string = lambda s: bytes([2 + 2*len(s), 3]) + s.encode("utf-16le")
strings = {0: bytes([4, 3, 9, 4]), 1: string("Realtek"), 2: string("802.11n NIC"), 3: string("00E04C0001")}

# --- the chip
efuse_map = bytearray(b"\xff" * 512)
efuse_map[0:2] = b"\x29\x81"; efuse_map[0x10:0x3a] = b"\x28" * 0x2a; efuse_map[0xb9] = 0x20; efuse_map[0xba] = 0x1a
efuse_map[0xd7:0xdd] = MAC
efuse = b""
for off in range(64):
    b = efuse_map[off*8:off*8+8]
    if b != b"\xff"*8: efuse += bytes([((off & 7) << 5) | 0x0f, ((off >> 3) << 4)]) + b
efuse = efuse.ljust(1024, b"\xff")
reg = bytearray(65536); reg[0xf0:0xf4] = struct.pack("<I", 0x00000000)
fw_bytes = 0; rx_wait = []; radio = False

def read(a, n):
    if a <= 0x33 and a + n > 0x33:                                   # efuse data ready
        ad = reg[0x31] | (reg[0x32] & 3) << 8; reg[0x30] = efuse[ad]; reg[0x33] |= 0x80
    if a <= 6 < a + n: reg[6] |= 2                                    # APS_FSMCO: power ready
    if a <= 5 < a + n: reg[5] &= ~1                                   # MAC enable done
    if a <= 0x80 < a + n: reg[0x80] |= 0x04 | (0x40 if reg[0x80] & 2 else 0)   # checksum fine, firmware runs
    if a <= 0x1e3 < a + n: reg[0x1e3] &= 0x3f                         # link list written
    return bytes(reg[a:a+n])

def write(a, d):
    global fw_bytes, radio
    if 0x1000 <= a < 0x2000 and reg[0x80] & 1:
        fw_bytes += len(d); once("fw", "firmware download starts"); return
    reg[a:a+len(d)] = d
    if a <= 0x100 < a + len(d) + 1 and reg[0x100] & 0xc0 == 0xc0 and not radio: radio = True; log(f"chip is on, receiver enabled, firmware bytes {fw_bytes}")

RSN = bytes.fromhex("30140100000fac040100000fac040100000fac020000")      # WPA2-PSK, CCMP
def beacon():
    ie = bytes([0, len(SSID)]) + SSID + bytes([1, 8, 0x82, 0x84, 0x8b, 0x96, 12, 18, 24, 36, 3, 1, 6]) + (RSN if PSK else b"")
    f = struct.pack("<HH", 0x0080, 0) + b"\xff"*6 + AP + AP + b"\0\0" + struct.pack("<QHH", int((time.time()-t0)*1e6), 100, 0x0011 if PSK else 0x0001) + ie
    return f

def rx(frame, aes=False):                                                        # rtl8xxxu_rxdesc16, 32 bytes phy status, frame, FCS
    f = frame + struct.pack("<I", zlib.crc32(frame))
    d = struct.pack("<6I", len(f) | 4 << 16 | 1 << 26 | 3 << 28 | (4 << 20 if aes else 0), 0, 1 << 16, 0, 0, int((time.time()-t0)*1e6) & 0xffffffff)
    return d + bytes([40, 40]) + b"\0" * 30 + f

# --- the access point: open network, one client, DHCP server 10.0.7.1
air = []                                                              # frames waiting for the driver
seqno = 0
def mgmt(sub, body):
    global seqno; seqno += 1
    air.append(struct.pack("<HH", sub << 4, 0) + MAC + AP + AP + struct.pack("<H", (seqno & 0xfff) << 4) + body)

def csum(b):
    b += b"\0" * (len(b) & 1); t = sum(struct.unpack(f">{len(b)//2}H", b))
    while t >> 16: t = (t & 0xffff) + (t >> 16)
    return ~t & 0xffff

def data(eth_type, payload, dst=MAC):
    """a data frame; after the WPA2 handshake as the chip delivers it: decrypted, with CCMP header and MIC still there"""
    global seqno; seqno += 1
    head = struct.pack("<HH", 0x4208 if secured else 0x0208, 0) + dst + AP + AP + struct.pack("<H", (seqno & 0xfff) << 4)
    body = bytes.fromhex("aaaa03000000") + struct.pack(">H", eth_type) + payload
    if secured:
        key = 1 if dst[0] & 1 else 0
        body = bytes([seqno & 255, seqno >> 8, 0, 0x20 | key << 6, 0, 0, 0, 0]) + body + b"\0"*8
    air.append((head + body, True) if secured else head + body)

# --- WPA2: the access point's side of the 4-way handshake
waiting = None                                                        # message 1 repeats until it is answered: [number, time]
replay = 0
secured = False; anonce = os.urandom(32); gtk = os.urandom(16); ptk = None
def eapol(info, nonce, body=b"", replay=1):
    m = bytes([2, 3]) + struct.pack(">H", 95 + len(body)) + struct.pack(">BHHQ", 2, info, 16, replay) + nonce + b"\0"*32
    mic = b"\0"*16
    if info & 0x100: mic = hmac.new(ptk[:16], m + mic + struct.pack(">H", len(body)) + body, hashlib.sha1).digest()[:16]
    data(0x888e, m + mic + struct.pack(">H", len(body)) + body)

def handshake(m):
    global ptk, secured, waiting, replay
    info = struct.unpack(">H", m[5:7])[0]; snonce, mic = m[17:49], m[81:97]
    if not info & 0x200:                                              # message 2
        pmk = hashlib.pbkdf2_hmac("sha1", PSK.encode(), SSID, 4096, 32)
        seed = min(AP, MAC) + max(AP, MAC) + min(anonce, snonce) + max(anonce, snonce)
        ptk = b"".join(hmac.new(pmk, b"Pairwise key expansion\0" + seed + bytes([i]), hashlib.sha1).digest() for i in range(4))[:48]
        good = hmac.new(ptk[:16], m[:81] + b"\0"*16 + m[97:], hashlib.sha1).digest()[:16] == mic
        log("WPA2: passphrase", "correct" if good else "WRONG")
        if not good: return
        waiting = None; replay = struct.unpack(">Q", m[9:17])[0]
        from cryptography.hazmat.primitives.keywrap import aes_key_wrap
        kde = RSN + bytes([0xdd, 22, 0, 0x0f, 0xac, 1, 1, 0]) + gtk
        kde += b"\xdd" + b"\0" * ((-len(kde) - 1) % 8)
        eapol(0x13ca, anonce, aes_key_wrap(ptk[16:32], kde), replay + 1)
    elif ptk: secured = True; log("WPA2: keys installed, connection is encrypted")

def ip(proto, src, dst, body):
    h = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(body), 1, 0, 64, proto, 0, src, dst)
    return h[:10] + struct.pack(">H", csum(h)) + h[12:] + body

ME, CLIENT = bytes([10, 0, 7, 1]), bytes([10, 0, 7, 55])
def dhcp(p):
    xid = p[4:8]; o = p[240:]; kind = None
    while o and o[0] != 255:
        if o[0] == 0: o = o[1:]; continue
        if o[0] == 53: kind = o[2]
        o = o[2 + o[1]:]
    log("DHCP", {1: "discover", 3: "request"}.get(kind, kind), "received")
    if kind not in (1, 3): return
    r = struct.pack(">BBBB4sHH4s4s4s4s", 2, 1, 6, 0, xid, 0, 0x8000, b"\0"*4, CLIENT, ME, b"\0"*4) + MAC + b"\0"*10 + b"\0"*192
    r += bytes.fromhex("63825363") + bytes([53, 1, 2 if kind == 1 else 5, 54, 4]) + ME + bytes([51, 4, 0, 0, 14, 16, 1, 4, 255, 255, 255, 0, 3, 4]) + ME + bytes([6, 4]) + ME + b"\xff"
    r = r.ljust(300, b"\0")
    data(0x0800, ip(17, ME, b"\xff"*4, struct.pack(">HHHH", 67, 68, 8 + len(r), 0) + r), b"\xff"*6)

def tx(ep, d):
    f = d[32:]                                                        # after the 32-byte descriptor of the 8188e
    fc = struct.unpack("<H", f[:2])[0]; typ, sub = fc >> 2 & 3, fc >> 4 & 15
    once((typ, sub), f"driver sends type {typ} subtype {sub}, {len(f)} bytes")
    if typ == 0 and sub == 11: mgmt(11, struct.pack("<HHH", 0, 2, 0))
    if typ == 0 and sub in (0, 2):
        mgmt(sub + 1, struct.pack("<HHH", 1, 0, 0xc001) + bytes([1, 8, 0x82, 0x84, 0x8b, 0x96, 12, 18, 24, 36]))
        global secured, waiting; secured = False
        if PSK and sub in (0, 2): waiting = [1, time.time() + .2]
    if typ == 2 and not sub & 4:
        b = f[26 if sub & 8 else 24:]
        if fc & 0x4000: b = b[8:]                                     # CCMP header, the chip encrypts
        et = struct.unpack(">H", b[6:8])[0]; b = b[8:]
        if et == 0x888e and PSK: handshake(b)
        if et == 0x0800 and b[9] == 17 and b[22:24] == b"\0\x43": dhcp(b[28:])
        if et == 0x0806 and b[6:8] == b"\0\1" and b[24:28] == ME:
            log("ARP request for the gateway"); data(0x0806, b[:6] + b"\0\2" + AP + ME + b[8:18])

def control(id, p):
    ep, req, rt, st, val, idx, ln = struct.unpack("<BBBBHHH", p[:10]); data = p[10:]; out = b""
    if rt == 0xc0 and req == 5: out = read(val, ln)
    elif rt == 0x40 and req == 5: write(val, data)
    elif rt == 0x80 and req == 6:
        t, i = val >> 8, val & 255
        out = {1: dev, 2: conf, 3: strings.get(i, b"")}.get(t, b"")[:ln]
        if not out: st = 4
    elif rt == 0x80 and req == 0: out = b"\0\0"[:ln]
    elif rt & 0x80: log(f"control in {rt:#x} {req} {val:#x} {ln}"); st = 4
    n = len(out) if rt & 0x80 else ln
    send(100, struct.pack("<BBBBHHH", ep, req, rt, st, val, idx, n) + out, id)

def hello(): send(0, b"hermos fake stick".ljust(64, b"\0") + struct.pack("<I", 1 << 1 | 1 << 4 | 1 << 5 | 1 << 6))

def connect():
    count = [(0x81), 0x02, 0x03]; typ = bytearray(b"\xff"*32); mps = [0]*32; typ[0] = typ[16] = 0; mps[0] = mps[16] = 64
    for a, t, m in EPS: i = (a & 0x80) >> 3 | a & 15; typ[i] = t; mps[i] = m
    info = lambda v: bytes([v]) + b"\0"*31
    send(4, struct.pack("<I", 1) + info(0) + info(255) + info(255) + info(255))
    send(5, bytes(typ) + b"\0"*32 + b"\0"*32 + struct.pack("<32H", *mps))
    send(1, struct.pack("<BBBBHHH", 2, 0, 0, 0, VID, PID, 0x0200)); log("stick plugged in")

hello(); buf = b""; last = 0; beacons = 0; started = False
while True:
    r, _, _ = select.select([sock], [], [], .05)
    if r:
        d = sock.recv(1 << 20)
        if not d: log("closed"); break
        buf += d
    while len(buf) >= struct.calcsize(HDR):
        n = struct.calcsize(HDR); t, l, id = struct.unpack(HDR, buf[:n])
        if len(buf) < n + l: break
        p = buf[n:n+l]; buf = buf[n+l:]
        if t == 0:
            HDR = "<IIQ"; log("host:", p[:64].rstrip(b"\0").decode()); connect()
        elif t == 3: log("reset")
        elif t == 6: send(8, bytes([0, p[0]]), id); once("cfg", "configuration", p[0])
        elif t == 7: send(8, bytes([0, 1]), id)
        elif t == 9: send(11, bytes([0, p[0], p[1]]), id)
        elif t == 10: send(11, bytes([0, p[0], 0]), id)
        elif t == 100: control(id, p)
        elif t == 101:
            ep, st, ln, stream, hi = struct.unpack("<BBHIH", p[:10]); ln |= hi << 16
            if ep & 0x80: once("rx", "driver waits for frames"); rx_wait.append((id, ep, ln))
            else: tx(ep, p[10:]); send(101, struct.pack("<BBHIH", ep, 0, ln & 0xffff, stream, ln >> 16), id)
        elif t == 21:                                                 # cancel
            for w in rx_wait:
                if w[0] == id: rx_wait.remove(w); send(101, struct.pack("<BBHIH", w[1], 1, 0, 0, 0), id); break
        else: once(("t", t), "message", t, l)
    if waiting and time.time() > waiting[1]:
        if waiting[0] > 1: log('router repeats key message 1')
        eapol(0x008a, anonce, b'', waiting[0]); waiting = [waiting[0] + 1, time.time() + 1] if waiting[0] < 10 else None
    if rx_wait and radio and air:
        id, ep, ln = rx_wait.pop(0); f = air.pop(0); d = (rx(*f) if isinstance(f, tuple) else rx(f))[:ln]
        send(101, struct.pack("<BBHIH", ep, 0, len(d), 0, 0) + d, id)
    elif rx_wait and radio and time.time() - last > .1:
        last = time.time(); id, ep, ln = rx_wait.pop(0); d = rx(beacon())[:ln]; beacons += 1
        send(101, struct.pack("<BBHIH", ep, 0, len(d), 0, 0) + d, id)
        if beacons in (1, 50, 500): log("beacons delivered:", beacons)
