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
    {"cmf", CMF, CMF},
    {"gmf", GMF, GMF},
    {"hmi", HMI, HMP},
    {"hmp", HMP, HMI},
    {"imf", IMF, IMF},
    {"kar", SMF, RMI},
    {"klm", KLM, KLM},
    {"mid", SMF, RMI},
    {"midi", SMF, RMI},
    {"mus", DMX_MUS, RSXX},
    {"rmi", RMI, SMF},
    {"smf", SMF, RMI},
    {"wlf", IMF, IMF},
    {"xmi", XMI, XMI}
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

private:
    const uint8_t * data_;
    size_t position_;
    size_t end_;
};

/**
 * Tells if a track of Standard MIDI events reaches its End of Track event (FF 2F and its length) in
 * [begin, end), read as libADLMIDI reads GMF, CMF and EA MUS tracks: a delay before each event (but the first
 * of an EA MUS track), running status, and for EA MUS the event FC that ends the track unless its value is
 * 0x80 (a loop end).
 */
bool smfTrackEnds(const uint8_t * data, size_t begin, size_t end, bool rsxx)
{
    Reader reader(data, begin, end);
    uint64_t value;
    if (!rsxx && !reader.varlen(value))
    {
        return false;
    }
    unsigned status = 0;
    for (;;)
    {
        uint8_t b;
        if (!reader.byte(b))
        {
            return false;
        }
        if (b == 0xF0 || b == 0xF7)
        {
            if (!reader.varlen(value) || !reader.skip(value))
            {
                return false;
            }
        }
        else if (b == 0xFF)
        {
            uint8_t type;
            if (!reader.byte(type) || !reader.varlen(value) || !reader.skip(value))
            {
                return false;
            }
            if (type == 0x2F)
            {
                return true;
            }
        }
        else
        {
            if (b < 0x80)
            {
                b = static_cast<uint8_t>(status | 0x80);
                reader.back();
            }
            status = b;
            if (rsxx && b == 0xFC)
            {
                uint8_t mark;
                if (!reader.byte(mark))
                {
                    return false;
                }
                if (mark != 0x80)
                {
                    return true;
                }
            }
            else if (!reader.skip(b >= 0xF0 ? SYSTEM_SIZES[b & 0x0F] : EVENT_SIZES[b >> 4]))
            {
                return false;
            }
        }
        if (!reader.varlen(value))
        {
            return false;
        }
    }
}

/**
 * Tells if the events of an HMI track reach their End of Track event (FF 2F, without length) in [begin,
 * end), read as libADLMIDI reads them: a delay before each event, notes on followed by their duration, the
 * HMI events FE, running status.
 */
bool hmiTrackEnds(const uint8_t * data, size_t begin, size_t end)
{
    Reader reader(data, begin, end);
    uint64_t value;
    if (!reader.varlen(value))
    {
        return false;
    }
    unsigned status = 0;
    for (;;)
    {
        uint8_t b;
        if (!reader.byte(b))
        {
            return false;
        }
        if (b == 0xF0 || b == 0xF7)
        {
            if (!reader.varlen(value) || !reader.skip(value))
            {
                return false;
            }
        }
        else if (b == 0xFF)
        {
            uint8_t type;
            if (!reader.byte(type))
            {
                return false;
            }
            if (type == 0x2F)
            {
                return true;
            }
            if (!reader.varlen(value) || !reader.skip(value))
            {
                return false;
            }
        }
        else if (b == 0xFE)
        {
            uint8_t type;
            uint8_t extra;
            if (!reader.byte(type))
            {
                return false;
            }
            switch (type)
            {
            case 0x10: // branch location: 2 bytes, a length, its bytes and 4 more
                if (!reader.skip(2) || !reader.byte(extra) || !reader.skip(extra + 4U))
                {
                    return false;
                }
                break;
            case 0x11: // jump to a track branch, loop ends: 6 bytes
            case 0x13:
            case 0x15:
                if (!reader.skip(6))
                {
                    return false;
                }
                break;
            case 0x12: // loop starts, jump to a global branch: 2 bytes
            case 0x14:
            case 0x16:
                if (!reader.skip(2))
                {
                    return false;
                }
                break;
            default:
                return false;
            }
        }
        else if (b == 0xF1 || b == 0xF4 || b == 0xF5 || b == 0xF6 || (b >= 0xF8 && b <= 0xFD))
        {
            return false;
        }
        else
        {
            if (b < 0x80)
            {
                b = static_cast<uint8_t>(status | 0x80);
                reader.back();
            }
            status = b;
            if (!reader.skip(b >= 0xF0 ? SYSTEM_SIZES[b & 0x0F] : EVENT_SIZES[b >> 4]))
            {
                return false;
            }
            if ((b >> 4) == 0x9 && !reader.varlen(value))
            {
                return false;
            }
        }
        if (!reader.varlen(value))
        {
            return false;
        }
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
        uint8_t b;
        do
        {
            if (!reader.byte(b))
            {
                return false;
            }
        }
        while (b < 0x80);
        uint64_t value;
        switch (b >> 4)
        {
        case 0x9:
            if (!reader.skip(2) || !reader.varlen4(value))
            {
                return false;
            }
            break;
        case 0xC:
        case 0xD:
            if (!reader.skip(1))
            {
                return false;
            }
            break;
        case 0xF:
            if (b == 0xFF)
            {
                uint8_t type;
                if (!reader.byte(type))
                {
                    return false;
                }
                if (type == 0x2F)
                {
                    return true;
                }
            }
            if (!reader.varlen4(value) || !reader.skip(value))
            {
                return false;
            }
            break;
        default:
            if (!reader.skip(2))
            {
                return false;
            }
            break;
        }
    }
}

/** Tells if the commands of a KLM song reach its end command (FF) in [begin, end), read as libADLMIDI does. */
bool klmCommandsEnd(const uint8_t * data, size_t begin, size_t end, size_t instruments)
{
    Reader reader(data, begin, end);
    for (;;)
    {
        uint8_t command;
        if (!reader.byte(command))
        {
            return false;
        }
        const unsigned channel = command & 0x0F;
        if ((command & 0xF0) != 0xF0 && channel >= 11)
        {
            return false;
        }
        uint8_t value;
        switch (command & 0xF0)
        {
        case 0x00: // note off
        case 0x40: // note on without frequency
            break;
        case 0x10: // note on, with its frequency on the melodic channels and the bass drum
            if (channel <= 6 && !reader.skip(2))
            {
                return false;
            }
            break;
        case 0x20: // volume
            if (!reader.skip(1))
            {
                return false;
            }
            break;
        case 0x30: // instrument
            if (!reader.byte(value) || value >= instruments)
            {
                return false;
            }
            break;
        case 0xF0:
            if (command == 0xFF)
            {
                return true;
            }
            if (command == 0xFD || command == 0xFE)
            {
                if (!reader.skip(command == 0xFD ? 1 : 2))
                {
                    return false;
                }
                break;
            }
            return false;
        default:
            return false;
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

bool checkXmi(const uint8_t * data, size_t size, std::string & error)
{
    const uint64_t directoryLength = be32(data + 4);
    if (8 + directoryLength > size)
    {
        error = "XMIDI directory truncated";
        return false;
    }
    const uint64_t directoryEnd = 8 + directoryLength;
    uint64_t position = 12;
    unsigned songs = 0;
    while (position + 8 <= directoryEnd)
    {
        const uint32_t length = be32(data + position + 4);
        if (std::memcmp(data + position, "INFO", 4) == 0)
        {
            if (length >= 2 && position + 10 <= directoryEnd)
            {
                songs = le16(data + position + 8);
            }
            break;
        }
        position += 8 + padded(length);
    }
    if (songs == 0)
    {
        error = "XMIDI directory without songs";
        return false;
    }
    position = 8 + padded(static_cast<uint32_t>(directoryLength));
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
        if (position + 8 > size)
        {
            error = "XMIDI chunk truncated";
            return false;
        }
        const uint8_t * id = data + position;
        uint32_t length = be32(data + position + 4);
        position += 8;
        if (std::memcmp(id, "FORM", 4) == 0)
        {
            if (position + length > size || position + 12 > size)
            {
                error = "XMIDI song truncated";
                return false;
            }
            id = data + position + 4;
            length = be32(data + position + 8);
            position += 12;
        }
        if (position + length > size)
        {
            error = "XMIDI chunk truncated";
            return false;
        }
        if (std::memcmp(id, "EVNT", 4) == 0)
        {
            if (!xmiEventsEnd(data, static_cast<size_t>(position), static_cast<size_t>(position + length)))
            {
                error = "XMIDI song does not reach its end: truncated or malformed file";
                return false;
            }
            found++;
        }
        position += padded(length);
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
        return UNKNOWN;
    }
    if (std::memcmp(data, "MThd\0\0\0\6", 8) == 0)
    {
        return SMF;
    }
    if (std::memcmp(data, "RIFF", 4) == 0)
    {
        return RMI;
    }
    if (std::memcmp(data, "GMF\x01", 4) == 0)
    {
        return GMF;
    }
    if (std::memcmp(data, "MUS\x1A", 4) == 0)
    {
        return DMX_MUS;
    }
    if (std::memcmp(data, "HMI-MIDISONG06", 14) == 0)
    {
        return HMI;
    }
    if (std::memcmp(data, "HMIMIDIP", 8) == 0)
    {
        return HMP;
    }
    if (std::memcmp(data, "FORM", 4) == 0 && std::memcmp(data + 8, "XDIR", 4) == 0)
    {
        return XMI;
    }
    if (std::memcmp(data, "CTMF", 4) == 0)
    {
        return CMF;
    }
    if (isRsxx(data, size))
    {
        if (data[0] >= 0x80)
        {
            error = "EA MUS header with an offset from 0x80, read differently by processors";
            return UNKNOWN;
        }
        return RSXX;
    }
    if (isKlm(data, size))
    {
        return KLM;
    }
    if (isImf(data, size))
    {
        return IMF;
    }
    error = "Unknown or unsupported music format";
    return UNKNOWN;
}

bool check(Format format, const uint8_t * data, size_t size, std::string & error)
{
    switch (format)
    {
    case GMF:
        return checkGmf(data, size, error);
    case CMF:
        return checkCmf(data, size, error);
    case RSXX:
        return checkRsxx(data, size, error);
    case XMI:
        return checkXmi(data, size, error);
    case HMP:
        return checkHmp(data, size, error);
    case HMI:
        return checkHmi(data, size, error);
    case KLM:
        return checkKlm(data, size, error);
    case IMF:
        return checkImf(data, size, error);
    case SMF:
    case RMI:
    case DMX_MUS:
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
    case SMF:
        return "Standard MIDI File";
    case RMI:
        return "RIFF MIDI";
    case GMF:
        return "General MIDI Format (GMF)";
    case DMX_MUS:
        return "DMX MUS";
    case HMI:
        return "HMI MIDI";
    case HMP:
        return "HMI HMP";
    case XMI:
        return "XMIDI";
    case CMF:
        return "Creative Music File";
    case RSXX:
        return "EA MUS (RSXX)";
    case KLM:
        return "Wacky Wheels KLM";
    case IMF:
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
