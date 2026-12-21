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
 * The decoder over libADLMIDI: a player of libADLMIDI per play of a song, ticked by its own loop.
 *
 * The loop is the one of adl_play, with a fixed step: the sequencer is ticked at most every 512 frames,
 * the frames between two ticks are rendered by adl_generate, and the song ends when the sequencer reaches
 * its end event. adl_play itself drops the remainder of its last step at the end of a song, so its length
 * would depend on how much the caller reads at once; this loop does not, and the length is measured by the
 * same loop without sound (adl_tickEventsOnly).
 */

#include "adlmidi_decoder.h"
#include "adlmidi_formats.h"

#include <adlmidi.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

#ifndef ADLMIDI_DECODER_VERSION
# define ADLMIDI_DECODER_VERSION "dev"
#endif

#ifndef ADLMIDI_REVISION_TEXT
# define ADLMIDI_REVISION_TEXT "unknown"
#endif

namespace
{

/** Most frames rendered between two ticks of the sequencer (as adl_play). */
const double TICK_FRAMES_MAX = 512.0;

/** The emulators of libADLMIDI, by ADLMIDI_DECODER_EMULATOR_*. */
const std::array<int, 3> EMULATORS = {{ADLMIDI_EMU_NUKED, ADLMIDI_EMU_DOSBOX, ADLMIDI_EMU_OPAL}};

/** Samples rendered at once, ADLMIDI_DECODER_CHANNELS per frame. */
const int RENDER_SAMPLES = 2048;

/**
 * Guards what the players share: the tables Nuked OPL3 builds on its first reset, and the global error text
 * of libADLMIDI, both written when a player is created.
 */
std::mutex & creationLock()
{
    static std::mutex lock;
    return lock;
}

/** Lower case ASCII copy. */
std::string lower(const std::string & text)
{
    std::string result(text);
    for (char & c : result)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

/** The extension of a file name, lowercase, without its dot; empty if none. */
std::string extensionOf(const std::string & path)
{
    const std::string::size_type separator = path.find_last_of("/\\");
    const std::string name = separator == std::string::npos ? path : path.substr(separator + 1);
    const std::string::size_type dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : lower(name.substr(dot + 1));
}

/**
 * Writes a message, followed by its detail, to the error buffer of the caller, cut to the size of the buffer.
 * It allocates nothing: it is safe where an exception is being handled.
 */
void copyError(char * error, int error_size, const char * message, const char * detail = "") noexcept
{
    if (error != nullptr && error_size > 0)
    {
        std::snprintf(error, static_cast<size_t>(error_size), "%s%s", message, detail);
    }
}

/** Writes a message built by the caller to its error buffer. */
void copyError(char * error, int error_size, const std::string & message) noexcept
{
    copyError(error, error_size, message.c_str());
}

/** Closes a player of libADLMIDI. */
struct PlayerCloser
{
    void operator()(ADL_MIDIPlayer * player) const
    {
        adl_close(player);
    }
};

/** The progress of one play of a song: the ticks of the sequencer and the frames between them. */
struct Timeline
{
    /** Seconds before the next event, as the last tick gave them. */
    double delay = 0.0;
    /** Fraction of frame carried from step to step. */
    double carry = 0.0;
    /** Seconds of the current step, to tick once its frames are rendered. */
    double step = 0.0;
    /** Frames of the current step not rendered yet. */
    int64_t frames = 0;
    /** Frames given since the start of the song. */
    int64_t total = 0;
    /** True when the current step is to be ticked. */
    bool tick = false;
    /** Ticks of the sequencer since the start of the song. */
    int64_t ticks = 0;
    /** True once the song has ended. */
    bool ended = false;
};

}

struct adlmidi_decoder
{
    std::vector<unsigned char> music;
    std::vector<unsigned char> bankData;
    adlmidi_formats::Format format = adlmidi_formats::Format::UNKNOWN;
    int bank = 0;
    int rate = 0;
    int emulator = 0;
    int songs = 1;
    /** Frames of a play at most: ADLMIDI_DECODER_MAX_LENGTH at the output rate. */
    int64_t limit = 0;
    std::unique_ptr<ADL_MIDIPlayer, PlayerCloser> player;
    Timeline timeline;
    std::vector<short> render;
    std::string error;

    /**
     * Records the reason of a failed call: a message followed by its detail. It never throws: without memory
     * for the text, the reason is left empty.
     */
    void fail(const char * message, const char * detail = "") noexcept
    {
        try
        {
            error = message;
            error += detail;
        }
        catch (...)
        {
            error.clear();
        }
    }
};

namespace
{

/**
 * Creates a player of the music at a song, ready to play from its start.
 *
 * @return the player, NULL on failure (the reason in error).
 */
ADL_MIDIPlayer * createPlayer(const adlmidi_decoder & decoder, int song, std::string & error)
{
    std::lock_guard<std::mutex> guard(creationLock());
    std::unique_ptr<ADL_MIDIPlayer, PlayerCloser> player(adl_init(decoder.rate));
    if (!player)
    {
        error = std::string("cannot create the player: ") + adl_errorString();
        return nullptr;
    }
    if (adl_switchEmulator(player.get(), EMULATORS[decoder.emulator]) != 0)
    {
        error = std::string("emulator not available: ") + adl_errorInfo(player.get());
        return nullptr;
    }
    const int bank = decoder.bank == ADLMIDI_DECODER_BANK_FILE
                         ? adl_openBankData(player.get(), decoder.bankData.data(),
                                            static_cast<unsigned long>(decoder.bankData.size()))
                         : adl_setBank(player.get(), decoder.bank);
    if (bank != 0)
    {
        error = std::string("cannot load the bank: ") + adl_errorInfo(player.get());
        return nullptr;
    }
    adl_setLoopEnabled(player.get(), 0);
    adl_selectSongNum(player.get(), song - 1);
    if (adl_openData(player.get(), decoder.music.data(), static_cast<unsigned long>(decoder.music.size())) != 0)
    {
        error = std::string("not a music libADLMIDI can play: ") + adl_errorInfo(player.get());
        return nullptr;
    }
    return player.release();
}

/**
 * Moves the timeline to its next step: ticks the sequencer for the step rendered, then plans the frames of
 * the next one. With sound, the events change the chip; without, only the sequencer moves.
 */
void advance(ADL_MIDIPlayer * player, int rate, int64_t limit, Timeline & timeline, bool sound)
{
    if (timeline.tick)
    {
        const double minimum = 1.0 / rate;
        timeline.delay = sound ? adl_tickEvents(player, timeline.step, minimum)
                               : adl_tickEventsOnly(player, timeline.step, minimum);
        timeline.tick = false;
        timeline.ticks++;
        // A tick moves the sequencer by half a frame at least: more ticks than that would be a sequencer that
        // no longer moves, ended like a song too long.
        if (adl_atEnd(player) != 0 || timeline.total >= limit || timeline.ticks > 4 * limit + 1024)
        {
            timeline.ended = true;
            return;
        }
    }
    const double maximum = TICK_FRAMES_MAX / rate;
    timeline.step = timeline.delay < maximum ? timeline.delay : maximum;
    timeline.carry += rate * timeline.step;
    auto frames = static_cast<int64_t>(timeline.carry);
    timeline.carry -= static_cast<double>(frames);
    if (frames > limit - timeline.total)
    {
        frames = limit - timeline.total;
    }
    timeline.frames = frames;
    timeline.tick = true;
}

bool checkSong(adlmidi_decoder * decoder, int song)
{
    if (song < 1 || song > decoder->songs)
    {
        decoder->error = "song out of range: " + std::to_string(song);
        return false;
    }
    return true;
}

}

extern "C" {

ADLMIDI_DECODER_API adlmidi_decoder_t * adlmidi_decoder_open(const char * name, const void * data, int size, // NOSONAR: the C API
                                                            int bank, const void * bank_data, int bank_size,
                                                            int rate, int emulator, char * error,
                                                            int error_size)
{
    copyError(error, error_size, "");
    if (name == nullptr || name[0] == '\0' || std::memchr(name, '\0', ADLMIDI_DECODER_MAX_NAME + 1) == nullptr)
    {
        copyError(error, error_size, "invalid file name");
        return nullptr;
    }
    if (data == nullptr || size < 1)
    {
        copyError(error, error_size, "empty music");
        return nullptr;
    }
    try
    {
        if (bank_data == nullptr ? bank_size != 0 || bank < 0 || bank >= adl_getBanksCount()
                                 : bank_size < 1 || bank != ADLMIDI_DECODER_BANK_FILE)
        {
            copyError(error, error_size, "invalid bank: " + std::to_string(bank));
            return nullptr;
        }
        if (rate < ADLMIDI_DECODER_RATE_MIN || rate > ADLMIDI_DECODER_RATE_MAX)
        {
            copyError(error, error_size, "rate out of range: " + std::to_string(rate));
            return nullptr;
        }
        if (emulator < ADLMIDI_DECODER_EMULATOR_NUKED || emulator > ADLMIDI_DECODER_EMULATOR_OPAL)
        {
            copyError(error, error_size, "invalid emulator: " + std::to_string(emulator));
            return nullptr;
        }
        const std::string extension = extensionOf(name);
        if (!adlmidi_formats::known(extension))
        {
            copyError(error, error_size, "not an extension of a music format: ", name);
            return nullptr;
        }
        const auto * bytes = static_cast<const unsigned char *>(data);
        std::string reason;
        const adlmidi_formats::Format format = adlmidi_formats::detect(bytes, static_cast<size_t>(size), reason);
        if (format == adlmidi_formats::Format::UNKNOWN)
        {
            copyError(error, error_size, reason + ": " + name);
            return nullptr;
        }
        if (!adlmidi_formats::allowed(extension, format))
        {
            copyError(error,
                      error_size,
                      std::string(adlmidi_formats::name(format)) + " music in a file of another extension: " + name);
            return nullptr;
        }
        if (!adlmidi_formats::check(format, bytes, static_cast<size_t>(size), reason))
        {
            copyError(error, error_size, reason + ": " + name);
            return nullptr;
        }

        std::unique_ptr<adlmidi_decoder> decoder(new adlmidi_decoder()); // NOSONAR
        decoder->music.assign(bytes, bytes + size);
        if (bank_data != nullptr)
        {
            const auto * bankBytes = static_cast<const unsigned char *>(bank_data);
            decoder->bankData.assign(bankBytes, bankBytes + bank_size);
        }
        decoder->format = format;
        decoder->bank = bank;
        decoder->rate = rate;
        decoder->emulator = emulator;
        decoder->limit = static_cast<int64_t>(rate) * (ADLMIDI_DECODER_MAX_LENGTH / 1000);
        decoder->render.resize(RENDER_SAMPLES);

        std::string message;
        ADL_MIDIPlayer * player = createPlayer(*decoder, 1, message);
        if (player == nullptr)
        {
            copyError(error, error_size, message + ": " + name);
            return nullptr;
        }
        decoder->player.reset(player);
        const int songs = adl_getSongsCount(player);
        decoder->songs = songs < 1 ? 1 : songs;
        return decoder.release();
    }
    catch (const std::exception & exception)
    {
        copyError(error, error_size, "cannot open: ", exception.what());
    }
    catch (...)
    {
        copyError(error, error_size, "cannot open");
    }
    return nullptr;
}

ADLMIDI_DECODER_API int adlmidi_decoder_songs(const adlmidi_decoder_t * decoder)
{
    return decoder == nullptr ? 0 : decoder->songs;
}

ADLMIDI_DECODER_API int adlmidi_decoder_rate(const adlmidi_decoder_t * decoder)
{
    return decoder == nullptr ? 0 : decoder->rate;
}

ADLMIDI_DECODER_API int adlmidi_decoder_emulator(const adlmidi_decoder_t * decoder)
{
    return decoder == nullptr ? 0 : decoder->emulator;
}

ADLMIDI_DECODER_API int adlmidi_decoder_bank(const adlmidi_decoder_t * decoder)
{
    return decoder == nullptr ? 0 : decoder->bank;
}

ADLMIDI_DECODER_API const char * adlmidi_decoder_format(const adlmidi_decoder_t * decoder)
{
    return adlmidi_formats::name(decoder == nullptr ? adlmidi_formats::Format::UNKNOWN : decoder->format);
}

ADLMIDI_DECODER_API int adlmidi_decoder_play(adlmidi_decoder_t * decoder, int song)
{
    if (decoder == nullptr)
    {
        return -1;
    }
    try
    {
        if (!checkSong(decoder, song))
        {
            return -1;
        }
        ADL_MIDIPlayer * player = createPlayer(*decoder, song, decoder->error);
        if (player == nullptr)
        {
            return -1;
        }
        decoder->player.reset(player);
        decoder->timeline = Timeline();
        return 0;
    }
    catch (const std::exception & exception)
    {
        decoder->fail("cannot play: ", exception.what());
    }
    catch (...)
    {
        decoder->fail("cannot play");
    }
    return -1;
}

ADLMIDI_DECODER_API int adlmidi_decoder_read(adlmidi_decoder_t * decoder, int16_t * out, int frames)
{
    if (decoder == nullptr)
    {
        return -1;
    }
    if (out == nullptr || frames < 0)
    {
        decoder->fail("invalid output buffer");
        return -1;
    }
    if (!decoder->player)
    {
        decoder->fail("no song to read");
        return -1;
    }
    try
    {
        ADL_MIDIPlayer * player = decoder->player.get();
        Timeline & timeline = decoder->timeline;
        int written = 0;
        while (written < frames)
        {
            if (timeline.frames > 0)
            {
                int64_t count = frames - written;
                if (count > timeline.frames)
                {
                    count = timeline.frames;
                }
                if (count > RENDER_SAMPLES / ADLMIDI_DECODER_CHANNELS)
                {
                    count = RENDER_SAMPLES / ADLMIDI_DECODER_CHANNELS;
                }
                const int samples = static_cast<int>(count) * ADLMIDI_DECODER_CHANNELS;
                const int generated = adl_generate(player, samples, decoder->render.data());
                if (generated != samples)
                {
                    decoder->error = "the player rendered " + std::to_string(generated) + " samples of "
                                     + std::to_string(samples);
                    return -1;
                }
                std::memcpy(out + static_cast<size_t>(written) * ADLMIDI_DECODER_CHANNELS,
                            decoder->render.data(),
                            static_cast<size_t>(samples) * sizeof(int16_t));
                timeline.frames -= count;
                timeline.total += count;
                written += static_cast<int>(count);
            }
            else if (timeline.ended)
            {
                break;
            }
            else
            {
                advance(player, decoder->rate, decoder->limit, timeline, true);
            }
        }
        return written;
    }
    catch (const std::exception & exception)
    {
        decoder->fail("cannot read: ", exception.what());
    }
    catch (...)
    {
        decoder->fail("cannot read");
    }
    return -1;
}

ADLMIDI_DECODER_API int64_t adlmidi_decoder_frames(adlmidi_decoder_t * decoder, int song)
{
    if (decoder == nullptr)
    {
        return -1;
    }
    try
    {
        if (!checkSong(decoder, song))
        {
            return -1;
        }
        std::unique_ptr<ADL_MIDIPlayer, PlayerCloser> player(createPlayer(*decoder, song, decoder->error));
        if (!player)
        {
            return -1;
        }
        Timeline timeline;
        while (!timeline.ended)
        {
            timeline.total += timeline.frames;
            timeline.frames = 0;
            advance(player.get(), decoder->rate, decoder->limit, timeline, false);
        }
        return timeline.total;
    }
    catch (const std::exception & exception)
    {
        decoder->fail("cannot measure: ", exception.what());
    }
    catch (...)
    {
        decoder->fail("cannot measure");
    }
    return -1;
}

ADLMIDI_DECODER_API const char * adlmidi_decoder_error(const adlmidi_decoder_t * decoder)
{
    return decoder == nullptr ? "no decoder" : decoder->error.c_str();
}

ADLMIDI_DECODER_API void adlmidi_decoder_close(adlmidi_decoder_t * decoder)
{
    delete decoder; // NOSONAR: the handle of the C API
}

ADLMIDI_DECODER_API const char * adlmidi_decoder_extensions(void)
{
    return adlmidi_formats::extensions();
}

ADLMIDI_DECODER_API int adlmidi_decoder_banks(void)
{
    return adl_getBanksCount();
}

ADLMIDI_DECODER_API const char * adlmidi_decoder_bank_name(int bank)
{
    if (bank < 0 || bank >= adl_getBanksCount())
    {
        return nullptr;
    }
    return adl_getBankNames()[bank];
}

ADLMIDI_DECODER_API const char * adlmidi_decoder_version(void)
{
    return ADLMIDI_DECODER_VERSION " (" ADLMIDI_REVISION_TEXT ")";
}

} // extern "C"
