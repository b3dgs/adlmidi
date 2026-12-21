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
 * The music formats of libADLMIDI, internal to the decoder: detection from the bytes, in the order and with
 * the tests of libADLMIDI, the extensions of each format, and the structure checks that refuse a truncated
 * file, which libADLMIDI itself would play shorter.
 */

#ifndef ADLMIDI_FORMATS_H_
#define ADLMIDI_FORMATS_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace adlmidi_formats
{

/** A music format of libADLMIDI. */
enum class Format
{
    UNKNOWN,
    SMF,
    RMI,
    GMF,
    DMX_MUS,
    HMI,
    HMP,
    XMI,
    CMF,
    RSXX,
    KLM,
    IMF
};

/**
 * Detects the format of a music as libADLMIDI does (the same tests in the same order), its bytes read as
 * unsigned. A file that libADLMIDI would detect differently on another processor (an EA MUS header whose
 * offset byte is 0x80 or more, read as signed by some compilers) is refused.
 *
 * @param data the bytes.
 * @param size the number of bytes.
 * @param error the reason when the format is not detected.
 * @return the format, Format::UNKNOWN if none.
 */
Format detect(const uint8_t * data, size_t size, std::string & error);

/**
 * Checks the structure of a music: every chunk and track it declares is in the file, and the tracks that
 * reach the end of the file reach their end event there (for the formats that have one).
 *
 * @param format the detected format.
 * @param data the bytes.
 * @param size the number of bytes.
 * @param error the reason of a refusal.
 * @return true if the music is complete, false if it is truncated or malformed.
 */
bool check(Format format, const uint8_t * data, size_t size, std::string & error);

/**
 * Tells if a file of an extension may hold a format.
 *
 * @param extension the extension, lowercase, without its dot.
 * @param format the format.
 * @return true if the extension is one of the format.
 */
bool allowed(const std::string & extension, Format format);

/**
 * Tells if an extension is one of a format.
 *
 * @param extension the extension, lowercase, without its dot.
 * @return true if known.
 */
bool known(const std::string & extension);

/**
 * Gives the name of a format.
 *
 * @param format the format.
 * @return the name, a static text.
 */
const char * name(Format format);

/**
 * Gives the extensions of all formats.
 *
 * @return the extensions, lowercase, sorted, separated by one space; a static text.
 */
const char * extensions();

}

#endif /* ADLMIDI_FORMATS_H_ */
