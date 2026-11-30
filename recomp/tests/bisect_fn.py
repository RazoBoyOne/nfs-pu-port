"""Debug tool: find a failing trial of the given functions and report the nested calls that differ on their own.
run from the repository root with NFS_PATCH_OVERLAY set:
  bisect_fn.py 0xADDR[,0xADDR...] FPU_VALUES OBJ_DIR"""
import sys,os
TARGET=[int(x,16) for x in sys.argv[1].split(',')]; PRE=int(sys.argv[2]); OBJ_=sys.argv[3]
sys.argv=['x',"NFS PU/Need For Speed - Porsche Unleashed/nfs5.exe",'build/nfs5_discovered.json',OBJ_,'1','0','11']
os.environ['FNSHARD']='7/8'
exec(open('recomp/tests/difftest_fn.py').read().split('def worker():')[0].replace('os.path.abspath(__file__)',"os.path.abspath('recomp/tests/difftest_fn.py')"))
FS=set(funcs)|set(disc.get('secondary',[]))
def inputs(entry,t):
    rng.seed((11*1000003+entry)*1009+t)
    regs=[rand_dword() for _ in range(8)]; regs[4]=STACK+STACK_SZ-0x1000-32
    st=bytearray(make_buf()[:STACK_SZ]); struct.pack_into('<I',st,regs[4]-STACK,SENTINEL)
    return regs,make_buf(),bytes(st),[rng.uniform(-50,50) for _ in range(PRE)]
def ours(entry,regs,scr,st,fpu):
    c=setup_ours(regs,scr,st,fpu); r=RCODE[T.t_call(entry,ctypes.byref(c),3000)]; return c,r
def verdict(ref,info,c,code):
    if ref in('fault','limit') or stop.get('wrap') or stop.get('trig_inf') or code=='cpuid': return None
    if ref=='returned': 
        if code!='ok': return 'code '+code+T.t_msg().decode()
    else:
        got=c.ret_to if code=='ok' else T.t_msg_eip()
        if got!=info: return f'target {info:#x} {got:#x} {code}'
    d=compare(c); return None if d=='DEVIATION' else d
def fpstate():
    sw=uc.reg_read(UC_X86_REG_FPSW); tag=uc.reg_read(UC_X86_REG_FPTAG); return sw,tag
def probe(inp,entry,n):
    """stop the reference at its n-th function entry, run ours from there, finish that call in the reference, compare"""
    regs,scr,st,fpu=inp; k=[0]; at={}
    new_uc(); stop.clear(); dirty.clear()
    uc.mem_write(SCRATCH,scr); uc.mem_write(STACK,st)
    for i,r in enumerate(REGS): uc.reg_write(r,regs[i])
    uc.reg_write(UC_X86_REG_EFLAGS,0x202); uc.reg_write(UC_X86_REG_FPCW,0x27f); uc.reg_write(UC_X86_REG_FPSW,0); uc.reg_write(UC_X86_REG_FPTAG,0xffff)
    if fpu:
        m=len(fpu); uc.reg_write(UC_X86_REG_FPSW,((8-m)&7)<<11); uc.reg_write(UC_X86_REG_FPTAG,0xffff&((1<<(2*(8-m)))-1))
        for i,v in enumerate(fpu): uc.reg_write(UC_X86_REG_FP0+8-m+i,to80(v))
    def h(u,a,sz,_):
        if 'ret' in at:
            if a==at['ret'] and u.reg_read(UC_X86_REG_ESP)>at['esp']: at['done']=1; u.emu_stop()
        elif 'fn' not in at and a in FS:
            k[0]+=1
            if k[0]==n: at['fn']=a; u.emu_stop()
    uc.hook_add(UC_HOOK_CODE,h,None,CODE_LO,CODE_HI)
    try: uc.emu_start(entry,0xffffffff,timeout=20_000_000,count=1_000_000)
    except UcError: return 'end',0,k[0]
    if 'fn' not in at: return 'end',0,k[0]
    f=at['fn']; c=CPU(); T.t_reset()
    ctypes.memmove(MEMP+BASE,bytes(uc.mem_read(BASE,len(img))),len(img))
    pages=set(dirty)|set(range(SCRATCH>>12,(SCRATCH+SCRATCH_SZ)>>12))|set(range(STACK>>12,(STACK+STACK_SZ)>>12))
    for p in pages:
        if p<0x100000: ctypes.memmove(MEMP+(p<<12),bytes(uc.mem_read(p<<12,4096)),4096)
    c.r[:]=[uc.reg_read(r) for r in REGS]; c.cw=uc.reg_read(UC_X86_REG_FPCW); c.fs_base=TEB
    sw,tag=fpstate(); c.top=(sw>>11)&7; c.tagempty=sum(1<<p for p in range(8) if (tag>>(2*p))&3==3)
    for p in range(8): c.st[p]=f80(p) or 0.0
    st_in=[c.st[(c.top+i)&7] for i in range(2)]; esp=c.r[4]; args=[hex(x) for x in struct.unpack('<4I',bytes(uc.mem_read(esp+4,16)))]
    at['ret']=struct.unpack('<I',bytes(uc.mem_read(esp,4)))[0]; at['esp']=esp
    code=RCODE[T.t_call(f,ctypes.byref(c),3000)]
    for x in('returned','target'): stop.pop(x,None)
    try: uc.emu_start(f,0xffffffff,timeout=20_000_000,count=1_000_000)
    except UcError: return 'x',f,None
    if not(at.get('done') or stop.get('returned')): return 'nores',f,(code)
    d=compare(c) if code=='ok' else 'code '+code
    return ('FAIL' if d and d!='DEVIATION' else 'ok'),f,(d,args,[hex(x) for x in c.r][:4],'cw %#x'%c.cw,'trig_inf' if stop.get('trig_inf') else '','st_in',st_in)
for e in TARGET:
    for t in range(120):
        inp=inputs(e,t); ref,info=run_ref(e,*inp[:3],inp[3]); c,code=ours(e,*inp)
        v=verdict(ref,info,c,code)
        if v: break
    else: print(hex(e),'no failure in 120 trials',flush=True); continue
    print(hex(e),'trial',t,v,flush=True); last=None
    for n in range(1,160):
        k,f,d=probe(inp,e,n)
        if k=='end': break
        if k=='FAIL': last=(n,f,d); print('    call',n,hex(f),d,flush=True)
    print('  deepest:',last and (last[0],hex(last[1])),flush=True)
sys.stdout.flush(); os._exit(0)
