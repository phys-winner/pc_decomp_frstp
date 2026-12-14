"""Host UBSan differential, lowering/replay regressions and AArch64 codegen.

Run from the project root; Linux x86 native probes use the installed WSL clang.
No device is used. --out keeps all commands and output in one evidence folder.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

from lift64_checked import CheckedLifter
from fix_div_todos import transform, ReplayError, Lifter, images, COMMENT, tokens

ROOT=Path(__file__).resolve().parents[1]

def lowerings(out):
    lifter=CheckedLifter(image_base=0x180000000,image_size=0x10000)
    cases=0; functions=[]; rows=[]
    for sign in (False,True):
        for prefix,opcode,width in [('', 'f6',1),('66','f7',2),('','f7',4),('48','f7',8)]:
            for modrm in ('f0','f2','f4','31'):
                # /6 -> /7 for IDIV. Includes accumulator, high register and memory.
                mod=int(modrm,16)+(8 if sign else 0)
                raw=bytes.fromhex(prefix+opcode+f'{mod:02x}')
                ins=next(lifter.md.disasm(raw,0x180001000))
                code=' '.join(lifter.translate(ins,set()))
                assert 'frostpunk_divide(c,' in code and ', %d, '%width in code
                assert 'RECOMP_TODO' not in code
                functions.append('static void lifted_%d(CPU*c){%s}'%(cases,code))
                rows.append('{lifted_%d,%d,%d,%d}'%(cases,width,sign,('f0','f2','f4','31').index(modrm)))
                class PE:
                    def get_data(self,offset,length):return raw
                image=[(0x180000000,0x180010000,PE())]
                comment='/* %012X: %s %s */'%(ins.address,ins.mnemonic,ins.op_str)
                original=Lifter(image_base=0x180000000,image_size=0x10000).translate(ins,set())
                for nl in ('\n','\r\n'):
                    for style in ('first','repeated','last'):
                        body=nl.join('    '+line+(' '+comment if style=='repeated' or
                            (style=='first' and j==0) or (style=='last' and j==len(original)-1) else '')
                            for j,line in enumerate(original))
                        old=nl.join(['void f(CPU *c) {','keep_before();',body,'keep_after();','}',''])
                        # An empty old F1 filter must not suppress 8/16/32-bit PCs.
                        repaired,n=transform(old,set(),image)
                        assert n==1 and '_n/_d' not in repaired
                        assert repaired.startswith('void f(CPU *c) {'+nl+'keep_before();'+nl)
                        assert repaired.endswith('keep_after();'+nl+'}'+nl)
                        assert transform(repaired,set(),image)==(repaired,0)
                    for bad in [
                        'if (ready) { hand_div(c); '+comment+nl+'keep_after(); }'+nl,
                        'if (ready) { '+' '.join(original)+' '+comment+nl+'keep_after(); }'+nl,
                        'if (ready) { '+code+' '+comment+nl+'keep_after(); }'+nl,
                        'keep_before(); '+' '.join(original)+' '+comment+nl,
                        ' '.join(original)+' keep_after(); '+comment+nl,
                        code+' keep_after(); '+comment+nl,
                        ' '.join(original)+nl,
                    ]:
                        try:transform(bad,set(),image)
                        except ReplayError:pass
                        else:raise AssertionError('unsafe surrounding statement accepted')
                cases+=1
    ah=next(lifter.md.disasm(bytes.fromhex('f6f4'),0x1000))
    assert 'R8H(c->rax)' in lifter.translate(ah,set())[0]
    for j,raw in enumerate(('f3480fb8c1','f30fb8c1','66f30fb8c1')):
        ins=next(lifter.md.disasm(bytes.fromhex(raw),0x1000))
        code=' '.join(lifter.translate(ins,set()))
        assert 'c->zf=(_v==0)' in code and 'c->cf=c->of=c->sf=c->af=c->pf=0' in code
        functions.append('static void lifted_popcnt_%d(CPU*c){%s}'%(j,code))
    functions.append('static void (*const lifted_popcnt[])(CPU*)={lifted_popcnt_0,lifted_popcnt_1,lifted_popcnt_2};')
    for name,raw in [('cvtss32','f30f2dc1'),('cvtss64','f3480f2dc1'),('packed_self','660f5bc0')]:
        ins=next(lifter.md.disasm(bytes.fromhex(raw),0x1000))
        functions.append('static void lifted_%s(CPU*c){%s}'%(name,' '.join(lifter.translate(ins,set()))))
    unaligned=[]
    for prefix,opcode,width in [('', 'f6',1),('66','f7',2),('','f7',4),('48','f7',8)]:
        for sign in (0,1):
            raw=prefix+opcode+('79' if sign else '71')+'01'
            ins=next(lifter.md.disasm(bytes.fromhex(raw),0x1000));index=len(unaligned)
            functions.append('static void unaligned_div_%d(CPU*c){%s}'%(index,' '.join(lifter.translate(ins,set()))))
            unaligned.append('{unaligned_div_%d,%d,%d}'%(index,width,sign))
    functions.append('static const struct {void(*fn)(CPU*);unsigned bytes,sign;} unaligned_cases[]={'+','.join(unaligned)+'};')
    for name,raw in [('cvt32','f30f2d4101'),('cvt64','f3480f2d4101')]:
        ins=next(lifter.md.disasm(bytes.fromhex(raw),0x1000))
        functions.append('static void unaligned_%s(CPU*c){%s}'%(name,' '.join(lifter.translate(ins,set()))))
    for name,raw in [('address','67f77101'),('index_address','67f7749101'),('eip_address','6748f73501000000')]:
        ins=next(lifter.md.disasm(bytes.fromhex(raw),0x180001000))
        functions.append('static uint64_t wrapped_%s(CPU*c){return %s;}'%(name,lifter.addr_expr(ins,ins.operands[0])))
    ins=next(lifter.md.disasm(bytes.fromhex('6567f77101'),0x180001000))
    functions.append('static uint64_t wrapped_segment_offset(CPU*c){return %s;}'%lifter.seg_off(ins,ins.operands[0]))
    print('LOWERING_REPLAY PASS forms=%d CRLF/LF idempotence AH snapshot POPCNT flags'%cases)
    (out/'lifted_cases.inc').write_text('\n'.join(functions)+'\nstatic const struct {void(*fn)(CPU*);unsigned bytes,sign,operand;} lifted_cases[]={'+','.join(rows)+'};\n')

def emitted_samples(out):
    """Compile literal repaired statements from production units, not relifts."""
    import capstone
    from capstone.x86 import X86_OP_MEM, X86_OP_REG
    md=capstone.Cs(3,8);md.detail=True;loaded=images()
    lifters={b:CheckedLifter(image_base=b,image_size=e-b) for b,e,_ in loaded}
    selected=[];groups={};seen=set();functions=[];rows=[]
    sources=[ROOT/'build/fastlift/src/recomp_funcs_0986.c']+sorted((ROOT/'build/fastlift/src').glob('recomp_funcs_*.c'))
    for path in sources:
        for line in path.read_text().splitlines():
            match=COMMENT.search(line)
            if not match or match[2].split()[0] not in ('div','idiv'):continue
            pc=int(match[1],16)
            if pc in seen:continue
            base,end,pe=next((b,e,p) for b,e,p in loaded if b<=pc<e)
            ins=next(md.disasm(pe.get_data(pc-base,15),pc));s=ins.operands[0]
            memory=s.type==X86_OP_MEM
            if memory and (s.mem.index or s.mem.segment or ins.reg_name(s.mem.base) in ('rip','rax','rdx','')):continue
            if not memory and (s.type!=X86_OP_REG or ins.reg_name(s.reg) in ('eax','rax','edx','rdx')):continue
            group=(ins.mnemonic,s.size,memory)
            if groups.get(group,0)>=4 and pc not in (0x141c4bfc0,0x141c54b2f):continue
            lifter=lifters[base];code=line[:match.start()].strip()
            assert tokens(code)==tokens(' '.join(lifter.translate(ins,set()))),str(path)+':'+hex(pc)
            index=len(rows)
            functions.append('static void emitted_%d(CPU*c){%s}'%(index,code))
            functions.append('static uint64_t emitted_divisor_%d(CPU*c){return (uint64_t)(%s);}'%(index,lifter.src(ins,s)))
            setup=('c->%s=(uint64_t)(uintptr_t)memory-(%d);'%(ins.reg_name(s.mem.base),s.mem.disp)) if memory else '(void)c;(void)memory;'
            functions.append('static void emitted_setup_%d(CPU*c,uint64_t*memory){%s}'%(index,setup))
            setvalue=('*memory=value;' if memory else lifter.dst_write(ins,s,'value'))
            functions.append('static void emitted_set_%d(CPU*c,uint64_t*memory,uint64_t value){%s}'%(index,setvalue))
            rows.append('{emitted_%d,emitted_divisor_%d,emitted_setup_%d,emitted_set_%d,%d,%d}'%(index,index,index,index,s.size,ins.mnemonic=='idiv'))
            selected.append(dict(file=str(path.relative_to(ROOT)),pc=hex(pc),statement=line,width=s.size*8,memory=memory))
            groups[group]=groups.get(group,0)+1;seen.add(pc)
    assert 0x141c4bfc0 in seen and 0x141c54b2f in seen
    (out/'emitted_cases.inc').write_text('\n'.join(functions)+'\nstatic const struct {void(*fn)(CPU*);uint64_t(*divisor)(CPU*);void(*setup)(CPU*,uint64_t*);void(*set)(CPU*,uint64_t*,uint64_t);unsigned bytes,sign;} emitted_cases[]={'+','.join(rows)+'};\n')
    (out/'emitted-samples.json').write_text(json.dumps(selected,indent=2))
    print('EMITTED_SAMPLES',len(selected),'literal production statements including both review PCs')

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out',type=Path,default=ROOT/'build/instruction-math-test')
    args=ap.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    lowerings(out)
    emitted_samples(out)
    def run(command,label):
        p=subprocess.run(list(map(str,command)),cwd=ROOT,capture_output=True,text=True)
        (out/(label+'.log')).write_text(p.stdout+p.stderr)
        print(label,'PASS' if p.returncode==0 else 'FAIL')
        if p.returncode:raise RuntimeError(p.stdout+p.stderr)
    run([sys.executable,'-B',ROOT/'tests/test_div_replay_cli.py'],'cli-replay')
    linux=lambda p:'/mnt/'+str(p.drive)[0].lower()+p.as_posix()[2:]
    native_command='cd '+linux(ROOT)+' && clang -O2 -g -std=c11 -fsanitize=undefined,float-cast-overflow -fno-sanitize-recover=all -I native/runtime64 -I '+linux(out)+' tests/instruction_math.c -o '+linux(out/'instruction_math')+' && '+linux(out/'instruction_math')
    run(['wsl','-e','bash','-lc',native_command],'semantics')
    cfg=json.loads((ROOT/'port.json').read_text())
    clang=Path(cfg['android_sdk'])/'ndk'/cfg['android_ndk_version']/'toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe'
    smoke=out/'arm-smoke.c'
    smoke.write_text('#include "cpu64.h"\nvoid div_probe(CPU*c,uint64_t d,unsigned b,unsigned s){frostpunk_divide(c,d,b,s,0);}\n'
                     'uint64_t cvt_probe(CPU*c,double d,unsigned b){return frostpunk_cvt_integer(c,d,b);}\n'
                     'uint64_t cvt_f32_probe(CPU*c,uint32_t raw,unsigned b){return frostpunk_cvt_integer_f32_bits(c,raw,b);}\n'
                     'float to_float(CPU*c,int64_t n){return frostpunk_cvt_to_float(c,n);}\n'
                     'double to_double(CPU*c,int64_t n){return frostpunk_cvt_to_double(c,n);}\n')
    with smoke.open('a') as stream:
        lifter=CheckedLifter(image_base=0x180000000,image_size=0x10000)
        for name,raw in [('unaligned_cvt','f30f2d4101'),('unaligned_div','48f77101')]:
            ins=next(lifter.md.disasm(bytes.fromhex(raw),0x180001000))
            stream.write('void '+name+'(CPU*c){'+''.join(lifter.translate(ins,set()))+'}\n')
    command=[clang,'--target=aarch64-linux-android30','-O2','-std=c11','-I'+str(ROOT/'native/runtime64'),'-S','-emit-llvm',smoke,'-o',out/'arm-smoke.ll']
    run(command,'arm-compile')
    ir=(out/'arm-smoke.ll').read_text()
    assert 'fptosi ' not in ir and 'fptoui ' not in ir and 'x86_' not in ir
    assert 'fpext float' not in ir
    # Both guest-memory loads are integer loads with explicit alignment 1.
    import re
    for name,width in [('unaligned_cvt',32),('unaligned_div',64)]:
        body=re.search(r'define[^\n]*@'+name+r'\(.*?\n\}',ir,re.S)[0]
        assert re.search(r'load i%d, [^\n]*align 1\b'%width,body),name
    (out/'commands.json').write_text(json.dumps({'native':['wsl','-e','bash','-lc',native_command], 'arm':list(map(str,command))},indent=2))
    print('AARCH64 PASS no fptosi/fptoui or x86 intrinsic assumptions')

if __name__=='__main__':main()
