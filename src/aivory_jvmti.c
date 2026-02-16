/**
 * AIVory Monitor JVMTI Agent
 *
 * Native JVMTI agent for capturing full local variables on exceptions.
 * This provides debugger-level variable capture without pausing the JVM.
 *
 * Compile:
 *   Linux/Mac: gcc -shared -fPIC -I$JAVA_HOME/include -I$JAVA_HOME/include/linux \
 *              -o libaivory_jvmti.so aivory_jvmti.c
 *   Windows:   cl /LD /I"%JAVA_HOME%\include" /I"%JAVA_HOME%\include\win32" \
 *              aivory_jvmti.c /Fe:aivory_jvmti.dll
 *
 * Usage:
 *   java -agentpath:/path/to/libaivory_jvmti.so -javaagent:aivory-agent.jar ...
 */

#include <jvmti.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Configuration */
#define MAX_FRAMES 50
#define MAX_LOCALS_PER_FRAME 100
#define MAX_STRING_LENGTH 1000
#define DEBUG_ENABLED 1

/* Global JVMTI environment */
static jvmtiEnv *g_jvmti = NULL;
static jrawMonitorID g_lock = NULL;
static int g_debug = 0;

/* Java callback class and method */
static jclass g_callback_class = NULL;
static jmethodID g_callback_method = NULL;
static int g_callback_initialized = 0;

/* Forward declarations */
static void JNICALL exception_callback(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, jmethodID method, jlocation location,
    jobject exception, jmethodID catch_method, jlocation catch_location);
static void capture_local_variables(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, int depth, char *buffer, size_t buffer_size);
static void capture_variable_value(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, int depth, int slot, char signature,
    const char *name, char *buffer, size_t buffer_size);

/* Debug logging */
#define LOG_DEBUG(fmt, ...) \
    if (g_debug) { fprintf(stderr, "[AIVory JVMTI] " fmt "\n", ##__VA_ARGS__); }
#define LOG_ERROR(fmt, ...) \
    fprintf(stderr, "[AIVory JVMTI ERROR] " fmt "\n", ##__VA_ARGS__)
#define LOG_INFO(fmt, ...) \
    fprintf(stdout, "[AIVory JVMTI] " fmt "\n", ##__VA_ARGS__)

/**
 * Agent initialization - called when agent is loaded.
 */
JNIEXPORT jint JNICALL Agent_OnLoad(JavaVM *vm, char *options, void *reserved) {
    jvmtiEnv *jvmti;
    jvmtiError err;
    jvmtiCapabilities caps;
    jvmtiEventCallbacks callbacks;

    LOG_INFO("AIVory JVMTI Agent loading...");

    /* Parse options */
    if (options && strstr(options, "debug")) {
        g_debug = 1;
        LOG_INFO("Debug mode enabled");
    }

    /* Get JVMTI environment */
    jint res = (*vm)->GetEnv(vm, (void **)&jvmti, JVMTI_VERSION_1_2);
    if (res != JNI_OK) {
        LOG_ERROR("Failed to get JVMTI environment");
        return JNI_ERR;
    }
    g_jvmti = jvmti;

    /* Request capabilities */
    memset(&caps, 0, sizeof(caps));
    caps.can_generate_exception_events = 1;
    caps.can_access_local_variables = 1;
    caps.can_get_line_numbers = 1;
    caps.can_get_source_file_name = 1;

    err = (*jvmti)->AddCapabilities(jvmti, &caps);
    if (err != JVMTI_ERROR_NONE) {
        LOG_ERROR("Failed to add capabilities: %d", err);
        return JNI_ERR;
    }

    /* Create lock for thread safety */
    err = (*jvmti)->CreateRawMonitor(jvmti, "AIVory JVMTI Lock", &g_lock);
    if (err != JVMTI_ERROR_NONE) {
        LOG_ERROR("Failed to create lock: %d", err);
        return JNI_ERR;
    }

    /* Set up callbacks */
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.Exception = exception_callback;

    err = (*jvmti)->SetEventCallbacks(jvmti, &callbacks, sizeof(callbacks));
    if (err != JVMTI_ERROR_NONE) {
        LOG_ERROR("Failed to set callbacks: %d", err);
        return JNI_ERR;
    }

    /* Enable exception events */
    err = (*jvmti)->SetEventNotificationMode(jvmti, JVMTI_ENABLE,
        JVMTI_EVENT_EXCEPTION, NULL);
    if (err != JVMTI_ERROR_NONE) {
        LOG_ERROR("Failed to enable exception events: %d", err);
        return JNI_ERR;
    }

    LOG_INFO("AIVory JVMTI Agent loaded successfully");
    LOG_INFO("Full local variable capture enabled");

    return JNI_OK;
}

/**
 * Agent unload - cleanup.
 */
JNIEXPORT void JNICALL Agent_OnUnload(JavaVM *vm) {
    LOG_INFO("AIVory JVMTI Agent unloading");
    if (g_jvmti && g_lock) {
        (*g_jvmti)->DestroyRawMonitor(g_jvmti, g_lock);
    }
}

/**
 * Initialize callback to Java agent.
 */
static int init_java_callback(JNIEnv *jni) {
    if (g_callback_initialized) {
        return 1;
    }

    /* Find the callback class in the Java agent */
    jclass cls = (*jni)->FindClass(jni, "com/aivory/monitor/agent/jvmti/JVMTICallback");
    if (!cls) {
        /* Class not found - Java agent may not be loaded yet */
        (*jni)->ExceptionClear(jni);
        return 0;
    }

    g_callback_class = (*jni)->NewGlobalRef(jni, cls);
    if (!g_callback_class) {
        return 0;
    }

    /* Find the callback method */
    g_callback_method = (*jni)->GetStaticMethodID(jni, g_callback_class,
        "onException", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)V");
    if (!g_callback_method) {
        (*jni)->ExceptionClear(jni);
        LOG_ERROR("Callback method not found");
        return 0;
    }

    g_callback_initialized = 1;
    LOG_INFO("Java callback initialized");
    return 1;
}

/**
 * Exception event callback - called for every exception.
 * This runs in the context of the throwing thread WITHOUT pausing.
 */
static void JNICALL exception_callback(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, jmethodID method, jlocation location,
    jobject exception, jmethodID catch_method, jlocation catch_location) {

    jvmtiError err;
    char *method_name = NULL;
    char *class_sig = NULL;
    jclass declaring_class = NULL;

    /* Skip if we're handling exceptions from our own code */
    err = (*jvmti)->GetMethodName(jvmti, method, &method_name, NULL, NULL);
    if (err != JVMTI_ERROR_NONE || !method_name) {
        return;
    }

    err = (*jvmti)->GetMethodDeclaringClass(jvmti, method, &declaring_class);
    if (err != JVMTI_ERROR_NONE || !declaring_class) {
        (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
        return;
    }

    err = (*jvmti)->GetClassSignature(jvmti, declaring_class, &class_sig, NULL);
    if (err != JVMTI_ERROR_NONE || !class_sig) {
        (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
        return;
    }

    /* Skip internal classes */
    if (strncmp(class_sig, "Ljava/", 6) == 0 ||
        strncmp(class_sig, "Ljavax/", 7) == 0 ||
        strncmp(class_sig, "Lsun/", 5) == 0 ||
        strncmp(class_sig, "Ljdk/", 5) == 0 ||
        strncmp(class_sig, "Lcom/aivory/monitor/", 20) == 0 ||
        strncmp(class_sig, "Lcom/aivory/shadow/", 19) == 0) {
        (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
        (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
        return;
    }

    LOG_DEBUG("Exception in %s.%s", class_sig, method_name);

    /* Initialize Java callback if needed */
    if (!init_java_callback(jni)) {
        /* Java agent not ready yet */
        (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
        (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
        return;
    }

    /* Capture local variables from all frames */
    char *variables_json = malloc(65536);
    if (!variables_json) {
        (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
        (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
        return;
    }
    variables_json[0] = '\0';

    /* Build JSON with variables from each frame */
    strcat(variables_json, "{");

    /* Get stack frames and capture variables */
    jint frame_count;
    jvmtiFrameInfo frames[MAX_FRAMES];
    err = (*jvmti)->GetStackTrace(jvmti, thread, 0, MAX_FRAMES, frames, &frame_count);

    if (err == JVMTI_ERROR_NONE && frame_count > 0) {
        char frame_buffer[8192];
        int first_frame = 1;

        for (int i = 0; i < frame_count && i < MAX_FRAMES; i++) {
            /* Get method info for this frame */
            char *frame_method_name = NULL;
            char *frame_class_sig = NULL;
            jclass frame_class = NULL;

            err = (*jvmti)->GetMethodName(jvmti, frames[i].method, &frame_method_name, NULL, NULL);
            if (err != JVMTI_ERROR_NONE) continue;

            err = (*jvmti)->GetMethodDeclaringClass(jvmti, frames[i].method, &frame_class);
            if (err != JVMTI_ERROR_NONE) {
                (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_method_name);
                continue;
            }

            err = (*jvmti)->GetClassSignature(jvmti, frame_class, &frame_class_sig, NULL);
            if (err != JVMTI_ERROR_NONE) {
                (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_method_name);
                continue;
            }

            /* Skip internal frames */
            if (strncmp(frame_class_sig, "Ljava/", 6) == 0 ||
                strncmp(frame_class_sig, "Ljavax/", 7) == 0 ||
                strncmp(frame_class_sig, "Lsun/", 5) == 0) {
                (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_method_name);
                (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_class_sig);
                continue;
            }

            /* Capture locals for this frame */
            frame_buffer[0] = '\0';
            capture_local_variables(jvmti, jni, thread, i, frame_buffer, sizeof(frame_buffer));

            if (strlen(frame_buffer) > 2) { /* More than just "{}" */
                if (!first_frame) {
                    strcat(variables_json, ",");
                }
                first_frame = 0;

                /* Add frame key: "frame_0": {...} */
                char frame_key[256];
                snprintf(frame_key, sizeof(frame_key), "\"frame_%d_%s.%s\":%s",
                    i, frame_class_sig + 1, frame_method_name, frame_buffer);

                /* Remove trailing semicolon from class sig in key */
                char *semi = strchr(frame_key, ';');
                if (semi) *semi = '\0';
                strcat(frame_key, "\":");
                strcat(frame_key, frame_buffer);

                if (strlen(variables_json) + strlen(frame_key) < 65000) {
                    strcat(variables_json, frame_key);
                }
            }

            (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_method_name);
            (*jvmti)->Deallocate(jvmti, (unsigned char *)frame_class_sig);
        }
    }

    strcat(variables_json, "}");

    /* Build location string */
    char location_str[512];
    snprintf(location_str, sizeof(location_str), "%s.%s", class_sig + 1, method_name);
    /* Remove trailing semicolon */
    char *semi = strrchr(location_str, ';');
    if (semi) *semi = '\0';
    /* Replace slashes with dots */
    for (char *p = location_str; *p; p++) {
        if (*p == '/') *p = '.';
    }

    /* Call Java callback */
    jstring j_location = (*jni)->NewStringUTF(jni, location_str);
    jstring j_variables = (*jni)->NewStringUTF(jni, variables_json);

    if (j_location && j_variables && g_callback_method) {
        (*jni)->CallStaticVoidMethod(jni, g_callback_class, g_callback_method,
            j_location, j_variables, exception);

        if ((*jni)->ExceptionCheck(jni)) {
            (*jni)->ExceptionClear(jni);
        }
    }

    /* Cleanup */
    if (j_location) (*jni)->DeleteLocalRef(jni, j_location);
    if (j_variables) (*jni)->DeleteLocalRef(jni, j_variables);
    free(variables_json);
    (*jvmti)->Deallocate(jvmti, (unsigned char *)method_name);
    (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
}

/**
 * Try to capture a variable value by probing different types.
 * Used when we don't have type information (no debug info).
 * Returns 1 if successful, 0 if slot is empty/invalid.
 */
static int try_capture_slot(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, int depth, int slot,
    char *buffer, size_t buffer_size) {

    jvmtiError err;

    /* Try object first (most common) */
    jobject obj_value;
    err = (*jvmti)->GetLocalObject(jvmti, thread, depth, slot, &obj_value);
    if (err == JVMTI_ERROR_NONE) {
        if (obj_value == NULL) {
            snprintf(buffer, buffer_size, "{\"type\":\"object\",\"value\":null}");
            return 1;
        }

        /* Get object class and format */
        jclass cls = (*jni)->GetObjectClass(jni, obj_value);
        char *class_sig = NULL;
        (*jvmti)->GetClassSignature(jvmti, cls, &class_sig, NULL);

        if (class_sig && strcmp(class_sig, "Ljava/lang/String;") == 0) {
            const char *str = (*jni)->GetStringUTFChars(jni, (jstring)obj_value, NULL);
            if (str) {
                char escaped[MAX_STRING_LENGTH];
                int j = 0;
                for (int i = 0; str[i] && j < MAX_STRING_LENGTH - 10; i++) {
                    if (str[i] == '"' || str[i] == '\\') escaped[j++] = '\\';
                    if (str[i] >= 32 && str[i] < 127) escaped[j++] = str[i];
                }
                escaped[j] = '\0';
                snprintf(buffer, buffer_size, "{\"type\":\"String\",\"value\":\"%s\"}", escaped);
                (*jni)->ReleaseStringUTFChars(jni, (jstring)obj_value, str);
            }
        } else {
            char *type_name = class_sig ? class_sig + 1 : "Object";
            char *semi = type_name ? strchr(type_name, ';') : NULL;
            if (semi) *semi = '\0';
            for (char *p = type_name; p && *p; p++) if (*p == '/') *p = '.';

            snprintf(buffer, buffer_size, "{\"type\":\"%s\",\"value\":\"%s@%x\"}",
                type_name, type_name, (unsigned int)(size_t)obj_value);
        }

        if (class_sig) (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
        (*jni)->DeleteLocalRef(jni, cls);
        (*jni)->DeleteLocalRef(jni, obj_value);
        return 1;
    }

    /* Try int */
    jint int_value;
    err = (*jvmti)->GetLocalInt(jvmti, thread, depth, slot, &int_value);
    if (err == JVMTI_ERROR_NONE) {
        snprintf(buffer, buffer_size, "{\"type\":\"int\",\"value\":%d}", int_value);
        return 1;
    }

    /* Try long */
    jlong long_value;
    err = (*jvmti)->GetLocalLong(jvmti, thread, depth, slot, &long_value);
    if (err == JVMTI_ERROR_NONE) {
        snprintf(buffer, buffer_size, "{\"type\":\"long\",\"value\":%lld}", (long long)long_value);
        return 1;
    }

    /* Try double */
    jdouble double_value;
    err = (*jvmti)->GetLocalDouble(jvmti, thread, depth, slot, &double_value);
    if (err == JVMTI_ERROR_NONE) {
        snprintf(buffer, buffer_size, "{\"type\":\"double\",\"value\":%f}", double_value);
        return 1;
    }

    /* Try float */
    jfloat float_value;
    err = (*jvmti)->GetLocalFloat(jvmti, thread, depth, slot, &float_value);
    if (err == JVMTI_ERROR_NONE) {
        snprintf(buffer, buffer_size, "{\"type\":\"float\",\"value\":%f}", float_value);
        return 1;
    }

    return 0; /* Slot is empty or invalid */
}

/**
 * Capture all local variables for a specific stack frame.
 * Works with or without debug info (-g flag).
 */
static void capture_local_variables(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, int depth, char *buffer, size_t buffer_size) {

    jvmtiError err;
    jint entry_count;
    jvmtiLocalVariableEntry *table = NULL;
    jmethodID method;
    jlocation location;

    buffer[0] = '\0';
    strcat(buffer, "{");

    /* Get frame info */
    jvmtiFrameInfo frame;
    jint count;
    err = (*jvmti)->GetStackTrace(jvmti, thread, depth, 1, &frame, &count);
    if (err != JVMTI_ERROR_NONE || count < 1) {
        strcat(buffer, "}");
        return;
    }

    method = frame.method;
    location = frame.location;

    /* Try to get local variable table (requires -g) */
    err = (*jvmti)->GetLocalVariableTable(jvmti, method, &entry_count, &table);

    int first = 1;

    if (err == JVMTI_ERROR_NONE && table) {
        /* We have debug info - use variable names */
        for (int i = 0; i < entry_count && i < MAX_LOCALS_PER_FRAME; i++) {
            jvmtiLocalVariableEntry *entry = &table[i];

            /* Check if variable is in scope at current location */
            if (location < entry->start_location ||
                location >= entry->start_location + entry->length) {
                continue;
            }

            char var_buffer[1024];
            var_buffer[0] = '\0';

            /* Get variable value based on type signature */
            char sig_char = entry->signature[0];
            capture_variable_value(jvmti, jni, thread, depth, entry->slot,
                sig_char, entry->name, var_buffer, sizeof(var_buffer));

            if (strlen(var_buffer) > 0) {
                if (!first) strcat(buffer, ",");
                first = 0;

                if (strlen(buffer) + strlen(entry->name) + strlen(var_buffer) + 10 < buffer_size) {
                    strcat(buffer, "\"");
                    strcat(buffer, entry->name);
                    strcat(buffer, "\":");
                    strcat(buffer, var_buffer);
                }
            }

            /* Deallocate entry strings */
            (*jvmti)->Deallocate(jvmti, (unsigned char *)entry->name);
            (*jvmti)->Deallocate(jvmti, (unsigned char *)entry->signature);
            if (entry->generic_signature) {
                (*jvmti)->Deallocate(jvmti, (unsigned char *)entry->generic_signature);
            }
        }
        (*jvmti)->Deallocate(jvmti, (unsigned char *)table);

    } else {
        /* No debug info - probe slots directly */
        LOG_DEBUG("No LocalVariableTable for frame %d, probing slots", depth);

        /* Get max locals for this method */
        jint max_locals = 0;
        err = (*jvmti)->GetMaxLocals(jvmti, method, &max_locals);
        if (err != JVMTI_ERROR_NONE || max_locals <= 0) {
            max_locals = 20; /* Fallback: try first 20 slots */
        }

        /* Limit to reasonable number */
        if (max_locals > MAX_LOCALS_PER_FRAME) {
            max_locals = MAX_LOCALS_PER_FRAME;
        }

        /* Check if method is static (slot 0 is 'this' for instance methods) */
        jint modifiers = 0;
        (*jvmti)->GetMethodModifiers(jvmti, method, &modifiers);
        int is_static = (modifiers & 0x0008) != 0; /* ACC_STATIC = 0x0008 */

        for (int slot = 0; slot < max_locals; slot++) {
            char var_buffer[1024];
            var_buffer[0] = '\0';

            if (try_capture_slot(jvmti, jni, thread, depth, slot, var_buffer, sizeof(var_buffer))) {
                if (!first) strcat(buffer, ",");
                first = 0;

                /* Name: "this" for slot 0 of instance methods, else "slot_N" */
                char slot_name[32];
                if (slot == 0 && !is_static) {
                    strcpy(slot_name, "this");
                } else {
                    snprintf(slot_name, sizeof(slot_name), "slot_%d", slot);
                }

                if (strlen(buffer) + strlen(slot_name) + strlen(var_buffer) + 10 < buffer_size) {
                    strcat(buffer, "\"");
                    strcat(buffer, slot_name);
                    strcat(buffer, "\":");
                    strcat(buffer, var_buffer);
                }
            }
        }
    }

    strcat(buffer, "}");
}

/**
 * Capture a single variable's value.
 */
static void capture_variable_value(jvmtiEnv *jvmti, JNIEnv *jni,
    jthread thread, int depth, int slot, char signature,
    const char *name, char *buffer, size_t buffer_size) {

    jvmtiError err;

    switch (signature) {
        case 'Z': { /* boolean */
            jint value;
            err = (*jvmti)->GetLocalInt(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                snprintf(buffer, buffer_size, "{\"type\":\"boolean\",\"value\":%s}",
                    value ? "true" : "false");
            }
            break;
        }
        case 'B': /* byte */
        case 'C': /* char */
        case 'S': /* short */
        case 'I': { /* int */
            jint value;
            err = (*jvmti)->GetLocalInt(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                snprintf(buffer, buffer_size, "{\"type\":\"int\",\"value\":%d}", value);
            }
            break;
        }
        case 'J': { /* long */
            jlong value;
            err = (*jvmti)->GetLocalLong(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                snprintf(buffer, buffer_size, "{\"type\":\"long\",\"value\":%lld}",
                    (long long)value);
            }
            break;
        }
        case 'F': { /* float */
            jfloat value;
            err = (*jvmti)->GetLocalFloat(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                snprintf(buffer, buffer_size, "{\"type\":\"float\",\"value\":%f}", value);
            }
            break;
        }
        case 'D': { /* double */
            jdouble value;
            err = (*jvmti)->GetLocalDouble(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                snprintf(buffer, buffer_size, "{\"type\":\"double\",\"value\":%f}", value);
            }
            break;
        }
        case 'L': /* object reference */
        case '[': { /* array */
            jobject value;
            err = (*jvmti)->GetLocalObject(jvmti, thread, depth, slot, &value);
            if (err == JVMTI_ERROR_NONE) {
                if (value == NULL) {
                    snprintf(buffer, buffer_size, "{\"type\":\"object\",\"value\":null}");
                } else {
                    /* Get object class */
                    jclass cls = (*jni)->GetObjectClass(jni, value);
                    char *class_sig = NULL;
                    (*jvmti)->GetClassSignature(jvmti, cls, &class_sig, NULL);

                    /* For strings, get the value */
                    if (class_sig && strcmp(class_sig, "Ljava/lang/String;") == 0) {
                        const char *str = (*jni)->GetStringUTFChars(jni, (jstring)value, NULL);
                        if (str) {
                            /* Escape and truncate */
                            char escaped[MAX_STRING_LENGTH];
                            int j = 0;
                            for (int i = 0; str[i] && j < MAX_STRING_LENGTH - 10; i++) {
                                if (str[i] == '"' || str[i] == '\\') {
                                    escaped[j++] = '\\';
                                }
                                if (str[i] >= 32 && str[i] < 127) {
                                    escaped[j++] = str[i];
                                }
                            }
                            escaped[j] = '\0';
                            snprintf(buffer, buffer_size,
                                "{\"type\":\"String\",\"value\":\"%s\"}", escaped);
                            (*jni)->ReleaseStringUTFChars(jni, (jstring)value, str);
                        }
                    } else {
                        /* For other objects, just show type and hash */
                        jint hash = 0;
                        if (cls) {
                            jmethodID hashCode = (*jni)->GetMethodID(jni, cls, "hashCode", "()I");
                            if (hashCode) {
                                hash = (*jni)->CallIntMethod(jni, value, hashCode);
                                if ((*jni)->ExceptionCheck(jni)) {
                                    (*jni)->ExceptionClear(jni);
                                    hash = 0;
                                }
                            }
                        }

                        char *type_name = class_sig ? class_sig + 1 : "Object";
                        char *semi = class_sig ? strchr(type_name, ';') : NULL;
                        if (semi) *semi = '\0';
                        /* Replace slashes with dots */
                        for (char *p = type_name; *p; p++) {
                            if (*p == '/') *p = '.';
                        }

                        snprintf(buffer, buffer_size,
                            "{\"type\":\"%s\",\"value\":\"%s@%x\"}",
                            type_name, type_name, hash);
                    }

                    if (class_sig) (*jvmti)->Deallocate(jvmti, (unsigned char *)class_sig);
                    (*jni)->DeleteLocalRef(jni, cls);
                    (*jni)->DeleteLocalRef(jni, value);
                }
            }
            break;
        }
        default:
            LOG_DEBUG("Unknown type signature: %c for %s", signature, name);
            break;
    }
}
