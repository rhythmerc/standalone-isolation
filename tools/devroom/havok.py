"""Havok's files in one format made from the other: a level's .hkx64 (as Windows has them, which CathodeLib writes) into the .hkx that Feral's build reads.

  python havok.py <the player's game folder> convert <from .hkx64> <to .hkx>
  python havok.py <the player's game folder> check <level>...      converts what the game came with, and compares it with what it came with

A .hkx64 is memory as Visual C++ lays it out; a .hkx is a "tagfile", which names each member. What the classes are is taken from the player's own files:
the kinds of their members from Havok's tables in the game's binary, which of them are kept from the .hkx of the levels.
"""
import array, collections, functools, glob, os, struct, sys
ROOT = sys.argv[1]
LEVELS = os.path.join(ROOT, 'share/data/data/env/production')
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../recomp'))
from image import Image
b = Image(os.path.join(ROOT, 'bin/AlienIsolation')).data # (only the build whose tables are where they are looked for)

# ---- a tagfile, read ----
class Tag:
    def __init__(s,b):
        s.b=b; s.p=8; s.strings=['',None]; s.types=[None]; s.objs=[None]; s.order=[]; s.log=[]
        assert b[:8]==bytes.fromhex('1e0db0cacefa11d0')
        while True:
            t=s.int()
            if t==1: s.version=s.int(); s.sdk=s.str()
            elif t==2: s.typedef()
            elif t in(3,4): s.order.append(s.object(t==4))
            elif t==7 or t==-1: break
            else: raise Exception('tag %d at %#x'%(t,s.p))
    def int(s):
        c=s.b[s.p]; s.p+=1; neg=c&1; v=(c&0x7f)>>1; k=6
        while c&0x80: c=s.b[s.p]; s.p+=1; v|=(c&0x7f)<<k; k+=7
        return -v if neg else v
    def str(s):
        n=s.int()
        if n>0: r=s.b[s.p:s.p+n].decode('latin1'); s.p+=n; s.strings.append(r); return r
        return s.strings[-n]
    def typedef(s):
        name=s.str(); ver=s.int(); parent=s.int(); m=[]
        for _ in range(s.int()):
            n=s.str(); t=s.int(); tup=s.int() if t&32 else 0; c=s.str() if (t&15) in (8,9) else None; m.append((n,t,tup,c))
        s.types.append(dict(name=name,version=ver,parent=parent,own=m,all=(s.types[parent]['all'] if parent else [])+m))
    def bits(s,n):
        k=(n+7)//8; r=s.b[s.p:s.p+k]; s.p+=k; return [r[i>>3]>>(i&7)&1 for i in range(n)]
    def find(s,name): return next(t for t in s.types if t and t['name']==name)
    def object(s,remember):
        t=s.types[s.int()]; o={'':t['name']}
        if remember: s.objs.append(o)
        s.fields(t,o); return o
    def fields(s,t,o):
        for on,(n,ty,tup,c) in zip(s.bits(len(t['all'])),t['all']):
            if on: o[n]=s.value(ty,tup,c)
    def value(s,ty,tup,c):
        if ty&16: return s.array(ty&15,c,s.int())
        if ty&32: return s.array(ty&15,c,tup,True)
        return s.one(ty,c)
    def real(s): v=struct.unpack_from('<f',s.b,s.p)[0]; s.p+=4; return v
    def one(s,ty,c):
        if ty==1: s.p+=1; return s.b[s.p-1]
        if ty==2: return s.int()
        if ty==3: return s.real()
        if 4<=ty<=7: return tuple(s.real() for _ in range((ty-3)*4))
        if ty==8:
            i=s.int(); return ('ref',i)
        if ty==9: o={'':c}; s.fields(s.find(c),o); return o
        if ty==10: return s.str()
        raise Exception(ty)
    def array(s,ty,c,n,tup=False):
        if ty==9:
            t=s.find(c); r=[{'':c} for _ in range(n)]
            for on,(m,mt,mtup,mc) in zip(s.bits(len(t['all'])),t['all']):
                if on:
                    if mt&48:
                        for o in r: o[m]=s.value(mt,mtup,mc)
                    else:
                        for o,v in zip(r,s.array(mt,mc,n)): o[m]=v
            return r
        if ty==2 and not tup or ty==2: s.isz=s.int()
        if ty==4 and n:
            k=s.int(); s.vk=k; return [tuple(s.real() for _ in range(k)) for _ in range(n)]
        return [s.one(ty,c) for _ in range(n)]

# ---- Havok's tables of members, in the binary ----
n=struct.unpack_from('<H',b,56)[0]; o=struct.unpack_from('<Q',b,32)[0]
SEG=[(s[3],s[2],s[5]) for s in (struct.unpack_from('<IIQQQQQQ',b,o+i*56) for i in range(n)) if s[0]==1]
def off(v):
    for va,f,z in SEG:
        if va<=v<va+z: return f+v-va
def cs(v):
    p=off(v)
    if p is None: return None
    return b[p:b.index(0,p)].decode('latin1')
T='void bool char int8 uint8 int16 uint16 int32 uint32 int64 uint64 real vec4 quat mat3 rot qst mat4 transform zero ptr fnptr array inplace enum struct simplearray homog variant cstring ulong flags half stringptr relarray'.split()
W=dict(bool=1,char=1,int8=1,uint8=1,int16=2,uint16=2,int32=4,uint32=4,int64=8,uint64=8,real=4,vec4=16,quat=16,mat3=48,rot=48,qst=48,mat4=64,transform=64,ptr=8,fnptr=8,array=16,simplearray=16,cstring=8,ulong=8,half=2,stringptr=8,relarray=4,variant=16,void=0,zero=0)
A={k:min(v,16) if v else 1 for k,v in W.items()}; A.update(array=8,simplearray=8,relarray=2,variant=8)
ONE=dict(hkpMoppCodeCodeInfo='vec4',hkpBroadPhaseHandle='uint32',hkpConstraintAtom='uint16',hkcdStaticMeshTreeBaseSectionSharedVertices='uint32',hkcdStaticMeshTreeBaseSectionPrimitives='uint32',hkcdStaticMeshTreeBaseSectionDataRuns='uint32',hkUFloat8='uint8') # (of one member, whose name alone does not tell which it is)
EXTRA=dict(hkpStaticCompoundShape=1,hkpShapeCollection=1,hkpBvCompressedMeshShape=1,hkpCollisionFilter=4) # (what more they are, by the tables of functions that come before their own members)
VIRTUAL={'hkBaseObject','hkpShapeContainer'}
QS={} # every place in the binary that points at a text, by the text (texts share their ends)
def index():
    for va,f,z in SEG:
        if f==0: continue # (the pointers are in what is written to)
        q_=array.array('Q',b[(f+7)//8*8:(f+z)//8*8][:((f+z)//8*8-(f+7)//8*8)])
        for i,v in enumerate(q_):
            if 0x2000000<v<0x3300000: QS.setdefault(v,[]).append((f+7)//8*8+i*8)
index()
@functools.lru_cache(None)
def table(names):
    out=[]; key=max(range(len(names)),key=lambda i:len(names[i])); w=names[key].encode()+b'\0'; k=b.find(w)
    while k>=0:
        va=next((s[0]+k-s[1] for s in SEG if s[1]<=k<s[1]+s[2]),None)
        for j in QS.get(va,[]):
            j-=40*key; m=[]
            for i in range(len(names)):
                a,c,e,t,s,cnt,f,o=struct.unpack_from('<QQQBBhHH',b,j+i*40)
                if cs(a)!=names[i] or t>=len(T) or s>=len(T): break
                m.append((names[i],T[t],T[s],cnt,f,o))
            else: out.append(m)
        k=b.find(w,k+1)
    return out
class Layout:
    def __init__(s,types): s.t={t['name']:t for t in types[1:]}; s.types=types; s.c={}; s.missing=set()
    def of(s,name): # (members: name -> offset, type, sub, count, class; size; align)
        if name in s.c: return s.c[name]
        t=s.t[name]; m={}; at=0; al=1
        if t['parent']:
            pm,at,al=s.of(s.types[t['parent']]['name']); m.update(pm)
        if name in VIRTUAL: at,al=8,8
        if name in EXTRA: al=max(al,8); at=(at+7)//8*8+8*EXTRA[name]
        if t['own']:
            tb=table(tuple(x[0] for x in t['own']))
            if not tb: s.missing.add(name)
            tb=[x for x in tb if all(fits(y,o) for y,o in zip(x,t['own']))] or tb
            if name in ONE: tb=[[(t['own'][0][0],ONE[name],'void',0,0,0)]]
            tb=max(tb,key=lambda x:sum(y[1:]==x[1:] for y in tb)) if tb else [(n,)+FALL(ty)+(tup,0,0) for n,ty,tup,_ in t['own']]
            for (n,ty,sub,cnt,fl,o),(_,tt,tup,c) in zip(tb,t['own']):
                if ty in('enum','flags'): w=a=W[sub]; kind=sub
                elif ty=='struct':
                    if c is None: c='?'
                    if c in s.t: _,w,a=s.of(c)
                    else: w,a=UNSAVED.get(n,(8,8))
                    kind='struct'
                elif ty=='zero': w,a=W[sub],A[sub]; kind=sub
                else: w,a=W[ty],A[ty]; kind=ty
                if fl&0x100: a=max(a,16)
                if fl&0x80: a=max(a,8)
                at=(at+a-1)//a*a; m[n]=(at,kind,sub,tup or cnt,c,tt,w); at+=w*max(cnt,1); al=max(al,a)
        size=(max(at,1 if not t['own'] and not t['parent'] else at)+al-1)//al*al
        s.c[name]=(m,size,al); return s.c[name]
def fits(m,o): # the binary's kind of a member and the tagfile's
    ty=o[1]&15; k=m[2] if m[1] in('enum','flags') or o[1]&16 or m[1]=='zero' else m[1]
    if (o[1]&16>0)!=(m[1] in('array','simplearray')) and ty: return False
    if (m[3]>0)!=(o[1]&32>0) and ty: return False
    return {0:True,1:k in('bool','char','uint8'),2:k in('int8','int16','uint16','int32','uint32','int64','uint64','ulong'),3:k in('real','half'),8:k=='ptr',9:k=='struct',10:k in('stringptr','cstring')}.get(ty,True)
def FALL(ty): return {0:('ptr','void'),1:('uint8','void'),2:('uint32','void'),3:('real','void'),4:('vec4','void'),5:('quat','void'),6:('qst','void'),7:('transform','void'),8:('ptr','struct'),9:('struct','void'),10:('stringptr','void')}[ty&15] if not ty&16 else ('array','void')
UNSAVED={'boundingVolumeData':(56,8),'constraintsMaster':(16,8),'contactListeners':(16,8),'actions':(16,8),'listeners':(16,8)} # (Havok's small arrays, and boxes it keeps)
class Pack:
    def __init__(s,d):
        s.d=d; sec=[]; h=64
        for i in range(3):
            v=struct.unpack_from('<20s7I',d,h+48*i); sec.append(v)
        for v in sec:
            if v[0].startswith(b'__data__'): s.o,l,g,v_,e=v[1],v[2],v[3],v[4],v[5]
            if v[0].startswith(b'__classnames__'): cn=v[1]
        s.ptr={}; s.cls={}
        for i in range(s.o+l,s.o+g-7,8):
            a,c=struct.unpack_from('<II',d,i)
            if a!=0xffffffff: s.ptr[a]=c
        for i in range(s.o+g,s.o+v_-11,12):
            a,_,c=struct.unpack_from('<III',d,i)
            if a!=0xffffffff: s.ptr[a]=c
        for i in range(s.o+v_,s.o+e-11,12):
            a,_,c=struct.unpack_from('<III',d,i)
            if a!=0xffffffff: s.cls[a]=d[cn+c:d.index(0,cn+c)].decode()
    def u(s,f,a): return struct.unpack_from('<'+f,s.d,s.o+a)
    def str(s,a):
        if a not in s.ptr: return None
        k=s.o+s.ptr[a]; return s.d[k:s.d.index(0,k)].decode('latin1')
F=dict(bool='B',char='B',int8='b',uint8='B',int16='h',uint16='H',int32='i',uint32='I',int64='q',uint64='Q',ulong='Q',real='f')
def scalar(P,L,kind,a,c):
    if kind in F: return P.u(F[kind],a)[0]
    if kind=='half': return struct.unpack('<f',b'\0\0'+P.d[P.o+a:P.o+a+2])[0]
    if kind in('vec4','quat'): return P.u('4f',a)
    if kind in('qst','mat3','rot'): return P.u('12f',a)
    if kind in('transform','mat4'): return P.u('16f',a)
    if kind=='stringptr' or kind=='cstring': return P.str(a)
    if kind=='ptr': return ('ref',P.ptr.get(a))
    if kind=='struct': return read(P,L,c,a)
def read(P,L,name,a):
    m,_,_=L.of(name); o={'':name}
    for n,(at,kind,sub,cnt,c,tt,w) in m.items():
        if tt==0: continue
        if kind in('array','simplearray'):
            k=P.u('i',a+at+8)[0]; e=P.ptr.get(a+at); el=sub if sub!='struct' else 'struct'
            sz=L.of(c)[1] if el=='struct' else W[el]
            o[n]=[scalar(P,L,el,e+i*sz,c) for i in range(k)] if e is not None else []
        elif cnt: o[n]=[scalar(P,L,kind,a+at+i*w,c) for i in range(cnt)]
        else: o[n]=scalar(P,L,kind,a+at,c)
    return o

# ---- a tagfile, written ----
def nothing(v): return v is None or v == 0 or v == '' or v == () or v == ('ref', None) or (isinstance(v, dict) and all(nothing(x) for k, x in v.items() if k)) or (isinstance(v, tuple) and v[0] != 'ref' and not any(v))
class Writer:
    def __init__(s, pack, types):
        s.P, s.out, s.strings, s.given, s.L = pack, bytearray(bytes.fromhex('1e0db0cacefa11d0')), {'': 0, None: 1}, {}, Layout(types)
        s.int(1), s.int(4), s.str('hk_2012.2.0-r1')
        ids, todo, k = {0: 1}, [0], 0
        s.ids = ids
        while k < len(todo): # (each object by the first that names it)
            at = todo[k]; k += 1
            o = read(pack, s.L, kind_of(pack, at), at)
            s.refer(o, ids, todo)
            s.types(o[''])
            s.int(4), s.int(s.given[o['']]), s.fields(o)
        s.int(7)
    def refer(s, v, ids, todo):
        if isinstance(v, dict): [s.refer(x, ids, todo) for x in v.values()]
        elif isinstance(v, list): [s.refer(x, ids, todo) for x in v]
        elif isinstance(v, tuple) and v and v[0] == 'ref' and v[1] is not None and v[1] not in ids: ids[v[1]] = len(ids) + 1; todo.append(v[1])
    def types(s, name): # (with what it is made of, before it)
        if name in s.given or name not in s.L.t: return
        t = s.L.t[name]; parent = s.L.types[t['parent']]['name'] if t['parent'] else None
        if parent: s.types(parent)
        s.given[name] = len(s.given) + 1
        s.int(2), s.str(name), s.int(t['version']), s.int(s.given[parent] if parent else 0), s.int(len(t['own']))
        for n, ty, tup, c in t['own']:
            s.str(n), s.int(ty)
            if ty & 32: s.int(tup)
            if ty & 15 in (8, 9): s.str(c)
        for _, ty, _, c in t['own']:
            if ty & 15 in (8, 9): s.types(c)
    def int(s, v):
        neg, v = v < 0, abs(v); s.out.append((v & 63) << 1 | neg | (v > 63) << 7); v >>= 6
        while v: s.out.append(v & 127 | (v > 127) << 7); v >>= 7
    def str(s, v):
        if v in s.strings: s.int(-s.strings[v]) if s.strings[v] else s.out.append(0); return
        e = v.encode('latin1'); s.int(len(e)); s.out += e; s.strings[v] = len(s.strings)
    def bits(s, on):
        r = bytearray((len(on) + 7) // 8)
        for i, x in enumerate(on): r[i >> 3] |= x << (i & 7)
        s.out += r
    def fields(s, o):
        ms = s.L.t[o['']]['all']; on = [ty & 15 != 0 and n in o and not (nothing(o[n]) or o[n] == [] or (ty & 32 and all(nothing(x) for x in o[n]))) for n, ty, _, _ in ms]
        s.bits(on)
        for x, (n, ty, tup, c) in zip(on, ms):
            if x: s.value(ty, c, o[n])
    def value(s, ty, c, v):
        if ty & 16: s.int(len(v))
        if ty & 48: s.many(ty & 15, c, v)
        else: s.one(ty, v)
    def one(s, ty, v):
        if ty == 1: s.out.append(int(v) & 255)
        elif ty == 2: s.int(v)
        elif ty == 3: s.out += struct.pack('<f', v)
        elif ty < 8: s.out += struct.pack('<%df' % ((ty - 3) * 4), *v[:(ty - 3) * 4])
        elif ty == 8: s.int(s.ids[v[1]]) if v and v[1] is not None else s.out.append(0)
        elif ty == 9: s.fields(v)
        else: s.str(v)
    def many(s, ty, c, v):
        if ty == 9:
            ms = s.L.t[c]['all']; on = [ty & 15 != 0 and any(not nothing(o[n]) and o[n] != [] for o in v) for n, ty, _, _ in ms]
            s.bits(on)
            for x, (n, ty, tup, c) in zip(on, ms):
                if not x: continue
                if ty & 48: [s.value(ty, c, o[n]) for o in v]
                else: s.many(ty, c, [o[n] for o in v])
            return
        if ty == 2: s.int(4 if all(-1 << 31 <= x < 1 << 32 for x in v) else 8)
        if ty == 4 and v: s.int(4)
        for x in v: s.one(ty, x)

def kind_of(P, at): return P.cls[at].replace('::', '').replace('<', '').replace('>', '')
def all_types(names): # those the levels' files tell of, until all that are asked for are there
    t, seen = [None], {}
    for f in sorted(glob.glob(LEVELS + '/*/world/*.hkx'), key=os.path.getsize):
        if names <= set(seen): break
        own = Tag(open(f, 'rb').read()).types
        for x in own[1:]:
            if x['name'] in seen: continue
            seen[x['name']] = len(t); t.append(dict(x, parent=seen[own[x['parent']]['name']] if x['parent'] else 0))
    if not names <= set(seen): raise SystemExit('none of the levels tells of ' + ', '.join(names - set(seen)))
    return t
def convert(data):
    P = Pack(data)
    return bytes(Writer(P, all_types({kind_of(P, a) for a in P.cls})).out)

def differences(t, P): # what a tagfile says against a .hkx64
    L, bad, done, todo = Layout(t.types), collections.Counter(), {1: 0}, [(1, 0)]
    def same(x, y, w):
        if isinstance(x, dict) or isinstance(y, dict):
            x, y = x or {}, y or {}
            for k in set(x) | set(y):
                if k: same(x.get(k), y.get(k), w.split('.')[-1] + '.' + k)
            return
        if isinstance(y, tuple) and y and y[0] == 'ref':
            i, a = x[1] if x else 0, y[1]
            if i and a is not None:
                if done.setdefault(i, a) != a: bad[w + ' (another)'] += 1
                elif (i, a) not in seen: seen.add((i, a)), todo.append((i, a))
            elif i or a is not None: bad[w] += 1
            return
        if isinstance(x, list) or isinstance(y, list):
            x, y = x or [], y or []
            if len(x) != len(y) and not (not x and all(nothing(v) for v in y)): bad[w] += 1
            for p, q in zip(x, y): same(p, q, w)
            return
        if x is None or y is None: ok = nothing(x) and nothing(y)
        elif isinstance(x, tuple): ok = isinstance(y, tuple) and all(p == q or p != p for p, q in zip(x, y))
        elif isinstance(x, int) and isinstance(y, int): ok = (x - y) & 0xffffffff == 0
        else: ok = x == y or x != x
        if not ok: bad[w] += 1
    seen, n = set(), 0
    while todo:
        i, a = todo.pop(); n += 1
        if kind_of(P, a) != t.objs[i]['']: bad['kind of ' + t.objs[i]['']] += 1; continue
        same(t.objs[i], read(P, L, t.objs[i][''], a), t.objs[i][''])
    if n != len(P.cls) or n != len(t.objs) - 1: bad['objects not reached'] += len(P.cls) - n or 1
    return n, bad

if __name__ == '__main__':
    if sys.argv[2] == 'convert':
        with open(sys.argv[3], 'rb') as f: made = convert(f.read())
        with open(sys.argv[4], 'wb') as f: f.write(made)
    else:
        failed = 0
        for level in sys.argv[3:]:
            for f in ('physics', 'collision'):
                at = os.path.join(LEVELS, level, 'world', f); data = open(at + '.hkx64', 'rb').read(); P = Pack(data)
                theirs, made = open(at + '.hkx', 'rb').read(), convert(data)
                for what, t in ('theirs', theirs), ('made', made):
                    n, bad = differences(Tag(t), P); failed += bool(bad)
                    print('%s %s, %s: %d objects of %d, %d bytes%s' % (level, f, what, n, len(P.cls), len(t), ' '.join(['; not the same:'] + ['%s %d' % x for x in bad.most_common(12)]) if bad else ', the same'))
        sys.exit(failed != 0)
