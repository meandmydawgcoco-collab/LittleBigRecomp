# levels_list.py <levels.db> <list.tsv> [checks]: the levels the disc's version (format 0x23D) can open, most loved first.
# Published before 18 December 2008 all of them are; of the later ones the <checks> most loved are looked at, 12 bytes each.
import sqlite3,sys,re,struct,time,urllib.request,concurrent.futures as cf
CUT=1229558400000
db=sqlite3.connect(sys.argv[1]); n=int(sys.argv[3]) if len(sys.argv)>3 else 0
def made(h):
    for k in range(3):
        try:
            with urllib.request.urlopen(urllib.request.Request(f'https://archive.org/download/dry23r{h[0]}/dry{h[:2]}.zip/{h[:2]}%2F{h[2:4]}%2F{h}',headers={'User-Agent':'level-list/1.0'}),timeout=60) as r: return struct.unpack('>I',r.read(12)[4:8])[0]
        except urllib.error.HTTPError as e:
            if e.code==404: return None
        except Exception: pass
        time.sleep(2+3*k)
Q='select root,hearts,plays,name,author,about from level where not sub and '
rows=db.execute(Q+'updated<?',(CUT,)).fetchall(); later=db.execute(Q+'updated>=? and updated<1262304000000 order by hearts desc limit ?',(CUT,n)).fetchall()
with cf.ThreadPoolExecutor(5) as ex: ok=[r for r,v in zip(later,ex.map(made,[r[0].hex() for r in later])) if v and v<=0x23D]
print(len(rows),'early;',len(ok),'of',len(later),'later ones')
c=lambda s,k: re.sub(r'\s+',' ',''.join(x for x in s or '' if x.isprintable() or x.isspace())).strip()[:k]
with open(sys.argv[2],'w',encoding='utf8',newline='\n') as f:
    for r in sorted(rows+ok,key=lambda r:(-r[1],-(r[2] or 0))):
        if c(r[3],80): f.write('\t'.join((r[0].hex(),str(r[1]),str(r[2] or 0),c(r[3],80),c(r[4],30),c(r[5],260)))+'\n')
