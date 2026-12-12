/*
 * Copyright (C) 2013-2026 Byron 3D Games Studio (www.b3dgs.com) Pierre-Alexandre (contact@b3dgs.com)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/*
 * JNI binding of adlmidi_decoder.h for the class com.b3dgs.adlmidi.AdlMidi. The handle of a decoder is a
 * Java long; the Java class checks its arguments and that it is open before every call.
 */

#include "adlmidi_decoder.h"

#include <jni.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ERROR_SIZE 256
#define CHUNK_FRAMES 1024

static void throw_java(JNIEnv * env, const char * type, const char * message)
{
    jclass cls = (*env)->FindClass(env, type);

    if (cls != NULL)
    {
        (*env)->ThrowNew(env, cls, message);
    }
}

static adlmidi_decoder_t * from(jlong handle)
{
    return (adlmidi_decoder_t *) (intptr_t) handle;
}

JNIEXPORT jlong JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeOpen(JNIEnv * env, jclass cls, jstring name,
                                                                  jbyteArray data, jint bank, jbyteArray bank_data,
                                                                  jint rate, jint emulator)
{
    char error[ERROR_SIZE];
    const char * name_text;
    jbyte * bytes;
    jbyte * bank_bytes = NULL;
    jsize size;
    jsize bank_size = 0;
    adlmidi_decoder_t * decoder;

    (void) cls;
    if (name == NULL || data == NULL)
    {
        throw_java(env, "java/lang/NullPointerException", "name or data");
        return 0;
    }
    name_text = (*env)->GetStringUTFChars(env, name, NULL);
    if (name_text == NULL)
    {
        /* An OutOfMemoryError is pending. */
        return 0;
    }
    size = (*env)->GetArrayLength(env, data);
    bytes = (*env)->GetByteArrayElements(env, data, NULL);
    if (bytes == NULL)
    {
        (*env)->ReleaseStringUTFChars(env, name, name_text);
        return 0;
    }
    if (bank_data != NULL)
    {
        bank_size = (*env)->GetArrayLength(env, bank_data);
        bank_bytes = (*env)->GetByteArrayElements(env, bank_data, NULL);
        if (bank_bytes == NULL)
        {
            (*env)->ReleaseByteArrayElements(env, data, bytes, JNI_ABORT);
            (*env)->ReleaseStringUTFChars(env, name, name_text);
            return 0;
        }
    }
    error[0] = '\0';
    decoder = adlmidi_decoder_open(name_text, bytes, (int) size, (int) bank, bank_bytes, (int) bank_size, (int) rate,
                                   (int) emulator, error, ERROR_SIZE);
    if (bank_bytes != NULL)
    {
        (*env)->ReleaseByteArrayElements(env, bank_data, bank_bytes, JNI_ABORT);
    }
    (*env)->ReleaseByteArrayElements(env, data, bytes, JNI_ABORT);
    (*env)->ReleaseStringUTFChars(env, name, name_text);
    if (decoder == NULL)
    {
        throw_java(env, "java/io/IOException", error);
        return 0;
    }
    return (jlong) (intptr_t) decoder;
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeSongs(JNIEnv * env, jclass cls, jlong handle)
{
    (void) env;
    (void) cls;
    return adlmidi_decoder_songs(from(handle));
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeRate(JNIEnv * env, jclass cls, jlong handle)
{
    (void) env;
    (void) cls;
    return adlmidi_decoder_rate(from(handle));
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeEmulator(JNIEnv * env, jclass cls, jlong handle)
{
    (void) env;
    (void) cls;
    return adlmidi_decoder_emulator(from(handle));
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeBank(JNIEnv * env, jclass cls, jlong handle)
{
    (void) env;
    (void) cls;
    return adlmidi_decoder_bank(from(handle));
}

JNIEXPORT jstring JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeFormat(JNIEnv * env, jclass cls, jlong handle)
{
    (void) cls;
    return (*env)->NewStringUTF(env, adlmidi_decoder_format(from(handle)));
}

JNIEXPORT void JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativePlay(JNIEnv * env, jclass cls, jlong handle,
                                                                 jint song)
{
    (void) cls;
    if (adlmidi_decoder_play(from(handle), (int) song) != 0)
    {
        throw_java(env, "java/io/IOException", adlmidi_decoder_error(from(handle)));
    }
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeRead(JNIEnv * env, jclass cls, jlong handle,
                                                                 jshortArray target, jint offset, jint frames)
{
    int16_t buffer[CHUNK_FRAMES * ADLMIDI_DECODER_CHANNELS];
    jint done = 0;

    (void) cls;
    while (done < frames)
    {
        int wanted = frames - done < CHUNK_FRAMES ? frames - done : CHUNK_FRAMES;
        int read = adlmidi_decoder_read(from(handle), buffer, wanted);

        if (read < 0)
        {
            throw_java(env, "java/io/IOException", adlmidi_decoder_error(from(handle)));
            return -1;
        }
        if (read > 0)
        {
            (*env)->SetShortArrayRegion(env, target, offset + done * ADLMIDI_DECODER_CHANNELS,
                                        read * ADLMIDI_DECODER_CHANNELS, (const jshort *) buffer);
            done += read;
        }
        if (read < wanted)
        {
            break;
        }
    }
    return done;
}

JNIEXPORT jlong JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeFrames(JNIEnv * env, jclass cls, jlong handle,
                                                                    jint song)
{
    int64_t frames;

    (void) cls;
    frames = adlmidi_decoder_frames(from(handle), (int) song);
    if (frames < 0)
    {
        throw_java(env, "java/io/IOException", adlmidi_decoder_error(from(handle)));
        return -1;
    }
    return (jlong) frames;
}

JNIEXPORT void JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeClose(JNIEnv * env, jclass cls, jlong handle)
{
    (void) env;
    (void) cls;
    adlmidi_decoder_close(from(handle));
}

JNIEXPORT jstring JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeExtensions(JNIEnv * env, jclass cls)
{
    (void) cls;
    return (*env)->NewStringUTF(env, adlmidi_decoder_extensions());
}

JNIEXPORT jint JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeBanks(JNIEnv * env, jclass cls)
{
    (void) env;
    (void) cls;
    return adlmidi_decoder_banks();
}

JNIEXPORT jstring JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeBankName(JNIEnv * env, jclass cls, jint bank)
{
    const char * name;

    (void) cls;
    name = adlmidi_decoder_bank_name((int) bank);
    return name == NULL ? NULL : (*env)->NewStringUTF(env, name);
}

JNIEXPORT jstring JNICALL Java_com_b3dgs_adlmidi_AdlMidi_nativeVersion(JNIEnv * env, jclass cls)
{
    (void) cls;
    return (*env)->NewStringUTF(env, adlmidi_decoder_version());
}
