"""Exercise the exact-address reservation helper on Linux (WSL on Windows)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GuestRangesTest(unittest.TestCase):
    def test_reserve_claim_and_collision(self):
        harness = r"""
#define _GNU_SOURCE
#include <assert.h>
#include <sys/mman.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
static int mode, calls, unmapped, fixed;
static void *fake_mmap(void *p,size_t n,int prot,int flags,int fd,off_t off) {
    if (mode==4) return mmap(p,n,prot,flags,fd,off);
    (void)n;(void)fd;(void)off; ++calls;
    if (flags&MAP_FIXED) {
        assert(prot==(PROT_READ|PROT_WRITE)); ++fixed; return p;
    }
    assert(prot==PROT_NONE && (flags&MAP_NORESERVE));
    if (calls%2==0) assert(flags&0x100000);
    if (mode==1 && calls==1) return (void *)0x300000000ULL;
    if (mode==2) return (void *)0x300000000ULL; /* ignored NOREPLACE */
    if (mode==3) { errno=EEXIST; return MAP_FAILED; }
    return p;
}
static int fake_munmap(void *p,size_t n) {
    if (mode==4) return munmap(p,n);
    (void)n; assert(p==(void *)0x300000000ULL); ++unmapped; return 0;
}
#define mmap fake_mmap
#define munmap fake_munmap
#include "android/host/guest_ranges.h"
#undef mmap
#undef munmap
int main(void) {
    char error[8192];
    fp_guest_range r={0x140000000ULL,0x10000,0,0};
    assert(fp_range_reserve(&r) && calls==1 && r.owned);
    assert(fp_range_reserve(&r) && calls==1); /* idempotent */
    assert(fp_range_claim(&r,r.base,4096,error,sizeof(error))==(void *)r.base);
    assert(fixed==1 && r.claimed);
    assert(fp_range_claim(&r,r.base,4096,error,sizeof(error))==MAP_FAILED);
    assert(fixed==1); /* never overwrite a previously claimed mapping */
    r=(fp_guest_range){0x140000000ULL,0x10000,0,0};
    mode=1; calls=unmapped=0;
    assert(fp_range_reserve(&r) && calls==2 && unmapped==1);
    for (mode=2;mode<=3;++mode) {
        r=(fp_guest_range){0x140000000ULL,0x10000,0,0}; calls=unmapped=0;
        assert(fp_range_claim(&r,r.base,4096,error,sizeof(error))==MAP_FAILED);
        assert(calls==2 && !r.owned && fixed==1);
        assert(unmapped==(mode==2?2:0));
        assert(strstr(error,"overlapping /proc/self/maps"));
    }
    /* Real maps parser: the occupant pathname must survive into the error. */
    FILE *f=tmpfile(); assert(f); int fd=fileno(f); assert(!ftruncate(fd,4096));
    void *p=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0); assert(p!=MAP_FAILED);
    fp_range_report((uintptr_t)p,4096,error,sizeof(error));
    assert(strstr(error,"(deleted)"));
    char small[32]; fp_range_report((uintptr_t)p,4096,small,sizeof(small));
    assert(small[31]==0);
    munmap(p,4096); fclose(f);
    /* Real syscalls: reserve NONE, replace only our reservation, stay NX, and
     * refuse a fresh reservation over the live claimed mapping. */
    mode=4;
    size_t page=(size_t)sysconf(_SC_PAGESIZE);
    p=mmap(NULL,page,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); assert(p!=MAP_FAILED);
    munmap(p,page);
    r=(fp_guest_range){(uintptr_t)p,page,0,0};
    assert(fp_range_reserve(&r));
    fp_range_report(r.base,page,error,sizeof(error)); assert(strstr(error,"---p"));
    assert(fp_range_claim(&r,r.base,page,error,sizeof(error))==p);
    memset(p,0x5a,page);
    fp_range_report(r.base,page,error,sizeof(error)); assert(strstr(error,"rw-p"));
    fp_guest_range collision={r.base,page,0,0};
    assert(!fp_range_reserve(&collision));
    assert(((unsigned char *)p)[0]==0x5a && ((unsigned char *)p)[page-1]==0x5a);
    munmap(p,page);
    puts("guest reservations: reserve, claim, fallback, old kernel, collision/maps PASS");
}
"""
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='guest-ranges-', dir=build) as temp:
            directory = Path(temp)
            (directory / 'fixture.c').write_text(harness, encoding='utf8')
            relative = directory.relative_to(ROOT).as_posix()
            prefix = []
            if os.name == 'nt':
                cwd = '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:]
                prefix = ['wsl.exe', '--cd', cwd, '--']
            subprocess.run(prefix + ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I.',
                           relative + '/fixture.c', '-o', relative + '/fixture'], cwd=ROOT, check=True)
            subprocess.run(prefix + [relative + '/fixture'], cwd=ROOT, check=True)


if __name__ == '__main__':
    unittest.main()
