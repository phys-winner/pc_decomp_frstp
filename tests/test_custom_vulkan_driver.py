"""Run the production driver.c against fake RADV and PanVK libraries: the imported file must be the library that
answers, with the expected driver and vendor id, and it must create a device. Runs on a Linux host (WSL under
Windows) or, with FP_FIXTURE_SERIAL set, on that Android device."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SERIAL = os.environ.get('FP_FIXTURE_SERIAL')

# Stands in for libadrenotools.so: opens the named file, or another one when FAKE_OTHER is set (a loader that
# silently fell back to a different driver).
TOOLS = r'''
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
void *adrenotools_open_libvulkan(int flags,int feature,const char *tmp,const char *hooks,const char *dir,const char *name,const char *redirect,void **user) {
    (void)feature;(void)tmp;(void)hooks;(void)redirect;(void)user;
    char path[4096];snprintf(path,sizeof path,"%s%s",dir,name);
    return dlopen(getenv("FAKE_OTHER")?getenv("FAKE_OTHER"):path,flags);
}
'''
DRIVER = r'''
#include <vulkan/vulkan.h>
#include <stdlib.h>
#include <string.h>
static int number(const char *name,int fallback){const char *v=getenv(name);return v?(int)strtol(v,NULL,0):fallback;}
static VkResult VKAPI_CALL instance(const VkInstanceCreateInfo *i,const VkAllocationCallbacks *a,VkInstance *out){(void)i;(void)a;*out=(VkInstance)1;return number("FAKE_INSTANCE",0);}
static void VKAPI_CALL no_instance(VkInstance i,const VkAllocationCallbacks *a){(void)i;(void)a;}
static VkResult VKAPI_CALL enumerate(VkInstance i,uint32_t *n,VkPhysicalDevice *d){(void)i;*n=1;if(d)*d=(VkPhysicalDevice)2;return VK_SUCCESS;}
static void VKAPI_CALL props(VkPhysicalDevice d,VkPhysicalDeviceProperties2 *p){(void)d;p->properties.vendorID=(uint32_t)number("FAKE_VENDOR",0);
    strcpy(p->properties.deviceName,"Fake GPU");((VkPhysicalDeviceDriverProperties*)p->pNext)->driverID=(VkDriverId)number("FAKE_ID",0);}
static void VKAPI_CALL queues(VkPhysicalDevice d,uint32_t *n,VkQueueFamilyProperties *q){(void)d;*n=1;if(q){memset(q,0,sizeof *q);q->queueCount=1;q->queueFlags=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;}}
static VkResult VKAPI_CALL device(VkPhysicalDevice d,const VkDeviceCreateInfo *i,const VkAllocationCallbacks *a,VkDevice *out){(void)d;(void)i;(void)a;*out=(VkDevice)3;return number("FAKE_DEVICE",0);}
static void VKAPI_CALL no_device(VkDevice d,const VkAllocationCallbacks *a){(void)d;(void)a;}
PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance i,const char *n){(void)i;
#define P(name,f) if(!strcmp(n,name))return (PFN_vkVoidFunction)f
    P("vkCreateInstance",instance);P("vkDestroyInstance",no_instance);P("vkEnumeratePhysicalDevices",enumerate);P("vkGetPhysicalDeviceProperties2",props);
    P("vkGetPhysicalDeviceQueueFamilyProperties",queues);P("vkCreateDevice",device);P("vkDestroyDevice",no_device);return NULL;}
'''
MAIN = r'''
#include "driver.h"
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){char error[256]={0};
    PFN_vkGetInstanceProcAddr get=!strcmp(argv[1],"radv")?frostpunk_gpu_open_radv(argv[2],error,sizeof error):frostpunk_gpu_open_panvk(argv[2],error,sizeof error);
    (void)argc;printf("%d|%s\n",get!=NULL,error);return 0;}
'''


def linux(path):
    return str(path) if SERIAL or os.name != 'nt' else '/mnt/' + path.drive[0].lower() + path.as_posix()[2:]


def compiler(directory, *arguments):
    if not SERIAL:
        return shell(directory, 'cc', *arguments)
    sys.path.insert(0, str(ROOT / 'tools'))
    from fastbuild import CLANG
    subprocess.run([str(CLANG), '--target=aarch64-linux-android30', *arguments], cwd=directory, check=True)


def shell(directory, *command):
    if SERIAL:
        line = f"cd {directory} && " + ' '.join("'" + word + "'" for word in command)
        result = subprocess.run(['adb', '-s', SERIAL, 'shell', line], capture_output=True, text=True, timeout=60)
        if result.returncode:
            raise AssertionError(result.stdout + result.stderr)
        return result
    prefix = ['wsl.exe', '--cd', linux(directory), '--'] if os.name == 'nt' else []
    result = subprocess.run(prefix + list(command), cwd=directory, capture_output=True, text=True, timeout=60)
    if result.returncode:
        raise AssertionError(result.stdout + result.stderr)
    return result


class CustomVulkanDriver(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        (ROOT / 'build').mkdir(exist_ok=True)
        cls.temporary = tempfile.TemporaryDirectory(prefix='custom-driver-', dir=ROOT / 'build')
        cls.folder = Path(cls.temporary.name)
        for name, text in (('tools.c', TOOLS), ('fake.c', DRIVER), ('main.c', MAIN)):
            (cls.folder / name).write_text(text, encoding='utf-8')
        include = ['-I' + linux(ROOT / 'reference/dxvk/include/vulkan/include'), '-I' + linux(ROOT / 'android/gpu')]
        flags = ['-O1', '-std=gnu11', '-Wall', '-Wextra', '-Werror']
        compiler(cls.folder, *flags, '-shared', '-fPIC', '-o', 'libadrenotools.so', 'tools.c', '-ldl')
        for name in ('vulkan.radeon.so', 'libvulkan_panfrost.so', 'other.so'):
            compiler(cls.folder, *flags, *include, '-shared', '-fPIC', '-o', name, 'fake.c')
        compiler(cls.folder, *flags, *include, '-DFP_GPU_SYSTEM=1', '-o', 'main', 'main.c',
                 linux(ROOT / 'android/gpu/driver.c'), '-ldl')
        cls.run_in, cls.root = cls.folder, linux(cls.folder)
        if SERIAL:
            cls.run_in = cls.root = '/data/local/tmp/fp-' + cls.folder.name
            subprocess.run(['adb', '-s', SERIAL, 'shell', 'mkdir', cls.root], check=True)
            subprocess.run(['adb', '-s', SERIAL, 'push', *[str(cls.folder / name) for name in (
                'libadrenotools.so', 'vulkan.radeon.so', 'libvulkan_panfrost.so', 'other.so', 'main')], cls.root],
                check=True, capture_output=True)
            shell(cls.root, 'chmod', '700', 'main')

    @classmethod
    def tearDownClass(cls):
        if SERIAL:
            subprocess.run(['adb', '-s', SERIAL, 'shell', 'rm', '-rf', cls.root], check=True)
        cls.temporary.cleanup()

    def open(self, driver, **values):
        environment = ['LD_LIBRARY_PATH=' + self.root] + [f'{k}={v}' for k, v in values.items()]
        result = shell(self.run_in, 'env', *environment, './main', driver, self.root)
        ok, _, error = result.stdout.strip().splitlines()[-1].partition('|')
        return ok == '1', error, result.stderr

    def test_radv(self):
        path = self.root + '/vulkan.radeon.so'
        for vendor in ('0x1002', '0x144d'):
            ok, error, log = self.open('radv', PORT_RADV_DRIVER=path, FAKE_VENDOR=vendor, FAKE_ID=3)
            self.assertTrue(ok, error)
            self.assertIn('RADV_DEVICE_CHECK device=Fake GPU vkCreateDevice=0', log)
        refused = {
            'No RADV driver was imported': {},
            'No RADV driver was imported ': dict(PORT_RADV_DRIVER='vulkan.radeon.so', FAKE_VENDOR='0x1002', FAKE_ID=3),
            'Cannot read RADV driver at': dict(PORT_RADV_DRIVER=self.root + '/absent.so'),
            'RADV driver not active (driver ID 21, library mapped 1)': dict(PORT_RADV_DRIVER=path, FAKE_VENDOR='0x144d', FAKE_ID=21),
            'RADV driver not active (driver ID 3, library mapped 1)': dict(PORT_RADV_DRIVER=path, FAKE_VENDOR='0x13b5', FAKE_ID=3),
            'RADV driver not active (driver ID 3, library mapped 0)':
                dict(PORT_RADV_DRIVER=path, FAKE_VENDOR='0x1002', FAKE_ID=3, FAKE_OTHER=self.root + '/other.so'),
            'RADV vkCreateInstance failed (-9)': dict(PORT_RADV_DRIVER=path, FAKE_VENDOR='0x1002', FAKE_ID=3, FAKE_INSTANCE=-9),
            'RADV vkCreateDevice failed (-7)': dict(PORT_RADV_DRIVER=path, FAKE_VENDOR='0x1002', FAKE_ID=3, FAKE_DEVICE=-7),
        }
        for message, values in refused.items():
            ok, error, _ = self.open('radv', **values)
            self.assertFalse(ok, message)
            self.assertIn(message.strip(), error)

    def test_panvk_unchanged(self):
        ok, error, log = self.open('panvk', FAKE_VENDOR='0x13b5', FAKE_ID=20)
        self.assertTrue(ok, error)
        self.assertIn('PANVK_DEVICE_CHECK device=Fake GPU vkCreateDevice=0', log)
        for message, values in {
                'PanVK driver not active (driver ID 3, library mapped 1)': dict(FAKE_VENDOR='0x13b5', FAKE_ID=3),
                'PanVK driver not active (driver ID 20, library mapped 1)': dict(FAKE_VENDOR='0x144d', FAKE_ID=20),
                'Cannot read PanVK driver at': dict(PORT_PANVK_DRIVER=self.root + '/absent.so'),
                'PanVK vkCreateDevice failed (-7)': dict(FAKE_VENDOR='0x13b5', FAKE_ID=20, FAKE_DEVICE=-7)}.items():
            ok, error, _ = self.open('panvk', **values)
            self.assertFalse(ok, message)
            self.assertIn(message, error)


if __name__ == '__main__':
    unittest.main()
