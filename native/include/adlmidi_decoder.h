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
 * Decoder of MIDI music on an emulated OPL3 chip: turns a music file of one of the formats of libADLMIDI,
 * held in memory, into 16-bit signed stereo PCM, its instruments taken from an FM bank.
 *
 * The decoder opens no sound device and reads no file: the caller gives the bytes of the music, and of a
 * bank file if it wants its own instruments, reads the PCM and plays it. Each decoder is an independent
 * handle; one handle is used by one thread at a time. Different handles may be used by different threads.
 */

#ifndef ADLMIDI_DECODER_H_
#define ADLMIDI_DECODER_H_

#include <stdint.h>

#if defined(_WIN32)
# define ADLMIDI_DECODER_API __declspec(dllexport)
#elif defined(__GNUC__)
# define ADLMIDI_DECODER_API __attribute__((visibility("default")))
#else
# define ADLMIDI_DECODER_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** Number of interleaved channels of the PCM: left then right. */
#define ADLMIDI_DECODER_CHANNELS 2

/** Lowest output rate in Hz. */
#define ADLMIDI_DECODER_RATE_MIN 8000

/** Highest output rate in Hz. */
#define ADLMIDI_DECODER_RATE_MAX 96000

/** Nuked OPL3 emulator (1.8): the most accurate, the most expensive. */
#define ADLMIDI_DECODER_EMULATOR_NUKED 0

/** DOSBox OPL3 emulator: the lightest, less accurate. */
#define ADLMIDI_DECODER_EMULATOR_DOSBOX 1

/** Opal OPL3 emulator (of Reality AdLib Tracker): between the two others in cost. */
#define ADLMIDI_DECODER_EMULATOR_OPAL 2

/** The bank of a decoder whose instruments come from a bank file. */
#define ADLMIDI_DECODER_BANK_FILE (-1)

/** Longest play of a song in milliseconds: a song that has not ended by then ends there. */
#define ADLMIDI_DECODER_MAX_LENGTH 600000

/** Longest file name in bytes, without the terminating 0. */
#define ADLMIDI_DECODER_MAX_NAME 255

/** An open music. */
typedef struct adlmidi_decoder adlmidi_decoder_t;

/**
 * Opens a music from memory and starts its first song.
 *
 * The format is detected from the bytes as libADLMIDI does, and must be one of the formats of the
 * extension of the name (see adlmidi_decoder_extensions): a file of the wrong extension is refused. So is
 * a truncated file, which libADLMIDI itself would play shorter: a file cut inside one of its chunks or
 * tracks, or whose last track does not reach its end event (for the formats that have one).
 *
 * The instruments come from an embedded bank of libADLMIDI, or from a bank file in the WOPL format of
 * libADLMIDI (OPL3 Bank Editor). The data is copied: the caller may free it after the call.
 *
 * @param name the file name of the music, with its extension; a folder before it is ignored.
 * @param data the bytes of the music.
 * @param size the number of bytes, from 1.
 * @param bank the embedded bank, 0 to adlmidi_decoder_banks() - 1, when bank_data is NULL;
 *        ADLMIDI_DECODER_BANK_FILE when it is not.
 * @param bank_data the bytes of a WOPL bank file, NULL for an embedded bank.
 * @param bank_size the number of bytes of the bank file, from 1; 0 when bank_data is NULL.
 * @param rate the output rate in Hz (ADLMIDI_DECODER_RATE_MIN to ADLMIDI_DECODER_RATE_MAX).
 * @param emulator ADLMIDI_DECODER_EMULATOR_NUKED, ADLMIDI_DECODER_EMULATOR_DOSBOX or
 *        ADLMIDI_DECODER_EMULATOR_OPAL.
 * @param error a buffer receiving the reason of a failure, may be NULL.
 * @param error_size the size of error in bytes.
 * @return the decoder, NULL on failure.
 */
ADLMIDI_DECODER_API adlmidi_decoder_t * adlmidi_decoder_open(const char * name, const void * data, int size,
                                                            int bank, const void * bank_data, int bank_size,
                                                            int rate, int emulator, char * error,
                                                            int error_size);

/**
 * Gives the number of songs of the music: the songs of an XMIDI file, 1 for the other formats.
 *
 * @param decoder the decoder.
 * @return the number of songs, from 1.
 */
ADLMIDI_DECODER_API int adlmidi_decoder_songs(const adlmidi_decoder_t * decoder);

/**
 * Gives the output rate.
 *
 * @param decoder the decoder.
 * @return the rate in Hz.
 */
ADLMIDI_DECODER_API int adlmidi_decoder_rate(const adlmidi_decoder_t * decoder);

/**
 * Gives the emulator.
 *
 * @param decoder the decoder.
 * @return ADLMIDI_DECODER_EMULATOR_NUKED, ADLMIDI_DECODER_EMULATOR_DOSBOX or ADLMIDI_DECODER_EMULATOR_OPAL.
 */
ADLMIDI_DECODER_API int adlmidi_decoder_emulator(const adlmidi_decoder_t * decoder);

/**
 * Gives the bank of the instruments.
 *
 * @param decoder the decoder.
 * @return the embedded bank, or ADLMIDI_DECODER_BANK_FILE for a bank file.
 */
ADLMIDI_DECODER_API int adlmidi_decoder_bank(const adlmidi_decoder_t * decoder);

/**
 * Gives the format of the music (for example "Standard MIDI File").
 *
 * @param decoder the decoder.
 * @return the format, never NULL, a static text.
 */
ADLMIDI_DECODER_API const char * adlmidi_decoder_format(const adlmidi_decoder_t * decoder);

/**
 * Starts a song from its beginning, on a fresh chip. Reading then gives this song only, once, and ends
 * with it: at its end event (its loop points are ignored and nothing is played after it), or after
 * ADLMIDI_DECODER_MAX_LENGTH milliseconds.
 *
 * @param decoder the decoder.
 * @param song the song, from 1 to the number of songs.
 * @return 0 on success, -1 on failure (see adlmidi_decoder_error).
 */
ADLMIDI_DECODER_API int adlmidi_decoder_play(adlmidi_decoder_t * decoder, int song);

/**
 * Decodes the next frames of the current song.
 *
 * @param decoder the decoder.
 * @param out the target, frames * ADLMIDI_DECODER_CHANNELS samples.
 * @param frames the number of frames wanted, from 0.
 * @return the number of frames written, less than frames only at the end of the song (0 after it), -1 on
 *         failure (see adlmidi_decoder_error).
 */
ADLMIDI_DECODER_API int adlmidi_decoder_read(adlmidi_decoder_t * decoder, int16_t * out, int frames);

/**
 * Gives the length of one play of a song, as reading gives it, by running its sequencer without sound. The
 * current song and its position are not changed.
 *
 * @param decoder the decoder.
 * @param song the song, from 1 to the number of songs.
 * @return the length in frames at the output rate, at most ADLMIDI_DECODER_MAX_LENGTH milliseconds, -1 on
 *         failure (see adlmidi_decoder_error).
 */
ADLMIDI_DECODER_API int64_t adlmidi_decoder_frames(adlmidi_decoder_t * decoder, int song);

/**
 * Gives the reason of the last failure.
 *
 * @param decoder the decoder.
 * @return the message, never NULL.
 */
ADLMIDI_DECODER_API const char * adlmidi_decoder_error(const adlmidi_decoder_t * decoder);

/**
 * Releases a decoder. NULL is ignored.
 *
 * @param decoder the decoder.
 */
ADLMIDI_DECODER_API void adlmidi_decoder_close(adlmidi_decoder_t * decoder);

/**
 * Gives the file extensions of the formats the decoder plays.
 *
 * @return the extensions in lowercase, without their dot, separated by one space, sorted and without
 *         duplicates; a static text, never NULL.
 */
ADLMIDI_DECODER_API const char * adlmidi_decoder_extensions(void);

/**
 * Gives the number of embedded banks.
 *
 * @return the number of banks, from 1.
 */
ADLMIDI_DECODER_API int adlmidi_decoder_banks(void);

/**
 * Gives the name of an embedded bank (for example "AIL (The Fat Man 2op set, default AIL)").
 *
 * @param bank the bank, 0 to adlmidi_decoder_banks() - 1.
 * @return the name, a static text, NULL for a bank out of range.
 */
ADLMIDI_DECODER_API const char * adlmidi_decoder_bank_name(int bank);

/**
 * Gives the version of the decoder library and of libADLMIDI.
 *
 * @return the version text.
 */
ADLMIDI_DECODER_API const char * adlmidi_decoder_version(void);

#ifdef __cplusplus
}
#endif

#endif /* ADLMIDI_DECODER_H_ */
