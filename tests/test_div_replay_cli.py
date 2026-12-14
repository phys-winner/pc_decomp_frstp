"""Exercise the real replay CLI over isolated emitted-source copies."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from fix_div_todos import images, Lifter, CheckedLifter


class ReplayCLI(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.loaded=images()

    def statement(self,pc):
        base,end,pe=next((b,e,p) for b,e,p in self.loaded if b<=pc<e)
        lifter=CheckedLifter(image_base=base,image_size=end-base)
        ins=next(lifter.md.disasm(pe.get_data(pc-base,15),pc))
        old=Lifter(image_base=base,image_size=end-base).translate(ins,set())
        current=' '.join(lifter.translate(ins,set()))
        annotation='/* %012X: %s %s */'%(pc,ins.mnemonic,ins.op_str)
        return old,current,annotation

    def cli(self,tree,*options):
        return subprocess.run([sys.executable,'-B',str(ROOT/'tools/fix_div_todos.py'),
                               '--tree',str(tree),*map(str,options)],cwd=ROOT,capture_output=True,text=True)

    def snapshot(self,tree):
        return {p.relative_to(tree).as_posix():(p.read_bytes(),p.stat().st_mtime_ns)
                for p in tree.rglob('*') if p.is_file()}

    def test_default_replay_twice_and_readonly_check(self):
        with tempfile.TemporaryDirectory(prefix='frostpunk-replay-') as name:
            base=Path(name);tree=base/'copy';tree.mkdir()
            old,current,pc=self.statement(0x141C4BFC0)
            a=tree/'unit.c';b=tree/'no-newline.c'
            prefix='// leading note\r\nvoid f(CPU*c) {\r\n    '
            suffix=' '+pc+' // keep this note\r\n}\r\n'
            a.write_bytes((prefix+' '.join(old)+suffix).encode())
            b.write_bytes(('    '+' '.join(old)+' '+pc+' // no final newline').encode())
            inventory=tree/'input.tsv'
            # A legacy input containing a different PC must not filter this one.
            inventory.write_bytes(b'pc\tmnemonic\r\n0x140E26FB5\tdiv\r\n')
            original_inventory=inventory.read_bytes()
            for folder in ('before','backup','backups','old.before'):
                path=tree/folder/'old.c';path.parent.mkdir()
                path.write_bytes((' '.join(old)+' '+pc).encode())
            (tree/'backups/fastlift_cpu64.h').write_bytes(b'untouched backup header')
            names=set(self.snapshot(tree))
            legacy_default=ROOT/'build/instruction-math/inventory.tsv'
            legacy_before=(legacy_default.read_bytes(),legacy_default.stat().st_mtime_ns) if legacy_default.exists() else None
            first=self.cli(tree,'--inventory',inventory)
            self.assertEqual(first.returncode,0,first.stdout+first.stderr)
            self.assertIn('pending_files 2 pending_statements 2',first.stdout)
            self.assertEqual(a.read_bytes(),(prefix+current+suffix).encode())
            self.assertEqual(b.read_bytes(),('    '+current+' '+pc+' // no final newline').encode())
            self.assertEqual(set(self.snapshot(tree)),names)
            snapshot=self.snapshot(tree)
            second=self.cli(tree,'--inventory',inventory)
            self.assertEqual(second.returncode,0,second.stdout+second.stderr)
            self.assertIn('pending_files 0 pending_statements 0',second.stdout)
            self.assertEqual(self.snapshot(tree),snapshot)
            sentinel=base/'manifest.json';sentinel.write_bytes(b'keep manifest')
            check=self.cli(tree,'--check','--inventory',inventory,'--manifest',sentinel,
                           '--write-inventory',inventory)
            self.assertEqual(check.returncode,0,check.stdout+check.stderr)
            self.assertEqual(self.snapshot(tree),snapshot)
            self.assertEqual(inventory.read_bytes(),original_inventory)
            self.assertEqual(sentinel.read_bytes(),b'keep manifest')
            legacy_after=(legacy_default.read_bytes(),legacy_default.stat().st_mtime_ns) if legacy_default.exists() else None
            self.assertEqual(legacy_after,legacy_before)

    def test_external_opt_in_backup_and_multiline_notes(self):
        with tempfile.TemporaryDirectory(prefix='frostpunk-replay-') as name:
            base=Path(name);tree=base/'copy';tree.mkdir();backup=base/'saved'
            old,current,pc=self.statement(0x140E26FB5)
            original='\r\n'.join('    '+line+' '+pc+(' // inner note' if i==0 else '')
                                  for i,line in enumerate(old)).encode()
            source=tree/'unit.c';source.write_bytes(original)
            out=self.cli(tree,'--backup-dir',backup,'--write-inventory',base/'output.tsv')
            self.assertEqual(out.returncode,0,out.stdout+out.stderr)
            self.assertEqual((backup/'unit.c').read_bytes(),original)
            fixed=source.read_bytes()
            self.assertIn(current.encode(),fixed)
            self.assertIn(b'// inner note',fixed)
            self.assertEqual(fixed.count(pc.encode()),len(old))
            self.assertFalse(fixed.endswith(b'\n'))
            self.assertNotIn(b'\n',fixed.replace(b'\r\n',b''))
            snapshot=self.snapshot(base)
            out=self.cli(tree,'--backup-dir',backup)
            self.assertEqual(out.returncode,0,out.stdout+out.stderr)
            self.assertIn('pending_files 0 pending_statements 0',out.stdout)
            self.assertEqual(self.snapshot(base),snapshot)
            out=self.cli(tree,'--check','--backup-dir',backup)
            self.assertEqual(out.returncode,0,out.stdout+out.stderr)
            self.assertEqual(self.snapshot(base),snapshot)
            out=self.cli(tree,'--backup-dir',tree/'before')
            self.assertEqual(out.returncode,2)
            self.assertEqual(self.snapshot(base),snapshot)

    def test_refusal_is_atomic_and_input_is_never_an_output(self):
        with tempfile.TemporaryDirectory(prefix='frostpunk-replay-') as name:
            base=Path(name);tree=base/'copy';tree.mkdir()
            old,current,pc=self.statement(0x141C4BFC0)
            (tree/'good.c').write_text(' '.join(old)+' '+pc)
            (tree/'guard.c').write_text('if (ready) { hand_div(c); '+pc+'\nkeep_after(); }')
            inventory=base/'input.tsv';inventory.write_bytes(b'pc\n0x141C4BFC0\n')
            original=self.snapshot(base)
            out=self.cli(tree,'--manifest',base/'out.json','--write-inventory',base/'out.tsv')
            self.assertEqual(out.returncode,2,out.stdout+out.stderr)
            self.assertIn('unknown statement shape',out.stdout)
            self.assertEqual(self.snapshot(base),original)
            out=self.cli(tree,'--inventory',inventory,'--write-inventory',inventory)
            self.assertEqual(out.returncode,2)
            self.assertEqual(self.snapshot(base),original)


if __name__=='__main__':unittest.main(verbosity=2)
