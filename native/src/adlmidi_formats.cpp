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

#include "adlmidi_formats.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace adlmidi_formats
{

namespace
{

/** Bytes libADLMIDI reads before it detects a format. */
const size_t HEADER_SIZE = 14;

/** The extensions and the formats each may hold. */
struct Extension
{
    const char * extension;
    Format first;
    Format second;
};

const std::array<Extension, 14> EXTENSIONS =
{{
    {"cmf", Format::CMF, Format::CMF},
    {"gmf", Format::GMF, Format::GMF},
    {"hmi", Format::HMI, Format::HMP},
    {"hmp", Format::HMP, Format::HMI},
    {"imf", Format::IMF, Format::IMF},
    {"kar", Format::SMF, Format::RMI},
    {"klm", Format::KLM, Format::KLM},
    {"mid", Format::SMF, Format::RMI},
    {"midi", Format::SMF, Format::RMI},
    {"mus", Format::DMX_MUS, Format::RSXX},
    {"rmi", Format::RMI, Format::SMF},
    {"smf", Format::SMF, Format::RMI},
    {"wlf", Format::IMF, Format::IMF},
    {"xmi", Format::XMI, Format::XMI}
}};

const char ALL_EXTENSIONS[] = "cmf gmf hmi hmp imf kar klm mid midi mus rmi smf wlf xmi";

/** Data bytes of the MIDI channel events, by the high nibble of their status (libADLMIDI). */
const std::array<uint8_t, 16> EVENT_SIZES = {{0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 1, 1, 2, 0}};

/** Data bytes of the system events read as such, by the low nibble of their status (libADLMIDI). */
const std::array<uint8_t, 16> SYSTEM_SIZES = {{0, 1, 2, 1, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2}};

/** Most tracks of an HMP file (libADLMIDI). */
const uint32_t HMP_MAX_TRACKS = 32;

/** Bytes of the header of an HMP track: its number, its length (header included), its channel. */
const size_t HMP_TRACK_HEADER = 12;

/** Offset of the offset of the events in an HMI track header. */
const size_t HMI_TRACK_DATA_OFFSET = 0x57;

/** Bytes of an HMI track header up to the end of its device list, which libADLMIDI reads. */
const size_t HMI_TRACK_HEADER = 0x99 + 16;

uint16_t le16(const uint8_t * p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t le32(const uint8_t * p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16)
           | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t be32(const uint8_t * p)
{
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16)
           | (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

/** Size of an IFF chunk body padded to an even number of bytes. */
uint64_t padded(uint32_t length)
{
    return (static_cast<uint64_t>(length) + 1) & ~static_cast<uint64_t>(1);
}

/** Reads bytes in [position, end), never past end. */
class Reader
{
public:
    Reader(const uint8_t * data, size_t position, size_t end) :
        data_(data),
        position_(position),
        end_(end)
    {
    }

    bool byte(uint8_t & value)
    {
        if (position_ >= end_)
        {
            return false;
        }
        value = data_[position_++];
        return true;
    }

    bool skip(uint64_t count)
    {
        if (count > end_ - position_)
        {
            return false;
        }
        position_ += static_cast<size_t>(count);
        return true;
    }

    void back()
    {
        position_--;
    }

    /** MIDI variable length quantity, of any number of bytes, as libADLMIDI reads it. */
    bool varlen(uint64_t & value)
    {
        value = 0;
        for (;;)
        {
            uint8_t b;
            if (!byte(b))
            {
                return false;
            }
            value = (value << 7) + (b & 0x7F);
            if ((b & 0x80) == 0)
            {
                return true;
            }
        }
    }

    /** MIDI variable length quantity of 4 bytes at most, as the XMIDI converter of libADLMIDI reads it. */
    bool varlen4(uint64_t & value)
    {
        value = 0;
        for (int i = 0; i < 4; i++)
        {
            uint8_t b;
            if (!byte(b))
            {
                return false;
            }
            value = (value << 7) | (b & 0x7F);
            if ((b & 0x80) == 0)
            {
                break;
            }
        }
        return true;
    }

    /** Skips a MIDI variable length quantity: a delay or a duration. */
    bool skipVarlen()
    {
        uint64_t value;
        return varlen(value);
    }

    /** Skips a length and that many bytes: the body of a system exclusive or meta event. */
    bool skipSized()
    {
        uint64_t length;
        return varlen(length) && skip(length);
    }

private:
    const uint8_t * data_;
    size_t position_;
    size_t end_;
};

/** What reading one event of a track gives. */
enum class Event
{
    /** An event of the track, which goes on. */
    NEXT,
    /** The event that ends the track. */
    END,
    /** The data ends before the event does, or libADLMIDI does not read such an event. */
    INVALID
};

/** Gives the result of an event that does not end its track, from whether it was read. */
Event nextIf(bool read)
{
    return read ? Event::NEXT : Event::INVALID;
}

/**
 * Gives the status of a channel or system event from its first byte. With running status, a data byte stands
 * in place of the status: the event has the last status, and the byte goes back to the reader.
 */
uint8_t eventStatus(Reader & reader, uint8_t first, unsigned & running)
{
    uint8_t status = first;
    if (first < 0x80)
    {
        status = static_cast<uint8_t>(running | 0x80);
        reader.back();
    }
    running = status;
    return status;
}

/** Data bytes after the status of a channel or system event. */
unsigned eventSize(uint8_t status)
{
    return status >= 0xF0 ? SYSTEM_SIZES[status & 0x0F] : EVENT_SIZES[status >> 4];
}

/** Reads one event of a track of Standard MIDI events, after its delay. */
Event smfEvent(Reader & reader, unsigned & running, bool rsxx)
{
    uint8_t first;
    if (!reader.byte(first))
    {
        return Event::INVALID;
    }
    if (first == 0xF0 || first == 0xF7)
    {
        return nextIf(reader.skipSized());
    }
    if (first == 0xFF)
    {
        uint8_t type;
        if (!reader.byte(type) || !reader.skipSized())
        {
            return Event::INVALID;
        }
        return type == 0x2F ? Event::END : Event::NEXT;
    }
    const uint8_t status = eventStatus(reader, first, running);
    if (rsxx && status == 0xFC)
    {
        uint8_t mark;
        if (!reader.byte(mark))
        {
            return Event::INVALID;
        }
        return mark == 0x80 ? Event::NEXT : Event::END;
    }
    return nextIf(reader.skip(eventSize(status)));
}

/**
 * Tells if a track of Standard MIDI events reaches its End of Track event (FF 2F and its length) in
 * [begin, end), read as libADLMIDI reads GMF, CMF and EA MUS tracks: a delay before each event (but the first
 * of an EA MUS track), running status, and for EA MUS the event FC that ends the track unless its value is
 * 0x80 (a loop end).
 */
bool smfTrackEnds(const uint8_t * data, size_t begin, size_t end, bool rsxx)
{
    Reader reader(data, begin, end);
    if (!rsxx && !reader.skipVarlen())
    {
        return false;
    }
    unsigned running = 0;
    for (;;)
    {
        const Event event = smfEvent(reader, running, rsxx);
        if (event != Event::NEXT)
        {
            return event == Event::END;
        }
        if (!reader.skipVarlen())
        {
            return false;
        }
    }
}

/** Skips an HMI event (FE) after its status: a type, then data whose size depends on the type. */
bool skipHmiEvent(Reader & reader)
{
    uint8_t type;
    if (!reader.byte(type))
    {
        return false;
    }
    switch (type)
    {
    case 0x10: // branch location: 2 bytes, a length, its bytes and 4 more
    {
        uint8_t length;
        return reader.skip(2) && reader.byte(length) && reader.skip(length + 4U);
    }
    case 0x11: // jump to a track branch, loop ends: 6 bytes
    case 0x13:
    case 0x15:
        return reader.skip(6);
    case 0x12: // loop starts, jump to a global branch: 2 bytes
    case 0x14:
    case 0x16:
        return reader.skip(2);
    default:
        return false;
    }
}

/** Tells if a status is one libADLMIDI refuses in an HMI track. */
bool hmiRefuses(uint8_t status)
{
    return status == 0xF1 || status == 0xF4 || status == 0xF5 || status == 0xF6 || (status >= 0xF8 && status <= 0xFD);
}

/** Reads one event of an HMI track, after its delay. */
Event hmiEvent(Reader & reader, unsigned & running)
{
    uint8_t first;
    if (!reader.byte(first))
    {
        return Event::INVALID;
    }
    if (first == 0xF0 || first == 0xF7)
    {
        return nextIf(reader.skipSized());
    }
    if (first == 0xFF)
    {
        // End of Track has no length here.
        uint8_t type;
        if (!reader.byte(type))
        {
            return Event::INVALID;
        }
        return type == 0x2F ? Event::END : nextIf(reader.skipSized());
    }
    if (first == 0xFE)
    {
        return nextIf(skipHmiEvent(reader));
    }
    if (hmiRefuses(first))
    {
        return Event::INVALID;
    }
    const uint8_t status = eventStatus(reader, first, running);
    // A note on is followed by its duration.
    return nextIf(reader.skip(eventSize(status)) && ((status >> 4) != 0x9 || reader.skipVarlen()));
}

/**
 * Tells if the events of an HMI track reach their End of Track event (FF 2F, without length) in [begin,
 * end), read as libADLMIDI reads them: a delay before each event, notes on followed by their duration, the
 * HMI events FE, running status.
 */
bool hmiTrackEnds(const uint8_t * data, size_t begin, size_t end)
{
    Reader reader(data, begin, end);
    if (!reader.skipVarlen())
    {
        return false;
    }
    unsigned running = 0;
    for (;;)
    {
        const Event event = hmiEvent(reader, running);
        if (event != Event::NEXT)
        {
            return event == Event::END;
        }
        if (!reader.skipVarlen())
        {
            return false;
        }
    }
}

/** Reads one event of an XMIDI song, after its status. */
Event xmiEvent(Reader & reader, uint8_t status)
{
    uint64_t value;
    switch (status >> 4)
    {
    case 0x9: // note on: two data bytes, then its duration
        return nextIf(reader.skip(2) && reader.varlen4(value));
    case 0xC:
    case 0xD:
        return nextIf(reader.skip(1));
    case 0xF:
        if (status == 0xFF)
        {
            uint8_t type;
            if (!reader.byte(type))
            {
                return Event::INVALID;
            }
            if (type == 0x2F)
            {
                return Event::END;
            }
        }
        return nextIf(reader.varlen4(value) && reader.skip(value));
    default:
        return nextIf(reader.skip(2));
    }
}

/**
 * Tells if the events of an XMIDI song reach their End of Track event (FF 2F) in [begin, end), read as the
 * converter of libADLMIDI reads them: delays as sums of bytes below 0x80, notes on followed by their
 * duration, no running status.
 */
bool xmiEventsEnd(const uint8_t * data, size_t begin, size_t end)
{
    Reader reader(data, begin, end);
    for (;;)
    {
        // The bytes of a delay, up to the status of the event.
        uint8_t status;
        do
        {
            if (!reader.byte(status))
            {
                return false;
            }
        }
        while (status < 0x80);
        const Event event = xmiEvent(reader, status);
        if (event != Event::NEXT)
        {
            return event == Event::END;
        }
    }
}

/** Reads one command of a KLM song. */
Event klmCommand(Reader & reader, size_t instruments)
{
    uint8_t command;
    if (!reader.byte(command))
    {
        return Event::INVALID;
    }
    const unsigned channel = command & 0x0F;
    if ((command & 0xF0) != 0xF0 && channel >= 11)
    {
        return Event::INVALID;
    }
    switch (command & 0xF0)
    {
    case 0x00: // note off
    case 0x40: // note on without frequency
        return Event::NEXT;
    case 0x10: // note on, with its frequency on the melodic channels and the bass drum
        return nextIf(channel > 6 || reader.skip(2));
    case 0x20: // volume
        return nextIf(reader.skip(1));
    case 0x30: // instrument
    {
        uint8_t instrument;
        return nextIf(reader.byte(instrument) && instrument < instruments);
    }
    case 0xF0:
        if (command == 0xFF)
        {
            return Event::END;
        }
        // The two commands with data: FD has one byte, FE has two.
        return nextIf((command == 0xFD && reader.skip(1)) || (command == 0xFE && reader.skip(2)));
    default:
        return Event::INVALID;
    }
}

/** Tells if the commands of a KLM song reach its end command (FF) in [begin, end), read as libADLMIDI does. */
bool klmCommandsEnd(const uint8_t * data, size_t begin, size_t end, size_t instruments)
{
    Reader reader(data, begin, end);
    for (;;)
    {
        const Event event = klmCommand(reader, instruments);
        if (event != Event::NEXT)
        {
            return event == Event::END;
        }
    }
}

bool checkGmf(const uint8_t * data, size_t size, std::string & error)
{
    if (!smfTrackEnds(data, 7, size, false))
    {
        error = "GMF track does not reach its end: truncated or malformed file";
        return false;
    }
    return true;
}

bool checkCmf(const uint8_t * data, size_t size, std::string & error)
{
    const unsigned major = data[4];
    const unsigned minor = data[5];
    if (major != 1 || minor > 1)
    {
        error = "CMF version not supported";
        return false;
    }
    const size_t header = minor == 0 ? 37 : 40;
    if (size < header)
    {
        error = "CMF header truncated";
        return false;
    }
    const size_t instrumentsStart = le16(data + 6);
    const size_t musicStart = le16(data + 8);
    const size_t instruments = minor == 0 ? data[36] : le16(data + 36);
    if (instrumentsStart + instruments * 16 > size)
    {
        error = "CMF instruments truncated";
        return false;
    }
    if (musicStart >= size || !smfTrackEnds(data, musicStart, size, false))
    {
        error = "CMF music does not reach its end: truncated or malformed file";
        return false;
    }
    return true;
}

bool checkRsxx(const uint8_t * data, size_t size, std::string & error)
{
    if (!smfTrackEnds(data, data[0], size, true))
    {
        error = "EA MUS track does not reach its end: truncated or malformed file";
        return false;
    }
    return true;
}

/** Gives the number of songs the INFO chunk of an XMIDI directory tells, 0 without such a chunk. */
unsigned xmiSongs(const uint8_t * data, uint64_t directoryEnd)
{
    uint64_t position = 12;
    while (position + 8 <= directoryEnd)
    {
        const uint32_t length = be32(data + position + 4);
        if (std::memcmp(data + position, "INFO", 4) == 0)
        {
            return length >= 2 && position + 10 <= directoryEnd ? le16(data + position + 8) : 0;
        }
        position += 8 + padded(length);
    }
    return 0;
}

/** A chunk among the songs of an XMIDI file. */
struct XmiChunk
{
    /** The four characters of its type. */
    const uint8_t * id;
    /** The position of its body. */
    uint64_t body;
    /** The length of its body, in the file. */
    uint32_t length;
};

/**
 * Reads the chunk at a position among the songs of an XMIDI file. A FORM is entered: the chunk is then the
 * first one it holds.
 *
 * @return false if the chunk is truncated (the reason in error).
 */
bool xmiChunk(const uint8_t * data, size_t size, uint64_t position, XmiChunk & chunk, std::string & error)
{
    if (position + 8 > size)
    {
        error = "XMIDI chunk truncated";
        return false;
    }
    chunk.id = data + position;
    chunk.length = be32(data + position + 4);
    chunk.body = position + 8;
    if (std::memcmp(chunk.id, "FORM", 4) == 0)
    {
        if (chunk.body + chunk.length > size || chunk.body + 12 > size)
        {
            error = "XMIDI song truncated";
            return false;
        }
        chunk.id = data + chunk.body + 4;
        chunk.length = be32(data + chunk.body + 8);
        chunk.body += 12;
    }
    if (chunk.body + chunk.length > size)
    {
        error = "XMIDI chunk truncated";
        return false;
    }
    return true;
}

bool checkXmi(const uint8_t * data, size_t size, std::string & error)
{
    const uint64_t directoryLength = be32(data + 4);
    if (8 + directoryLength > size)
    {
        error = "XMIDI directory truncated";
        return false;
    }
    const unsigned songs = xmiSongs(data, 8 + directoryLength);
    if (songs == 0)
    {
        error = "XMIDI directory without songs";
        return false;
    }
    uint64_t position = 8 + padded(static_cast<uint32_t>(directoryLength));
    if (position + 12 > size || std::memcmp(data + position, "CAT ", 4) != 0
        || std::memcmp(data + position + 8, "XMID", 4) != 0)
    {
        error = "XMIDI songs not found: truncated or malformed file";
        return false;
    }
    if (position + 8 + be32(data + position + 4) > size)
    {
        error = "XMIDI songs truncated";
        return false;
    }
    position += 12;
    unsigned found = 0;
    while (position < size && found != songs)
    {
        XmiChunk chunk;
        if (!xmiChunk(data, size, position, chunk, error))
        {
            return false;
        }
        if (std::memcmp(chunk.id, "EVNT", 4) == 0)
        {
            if (!xmiEventsEnd(data, static_cast<size_t>(chunk.body), static_cast<size_t>(chunk.body + chunk.length)))
            {
                error = "XMIDI song does not reach its end: truncated or malformed file";
                return false;
            }
            found++;
        }
        position = chunk.body + padded(chunk.length);
    }
    if (found != songs)
    {
        error = "XMIDI file holds fewer songs than its directory: truncated or malformed file";
        return false;
    }
    return true;
}

bool checkHmp(const uint8_t * data, size_t size, std::string & error)
{
    uint64_t position = data[8] == 0 ? 0x308 : 0x388;
    if (data[8] != 0 && std::memcmp(data + 8, "013195", 6) != 0)
    {
        error = "HMP version not supported";
        return false;
    }
    if (size < 0x34 + 4)
    {
        error = "HMP header truncated";
        return false;
    }
    const uint32_t tracks = le32(data + 0x30);
    if (tracks == 0 || tracks > HMP_MAX_TRACKS)
    {
        error = "HMP track count out of range";
        return false;
    }
    for (uint32_t track = 0; track < tracks; track++)
    {
        if (position + HMP_TRACK_HEADER > size)
        {
            error = "HMP track truncated";
            return false;
        }
        const uint32_t length = le32(data + position + 4);
        if (le32(data + position) != track || length < HMP_TRACK_HEADER)
        {
            error = "HMP track header malformed";
            return false;
        }
        if (position + length > size)
        {
            error = "HMP track truncated";
            return false;
        }
        position += length;
    }
    return true;
}

bool checkHmi(const uint8_t * data, size_t size, std::string & error)
{
    if (size < 0xE8 + 4)
    {
        error = "HMI header truncated";
        return false;
    }
    const unsigned tracks = le16(data + 0xE4);
    const uint64_t directory = le32(data + 0xE8);
    if (tracks == 0 || directory + 4 * static_cast<uint64_t>(tracks) > size)
    {
        error = "HMI track directory truncated";
        return false;
    }
    for (unsigned track = 0; track < tracks; track++)
    {
        const uint64_t start = le32(data + directory + 4 * track);
        if (start + HMI_TRACK_HEADER > size || std::memcmp(data + start, "HMI-MIDITRACK", 13) != 0)
        {
            error = "HMI track header truncated or malformed";
            return false;
        }
        uint64_t end = size;
        if (track + 1 < tracks)
        {
            end = le32(data + directory + 4 * (track + 1));
            if (end < start)
            {
                error = "HMI track directory malformed";
                return false;
            }
        }
        const uint64_t events = start + le32(data + start + HMI_TRACK_DATA_OFFSET);
        if (events > end || events > size)
        {
            error = "HMI track events truncated";
            return false;
        }
        // A track that reaches the end of the file may have been cut: it has to reach its end event.
        if (end >= size && !hmiTrackEnds(data, static_cast<size_t>(events), size))
        {
            error = "HMI track does not reach its end: truncated or malformed file";
            return false;
        }
    }
    return true;
}

bool checkKlm(const uint8_t * data, size_t size, std::string & error)
{
    const size_t song = le16(data + 3);
    if (!klmCommandsEnd(data, song, size, (song - 5) / 11))
    {
        error = "KLM song does not reach its end: truncated or malformed file";
        return false;
    }
    return true;
}

bool checkImf(const uint8_t * data, size_t size, std::string & error)
{
    const size_t length = le16(data);
    if (length == 0 ? size % 4 != 0 : 2 + length > size)
    {
        error = "IMF data truncated";
        return false;
    }
    return true;
}

/** EA MUS as libADLMIDI detects it (its offset byte read as unsigned). */
bool isRsxx(const uint8_t * data, size_t size)
{
    const size_t start = data[0];
    return start >= 0x5D && size > start && std::memcmp(data + start - 0x10, "rsxx}u", 6) == 0;
}

/** KLM as libADLMIDI detects it. */
bool isKlm(const uint8_t * data, size_t size)
{
    const int song = le16(data + 3);
    return data[2] == 0x01 && static_cast<size_t>(song) <= size && song >= 5 && (song - 5) % 11 == 0;
}

/** IMF as libADLMIDI detects it: more register than delay weight in its first records. */
bool isImf(const uint8_t * data, size_t size)
{
    const size_t end = le16(data);
    if ((end & 3) != 0)
    {
        return false;
    }
    int64_t registers = 0;
    int64_t delays = 0;
    size_t position = end > 0 ? 2 : 0;
    for (size_t n = 0; n < 16383 && position + 4 <= size; n++, position += 4)
    {
        registers += le16(data + position);
        delays += le16(data + position + 2);
    }
    return registers > delays;
}

}

Format detect(const uint8_t * data, size_t size, std::string & error)
{
    if (size < HEADER_SIZE)
    {
        error = "File too short for a music";
        return Format::UNKNOWN;
    }
    if (std::memcmp(data, "MThd\0\0\0\6", 8) == 0)
    {
        return Format::SMF;
    }
    if (std::memcmp(data, "RIFF", 4) == 0)
    {
        return Format::RMI;
    }
    if (std::memcmp(data, "GMF\x01", 4) == 0)
    {
        return Format::GMF;
    }
    if (std::memcmp(data, "MUS\x1A", 4) == 0)
    {
        return Format::DMX_MUS;
    }
    if (std::memcmp(data, "HMI-MIDISONG06", 14) == 0)
    {
        return Format::HMI;
    }
    if (std::memcmp(data, "HMIMIDIP", 8) == 0)
    {
        return Format::HMP;
    }
    if (std::memcmp(data, "FORM", 4) == 0 && std::memcmp(data + 8, "XDIR", 4) == 0)
    {
        return Format::XMI;
    }
    if (std::memcmp(data, "CTMF", 4) == 0)
    {
        return Format::CMF;
    }
    if (isRsxx(data, size))
    {
        if (data[0] >= 0x80)
        {
            error = "EA MUS header with an offset from 0x80, read differently by processors";
            return Format::UNKNOWN;
        }
        return Format::RSXX;
    }
    if (isKlm(data, size))
    {
        return Format::KLM;
    }
    if (isImf(data, size))
    {
        return Format::IMF;
    }
    error = "Unknown or unsupported music format";
    return Format::UNKNOWN;
}

bool check(Format format, const uint8_t * data, size_t size, std::string & error)
{
    switch (format)
    {
    case Format::GMF:
        return checkGmf(data, size, error);
    case Format::CMF:
        return checkCmf(data, size, error);
    case Format::RSXX:
        return checkRsxx(data, size, error);
    case Format::XMI:
        return checkXmi(data, size, error);
    case Format::HMP:
        return checkHmp(data, size, error);
    case Format::HMI:
        return checkHmi(data, size, error);
    case Format::KLM:
        return checkKlm(data, size, error);
    case Format::IMF:
        return checkImf(data, size, error);
    case Format::SMF:
    case Format::RMI:
    case Format::DMX_MUS:
        // libADLMIDI checks the chunk and song lengths of these formats itself.
        return true;
    default:
        error = "Unknown or unsupported music format";
        return false;
    }
}

bool allowed(const std::string & extension, Format format)
{
    for (const Extension & entry : EXTENSIONS)
    {
        if (extension == entry.extension)
        {
            return format == entry.first || format == entry.second;
        }
    }
    return false;
}

bool known(const std::string & extension)
{
    return std::any_of(EXTENSIONS.begin(), EXTENSIONS.end(),
                       [&extension](const Extension & entry) { return extension == entry.extension; });
}

const char * name(Format format)
{
    switch (format)
    {
    case Format::SMF:
        return "Standard MIDI File";
    case Format::RMI:
        return "RIFF MIDI";
    case Format::GMF:
        return "General MIDI Format (GMF)";
    case Format::DMX_MUS:
        return "DMX MUS";
    case Format::HMI:
        return "HMI MIDI";
    case Format::HMP:
        return "HMI HMP";
    case Format::XMI:
        return "XMIDI";
    case Format::CMF:
        return "Creative Music File";
    case Format::RSXX:
        return "EA MUS (RSXX)";
    case Format::KLM:
        return "Wacky Wheels KLM";
    case Format::IMF:
        return "id Software Music File";
    default:
        return "unknown";
    }
}

const char * extensions()
{
    return ALL_EXTENSIONS;
}

}
