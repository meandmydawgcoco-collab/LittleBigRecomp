# levels_fetch.py <levels.db>: reads the "slot" table of archive.org's dry.db (item dry23db) in pieces over the net and
# keeps the LittleBigPlanet 1 levels. Nothing but the list is written.
import sys,struct,sqlite3,time,urllib.request,concurrent.futures as cf
U='https://archive.org/download/dry23db/dry.db'; P=4096; N=552960; B=1024 # the whole file has 647302 pages, the ones after these hold other tables
def get(a,n):
    for k in range(8):
        try:
            r=urllib.request.Request(U,headers={'Range':f'bytes={a}-{a+n-1}','User-Agent':'level-list/1.0'})
            d=urllib.request.urlopen(r,timeout=90).read()
            if len(d)==n: return d
        except Exception as e: err=e
        time.sleep(3*2**k)
    raise SystemExit(f'gave up at {a}: {err}')
def vi(d,i):
    v=0
    for k in range(8):
        b=d[i]; i+=1; v=v<<7|b&127
        if b<128: return v,i
    return v<<8|d[i],i+1
SZ={0:0,1:1,2:2,3:3,4:4,5:6,6:8,7:8,8:0,9:0}
def rows(pg):
    if pg[0]!=13: return
    for k in range(struct.unpack_from('>H',pg,3)[0]):
        try:
            c=struct.unpack_from('>H',pg,8+2*k)[0]; n,i=vi(pg,c); _,i=vi(pg,i); h,j=vi(pg,i); e=i+h; ty=[]
            while j<e: t,j=vi(pg,j); ty.append(t)
            if len(ty)!=48+0 and len(ty)<40: continue
            local=n if n<=P-35 else None
            if local is None:
                m=(P-12)*32//255-23; kk=m+(n-m)%(P-4); local=kk if kk<=P-35 else m
            end=i+local; out=[]; q=e
            for t in ty:
                L=SZ[t] if t<10 else (t-12)//2
                if q+L>end: out.append(None); q=end+1; continue
                b=pg[q:q+L]; q+=L
                out.append(None if t==0 else 0 if t==8 else 1 if t==9 else struct.unpack('>d',b)[0] if t==7 else int.from_bytes(b,'big',signed=True) if t<7 else b.decode('utf8','replace') if t&1 else b)
            yield out
        except (IndexError,struct.error): pass
def part(p):
    n=min(B,N-p); d=get(p*P,n*P); out=[]; seen=0
    for k in range(n):
        for r in rows(d[k*P:k*P+P]):
            seen+=1
            if r[4]==0 and r[7] and len(r[7])==20 and ((r[21] or 0)>=3 or r[25] or r[10]): out.append(r)
    return p,seen,out
if __name__=='__main__':
    db=sqlite3.connect(sys.argv[1]); db.execute('create table if not exists level(id integer primary key,name text,author text,about text,root blob,icon blob,hearts int,up int,down int,plays int,done int,players int,published int,updated int,picked int,sub int)'); db.execute('create table if not exists part(p integer primary key)')
    have={x for x, in db.execute('select p from part')}; todo=[p for p in range(0,N,B) if p not in have]; t=time.time(); tot=0
    with cf.ThreadPoolExecutor(4) as ex:
        for k,(p,seen,out) in enumerate(ex.map(part,todo)):
            db.executemany('insert or replace into level values(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)',[(r[0],r[5],r[1],None if r[10] and (r[21] or 0)<3 else r[6],r[7],r[8],r[21],r[22],r[23],r[38],r[39],r[18],r[32],r[33],r[25],r[10]) for r in out])
            db.execute('insert into part values(?)',(p,)); db.commit(); tot+=len(out)
            if k%20==0: print(k+1,'of',len(todo),'levels',tot,'of',seen,'last piece;',round(time.time()-t),'s',flush=True)
    print('done',db.execute('select count(*) from level').fetchone())
