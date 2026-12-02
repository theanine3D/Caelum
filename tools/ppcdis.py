"""Disassemble PsoV3.dol ranges with capstone: python tools/ppcdis.py START END
Gekko paired-single instructions (opcode 4, psq_l/psq_st 56/57/60/61), which capstone decodes as
AltiVec/VSX, are decoded here instead."""
import struct,sys,capstone
B=open(__import__('os').path.join(__import__('os').path.dirname(__file__),'..','pso_ep3_extracted','PsoV3.dol'),'rb').read()
O=struct.unpack_from('>18I',B,0);A=struct.unpack_from('>18I',B,0x48);S=struct.unpack_from('>18I',B,0x90)
def a2f(a):
    for s in range(18):
        if O[s] and A[s]<=a<A[s]+S[s]: return O[s]+a-A[s]
def u32(a): return struct.unpack_from('>I',B,a2f(a))[0]
def cstr(a):
    f=a2f(a); return B[f:B.index(b'\0',f)]
md=capstone.Cs(capstone.CS_ARCH_PPC,capstone.CS_MODE_32|capstone.CS_MODE_BIG_ENDIAN)
md.skipdata=True

PS5={10:'ps_sum0',11:'ps_sum1',12:'ps_muls0',13:'ps_muls1',14:'ps_madds0',15:'ps_madds1',18:'ps_div',
     20:'ps_sub',21:'ps_add',23:'ps_sel',24:'ps_res',25:'ps_mul',26:'ps_rsqrte',28:'ps_msub',29:'ps_madd',
     30:'ps_nmsub',31:'ps_nmadd'}
PS10={0:'ps_cmpu0',32:'ps_cmpo0',40:'ps_neg',64:'ps_cmpu1',72:'ps_mr',96:'ps_cmpo1',136:'ps_nabs',264:'ps_abs',
      528:'ps_merge00',560:'ps_merge01',592:'ps_merge10',624:'ps_merge11',1014:'dcbz_l'}
class Ins:
    def __init__(s,a,m,o): s.address,s.mnemonic,s.op_str=a,m,o
def ps(a,w):
    op=w>>26; d=(w>>21)&31; ra=(w>>16)&31; rb=(w>>11)&31; rc=(w>>6)&31
    if op in (56,57,60,61):
        off=w&0xFFF; off=off-0x1000 if off&0x800 else off
        return Ins(a,{56:'psq_l',57:'psq_lu',60:'psq_st',61:'psq_stu'}[op],
                   'f%d, %s(r%d), %d, qr%d'%(d,hex(off),ra,(w>>15)&1,(w>>12)&7))
    if op!=4: return None
    x5=(w>>1)&31; x10=(w>>1)&0x3FF
    if x5 in PS5:
        m=PS5[x5]
        if x5 in (18,20,21): o='f%d, f%d, f%d'%(d,ra,rb)
        elif x5 in (24,26): o='f%d, f%d'%(d,rb)
        elif x5 in (12,13,25): o='f%d, f%d, f%d'%(d,ra,rc)
        else: o='f%d, f%d, f%d, f%d'%(d,ra,rc,rb)
        return Ins(a,m,o)
    if x10 in PS10: return Ins(a,PS10[x10],'f%d, f%d, f%d'%(d,ra,rb))
    x6=(w>>1)&63
    if x6 in (6,7,38,39):
        return Ins(a,{6:'psq_lx',7:'psq_stx',38:'psq_lux',39:'psq_stux'}[x6],'f%d, r%d, r%d'%(d,ra,rb))
    return Ins(a,'.long',hex(w))
def dis(s,e):
    for a in range(s,e,4):
        w=u32(a); p=ps(a,w)
        if p: yield p; continue
        f=a2f(a); i=next(md.disasm(B[f:f+4],a),None)
        yield i if i else Ins(a,'.long',hex(w))
if __name__=='__main__':
    s,e=int(sys.argv[1],16),int(sys.argv[2],16)
    for i in dis(s,e): print('%08x  %-8s %s'%(i.address,i.mnemonic,i.op_str))
