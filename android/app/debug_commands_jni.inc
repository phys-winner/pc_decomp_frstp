/* Included after app_context/current_mutex and the ordinary TouchControls JNI bridge. */
JNIEXPORT void JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeHintShown(JNIEnv *env,jclass cls,jstring hint,jlong epoch){
    (void)cls;if(!hint)return;
    const char *text=(*env)->GetStringUTFChars(env,hint,NULL);if(!text)return;
    char line[1200];snprintf(line,sizeof(line),"FP_DEVELOPER_HINT shown=1 epoch=%llu text=%s",(unsigned long long)epoch,text);
    for(char *p=line;*p;++p)if((unsigned char)*p<32)*p=' ';
    log_text(line);(*env)->ReleaseStringUTFChars(env,hint,text);
}
JNIEXPORT jint JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeState(JNIEnv *env,jclass cls){
    (void)env;(void)cls;pthread_mutex_lock(&current_mutex);app_context *c=current;
    unsigned (*state)(void)=c&&c->runtime_handle?dlsym(c->runtime_handle,"frostpunk_debug_state"):NULL;
    unsigned value=state?state():0;pthread_mutex_unlock(&current_mutex);return (jint)value;
}
JNIEXPORT jboolean JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeMenuAt(JNIEnv *env,jclass cls,jfloat x,jfloat y){
    (void)env;(void)cls;pthread_mutex_lock(&current_mutex);app_context *c=current;
    int (*hit)(float,float)=c&&c->runtime_handle?dlsym(c->runtime_handle,"frostpunk_mobile_debug_hit"):NULL;
    int value=hit?hit(x,y):0;pthread_mutex_unlock(&current_mutex);return value?JNI_TRUE:JNI_FALSE;
}
JNIEXPORT void JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeModal(JNIEnv *env,jclass cls,jboolean visible){
    (void)env;(void)cls;pthread_mutex_lock(&current_mutex);app_context *c=current;
    void (*set)(int)=c&&c->runtime_handle?dlsym(c->runtime_handle,"frostpunk_debug_modal"):NULL;
    if(set)set(visible!=0);pthread_mutex_unlock(&current_mutex);
}
JNIEXPORT jboolean JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeExecute(JNIEnv *env,jclass cls,jstring id,jlong epoch){
    (void)cls;if(!id||(*env)->GetStringLength(env,id)>63)return JNI_FALSE;
    const char *name=(*env)->GetStringUTFChars(env,id,NULL);if(!name)return JNI_FALSE;
    pthread_mutex_lock(&current_mutex);app_context *c=current;
    int (*submit)(const char*,uint64_t)=c&&c->runtime_handle?dlsym(c->runtime_handle,"frostpunk_debug_submit"):NULL;
    int accepted=submit?submit(name,(uint64_t)epoch):0;pthread_mutex_unlock(&current_mutex);
    (*env)->ReleaseStringUTFChars(env,id,name);return accepted?JNI_TRUE:JNI_FALSE;
}
JNIEXPORT jstring JNICALL Java_com_frostpunk_staticrecomp_DebugCommands_nativeCatalog(JNIEnv *env,jclass cls){
    (void)cls;char *buffer=NULL;size_t length=0;int copied=0;
    pthread_mutex_lock(&current_mutex);app_context *c=current;
    size_t (*snapshot)(char*,size_t)=c&&c->runtime_handle?dlsym(c->runtime_handle,"frostpunk_debug_snapshot"):NULL;
    if(snapshot)for(unsigned attempt=0;attempt<3;++attempt){
        length=snapshot(NULL,0);if(!length||length>32u*1024*1024)break;
        char *next=realloc(buffer,length);if(!next)break;buffer=next;
        size_t actual=snapshot(buffer,length);if(actual&&actual<=length){length=actual;copied=1;break;}
    }
    pthread_mutex_unlock(&current_mutex);
    if(!copied){free(buffer);return NULL;}
    /* Standard UTF-8 (including supplementary event names), not JNI modified UTF-8. */
    jbyteArray bytes=(*env)->NewByteArray(env,(jsize)(length-1));jstring result=NULL;
    if(bytes){(*env)->SetByteArrayRegion(env,bytes,0,(jsize)(length-1),(const jbyte*)buffer);
        jclass string=(*env)->FindClass(env,"java/lang/String");
        if(string){jmethodID ctor=(*env)->GetMethodID(env,string,"<init>","([BLjava/lang/String;)V");
            jstring encoding=(*env)->NewStringUTF(env,"UTF-8");
            if(ctor&&encoding)result=(jstring)(*env)->NewObject(env,string,ctor,bytes,encoding);
            if(encoding)(*env)->DeleteLocalRef(env,encoding);(*env)->DeleteLocalRef(env,string);}
        (*env)->DeleteLocalRef(env,bytes);}
    free(buffer);return result;
}
