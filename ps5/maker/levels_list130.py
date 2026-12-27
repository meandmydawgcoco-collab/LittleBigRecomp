# levels_list130.py <levels.db> <list130.tsv>: the levels for the game as updated to 1.30, most loved first.
# Every LittleBigPlanet 1 level that levels_fetch.py kept: three or more hearts, whenever it was published. A level in a
# format newer than 1.30's (0x272) is refused when it's picked, not here: that would mean asking the archive for all of them.
# A level that others published again unchanged (one of them 16,000 times) is there once: its most loved copy.
import sqlite3,sys,re
db=sqlite3.connect(sys.argv[1]); db.text_factory=lambda b:b.decode('utf8','replace')
c=lambda s,k: re.sub(r'\s+',' ',''.join(x for x in s or '' if x.isprintable() or x.isspace())).strip()[:k]
seen=set()
with open(sys.argv[2],'w',encoding='utf8',newline='\n') as f:
    for r in db.execute('select root,hearts,plays,name,author,about from level where not sub order by hearts desc,plays desc'):
        if r[0] and len(r[0])==20 and r[0] not in seen and c(r[3],80):
            f.write('\t'.join((r[0].hex(),str(r[1]),str(r[2] or 0),c(r[3],80),c(r[4],30),c(r[5],260)))+'\n'); seen.add(r[0])
print(len(seen),'levels')
