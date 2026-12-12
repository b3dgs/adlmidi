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
 * Test of the decoder on the test music of tools/make-test-music.py.
 *
 * Usage: adlmidi_decoder_test <folder of the test music>
 */

#include "adlmidi_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 44100
#define CHUNK 1000
#define ERROR_SIZE 256

static int failures = 0;

#define CHECK(condition) check((condition), #condition, __LINE__)

static void check(int condition, const char * text, int line)
{
    if (!condition)
    {
        fprintf(stderr, "line %d: failed: %s\n", line, text);
        failures++;
    }
}

static unsigned char * load(const char * folder, const char * name, int * size)
{
    char path[1024];
    FILE * file;
    unsigned char * data;
    long length;

    snprintf(path, sizeof(path), "%s/%s", folder, name);
    file = fopen(path, "rb");
    if (file == NULL)
    {
        fprintf(stderr, "cannot open %s\n", path);
        exit(2);
    }
    fseek(file, 0, SEEK_END);
    length = ftell(file);
    fseek(file, 0, SEEK_SET);
    data = (unsigned char *) malloc((size_t) length);
    if (data == NULL || fread(data, 1, (size_t) length, file) != (size_t) length)
    {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    fclose(file);
    *size = (int) length;
    return data;
}

/* Reads the current song to its end by chunks of frames: the frames read, the peak in *peak, a checksum in *sum. */
static long long read_all(adlmidi_decoder_t * decoder, int chunk, int * peak, unsigned long * sum)
{
    static int16_t pcm[CHUNK * ADLMIDI_DECODER_CHANNELS];
    long long total = 0;
    int read;
    int i;

    *peak = 0;
    *sum = 0;
    while ((read = adlmidi_decoder_read(decoder, pcm, chunk)) > 0)
    {
        for (i = 0; i < read * ADLMIDI_DECODER_CHANNELS; i++)
        {
            int value = pcm[i] < 0 ? -pcm[i] : pcm[i];
            if (value > *peak)
            {
                *peak = value;
            }
            *sum = *sum * 31 + (unsigned short) pcm[i];
        }
        total += read;
        if (read < chunk)
        {
            break;
        }
    }
    CHECK(read >= 0);
    CHECK(adlmidi_decoder_read(decoder, pcm, chunk) == 0);
    return total;
}

static adlmidi_decoder_t * open_music(const char * folder, const char * file, const char * name, int bank,
                                      int emulator)
{
    char error[ERROR_SIZE];
    adlmidi_decoder_t * decoder;
    unsigned char * data;
    int size;

    data = load(folder, file, &size);
    decoder = adlmidi_decoder_open(name, data, size, bank, NULL, 0, RATE, emulator, error, sizeof(error));
    free(data);
    if (decoder == NULL)
    {
        fprintf(stderr, "%s: %s\n", name, error);
    }
    return decoder;
}

/* A music of the test set: its file, its format, the frames of its first song at 44,100 Hz. */
typedef struct music
{
    const char * file;
    const char * format;
    long long frames;
} music_t;

static const music_t MUSICS[] =
{
    {"tone.mid", "Standard MIDI File", 44100},
    {"tone.rmi", "RIFF MIDI", 44100},
    {"songs.xmi", "XMIDI", 44100},
    /* 140 ticks at 257 ticks per 1,804,806 us. */
    {"tone.mus", "DMX MUS", 43357},
    {"tone.hmp", "HMI HMP", 44100},
    {"tone.hmi", "HMI MIDI", 44100},
    {"tone.gmf", "General MIDI Format (GMF)", 44100},
    {"tone.cmf", "Creative Music File", 44100},
    /* 700 ticks of 1,428 us. */
    {"tone.imf", "id Software Music File", 44082},
    {"tone.klm", "Wacky Wheels KLM", 44100},
    {"tone.rsxx.mus", "EA MUS (RSXX)", 44100}
};

#define MUSIC_COUNT ((int) (sizeof(MUSICS) / sizeof(MUSICS[0])))

static void test_music(const char * folder, const music_t * music, int emulator)
{
    char name[300];
    adlmidi_decoder_t * decoder;
    int peak;
    int other;
    unsigned long sum;
    unsigned long again;

    snprintf(name, sizeof(name), "music/%s", music->file);
    decoder = open_music(folder, music->file, name, 0, emulator);
    CHECK(decoder != NULL);
    if (decoder == NULL)
    {
        return;
    }
    CHECK(adlmidi_decoder_rate(decoder) == RATE);
    CHECK(adlmidi_decoder_emulator(decoder) == emulator);
    CHECK(adlmidi_decoder_bank(decoder) == 0);
    CHECK(strcmp(adlmidi_decoder_format(decoder), music->format) == 0);
    CHECK(adlmidi_decoder_frames(decoder, 1) == music->frames);
    CHECK(read_all(decoder, CHUNK, &peak, &sum) == music->frames);
    CHECK(peak > 100);
    /* A play restarts on a fresh chip: the same samples, whatever the size of the reads. */
    CHECK(adlmidi_decoder_play(decoder, 1) == 0);
    CHECK(read_all(decoder, 7, &other, &again) == music->frames);
    CHECK(sum == again);
    CHECK(peak == other);
    adlmidi_decoder_close(decoder);
}

/* Every cut of a music is refused: libADLMIDI would play a shorter music. */
static void test_truncated(const char * folder, const music_t * music)
{
    char error[ERROR_SIZE];
    char name[300];
    adlmidi_decoder_t * decoder;
    unsigned char * data;
    int size;
    int cut;
    int accepted = 0;

    snprintf(name, sizeof(name), "%s", music->file);
    data = load(folder, music->file, &size);
    for (cut = 1; cut < size; cut++)
    {
        decoder = adlmidi_decoder_open(name, data, cut, 0, NULL, 0, RATE, ADLMIDI_DECODER_EMULATOR_OPAL, error,
                                       sizeof(error));
        if (decoder != NULL)
        {
            fprintf(stderr, "%s cut at %d of %d accepted\n", music->file, cut, size);
            accepted++;
            adlmidi_decoder_close(decoder);
        }
        else
        {
            CHECK(strlen(error) > 0);
        }
    }
    CHECK(accepted == 0);
    free(data);
}

static void test_songs(const char * folder)
{
    adlmidi_decoder_t * decoder;
    int peak;
    unsigned long first;
    unsigned long second;

    decoder = open_music(folder, "songs.xmi", "songs.xmi", 0, ADLMIDI_DECODER_EMULATOR_DOSBOX);
    CHECK(decoder != NULL);
    if (decoder == NULL)
    {
        return;
    }
    CHECK(adlmidi_decoder_songs(decoder) == 2);
    CHECK(adlmidi_decoder_frames(decoder, 2) == 22050);
    CHECK(read_all(decoder, CHUNK, &peak, &first) == 44100);
    CHECK(adlmidi_decoder_play(decoder, 2) == 0);
    /* Measuring a song does not move the current one. */
    CHECK(adlmidi_decoder_frames(decoder, 1) == 44100);
    CHECK(read_all(decoder, CHUNK, &peak, &second) == 22050);
    CHECK(peak > 100);
    CHECK(first != second);
    CHECK(adlmidi_decoder_play(decoder, 0) == -1);
    CHECK(strstr(adlmidi_decoder_error(decoder), "song out of range") != NULL);
    CHECK(adlmidi_decoder_play(decoder, 3) == -1);
    CHECK(adlmidi_decoder_frames(decoder, 3) == -1);
    adlmidi_decoder_close(decoder);

    decoder = open_music(folder, "tone.mid", "tone.mid", 0, ADLMIDI_DECODER_EMULATOR_DOSBOX);
    CHECK(decoder != NULL);
    if (decoder != NULL)
    {
        CHECK(adlmidi_decoder_songs(decoder) == 1);
        CHECK(adlmidi_decoder_play(decoder, 2) == -1);
        adlmidi_decoder_close(decoder);
    }
}

static void test_banks(const char * folder)
{
    char error[ERROR_SIZE];
    adlmidi_decoder_t * decoder;
    unsigned char * music;
    unsigned char * bank;
    int music_size;
    int bank_size;
    int peak;
    unsigned long fat_man;
    unsigned long hmi;
    unsigned long organ;

    CHECK(adlmidi_decoder_banks() == 79);
    CHECK(strstr(adlmidi_decoder_bank_name(0), "Fat Man") != NULL);
    CHECK(adlmidi_decoder_bank_name(-1) == NULL);
    CHECK(adlmidi_decoder_bank_name(adlmidi_decoder_banks()) == NULL);

    music = load(folder, "tone.mid", &music_size);
    bank = load(folder, "organ.wopl", &bank_size);

    decoder = adlmidi_decoder_open("tone.mid", music, music_size, 0, NULL, 0, RATE, ADLMIDI_DECODER_EMULATOR_DOSBOX,
                                   error, sizeof(error));
    CHECK(decoder != NULL);
    CHECK(read_all(decoder, CHUNK, &peak, &fat_man) == 44100);
    adlmidi_decoder_close(decoder);

    decoder = adlmidi_decoder_open("tone.mid", music, music_size, 2, NULL, 0, RATE, ADLMIDI_DECODER_EMULATOR_DOSBOX,
                                   error, sizeof(error));
    CHECK(decoder != NULL);
    CHECK(adlmidi_decoder_bank(decoder) == 2);
    CHECK(read_all(decoder, CHUNK, &peak, &hmi) == 44100);
    CHECK(peak > 100);
    CHECK(hmi != fat_man);
    adlmidi_decoder_close(decoder);

    decoder = adlmidi_decoder_open("tone.mid", music, music_size, ADLMIDI_DECODER_BANK_FILE, bank, bank_size, RATE,
                                   ADLMIDI_DECODER_EMULATOR_DOSBOX, error, sizeof(error));
    CHECK(decoder != NULL);
    if (decoder == NULL)
    {
        fprintf(stderr, "%s\n", error);
    }
    else
    {
        CHECK(adlmidi_decoder_bank(decoder) == ADLMIDI_DECODER_BANK_FILE);
        CHECK(read_all(decoder, CHUNK, &peak, &organ) == 44100);
        CHECK(peak > 100);
        CHECK(organ != fat_man);
        adlmidi_decoder_close(decoder);
    }

    /* A truncated bank file is refused. */
    decoder = adlmidi_decoder_open("tone.mid", music, music_size, ADLMIDI_DECODER_BANK_FILE, bank, bank_size - 1, RATE,
                                   ADLMIDI_DECODER_EMULATOR_DOSBOX, error, sizeof(error));
    CHECK(decoder == NULL);
    CHECK(strstr(error, "cannot load the bank") != NULL);
    /* Not a bank file. */
    decoder = adlmidi_decoder_open("tone.mid", music, music_size, ADLMIDI_DECODER_BANK_FILE, music, music_size, RATE,
                                   ADLMIDI_DECODER_EMULATOR_DOSBOX, error, sizeof(error));
    CHECK(decoder == NULL);
    free(bank);
    free(music);
}

/* A song longer than ADLMIDI_DECODER_MAX_LENGTH ends there. */
static void test_max_length(void)
{
    /* One track at 96 ticks per quarter and 500,000 us per quarter: 192 ticks per second, a note then 700 seconds. */
    static const unsigned char head[] = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96, 'M', 'T', 'r', 'k', 0, 0,
                                         0, 16, 0, 0xC0, 0, 0, 0x90, 60, 100};
    /* 134,400 ticks: 0x20D00, as a variable length quantity 0x88 0x9A 0x00. */
    static const unsigned char tail[] = {0x88, 0x9A, 0x00, 0x80, 60, 64, 0, 0xFF, 0x2F, 0};
    unsigned char data[sizeof(head) + sizeof(tail)];
    char error[ERROR_SIZE];
    adlmidi_decoder_t * decoder;
    int peak;
    unsigned long sum;

    memcpy(data, head, sizeof(head));
    memcpy(data + sizeof(head), tail, sizeof(tail));
    data[21] = (unsigned char) (sizeof(data) - 22);
    decoder = adlmidi_decoder_open("long.mid", data, (int) sizeof(data), 0, NULL, 0, ADLMIDI_DECODER_RATE_MIN,
                                   ADLMIDI_DECODER_EMULATOR_OPAL, error, sizeof(error));
    CHECK(decoder != NULL);
    if (decoder == NULL)
    {
        fprintf(stderr, "%s\n", error);
        return;
    }
    CHECK(adlmidi_decoder_frames(decoder, 1) == (long long) ADLMIDI_DECODER_RATE_MIN * 600);
    CHECK(read_all(decoder, CHUNK, &peak, &sum) == (long long) ADLMIDI_DECODER_RATE_MIN * 600);
    CHECK(peak > 100);
    adlmidi_decoder_close(decoder);
}

static void test_refused(const char * folder)
{
    static const char text[] = "Not a sound, only text.";
    char error[ERROR_SIZE];
    adlmidi_decoder_t * decoder;
    unsigned char * music;
    int size;
    char long_name[ADLMIDI_DECODER_MAX_NAME + 6];

    music = load(folder, "tone.mid", &size);

    CHECK(adlmidi_decoder_open(NULL, music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    memset(long_name, 'a', sizeof(long_name));
    memcpy(long_name + ADLMIDI_DECODER_MAX_NAME + 1 - 4, ".mid", 5);
    CHECK(adlmidi_decoder_open(long_name, music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "invalid file name") != NULL);
    CHECK(adlmidi_decoder_open("tone.mid", NULL, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, 0, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "empty music") != NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, NULL, 0, ADLMIDI_DECODER_RATE_MIN - 1, 0, error,
                               sizeof(error)) == NULL);
    CHECK(strstr(error, "rate out of range") != NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, NULL, 0, ADLMIDI_DECODER_RATE_MAX + 1, 0, error,
                               sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, NULL, 0, RATE, -1, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, NULL, 0, RATE, 3, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "invalid emulator") != NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, -1, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "invalid bank") != NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, adlmidi_decoder_banks(), NULL, 0, RATE, 0, error,
                               sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, NULL, 1, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, 0, music, size, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.mid", music, size, ADLMIDI_DECODER_BANK_FILE, music, 0, RATE, 0, error,
                               sizeof(error)) == NULL);

    /* The extension must be one of the format. */
    CHECK(adlmidi_decoder_open("tone", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "not an extension of a music format") != NULL);
    CHECK(adlmidi_decoder_open("tone.txt", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(adlmidi_decoder_open("tone.xmi", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "in a file of another extension") != NULL);
    CHECK(adlmidi_decoder_open("folder.mid/tone", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    decoder = adlmidi_decoder_open("TONE.MID", music, size, 0, NULL, 0, RATE, 0, error, sizeof(error));
    CHECK(decoder != NULL);
    adlmidi_decoder_close(decoder);

    /* Not a music. */
    CHECK(adlmidi_decoder_open("text.mid", text, (int) strlen(text), 0, NULL, 0, RATE, 0, error, sizeof(error))
          == NULL);
    CHECK(strstr(error, "Unknown or unsupported music format") != NULL);
    CHECK(adlmidi_decoder_open("text.imf", text, (int) strlen(text), 0, NULL, 0, RATE, 0, error, sizeof(error))
          == NULL);
    CHECK(adlmidi_decoder_open("short.mid", music, 13, 0, NULL, 0, RATE, 0, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "too short") != NULL);

    /* NULL handles. */
    CHECK(adlmidi_decoder_songs(NULL) == 0);
    CHECK(adlmidi_decoder_play(NULL, 1) == -1);
    CHECK(adlmidi_decoder_read(NULL, NULL, 1) == -1);
    CHECK(adlmidi_decoder_frames(NULL, 1) == -1);
    CHECK(strcmp(adlmidi_decoder_error(NULL), "no decoder") == 0);
    adlmidi_decoder_close(NULL);
    free(music);
}

int main(int argc, char ** argv)
{
    int i;
    int emulator;

    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <folder of the test music>\n", argv[0]);
        return 2;
    }
    printf("%s\n", adlmidi_decoder_version());
    CHECK(strstr(adlmidi_decoder_version(), "libADLMIDI v1.6.2.1") != NULL);
    CHECK(strcmp(adlmidi_decoder_extensions(), "cmf gmf hmi hmp imf kar klm mid midi mus rmi smf wlf xmi") == 0);
    for (i = 0; i < MUSIC_COUNT; i++)
    {
        for (emulator = ADLMIDI_DECODER_EMULATOR_NUKED; emulator <= ADLMIDI_DECODER_EMULATOR_OPAL; emulator++)
        {
            test_music(argv[1], &MUSICS[i], emulator);
        }
        test_truncated(argv[1], &MUSICS[i]);
    }
    test_songs(argv[1]);
    test_banks(argv[1]);
    test_max_length();
    test_refused(argv[1]);
    if (failures > 0)
    {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
