/* The few POSIX calls of android/host/port_settings.c and tests/port_settings_fixture.c on a Windows host
 * (tools/test_port_settings.py --windows, for a PC without WSL and without a phone). */
#pragma once
#define _CRT_SECURE_NO_WARNINGS
#define _CRT_NONSTDC_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#undef near
#undef far
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define PATH_MAX 512
#define F_OK 0
#define CLOCK_MONOTONIC 1
#define TIMER_ABSTIME 1
#ifndef EINTR
#define EINTR 4
#endif
typedef SRWLOCK pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
static inline int pthread_mutex_lock(pthread_mutex_t *m){AcquireSRWLockExclusive(m);return 0;}
static inline int pthread_mutex_unlock(pthread_mutex_t *m){ReleaseSRWLockExclusive(m);return 0;}
static inline int shim_clock_gettime(int clock,struct timespec *t){
    LARGE_INTEGER now,rate;(void)clock;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&rate);
    t->tv_sec=(time_t)(now.QuadPart/rate.QuadPart);
    t->tv_nsec=(long)(now.QuadPart%rate.QuadPart*INT64_C(1000000000)/rate.QuadPart);return 0;
}
static inline int shim_clock_nanosleep(int clock,int flags,const struct timespec *t,void *rest){
    (void)flags;(void)rest;
    for(;;){struct timespec now;shim_clock_gettime(clock,&now);
        int64_t left=(int64_t)(t->tv_sec-now.tv_sec)*INT64_C(1000000000)+t->tv_nsec-now.tv_nsec;
        if(left<=0)return 0;
        if(left>30000000)Sleep(10);else YieldProcessor();} /* the default timer is late by up to 16 ms */
}
#define clock_gettime shim_clock_gettime
#define clock_nanosleep shim_clock_nanosleep
static inline int usleep(unsigned us){struct timespec t;shim_clock_gettime(1,&t);t.tv_nsec+=(long)us*1000;
    t.tv_sec+=t.tv_nsec/1000000000;t.tv_nsec%=1000000000;return shim_clock_nanosleep(1,1,&t,0);}
static inline FILE *shim_fopen(const char *path,const char *mode){ /* 'e' (close on exec) is unknown here */
    char plain[8];size_t n=0;for(;*mode&&n<7;++mode)if(*mode!='e')plain[n++]=*mode;plain[n]=0;return fopen(path,plain);
}
static inline int shim_rename(const char *from,const char *to){return MoveFileExA(from,to,MOVEFILE_REPLACE_EXISTING)?0:(errno=EACCES,-1);}
static inline int shim_remove(const char *path){return DeleteFileA(path)||RemoveDirectoryA(path)?0:-1;}
static inline int shim_mkdir(const char *path,int mode){(void)mode;return _mkdir(path);}
static inline int setenv(const char *name,const char *value,int replace){return !replace&&getenv(name)?0:_putenv_s(name,value);}
static inline int unsetenv(const char *name){return _putenv_s(name,"");}
static inline char *mkdtemp(char *folder){return _mktemp(folder)&&!_mkdir(folder)?folder:NULL;}
#define fopen shim_fopen
#define rename shim_rename
#define remove shim_remove
#define mkdir shim_mkdir
#define fsync _commit
