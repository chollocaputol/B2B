"""THESIS research SD extractor: choose type and numbered/legacy file; REC2: bounded read retries and resumable independent verification."""
import argparse, csv, hashlib, io, json, re, tempfile, time, zlib
from contextlib import contextmanager
from datetime import datetime, timezone, timedelta
from pathlib import Path
UUID=re.compile(r'[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}')
NUMBER=re.compile(r'(?:0[1-9]|[1-9][0-9]{1,7})')
FOLDERS={'T':'telemetry','W':'weather'}
def valid_token(s):return bool(NUMBER.fullmatch(s) or UUID.fullmatch(s))
UTC_PATTERN=re.compile(r'\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z')
PHT=timezone(timedelta(hours=8))
def require(ok,msg):
    if not ok: raise RuntimeError(msg)
BUSY='[REX] BUSY RECORDING_OR_SHORE'
CHUNK=192
READ_TIMEOUT=15.0
LATE_GRACE=2.0
MAX_ATTEMPTS=4
class Connection:
    def __init__(self,port,log,node):
        self.port=port;self.log=log;self.node=node;self.buffer=bytearray();self.ready=False
        self.retried={};self.retries=0;self.duplicates=0
    def note(self,line):
        self.log.write(line+'\n');self.log.flush()
        print(line,flush=True)
    def read(self):
        data=self.port.readline()
        if not data:return None
        self.buffer.extend(data)
        require(len(self.buffer)<=16384,'Overlong serial line')
        if not self.buffer.endswith(b'\n'):return None
        line=self.buffer.decode('ascii',errors='replace').strip();self.buffer.clear()
        # Capture selected runtime diagnostics, not full payloads or Wi-Fi credentials.
        if line.startswith(('[IDENTITY]','[RESEARCH]','[SHORE]','[UPTIME-A]','[STUDY-SF] RECORD_MODE=','[STUDY-SF] CLOUD_SYNC_READY','[STUDY-SF] STORAGE_START_FAILED','[STUDY-SF] STORAGE_WRITE_FAILED','[STUDY-SF] SYNC_READ_OR_RECLAIM_FAILED','[STUDY-SF] CLOUD_CONFIG_UNAVAILABLE_OR_WRONG_NODE')):
            self.note(line)
            if line.startswith('[IDENTITY] READY id='):require(line.startswith(f'[IDENTITY] READY id={self.node} '),'Wrong vessel identity')
            require(not ('GATE=ALLOWED' in line or 'RECORD_MODE=CONTINUOUS' in line),'Unsafe export state; stop, preserve SD')
            require(not ('STORAGE_START_FAILED' in line or 'STORAGE_WRITE_FAILED' in line),'Storage failure; stop, preserve SD')
        return line
    def wait(self,seconds):
        until=time.monotonic()+seconds
        while time.monotonic()<until:
            line=self.read()
            require(not (line and line.startswith('[REX] ')),'Unexpected stale export reply; stop')
    def request(self,cmd):
        fields=cmd.split()
        if len(fields)==5 and fields[:2]==['SD','R']:
            stream,token,off=fields[2:]
            require(stream in FOLDERS and valid_token(token) and off.isascii() and off.isdecimal() and 0<=int(off)<=64000000,'Invalid read request')
            key=('[REX]','DATA',str(self.node),stream,token,off)
            require(key not in self.retried,'Previously retried offset repeated in same pass')
            raw=(cmd+'\n').encode('ascii')
            for attempt in range(1,MAX_ATTEMPTS+1):
                self.log.write(f'REQUEST {cmd} attempt={attempt}\n');self.log.flush()
                require(self.port.write(raw)==len(raw),'Short serial write');self.port.flush()
                for seconds in (READ_TIMEOUT,LATE_GRACE):
                    deadline=time.monotonic()+seconds
                    while time.monotonic()<deadline:
                        line=self.read()
                        if not line or not line.startswith('[REX] '):continue
                        got=tuple(line.split()[:6])
                        if got!=key and got in self.retried:
                            require(line==self.retried[got],'Conflicting delayed DATA reply')
                            self.duplicates+=1;self.note('Ignored identical delayed DATA at '+got[5]);continue
                        if attempt>1 and got==key:self.retried[key]=line
                        return line
                require(not self.buffer,'Incomplete serial line after timeout; checkpoint retained')
                if attempt<MAX_ATTEMPTS:
                    self.retries+=1;self.note(f'RETRY: no reply at offset {int(off):,}; resending identical read ({attempt+1}/{MAX_ATTEMPTS})')
            raise RuntimeError(f'No export reply for {cmd} after {MAX_ATTEMPTS} attempts; checkpoint retained')
        return self.request_once(cmd)
    def request_once(self,cmd):
        self.log.write('REQUEST '+cmd+'\n');self.log.flush()
        raw=(cmd+'\n').encode('ascii');require(self.port.write(raw)==len(raw),'Short serial write');self.port.flush();deadline=time.monotonic()+READ_TIMEOUT
        while time.monotonic()<deadline:
            line=self.read()
            if line and line.startswith('[REX] '):return line
        raise RuntimeError(f'No export reply for {cmd}; no blind retry after timeout')
def command(port,cmd):
    # Only retry an explicit, terminal admission refusal during initial discovery.
    # After first successful reply, any subsequent BUSY is a hard stop.
    until=time.monotonic()+60
    while True:
        line=port.request(cmd)
        if line==BUSY and not port.ready:
            port.note(line)
            if time.monotonic()>=until:raise RuntimeError('Persistent BUSY on same connection; see USB_DIAGNOSTIC.log')
            port.wait(3);continue
        if line.startswith(('[REX] ERROR','[REX] BUSY')):raise RuntimeError(line)
        port.ready=True;return line.split()
def files(port,node,stream):
    names=[]
    for i in range(10001):
        row=command(port,f'SD L {stream} {i}')
        require(row[2:5]==[str(node),stream,str(i)],'List reply identity mismatch')
        if row[1]=='END' and len(row)==5:return names
        require(len(row)==6 and row[1]=='LIST' and valid_token(row[5]) and row[5] not in names,'Invalid/duplicate list reply');names.append(row[5])
    raise RuntimeError('Directory exceeds export list bound')
def chunk(conn,node,stream,token,off,total=None):
    row=command(conn,f'SD R {stream} {token} {off}')
    require(len(row)==10 and row[:6]==['[REX]','DATA',str(node),stream,token,str(off)],'Chunk identity mismatch')
    size,n=int(row[6]),int(row[7])
    require(0<=size<=64000000 and (total is None or total==size) and 0<=off<=size and n==min(CHUNK,size-off),'Invalid or changing file extent')
    b=b'' if row[9]=='-' else bytes.fromhex(row[9])
    require(len(b)==n and zlib.crc32(b)==int(row[8],16),'Chunk CRC mismatch')
    return size,b
def utc_now():
    return datetime.now(timezone.utc).isoformat(timespec='seconds').replace('+00:00','Z')

def parse_utc(value):
    if not value or not UTC_PATTERN.fullmatch(value): return None
    try: return datetime.strptime(value,'%Y-%m-%dT%H:%M:%SZ').replace(tzinfo=timezone.utc)
    except ValueError: return None

def csv_metadata(binary,node,token,stream):
    # Read the actual recording; never substitute PC time or directory order for capture time.
    binary.seek(0)
    wrapper=io.TextIOWrapper(binary,encoding='ascii',newline='')
    try:
        reader=csv.DictReader(wrapper,strict=True)
        required={'recorder_node_id','boot_uuid','record_no','uptime_ms','captured_at_utc', 'event' if stream=='T' else 'record_type'}
        require(reader.fieldnames and len(set(reader.fieldnames))==len(reader.fieldnames) and required.issubset(reader.fieldnames),'Unexpected research CSV header')
        count=timed=bad_time=0;first=last=None;min_ms=max_ms=None;boot=token if UUID.fullmatch(token) else None
        for row in reader:
            require(None not in row and all(v is not None for v in row.values()),'Malformed research CSV row')
            require(UUID.fullmatch(row['boot_uuid']),'Invalid CSV boot UUID')
            if boot is None:boot=row['boot_uuid']
            require(row['recorder_node_id']==str(node) and row['boot_uuid']==boot,'CSV vessel/boot identity mismatch')
            ms=int(row['uptime_ms']);require(0<=ms<=0xffffffff,'Invalid uptime')
            min_ms=ms if min_ms is None else min(min_ms,ms);max_ms=ms if max_ms is None else max(max_ms,ms)
            count+=1;stamp=parse_utc(row['captured_at_utc'])
            if stamp is not None:
                timed+=1;first=stamp if first is None else min(first,stamp);last=stamp if last is None else max(last,stamp)
            elif row['captured_at_utc']: bad_time+=1
        fmt=lambda d:d.strftime('%Y-%m-%dT%H:%M:%SZ') if d else None
        return dict(boot_uuid=boot,rows=count,timed_rows=timed,invalid_timestamp_rows=bad_time,first_capture_utc=fmt(first),last_capture_utc=fmt(last),min_uptime_ms=min_ms,max_uptime_ms=max_ms)
    finally: wrapper.detach()

def catalog(conn,node,stream):
    names=files(conn,node,stream);require(names,'No recording files in selected directory')
    numbered=sorted((n for n in names if NUMBER.fullmatch(n)),key=int,reverse=True)
    legacy=sorted(n for n in names if UUID.fullmatch(n))
    return numbered+legacy

def choose_stream():
    print('\n1. Telemetry\n2. Weather and battery\n0. Exit')
    while True:
        choice=input('Choose recording type [1/2/0]: ').strip()
        if choice=='0': return None
        if choice in ('1','2'): return {'1':'T','2':'W'}[choice]
        print('Enter 1, 2 or 0.')

def choose_files(entries,node,stream):
    print(f'\nSD recordings: {FOLDERS[stream]}/v{node:04d}/')
    print('Numbered recordings: highest retained number first. Legacy UUID order is not chronological.')
    newest=next((n for n in entries if NUMBER.fullmatch(n)),None)
    for i,name in enumerate(entries,1):
        tag=' (Latest numbered file)' if name==newest else (' (Legacy; date unknown)' if UUID.fullmatch(name) else '')
        print(f'{i}. {name}.csv{tag}')
    print('A. All listed recordings\n0. Exit without saving')
    while True:
        choice=input('Choose recording file [number/A/0]: ').strip().lower()
        if choice=='0':return []
        if choice=='a':return entries
        if choice.isascii() and choice.isdecimal() and len(choice)<=6 and 1<=int(choice)<=len(entries):return [entries[int(choice)-1]]
        print('Choose a listed number, A or 0.')

def atomic_json(path,data):
    tmp=path.with_suffix(path.suffix+'.tmp')
    tmp.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8');tmp.replace(path)

def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(65536),b''):h.update(b)
    return h.hexdigest()

def load_json(path):return json.loads(path.read_text(encoding='utf-8'))

@contextmanager
def session(port,node,out):
    import serial
    s=serial.Serial(port=None,baudrate=115200,timeout=.5,write_timeout=2)
    try:
        s.dtr=False;s.rts=False;s.port=port;s.open()
        with tempfile.NamedTemporaryFile(mode='w',encoding='utf-8',prefix='USB_',suffix='.log',dir=out,delete=False) as log:
            conn=Connection(s,log,node)
            conn.note('Fresh connection; observing for 35 seconds without requesting reset')
            conn.wait(35);yield conn
    finally:s.close()

def paths(out,node,stream,token):
    folder=out/FOLDERS[stream]/f'v{node:04d}';folder.mkdir(parents=True,exist_ok=True)
    return folder/(token+'.csv'),folder/(token+'.csv.partial'),folder/(token+'.checkpoint.json')

def validate_checkpoint(st,node,stream,token,part):
    require(st.get('identity')==[node,stream,token],'Checkpoint identity mismatch')
    total=st.get('total');require(type(total) is int and 0<total<=64000000,'Invalid checkpoint extent')
    off=part.stat().st_size
    require(0<=off<=total and (off==total or off%CHUNK==0),'Partial length invalid')
    require(st.get('phase') in ('download','verify'),'Invalid checkpoint phase')
    if st['phase']=='verify':
        v=st.get('verified_bytes');require(type(v) is int and 0<=v<=total and (v==total or v%CHUNK==0),'Invalid verification offset')
        require(off==total and digest(part)==st.get('sha256'),'Local file differs from verification checkpoint')
    return total,off

def download(conn,node,stream,token,part,checkpoint):
    if checkpoint.exists():
        st=load_json(checkpoint);require(part.is_file(),'Checkpoint has no partial file')
        total,off=validate_checkpoint(st,node,stream,token,part)
        require(st['phase']=='download','Not a download checkpoint')
    else:
        require(not part.exists(),'Unbound partial file; preserve and inspect')
        total=None;off=0;st={'identity':[node,stream,token],'phase':'download'}
    size,first=chunk(conn,node,stream,token,0,total)
    require(size>0,'Empty CSV');total=size;st['total']=total
    if off:
        with part.open('rb') as f:require(f.read(len(first))==first,'Original SD first chunk differs')
    else:
        with part.open('xb') if not part.exists() else part.open('ab') as f:f.write(first)
        off=len(first)
    atomic_json(checkpoint,st)
    print(f'Download resume: {off:,}/{total:,}',flush=True)
    with part.open('ab') as f:
        while off<total:
            _,b=chunk(conn,node,stream,token,off,total);f.write(b);off+=len(b)
            if off==total or off%(CHUNK*100)==0:print(f'Download {off:,}/{total:,}',flush=True)
    st.update(phase='verify',sha256=digest(part),verified_bytes=0);atomic_json(checkpoint,st)

def verify(conn,node,stream,token,part,checkpoint):
    st=load_json(checkpoint);total,_=validate_checkpoint(st,node,stream,token,part)
    require(st['phase']=='verify','Download is not complete')
    v=st['verified_bytes'];print(f'Independent verification resume: {v:,}/{total:,}',flush=True)
    # When resuming a later offset, reconfirm identity, extent and first bytes.
    if v:
        _,first=chunk(conn,node,stream,token,0,total)
        with part.open('rb') as f:require(f.read(len(first))==first,'SD first chunk differs')
    with part.open('rb') as f:
        f.seek(v)
        try:
            while v<total:
                _,b=chunk(conn,node,stream,token,v,total)
                require(f.read(len(b))==b,f'SD verification mismatch at {v}')
                v+=len(b)
                if v==total or v%(CHUNK*100)==0:
                    st['verified_bytes']=v;atomic_json(checkpoint,st);print(f'Verify {v:,}/{total:,}',flush=True)
        finally:
            require(digest(part)==st['sha256'],'Local file changed during verification')
            st['verified_bytes']=v;atomic_json(checkpoint,st)
    with part.open('rb') as f:meta=csv_metadata(f,node,token,stream)
    return dict(recording_number=int(token) if NUMBER.fullmatch(token) else None,bytes=total,sha256=st['sha256'],**meta,exported_at_utc=utc_now(),verification='CRC-checked download and independent complete byte comparison across separate read-only sessions; CSV metadata validated')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',required=True);p.add_argument('--node',required=True,type=int,choices=(2,3));p.add_argument('--resume',type=Path,help='REC2 output workspace to resume')
    a=p.parse_args();print(f'=== THESIS SD EXTRACTOR REC2 | V{a.node:03d} | {a.port} ===')
    if a.resume:
        out=a.resume.resolve();plan=load_json(out/'EXPORT_PLAN.json');require(plan.get('version')==2 and plan.get('node')==a.node,'Wrong workspace or node')
        stream=plan['stream'];selected=plan['selected']
    else:
        stream=choose_stream()
        if stream is None:return
        downloads=Path.home()/'Downloads';require(downloads.is_dir(),'Downloads directory not found')
        out=Path(tempfile.mkdtemp(prefix=f'THESIS_REC2_EXPORT_V{a.node:03d}_',dir=downloads))
        selected=None
    print('Local output:',out,flush=True)
    print('Original card mounted; SOS_ARMED; no active emergency, recording or shore sync; close other monitors. No firmware write or reset requested.')
    require(input(f'Type V{a.node:03d} READ ONLY EXPORT to continue: ').strip()==f'V{a.node:03d} READ ONLY EXPORT','Cancelled')
    if selected is None:
        with session(a.port,a.node,out) as conn:
            selected=choose_files(catalog(conn,a.node,stream),a.node,stream)
        if not selected:return
        atomic_json(out/'EXPORT_PLAN.json',dict(version=2,node=a.node,stream=stream,selected=selected))
    require(stream in FOLDERS and isinstance(selected,list) and selected and len(set(selected))==len(selected) and all(isinstance(t,str) and valid_token(t) for t in selected),'Invalid export plan')
    manifest=out/'EXPORT_MANIFEST.json';report=load_json(manifest) if manifest.exists() else []
    require(isinstance(report,list),'Invalid manifest');known={x['path']:x for x in report};require(len(known)==len(report),'Duplicate manifest path')
    expected={f'{FOLDERS[stream]}/v{a.node:04d}/{t}.csv' for t in selected};require(set(known)<=expected,'Unexpected manifest file')
    for token in selected:
        dest,part,checkpoint=paths(out,a.node,stream,token);rel=dest.relative_to(out).as_posix()
        if rel in known:
            require(dest.is_file() and dest.stat().st_size==known[rel]['bytes'] and digest(dest)==known[rel]['sha256'],'Completed file modified')
            print('Already verified:',rel);continue
        require(not dest.exists(),'Unmanifested final file; preserve and inspect')
        if not checkpoint.exists() or load_json(checkpoint).get('phase')=='download':
            with session(a.port,a.node,out) as conn:
                require(token in catalog(conn,a.node,stream),'Selected recording missing')
                download(conn,a.node,stream,token,part,checkpoint)
        # Never verify in the download session: a delayed reply from the first
        # pass must not count as a second independent read of the same offset.
        with session(a.port,a.node,out) as conn:
            require(token in catalog(conn,a.node,stream),'Selected recording missing')
            rec=verify(conn,a.node,stream,token,part,checkpoint)
        rec['path']=rel;part.rename(dest);report.append(rec);atomic_json(manifest,report)
        print('VERIFIED',rel,rec['sha256'],flush=True)
    print('USB EXPORT PASS: selected files independently verified; no SD deletions',flush=True)

if __name__=='__main__':
    try:main()
    except (Exception,KeyboardInterrupt) as e:raise SystemExit('STOP: '+str(e))
