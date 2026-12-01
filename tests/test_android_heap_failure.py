"""Exercise the production heap failure path, including unreadable headers."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def test_heap_failures(tmp_path):
    source = (ROOT / 'android/host/win64.c').read_text(encoding='utf-8')
    header = source[source.index('typedef struct { uint64_t size; uint32_t magic;'):source.index('static uint64_t heap_allocate(')]
    failure = source[source.index('static _Noreturn void invalid('):source.index('/* The list/index is authoritative')]
    aligned = source[source.index('static int fast_aligned_free('):source.index('static int (*heap_fast_import(')]
    fixture = r'''
#define _GNU_SOURCE
#include <stdint.h>
#include <inttypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>
#define HEAP_MAGIC UINT32_C(0x46504831)
typedef struct { uint64_t rsp,rcx; } CPU;
static uint64_t image_base=UINT64_C(0x7000000000);
static size_t main_image_bytes=0x4000000;
static uint64_t released;
static void win64_free(uint64_t p) { assert(!released && p); released=p; }
''' + failure + header + aligned + r'''
int main(int argc,char **argv) {
    assert(argc==2);
    _Alignas(16) unsigned char block[64]={0};
    heap_header *h=(heap_header *)block;
    h->size=32;h->magic=HEAP_MAGIC;h->offset=16;
    uint64_t ret=UINT64_C(0x140123456);
    CPU c={.rsp=(uintptr_t)&ret,.rcx=(uintptr_t)(block+16)};
    if(!strcmp(argv[1],"heap"))h->heap=1;
    if(!strcmp(argv[1],"corrupt")){h->magic=0xabcdef12;h->aligned=1;}
    if(!strcmp(argv[1],"relocated"))ret=image_base+0x123456;
    if(!strcmp(argv[1],"sentinel"))ret=UINT64_C(0x7212345678);
    if(!strcmp(argv[1],"unreadable"))c.rcx=0x10001;
    if(!strcmp(argv[1],"no-caller"))heap_invalid(NULL,"invalid native HLE allocation free",c.rcx);
    if(!strcmp(argv[1],"valid")){h->aligned=1;return !(fast_aligned_free(&c) && released==c.rcx);}
    if(!strcmp(argv[1],"null")){c.rcx=0;return !(fast_aligned_free(&c) && !released);}
    return !fast_aligned_free(&c);
}
'''
    # Keep the scratch files on the mounted workspace so WSL can compile them.
    out = ROOT / 'build/relay-1129b/f2/heap-fixture'
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fixture.c').write_text(fixture, encoding='utf-8')
    prefix = ['wsl', '--cd', str(ROOT), '--exec'] if sys.platform == 'win32' else []
    executable = 'build/relay-1129b/f2/heap-fixture/check'
    compile_result = subprocess.run([*prefix, 'cc', '-std=c11', '-O2', (out.relative_to(ROOT) / 'fixture.c').as_posix(), '-o', executable], capture_output=True, text=True)
    assert compile_result.returncode == 0, compile_result.stderr
    logs = []
    for mode in ['malloc', 'heap', 'corrupt', 'relocated', 'sentinel', 'unreadable', 'no-caller', 'valid', 'null']:
        result = subprocess.run([*prefix, './' + executable, mode], capture_output=True, text=True)
        logs.append(f'{mode}: exit={result.returncode}\n{result.stderr}')
        if mode in ['valid', 'null']:
            assert result.returncode == 0 and 'STOP Win64' not in result.stderr
            continue
        assert result.returncode == 73, result.stderr
        assert 'pointer=0x' in result.stderr and 'aligned=' in result.stderr and 'heap=' in result.stderr
        if mode == 'sentinel':
            assert 'return=0x7212345678 original=0x0 caller_rva=0x0' in result.stderr
        elif mode != 'no-caller':
            assert 'original=0x140123456 caller_rva=0x123456 caller_readable=1' in result.stderr
        else:
            assert 'return=0x0 original=0x0 caller_rva=0x0 caller_readable=0' in result.stderr
        if mode == 'malloc':
            assert 'kind=malloc/HLE size=32 offset=16' in result.stderr
        if mode == 'heap':
            assert 'heap=1 kind=HeapAlloc' in result.stderr
        if mode == 'corrupt':
            assert 'magic=0xabcdef12 aligned=1' in result.stderr
        if mode == 'unreadable':
            assert 'header_readable=0' in result.stderr and 'kind=unreadable' in result.stderr
    (out / 'results.txt').write_text('\n'.join(logs), encoding='utf-8')
