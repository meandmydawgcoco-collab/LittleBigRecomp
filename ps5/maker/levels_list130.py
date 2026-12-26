# levels_list130.py <levels.db> <list130.tsv>: the levels for the game as updated to 1.30, most loved first.
# Every level published before 18 December 2008, and the ones with ten or more hearts until the end of 2010
# (LittleBigPlanet 2 came out in January 2011). A level in a format newer than 1.30's (0x272) is refused
# when it's picked, not here: that would mean asking the archive for 300,000 files.
import sqlite3,sys,re
CUT=1229558400000; END=1293840000000
db=sqlite3.connect(sys.argv[1])
rows=db.execute('select root,hearts,plays,name,author,about from level where not sub and '
                '(updated<? or (updated<? and hearts>=10))',(CUT,END)).fetchall()
c=lambda s,k: re.sub(r'\s+',' ',''.join(x for x in s or '' if x.isprintable() or x.isspace())).strip()[:k]
n=0
with open(sys.argv[2],'w',encoding='utf8',newline='\n') as f:
    for r in sorted(rows,key=lambda r:(-r[1],-(r[2] or 0))):
        if r[0] and len(r[0])==20 and c(r[3],80):
            f.write('\t'.join((r[0].hex(),str(r[1]),str(r[2] or 0),c(r[3],80),c(r[4],30),c(r[5],260)))+'\n'); n+=1
print(n,'levels')
