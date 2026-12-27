"""The last reference to a window must be dropped by a thread that has a JNIEnv (Android 13 BLASTBufferQueue)."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain  # noqa: E402

FIXTURE = r'''
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#define _Atomic(type) type
#define atomic_load(value) (*(value))
#define JNI_OK 0
#define JNI_EDETACHED (-2)
#define JNI_VERSION_1_6 0x00010006
typedef struct {int refs;} ANativeWindow;
typedef struct {int mutex;ANativeWindow *window;} app_context;
typedef const struct Vm *JavaVM;typedef const void *JNIEnv;
struct Vm {int (*GetEnv)(JavaVM *,void **,int);int (*AttachCurrentThread)(JavaVM *,JNIEnv **,void *);int (*DetachCurrentThread)(JavaVM *);};
static int attached,attaches,detaches,releases,refuse;static app_context *locked;
static void pthread_mutex_lock(int *m){assert(!*m);*m=1;}
static void pthread_mutex_unlock(int *m){assert(*m);*m=0;}
static int get_env(JavaVM *vm,void **env,int version){(void)vm;assert(version==JNI_VERSION_1_6);*env=NULL;return attached?JNI_OK:JNI_EDETACHED;}
static int attach(JavaVM *vm,JNIEnv **env,void *args){(void)vm;(void)env;assert(!args&&!attached);if(refuse)return -1;++attaches;attached=1;return JNI_OK;}
static int detach(JavaVM *vm){(void)vm;assert(attached);++detaches;attached=0;return JNI_OK;}
static void ANativeWindow_release(ANativeWindow *w){
    assert(w->refs>0);++releases;
    if(!--w->refs)assert(attached||refuse); /* the platform destructor needs JNIEnv */
}
SOURCE
int main(void){
    static const struct Vm table={get_env,attach,detach};static JavaVM vm=&table;
    ANativeWindow shown={2},old={1};app_context c={0,&shown};
    release_window(NULL);assert(!releases);
    window_vm=&vm;window_context=&c;
    release_window(&shown);assert(shown.refs==1&&!attaches&&!c.mutex);   /* every frame: no attach */
    release_window(&old);assert(!old.refs&&attaches==1&&detaches==1&&!attached&&!c.mutex);
    c.window=NULL;release_window(&shown);assert(!shown.refs&&attaches==2&&detaches==2); /* surface already gone */
    old.refs=1;attached=1;release_window(&old);assert(!old.refs&&attaches==2&&detaches==2&&attached); /* Java thread stays attached */
    attached=0;window_context=NULL;old.refs=1;release_window(&old);assert(attaches==3&&detaches==3);  /* after the application context */
    refuse=1;old.refs=2;release_window(&old);assert(old.refs==1&&detaches==3&&!attached);
    puts("WINDOW_RELEASE_THREAD cases=6 PASS");return 0;
}
'''


def test_window_release_thread():
    text = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    start = text.index('static _Atomic(app_context *) window_context;')
    source = text[start:text.index('\nstatic int stopping(', start)]
    assert text.count('.release_window=release_window') == 1
    assert text.count('atomic_store(&window_context,c);') == 1 and text.count('atomic_store(&window_context,NULL);') == 1
    out = ROOT / 'build/window-release-thread-test'
    out.mkdir(parents=True, exist_ok=True)
    unit, binary = out / 'fixture.c', out / 'fixture.exe'
    unit.write_text(FIXTURE.replace('SOURCE', source), encoding='utf-8')
    bins, env = windows_toolchain()
    built = subprocess.run([str(bins / 'cl.exe'), '/nologo', '/W3', '/std:c11', str(unit), '/Fo' + str(out / 'fixture.obj'), '/Fe' + str(binary)],
                           env=env, capture_output=True, text=True, timeout=60)
    assert not built.returncode, built.stdout + built.stderr
    checked = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert not checked.returncode, checked.stdout + checked.stderr
    print(checked.stdout.strip())


if __name__ == '__main__':
    test_window_release_thread()
