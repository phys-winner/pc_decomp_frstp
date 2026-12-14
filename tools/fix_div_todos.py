"""Strict, byte-verified replay of every emitted DIV/IDIV and math correction.

The inventory comes from emitted instruction comments decoded against pinned
images, not a TODO/reachability list. Only complete, known lifter statements
may change. Unknown shapes fail closed before any source is written.
"""
import argparse
import bisect
import collections
import csv
import hashlib
import json
import itertools
from pathlib import Path
import re
import subprocess
import sys

# --check is read-only even when the caller did not pass Python's -B flag.
sys.dont_write_bytecode = True

from lift64_checked import CheckedLifter
from lift64_cpu import Lifter
import capstone
import pefile

ROOT = Path(__file__).resolve().parents[1]
# Retained for the independent F1 feature-CFG evidence reader, never a filter.
DEFAULT_INVENTORY = ROOT.parent/'cross_instr_math/work/frostpunk/f1/reachable.tsv'
COMMENT = re.compile(r'/\* ([0-9A-Fa-f]{12}): (.*?) \*/')
MATH = {'div','idiv','lfence','popcnt','cvtss2si','cvtsd2si','cvtps2dq','cvtpd2dq',
        'cvtsi2ss','cvtsi2sd'}
MATH_COMMENT = re.compile(r'/\* ([0-9A-Fa-f]{12}): ((?:'+'|'.join(sorted(MATH))+r')\b.*?) \*/')
PLAIN_DIV = re.compile(r'\b_n\s*[/%]\s*_d\b')
IMAGES = [('research/ida/Frostpunk.exe','45d6a087515fab5e5fc55e673699b04f4d207da09958fd274ffe7467d5a09bdc'),
          ('generated/payload/input/SteamDRMP.dll','a74f148390a95c6c07446341bd901add520e18b221733ff22e111602d1044112'),
          ('generated/dependencies/msvcp140/input/msvcp140.static.dll','538c43b4dc37bc5a4f1795b40d21952aee4ff0ded75d8765c91e8fcd7877e9d8')]
TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|/\*.*?\*/|//[^\n]*|[A-Za-z_]\w*|0[xX][0-9A-Fa-f]+[uUlL]*|\d+[uUlLfF]*|>>=|<<=|->|==|!=|<=|>=|&&|\|\||<<|>>|\+\+|--|\S',re.S)

class ReplayError(ValueError):
    pass

def tokens(text):
    """Whitespace-insensitive C tokens; string literals stay literal."""
    return tuple(t for t in TOKEN.findall(text) if not t.startswith(('/*','//')))

def replacement_text(fragment, current):
    """Change C tokens only; preserve annotations, notes and the final terminator.

    Multi-line lifter comments move after the replacement statement, in order.
    The complete original suffix (including // notes and no-final-newline) is
    copied literally. A comment is never treated as disposable whitespace.
    """
    lexemes=list(TOKEN.finditer(fragment))
    code=[m for m in lexemes if not m[0].startswith(('/*','//'))]
    first,last=code[0],code[-1]
    comments=[]
    for m in lexemes:
        if first.start()<m.start()<last.end() and m[0].startswith(('/*','//')):
            ending='\n' if m[0].startswith('//') and fragment[m.end():].startswith('\n') else ''
            comments.append(' '+m[0]+ending)
    return fragment[:first.start()]+current+''.join(comments)+fragment[last.end():]

def images():
    result=[]
    for path, digest in IMAGES:
        data=(ROOT/path).read_bytes()
        if hashlib.sha256(data).hexdigest()!=digest: raise ValueError('image drift: '+path)
        pe=pefile.PE(data=data,fast_load=True)
        base=pe.OPTIONAL_HEADER.ImageBase
        result.append((base, base+pe.OPTIONAL_HEADER.SizeOfImage,pe))
    return result

def previous_f2_code(lifter, ins):
    """Exactly the F2a binary32 lowering, accepted solely for the DAZ replay."""
    if ins.mnemonic=='cvtss2si':
        d,s=ins.operands
        return lifter.dst_write(ins,d,'frostpunk_cvt_integer(c, %s, %d)' %
                                (lifter._ss(ins,s),d.size*8))
    if ins.mnemonic=='cvtps2dq':
        d,s=ins.operands
        body=' '.join('_r.u32[%d] = (uint32_t)frostpunk_cvt_integer(c, _s.f32[%d], 32);'%(i,i) for i in range(4))
        return '{ XMM _s = %s, _r = {{0}}; %s c->xmm[%d] = _r; }'%(lifter._xm(ins,s),body,lifter._xi(d))
    return None

def known_codes(lifter, original, ins):
    current=' '.join(lifter.translate(ins,set()))
    baseline=' '.join(original.translate(ins,set()))
    prior=previous_f2_code(lifter,ins)
    allowed={tokens(current):'exact',tokens(baseline):'original'}
    if prior and tokens(prior)!=tokens(current):allowed[tokens(prior)]='prior-f2'
    return current,allowed

def transform(text, reachable, loaded, counts=None, sites=None):
    """reachable is an obsolete compatibility argument: all emitted PCs count.

    Compare complete C token sequences with upstream/current/explicit prior-F2
    emission. Balanced braces alone never authorize replacement. No prefix or
    suffix on a shared line is discarded. Unknown patches raise ReplayError.
    """
    lines=text.splitlines(keepends=True)
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
    lifters={b:CheckedLifter(image_base=b,image_size=e-b) for b,e,_ in loaded}
    originals={b:Lifter(image_base=b,image_size=e-b) for b,e,_ in loaded}
    # Search in C regex code rather than visiting every non-math source line
    # in Python. Strict statement validation below is unchanged.
    offsets=list(itertools.accumulate(map(len,lines),initial=0))
    edits=[];consumed=0
    for match in MATH_COMMENT.finditer(text):
        i=bisect.bisect_right(offsets,match.start())-1
        if i<consumed:continue
        pc=int(match[1],16);mn=match[2].split()[0]
        source=next(((b,e,p) for b,e,p in loaded if b<=pc<e),None)
        if source is None:raise ReplayError('unmapped instruction '+hex(pc))
        base,end,pe=source
        ins=next(md.disasm(pe.get_data(pc-base,15),pc),None)
        if ins is None or ins.mnemonic+' '+ins.op_str!=match[2]:
            raise ReplayError('decode drift '+hex(pc)+' '+match[2])
        current,allowed=known_codes(lifters[base],originals[base],ins)
        accepted=None
        # First/repeated/last-comment layouts; never cross another guest PC.
        for start in range(i,max(consumed-1,i-13),-1):
            if any(int(m[1],16)!=pc for line in lines[start:i+1] for m in COMMENT.finditer(line)):break
            for stop in range(i+1,min(len(lines),start+13)+1):
                fragment=''.join(lines[start:stop])
                if any(int(m[1],16)!=pc for m in COMMENT.finditer(fragment)):break
                key=tokens(fragment)
                if key in allowed:
                    if key.count('{')!=key.count('}'):raise ReplayError('unbalanced known shape '+hex(pc))
                    accepted=(start,stop,allowed[key]);break
            if accepted:break
        if accepted is None:
            raise ReplayError('unknown statement shape at line %d PC %X: %s'%(i+1,pc,lines[i].strip()[:240]))
        start,stop,kind=accepted
        # A previous replay can retain repeated PC annotations on comment-only
        # lines. Consume their trivia as part of this statement, never C code.
        while stop<len(lines) and not tokens(lines[stop]):
            if any(int(m[1],16)!=pc for m in COMMENT.finditer(lines[stop])):break
            stop+=1
        replacement=replacement_text(''.join(lines[start:stop]),current)
        if kind!='exact':edits.append((start,stop,replacement,mn))
        if sites is not None:
            sites.append(dict(pc=hex(pc),mnemonic=mn,operands=ins.op_str,width=ins.operands[0].size*8 if mn in ('div','idiv') else 0,
                              line=start+1,end_line=stop,kind=kind,statement=''.join(lines[start:stop]),replacement=replacement))
        i=stop;consumed=stop
    for start,stop,replacement,mn in reversed(edits):lines[start:stop]=[replacement]
    out=''.join(lines)
    if PLAIN_DIV.search(out):
        raise ReplayError('unmatched plain division lowering (missing or unrecognized instruction annotation)')
    if counts is not None:counts.update(mn for *_,mn in edits)
    return out,len(edits)

def is_backup_path(path, root):
    return any(part in ('before','backup','backups','.replay-backups') or part.endswith('.before')
               for part in path.relative_to(root).parts[:-1])

def source_paths(root=ROOT):
    command=['rg','-l','--hidden','--no-ignore',r': (?:i?div|lfence|popcnt|cvt(?:ss2si|sd2si|ps2dq|pd2dq|si2ss|si2sd))\b|\b_n\s*[/%]\s*_d\b',
             '-g','*.c','-g','*.inc','-g','*.cpp','-g','*.h',
             '-g','!**/before/**','-g','!**/*.before/**','-g','!**/backup/**','-g','!**/backups/**',str(root)]
    found=subprocess.run(command,capture_output=True,text=True)
    if found.returncode not in (0,1):raise RuntimeError(found.stderr)
    return sorted(p for p in map(Path,found.stdout.splitlines()) if not is_backup_path(p,root))

def repair_cpu_snapshot(original):
    """Scoped CPU-contract edits; never regenerate a copied header."""
    out=original
    if b'#include "instruction_math.h"' not in out:
        boundary=re.search(br'#include "sse_scalar.h"(\r?\n)',out)
        if not boundary:raise ReplayError('missing runtime boundary')
        out=out[:boundary.end()]+b'#include "instruction_math.h"'+boundary[1]+out[boundary.end():]
    for bits in (16,32,64):
        old=('static inline uint%d_t rd%d(uint64_t a) { return *(uint%d_t *)(uintptr_t)a; }'%(bits,bits,bits)).encode()
        new=('static inline uint%d_t rd%d(uint64_t a) { uint%d_t v; memcpy(&v, (const void *)(uintptr_t)a, sizeof v); return v; }'%(bits,bits,bits)).encode()
        out=out.replace(old,new)
    return out

def digest(data):return hashlib.sha256(data).hexdigest()

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--check',action='store_true')
    ap.add_argument('--inventory',type=Path,help='legacy input TSV; read only, never restricts decoded coverage')
    ap.add_argument('--write-inventory',type=Path,help='explicit inventory output; ignored with --check')
    ap.add_argument('--manifest',type=Path,help='explicit manifest output; ignored with --check')
    ap.add_argument('--backup-dir',type=Path,help='opt-in backup directory outside the project and scanned tree')
    ap.add_argument('--tree',type=Path,default=ROOT,help='emitted source tree to scan (pinned images stay project-owned)')
    args=ap.parse_args();root=args.tree.resolve()
    if not root.is_dir():ap.error('scan tree is not a directory')
    if args.backup_dir:
        backup=args.backup_dir.resolve()
        if backup.is_relative_to(ROOT) or backup.is_relative_to(root):
            ap.error('backup directory must be outside the project and scanned tree')
    input_pcs=None
    if args.inventory:
        with args.inventory.open(encoding='utf-8-sig',newline='') as stream:
            input_rows=list(csv.DictReader(stream,delimiter='\t'))
        input_pcs={int(row['pc'],16) for row in input_rows}
    if not args.check:
        outputs=[p.resolve() for p in (args.manifest,args.write_inventory) if p]
        if len(set(outputs))!=len(outputs):ap.error('manifest and inventory outputs must differ')
        if args.inventory and args.inventory.resolve() in outputs:ap.error('output would overwrite the input inventory')
    loaded=images()
    plans=[];all_sites=[];trees=collections.Counter();counts=collections.Counter();errors=[]
    for path in source_paths(root):
        original=path.read_bytes();text=original.decode('utf-8');sites=[];local=collections.Counter()
        try:out,n=transform(text,None,loaded,local,sites)
        except (ReplayError,NotImplementedError) as error:
            errors.append(dict(file=path.relative_to(root).as_posix(),error=str(error)));continue
        rel=path.relative_to(root).as_posix()
        for site in sites:site['file']=rel
        all_sites.extend(sites);counts.update(local)
        if n:
            trees['/'.join(rel.split('/')[:2])]+=n
            plans.append(dict(file=rel,statements=n,before=digest(original),after=digest(out.encode()),
                              edits=[s for s in sites if s['kind']!='exact']))
    headers=subprocess.run(['rg','--files','--hidden','--no-ignore','-g','fastlift_cpu64.h',str(root)],capture_output=True,text=True)
    if headers.returncode not in (0,1):raise RuntimeError(headers.stderr)
    for path in map(Path,headers.stdout.splitlines()):
        if is_backup_path(path,root):continue
        original=path.read_bytes()
        try:out=repair_cpu_snapshot(original)
        except ReplayError as error:errors.append(dict(file=str(path),error=str(error)));continue
        if out==original:continue
        plans.append(dict(file=path.relative_to(root).as_posix(),statements=0,before=digest(original),after=digest(out),header=out.decode()))
    divs=[s for s in all_sites if s['mnemonic'] in ('div','idiv')]
    summary=dict(check=args.check,files=plans,statements_by_tree=dict(trees),statements_by_mnemonic=dict(counts),
                 div_pcs=len({s['pc'] for s in divs}),div_statements=len(divs),
                 div_by_tree=dict(collections.Counter('/'.join(s['file'].split('/')[:2]) for s in divs)),
                 plain_div_statements_before=sum(s['kind']!='exact' for s in divs),
                 remaining_plain_div_statements=sum(s['kind']!='exact' for s in divs) if args.check or errors else 0,
                 legacy_input_pcs=len(input_pcs) if input_pcs is not None else None,errors=errors)
    print(json.dumps({k:v for k,v in summary.items() if k!='files'}))
    if errors:return 2
    if not args.check:
        for plan in plans:
            path=root/plan['file'];raw=path.read_bytes()
            if digest(raw)!=plan['before']:raise ReplayError('concurrent source edit '+plan['file'])
            if args.backup_dir:
                saved=backup/plan['file'];saved.parent.mkdir(parents=True,exist_ok=True)
                if saved.exists() and saved.read_bytes()!=raw:raise ReplayError('backup already differs '+str(saved))
                saved.write_bytes(raw)
            if 'header' in plan:out=plan['header']
            else:
                lines=raw.decode('utf-8').splitlines(keepends=True)
                for edit in reversed(plan['edits']):lines[edit['line']-1:edit['end_line']]=[edit['replacement']]
                out=''.join(lines)
            assert digest(out.encode())==plan['after']
            path.write_bytes(out.encode('utf-8'))
        if args.write_inventory:
            args.write_inventory.parent.mkdir(parents=True,exist_ok=True)
            with args.write_inventory.open('w',newline='',encoding='utf-8') as stream:
                writer=csv.DictWriter(stream,fieldnames=['file','line','pc','mnemonic','operands','width','kind'],delimiter='\t',extrasaction='ignore')
                writer.writeheader();writer.writerows(divs)
        if args.manifest:
            args.manifest.parent.mkdir(parents=True,exist_ok=True)
            args.manifest.write_text(json.dumps(summary,indent=2)+'\n')
    print('pending_files',len(plans),'pending_statements',sum(counts.values()))
    return int(args.check and bool(plans))

if __name__=='__main__':sys.exit(main())
