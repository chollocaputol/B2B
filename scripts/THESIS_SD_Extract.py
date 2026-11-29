"""THESIS research SD extractor: choose type and numbered/legacy file; verified read-only retrieval."""
import argparse, csv, hashlib, io, json, re, tempfile, time, zlib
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
class Connection:
    def __init__(self,port,log,node):
        self.port=port;self.log=log;self.node=node;self.buffer=bytearray();self.ready=False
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
        self.log.write('REQUEST '+cmd+'\n');self.log.flush()
        self.port.write((cmd+'\n').encode('ascii'));self.port.flush();deadline=time.monotonic()+15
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
def fetch(port,node,stream,boot,output=None):
    off=0;total=None;h=hashlib.sha256()
    while True:
        row=command(port,f'SD R {stream} {boot} {off}')
        require(len(row)==10 and row[:6]==['[REX]','DATA',str(node),stream,boot,str(off)],'Chunk identity mismatch')
        size,n=int(row[6]),int(row[7]);require(0<=size<=64000000 and (total is None or total==size) and n==min(192,size-off) and n>=0,'Invalid or changing file extent');total=size
        b=b'' if row[9]=='-' else bytes.fromhex(row[9]);require(len(b)==n and zlib.crc32(b)==int(row[8],16),'Chunk CRC mismatch')
        h.update(b)
        if output is not None:output.write(b)
        off+=n
        if off==total:return total,h.hexdigest()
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

def save_manifest(out,report):
    # Write after each verified file so a later timeout cannot erase earlier verification evidence.
    dest=out/'EXPORT_MANIFEST.json';tmp=out/'EXPORT_MANIFEST.json.tmp'
    tmp.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8');tmp.replace(dest)

def save_selected(conn,node,stream,token,out):
    d=out/FOLDERS[stream]/f'v{node:04d}';d.mkdir(parents=True,exist_ok=True)
    dest=d/(token+'.csv');part=dest.with_suffix('.csv.partial')
    with part.open('xb') as f: size,sha=fetch(conn,node,stream,token,f)
    require(fetch(conn,node,stream,token)==(size,sha),'Independent SD read mismatch; partial retained')
    with part.open('rb') as f:
        h=hashlib.sha256()
        for b in iter(lambda:f.read(65536),b''):h.update(b)
        require(h.hexdigest()==sha,'Local file checksum mismatch; partial retained')
        meta=csv_metadata(f,node,token,stream)
    part.rename(dest)
    return dict(path=dest.relative_to(out).as_posix(),recording_number=int(token) if NUMBER.fullmatch(token) else None,bytes=size,sha256=sha,**meta,exported_at_utc=utc_now(),verification='two independent SD reads plus local SHA-256')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',required=True);p.add_argument('--node',required=True,type=int,choices=(2,3))
    a=p.parse_args();print(f'=== THESIS SD EXTRACTOR | V{a.node:03d} | {a.port} ===');stream=choose_stream()
    if stream is None: return
    import serial
    downloads=Path.home()/'Downloads';require(downloads.is_dir(),'Downloads directory not found')
    out=Path(tempfile.mkdtemp(prefix=f"THESIS_REC1_EXPORT_V{a.node:03d}_{datetime.now(PHT):%Y%m%d_%H%M%S}_",dir=downloads))
    print('Local output:',out,flush=True)
    report=[]
    s=serial.Serial(port=None,baudrate=115200,timeout=0.5,write_timeout=2)
    try:
        s.dtr=False;s.rts=False;s.port=a.port;s.open()
        with (out/'USB_DIAGNOSTIC.log').open('x',encoding='utf-8') as log:
            conn=Connection(s,log,a.node)
            conn.note('COM opened; observing startup for 35 seconds without reopening or resetting')
            conn.wait(35)
            entries=catalog(conn,a.node,stream)
            selected=choose_files(entries,a.node,stream)
            if not selected:
                print('Cancelled; no recording file saved.');return
            # Drain any queued serial diagnostics before a new request after interactive selection.
            conn.wait(1)
            for entry in selected:
                print('Extracting',entry+'.csv',flush=True)
                item=save_selected(conn,a.node,stream,entry,out);report.append(item);save_manifest(out,report)
                print('VERIFIED',item['path'],item['sha256'],flush=True)
    finally: s.close()
    require(len(report)==len(selected),'Incomplete extraction')
    print('USB EXPORT PASS: selected read-only files verified twice; no SD deletions',flush=True)
if __name__=='__main__':
    try:main()
    except (Exception,KeyboardInterrupt) as e:raise SystemExit('STOP: '+str(e))
