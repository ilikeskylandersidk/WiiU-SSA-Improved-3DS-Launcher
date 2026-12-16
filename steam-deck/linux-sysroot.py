# Downloads Debian 13 (amd64) libraries and headers from deb.debian.org and unpacks them into steam-deck/linux/sysroot, for
# building the Steam Deck version with clang on Windows: linux-sysroot.py  (checksums from the package list)
import sys,os,lzma,hashlib,urllib.request,subprocess,re,io,tarfile,shutil
base='https://deb.debian.org/debian/'; here=os.path.join(os.path.dirname(os.path.abspath(__file__)),'linux')
root=os.path.join(here,'sysroot'); debs=os.path.join(here,'debs'); os.makedirs(root,exist_ok=True); os.makedirs(debs,exist_ok=True)
def get(u):
    with urllib.request.urlopen(urllib.request.Request(u,headers={'User-Agent':'sysroot-script'}),timeout=120) as r: return r.read()
idx=os.path.join(here,'Packages')
if not os.path.exists(idx):
    rel=get(base+'dists/trixie/Release').decode()
    want=re.search(r'SHA256:(.*)',rel,re.S).group(1)
    want=re.search(r'([0-9a-f]{64})\s+\d+ main/binary-amd64/Packages\.xz',want).group(1)
    d=get(base+'dists/trixie/main/binary-amd64/Packages.xz'); assert hashlib.sha256(d).hexdigest()==want
    open(idx,'wb').write(lzma.decompress(d))
EXTRA={'libhidapi-hidraw0','libhidapi-dev','libhidapi-libusb0'}  # from sid: 0.15's hid_send_output_report
P={};prov={}
for b in open(idx,encoding='utf-8').read().split('\n\n'):
    f=dict(re.findall(r'^([A-Z][\w-]*): (.*)$',b,re.M))
    if 'Package' in f:
        P[f['Package']]=f
        for x in re.split(r',\s*',f.get('Provides','')):
            if x: prov.setdefault(x.split()[0],f['Package'])
sid=os.path.join(here,'Packages-sid')
if not os.path.exists(sid):
    rel=get(base+'dists/sid/Release').decode()
    want=re.search(r'([0-9a-f]{64})\s+\d+ main/binary-amd64/Packages\.xz',re.search(r'SHA256:(.*)',rel,re.S).group(1)).group(1)
    d=get(base+'dists/sid/main/binary-amd64/Packages.xz'); assert hashlib.sha256(d).hexdigest()==want
    open(sid,'wb').write(lzma.decompress(d))
for b in open(sid,encoding='utf-8').read().split('\n\n'):
    f=dict(re.findall(r'^([A-Z][\w-]*): (.*)$',b,re.M))
    if f.get('Package') in EXTRA: P[f['Package']]=f
skip={'libc-bin','debconf','perl','python3','init-system-helpers','dpkg','tar','install-info','adduser','passwd','systemd','dbus','ucf','perl-base','coreutils','bash','sh','mawk','gawk','libgl1-mesa-dri','libllvm19','mesa-libgallium','libx11-data','shared-mime-info','python3:any','linux-libc-dev-x'}
todo=sys.argv[1:] or ['libarchive-dev','libcurl4-openssl-dev','libfontconfig-dev','libharfbuzz-dev','libhidapi-dev','libopengl-dev',
    'libsdl2-dev','libsdl3-dev','libshaderc-dev','libstdc++-14-dev','libusb-1.0-0-dev','libvulkan-dev']
done=set()
while todo:
    n=todo.pop().split(':')[0]
    if n not in P: n=prov.get(n,n)
    if n in done or n in skip or n not in P or n.startswith(('python3','perl','fonts-')): continue
    done.add(n)
    for d in re.split(r',\s*',P[n].get('Depends','')+','+P[n].get('Pre-Depends','')):
        if d.strip(): todo.append(d.split('|')[0].split()[0])
tot=sum(int(P[n]['Size']) for n in done); print(len(done),'packages,',tot//2**20,'MB',flush=True)
links=[]
for n in sorted(done):
    f=P[n]; path=os.path.join(debs,os.path.basename(f['Filename']).replace(':','_'))
    if os.path.exists(path+'.ok'): continue
    d=get(base+f['Filename']); assert hashlib.sha256(d).hexdigest()==f['SHA256'],n
    pos=8
    while pos<len(d):
        name=d[pos:pos+16].decode().strip().rstrip('/'); size=int(d[pos+48:pos+58]); body=d[pos+60:pos+60+size]; pos+=60+size+(size&1)
        if name.startswith('data.tar'):
            assert name.endswith('.xz'),name
            t=tarfile.open(fileobj=io.BytesIO(body),mode='r:xz')
            for m in t:
                p=m.name.lstrip('./')
                if not re.match(r'(usr/)?(lib|lib64|include|share/(pkgconfig|doc))(/|$)',p) or '..' in p.split('/'): continue
                if p.startswith('usr/share/doc') and not p.endswith('copyright'): continue
                if not p.startswith('usr/'): p='usr/'+p
                o=os.path.join(root,*p.split('/'))
                if m.isfile(): os.makedirs(os.path.dirname(o),exist_ok=True); open(o,'wb').write(t.extractfile(m).read())
                elif m.issym() or m.islnk():
                    tgt=m.linkname if m.issym() else '/'+m.linkname.lstrip('./')
                    tgt=tgt if tgt.startswith('/') else os.path.dirname('/'+p)+'/'+tgt
                    tgt=os.path.normpath(tgt).replace('\\','/').lstrip('/')
                    if not tgt.startswith('usr/'): tgt='usr/'+tgt
                    links.append((o,tgt))
    open(path+'.ok','w').write(f['Version'])
# symlinks become copies (Windows)
for o,t in links:  # (an older package's copies)
    if os.path.isfile(o): os.remove(o)
for _ in range(6):
    rest=[]
    for o,t in links:
        s=os.path.join(root,*t.split('/'))
        if os.path.isfile(s):
            if not os.path.exists(o): os.makedirs(os.path.dirname(o),exist_ok=True); shutil.copyfile(s,o)
        elif os.path.isdir(s):
            if not os.path.exists(o): shutil.copytree(s,o)
        else: rest.append((o,t))
    links=rest
print('dangling',len(links),[os.path.basename(o) for o,_ in links][:12])
# the linker scripts name /lib and /lib64, which are links to /usr/lib and /usr/lib64 on Linux
l=os.path.join(root,'usr','lib','x86_64-linux-gnu')
for n in os.listdir(l):
    p=os.path.join(l,n)
    if n.endswith('.so') and os.path.getsize(p)<2000:
        s=open(p,'rb').read()
        if b'GROUP' in s or b'INPUT' in s: open(p,'wb').write(re.sub(rb'(?<!/usr)/lib(64)?/',rb'/usr/lib\1/',s))
