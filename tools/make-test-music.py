#!/usr/bin/env python3
#
# Copyright (C) 2013-2026 Byron 3D Games Studio (www.b3dgs.com) Pierre-Alexandre (contact@b3dgs.com)
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
"""Writes the test music of this project into src/test/resources/com/b3dgs/adlmidi.

Every file plays the same short tune of this project, written here note by note: three piano notes (C4, E4,
G4) of a quarter second each, a bass drum with the first and a snare drum after the third, one second in all,
in each format libADLMIDI reads (the raw OPL formats play the three notes only, on an instrument of this
project):

- tone.mid: Standard MIDI File of type 1 (a tempo track holding the loopStart and loopEnd markers, the
  piano track, the drum track);
- tone.rmi: the same music as a type 0 file in a RIFF RMID file;
- songs.xmi: an XMIDI file of two songs: the tune, then its two first notes (half a second);
- tone.mus: DMX MUS (Doom), 140 ticks per second (libADLMIDI plays MUS at 257 ticks per 1,804,806 us, about
  142.4 per second: 0.983 second);
- tone.hmp: HMI HMP (version 013195);
- tone.hmi: HMI HMI (MIDISONG061595);
- tone.gmf: GMF;
- tone.cmf: Creative Music File 1.1 with one instrument;
- tone.imf: id Software Music File of type 1, 700 Hz (raw OPL registers; libADLMIDI counts 1,428 us per tick:
  0.9996 second);
- tone.klm: Wacky Wheels KLM (raw OPL commands);
- tone.rsxx.mus: EA MUS (rsxx);

and organ.wopl, a WOPL bank (version 3) of this project: every melodic instrument the organ of the raw OPL
formats, every drum a short tone of its own.

Usage: tools/make-test-music.py [output folder]
"""

import os
import struct
import sys

# The tune, in steps of a sixteenth of its second: (start, length, MIDI note).
PIANO = [(0, 4, 60), (4, 4, 64), (8, 4, 67)]
# Drums of the percussion channel (10, numbered 9 from 0): (start, length, note).
DRUMS = [(0, 2, 36), (12, 2, 38)]
STEPS = 16
VELOCITY = 100
DRUM_VELOCITY = 127


def ticks(step, rate):
    """The tick of a step at a rate in ticks per second."""
    return step * rate // STEPS


def varlen(value):
    """MIDI variable length quantity: 7 bits per byte, most significant first."""
    out = [value & 0x7F]
    value >>= 7
    while value:
        out.insert(0, 0x80 | (value & 0x7F))
        value >>= 7
    return bytes(out)


def hmp_varlen(value):
    """HMP variable length quantity: 7 bits per byte, least significant first, the last byte marked by 0x80."""
    out = []
    while True:
        byte = value & 0x7F
        value >>= 7
        if value == 0:
            out.append(byte | 0x80)
            return bytes(out)
        out.append(byte)


def events(rate, steps=STEPS, drums=True, tempo=None, durations=False):
    """The tune as timed MIDI events, (tick, order, bytes), sorted by tick, the ends of notes first.

    rate: ticks per second; steps: the steps played; drums: with the drum notes; tempo: a tempo event first, in
    microseconds per quarter; durations: notes on holding their duration (XMIDI, HMI) instead of notes off."""
    result = []
    if tempo is not None:
        result.append((0, 0, b'\xFF\x51\x03' + struct.pack('>I', tempo)[1:]))
    result.append((0, 1, bytes([0xC0, 0])))
    notes = [(0x90, n) for n in PIANO] + ([(0x99, n) for n in DRUMS] if drums else [])
    for status, (start, length, note) in notes:
        if start + length > steps:
            continue
        velocity = DRUM_VELOCITY if status == 0x99 else VELOCITY
        on = bytes([status, note, velocity])
        if durations:
            on += varlen(ticks(length, rate))
        else:
            result.append((ticks(start + length, rate), 0, bytes([status - 0x10, note, 64])))
        result.append((ticks(start, rate), 2, on))
    return sorted(result, key=lambda e: (e[0], e[1]))


def track(timed, end_tick, first_delta=True, delta=varlen):
    """Events with their deltas, then the End of Track event at end_tick."""
    out = bytearray()
    tick = 0
    for index, (at, _, data) in enumerate(timed):
        if index > 0 or first_delta:
            out += delta(at - tick)
        out += data
        tick = at
    out += delta(end_tick - tick) + b'\xFF\x2F\x00'
    return bytes(out)


def chunk(name, data, order='>'):
    return name + struct.pack(order + 'I', len(data)) + data


def iff(name, data):
    """IFF chunk: big endian length, padded to an even size."""
    return chunk(name, data) + (b'\x00' if len(data) % 2 else b'')


def smf(tracks, division, smf_format):
    return chunk(b'MThd', struct.pack('>HHH', smf_format, len(tracks), division)) + b''.join(
        chunk(b'MTrk', t) for t in tracks)


def make_mid():
    """Type 1, 96 ticks per quarter at 500,000 us per quarter: 192 ticks per second. The tempo track holds the loop
    markers of the second and third notes: played once, the tune keeps its length."""
    rate = 192
    conductor = [(0, 0, b'\xFF\x51\x03\x07\xA1\x20'), (0, 0, b'\xFF\x03\x04tone'),
                 (ticks(4, rate), 0, b'\xFF\x06\x09loopStart'), (ticks(12, rate), 0, b'\xFF\x06\x07loopEnd')]
    piano = events(rate, drums=False)
    drums = [e for e in events(rate) if e[2][0] & 0x0F == 9]
    end = ticks(STEPS, rate)
    return smf([track(conductor, end), track(piano, end), track(drums, end)], 96, 1)


def make_rmi():
    """The tune as a type 0 file (192 ticks per second) in the data chunk of a RIFF RMID file."""
    rate = 192
    data = smf([track(events(rate, tempo=500000), ticks(STEPS, rate))], 96, 0)
    body = b'RMID' + chunk(b'data', data, '<')
    return b'RIFF' + struct.pack('<I', len(body)) + body


def xmi_events(steps):
    """XMIDI events at 120 ticks per second: the tempo event of 500,000 us per quarter that XMIDI files hold first
    (without it libADLMIDI counts 40 ticks per second), delays as sums of bytes below 0x80 before an event, notes on
    holding their duration, without notes off."""
    rate = 120
    out = bytearray()
    tick = 0

    def delay(count):
        while count > 0:
            step = min(count, 127)
            out.append(step)
            count -= step

    for at, _, data in events(rate, steps=steps, tempo=500000, durations=True):
        delay(at - tick)
        out += data
        tick = at
    delay(ticks(steps, rate) - tick)
    out += b'\xFF\x2F\x00'
    return bytes(out)


def make_xmi():
    """Two songs: the tune, then its first half (two notes and the bass drum)."""
    songs = [xmi_events(STEPS), xmi_events(STEPS // 2)]
    xdir = iff(b'FORM', b'XDIR' + iff(b'INFO', struct.pack('<H', len(songs))))
    forms = b''.join(iff(b'FORM', b'XMID' + iff(b'EVNT', song)) for song in songs)
    return xdir + iff(b'CAT ', b'XMID' + forms)


def make_mus():
    """DMX MUS at 140 ticks per second: events of one byte (last-in-group flag, type, channel), their data, then
    the delay after them when flagged. Channel 15 is the percussion channel."""
    instruments = [0, 135, 137]
    body = bytearray()

    def event(kind, channel, data, delay=0):
        body.append((0x80 if delay else 0) | kind << 4 | channel)
        body.extend(data)
        if delay:
            body.extend(varlen(delay))

    event(4, 0, [0, 0])                                    # instrument 0 on channel 0
    event(1, 15, [0x80 | 36, DRUM_VELOCITY])               # bass drum
    event(1, 0, [0x80 | 60, VELOCITY], 17)
    event(0, 15, [36], 18)
    event(0, 0, [60])
    event(1, 0, [64], 35)                                  # at the volume of the previous note
    event(0, 0, [64])
    event(1, 0, [67], 35)
    event(0, 0, [67])
    event(1, 15, [0x80 | 38, DRUM_VELOCITY], 17)
    event(0, 15, [38], 18)
    event(6, 0, [])                                        # score end
    header_size = 16 + 2 * len(instruments)
    header = b'MUS\x1A' + struct.pack('<HHHHHH', len(body), header_size, 1, 0, len(instruments), 0)
    return header + b''.join(struct.pack('<H', i) for i in instruments) + bytes(body)


def make_hmp():
    """Version 013195: tracks from 0x388, each with its number, length and channel. 120 ticks per second (the
    division field), HMP delays. Track 0 holds no note, as in the files of HMI."""
    rate = 120
    end = ticks(STEPS, rate)
    tracks = [track([], end, delta=hmp_varlen), track(events(rate), end, delta=hmp_varlen)]
    header = bytearray(0x388)
    header[0:14] = b'HMIMIDIP013195'
    body = bytearray()
    for number, data in enumerate(tracks):
        body += struct.pack('<III', number, 12 + len(data), 0) + data
    struct.pack_into('<I', header, 0x20, 0x388 + len(body))
    struct.pack_into('<IIII', header, 0x30, len(tracks), 60, rate, 1)
    return bytes(header) + bytes(body)


def make_hmi():
    """HMI: the division field times 4 ticks per quarter at the tempo of 4,000,000 us per quarter that libADLMIDI
    sets first: as many ticks per second as the division field, 120. One track, its events after a track header;
    notes on hold their duration; End of Track without length."""
    rate = 120
    # The End of Track event of HMI has no length byte: the track ends with FF 2F.
    data = track(events(rate, durations=True), ticks(STEPS, rate))[:-1]
    track_header = bytearray(0x99 + 16)
    track_header[0:13] = b'HMI-MIDITRACK'
    struct.pack_into('<I', track_header, 0x57, len(track_header))
    head = bytearray(0xF0)
    head[0:18] = b'HMI-MIDISONG061595'
    struct.pack_into('<H', head, 0xD4, rate)
    struct.pack_into('<H', head, 0xE4, 1)
    struct.pack_into('<I', head, 0xE8, len(head))
    directory = struct.pack('<I', len(head) + 4)
    return bytes(head) + directory + bytes(track_header) + data


def make_gmf():
    """GMF: a 7-byte header, then one track of MIDI events at 192 ticks per quarter and 500,000 us per quarter: 384
    ticks per second."""
    rate = 384
    return b'GMF\x01' + bytes(3) + track(events(rate, tempo=500000), ticks(STEPS, rate))


# An OPL instrument of this project: a soft organ. Modulator then carrier values of the registers 0x20, 0x40,
# 0x60, 0x80 and 0xE0, then the feedback and connection of 0xC0.
MODULATOR = [0x01, 0x10, 0xF4, 0x55, 0x00]
CARRIER = [0x01, 0x00, 0xF4, 0x55, 0x00]
FEEDBACK = 0x06


def make_cmf():
    """CMF 1.1 at 192 ticks per second, with the instrument above as its instrument 0; no drums."""
    rate = 192
    instrument = bytes([MODULATOR[0], CARRIER[0], MODULATOR[1], CARRIER[1], MODULATOR[2], CARRIER[2],
                        MODULATOR[3], CARRIER[3], MODULATOR[4], CARRIER[4], FEEDBACK]) + bytes(5)
    music = track(events(rate, drums=False), ticks(STEPS, rate))
    header = bytearray(40)
    header[0:4] = b'CTMF'
    header[4] = 1
    header[5] = 1
    struct.pack_into('<HHHH', header, 6, len(header), len(header) + len(instrument), 48, rate)
    header[20] = 1                                         # channel 1 in use
    struct.pack_into('<HH', header, 36, 1, 0)
    return bytes(header) + instrument + music


def opl_frequency(note):
    """F-number and block 4 of a MIDI note on the OPL clock of 49,716 Hz."""
    frequency = 440.0 * 2 ** ((note - 69) / 12.0)
    block = 4
    return int(round(frequency * (1 << (20 - block)) / 49716.0)), block


def opl_instrument(channel=0):
    """Register writes of the instrument above on one of the channels 0 to 2: (register, value)."""
    writes = [(0x01, 0x20)]
    for base, modulator, carrier in zip([0x20, 0x40, 0x60, 0x80, 0xE0], MODULATOR, CARRIER):
        writes.append((base + channel, modulator))
        writes.append((base + channel + 3, carrier))
    writes.append((0xC0 + channel, 0x30 | FEEDBACK))
    return writes


def make_imf():
    """Type 1 at 700 Hz: a data length, then records of register, value and delay before the next record."""
    rate = 700
    records = [(reg, value, 0) for reg, value in opl_instrument()]
    for _, length, note in PIANO:
        fnum, block = opl_frequency(note)
        records.append((0xA0, fnum & 0xFF, 0))
        records.append((0xB0, 0x20 | block << 2 | fnum >> 8, ticks(length, rate)))
        records.append((0xB0, block << 2 | fnum >> 8, 0))
    records[-1] = records[-1][:2] + (ticks(STEPS - 12, rate),)
    data = b''.join(struct.pack('<BBH', *r) for r in records)
    return struct.pack('<H', len(data)) + data


def make_klm():
    """Wacky Wheels: tempo (delay units per second), version 1 and offset of the song; instruments of 11 bytes;
    song commands: 0x3c instrument, 0x2c volume, 0x1c note on with its frequency, 0x0c note off on channel c, 0xFD a
    delay of one byte, 0xFF the end. 80 delay units per second."""
    rate = 80
    instrument = bytes([MODULATOR[1], CARRIER[1], MODULATOR[2], CARRIER[2], MODULATOR[3], CARRIER[3],
                        MODULATOR[0], CARRIER[0], MODULATOR[4], CARRIER[4], 0x30 | FEEDBACK])
    song = bytearray([0x30, 0, 0x20, 127])
    for _, length, note in PIANO:
        fnum, block = opl_frequency(note)
        song += bytes([0x10, fnum & 0xFF, block << 2 | fnum >> 8, 0xFD, ticks(length, rate), 0x00])
    song += bytes([0xFD, ticks(STEPS - 12, rate), 0xFF])
    return struct.pack('<HBH', rate, 1, 5 + len(instrument)) + instrument + bytes(song)


def make_rsxx():
    """EA MUS: the first byte is the offset of the music, "rsxx}u" 16 bytes before it, then one track of MIDI
    events at 60 ticks per second, without a delay before its first event."""
    rate = 60
    start = 0x60
    head = bytearray(start)
    head[0] = start
    head[start - 0x10:start - 0x10 + 6] = b'rsxx}u'
    return bytes(head) + track(events(rate), ticks(STEPS, rate), first_delta=False)


# A drum of this project: a short tone, fast decay and release.
DRUM_MODULATOR = [0x01, 0x00, 0xF8, 0xF6, 0x00]
DRUM_CARRIER = [0x01, 0x00, 0xF8, 0xF6, 0x00]


def wopl_instrument(name, modulator, carrier, key=0):
    """A WOPL instrument of version 3: name, note offsets, velocity offset, detune, percussion key, flags (two
    operators), feedback and connection of the two voices, operators carrier 1, modulator 1, carrier 2, modulator
    2 (registers 0x20, 0x40, 0x60, 0x80, 0xE0), delays on and off."""
    head = name.encode('ascii').ljust(32, b'\x00') + struct.pack('>hhbbBBBB', 0, 0, 0, 0, key, 0, FEEDBACK, 0)
    operators = bytes(carrier) + bytes(modulator) + bytes(10)
    return head + operators + struct.pack('>HH', 0, 0)


def make_wopl():
    """WOPL bank of version 3: one melodic bank of 128 organs, one percussion bank of 128 drums played at C3."""
    header = b'WOPL3-BANK\x00' + struct.pack('<H', 3) + struct.pack('>HH', 1, 1) + bytes([0, 0])
    names = b'b3dgs melodic'.ljust(32, b'\x00') + bytes(2) + b'b3dgs drums'.ljust(32, b'\x00') + bytes(2)
    melodic = wopl_instrument('organ', MODULATOR, CARRIER) * 128
    drums = wopl_instrument('drum', DRUM_MODULATOR, DRUM_CARRIER, 48) * 128
    return header + names + melodic + drums


FILES = {
    'tone.mid': make_mid,
    'tone.rmi': make_rmi,
    'songs.xmi': make_xmi,
    'tone.mus': make_mus,
    'tone.hmp': make_hmp,
    'tone.hmi': make_hmi,
    'tone.gmf': make_gmf,
    'tone.cmf': make_cmf,
    'tone.imf': make_imf,
    'tone.klm': make_klm,
    'tone.rsxx.mus': make_rsxx,
    'organ.wopl': make_wopl,
}


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'src', 'test', 'resources', 'com', 'b3dgs',
                                                                   'adlmidi')
    os.makedirs(folder, exist_ok=True)
    for name, make in FILES.items():
        data = make()
        with open(os.path.join(folder, name), 'wb') as output:
            output.write(data)
        print('%s: %d bytes' % (name, len(data)))


if __name__ == '__main__':
    main()
