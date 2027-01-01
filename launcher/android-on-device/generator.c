#include <Python.h>
#include <jni.h>
#include <android/log.h>
#include <stdlib.h>
extern PyObject* PyInit__ctypes(void);
extern PyObject* PyInit__struct(void);
extern PyObject* PyInit__sha2(void);
extern PyObject* PyInit__sha1(void);
extern PyObject* PyInit__sha3(void);
extern PyObject* PyInit__md5(void);
extern PyObject* PyInit__blake2(void);
extern PyObject* PyInit__bisect(void);
extern PyObject* PyInit__heapq(void);
extern PyObject* PyInit__random(void);
extern PyObject* PyInit__posixsubprocess(void);
extern PyObject* PyInit_fcntl(void);
extern PyObject* PyInit_select(void);
extern PyObject* PyInit_math(void);
extern PyObject* PyInit_binascii(void);
extern PyObject* PyInit_zlib(void);
extern PyObject* PyInit_array(void);
extern PyObject* PyInit__socket(void);
extern PyObject* PyInit__pickle(void);
extern PyObject* PyInit__json(void);

JNIEXPORT jstring JNICALL Java_com_killersheaven_frogminutes_FrogLauncherActivity_generate(JNIEnv* env,jobject obj,jstring path,jstring native,jstring working) { (void)obj;const char* zip=(*env)->GetStringUTFChars(env,path,0);const char* dir=(*env)->GetStringUTFChars(env,native,0);if(!zip||!dir)return 0;setenv("LIBCAPSTONE_PATH",dir,1);(*env)->ReleaseStringUTFChars(env,native,dir);if(PyImport_AppendInittab("_ctypes",PyInit__ctypes)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_struct",PyInit__struct)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_sha2",PyInit__sha2)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_sha1",PyInit__sha1)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_sha3",PyInit__sha3)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_md5",PyInit__md5)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_blake2",PyInit__blake2)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_bisect",PyInit__bisect)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_heapq",PyInit__heapq)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_random",PyInit__random)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_posixsubprocess",PyInit__posixsubprocess)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("fcntl",PyInit_fcntl)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("select",PyInit_select)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("math",PyInit_math)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("binascii",PyInit_binascii)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("zlib",PyInit_zlib)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("array",PyInit_array)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_socket",PyInit__socket)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_pickle",PyInit__pickle)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");
if(PyImport_AppendInittab("_json",PyInit__json)<0)return (*env)->NewStringUTF(env,"FAIL: Python module registration");

PyConfig config;PyConfig_InitIsolatedConfig(&config);config.site_import=0;config.write_bytecode=0;config.module_search_paths_set=1;wchar_t* w=Py_DecodeLocale(zip,0);(*env)->ReleaseStringUTFChars(env,path,zip);if(!w){PyConfig_Clear(&config);return (*env)->NewStringUTF(env,"FAIL: Python path");}PyStatus st=PyWideStringList_Append(&config.module_search_paths,w);PyMem_RawFree(w);if(!PyStatus_Exception(st))st=Py_InitializeFromConfig(&config);PyConfig_Clear(&config);if(PyStatus_Exception(st))return (*env)->NewStringUTF(env,"FAIL: Python init");
const char* work=(*env)->GetStringUTFChars(env,working,0);if(!work)return 0;PyObject* sysPath=PySys_GetObject("path");PyObject* toolDir=PyUnicode_FromFormat("%s/tools",work);if(!toolDir||PyList_Insert(sysPath,0,toolDir)<0){(*env)->ReleaseStringUTFChars(env,working,work);return (*env)->NewStringUTF(env,"FAIL: tools path");}Py_DECREF(toolDir);PyObject* module=PyImport_ImportModule("generation_gate");PyObject* func=module?PyObject_GetAttrString(module,"run"):NULL;PyObject* result=func?PyObject_CallFunction(func,"s",work):NULL;(*env)->ReleaseStringUTFChars(env,working,work);if(!result){PyErr_Print();__android_log_write(ANDROID_LOG_ERROR,"KH_FROG_GENERATION","FAIL: generation exception");return (*env)->NewStringUTF(env,"FAIL: generation exception (see logcat)");}const char* text=PyUnicode_AsUTF8(result);if(!text){PyErr_Print();return (*env)->NewStringUTF(env,"FAIL: generation result");}__android_log_write(ANDROID_LOG_INFO,"KH_FROG_GENERATION",text);jstring out=(*env)->NewStringUTF(env,text);Py_DECREF(result);Py_XDECREF(func);Py_XDECREF(module);return out;}
