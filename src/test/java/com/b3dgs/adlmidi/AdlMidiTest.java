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
package com.b3dgs.adlmidi;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

import org.junit.jupiter.api.Test;

/**
 * Test the decoder through the native library on the test music of tools/make-test-music.py: the same tune of one
 * second in each format, songs.xmi of two songs, and organ.wopl, a bank of this project.
 */
final class AdlMidiTest
{
    private static final int RATE = 44_100;
    /** The test music: file, format, frames of the first song at 44,100 Hz. */
    private static final Object[][] MUSICS =
    {
        {"tone.mid", "Standard MIDI File", 44_100L},
        {"tone.rmi", "RIFF MIDI", 44_100L},
        {"songs.xmi", "XMIDI", 44_100L},
        // 140 ticks at 257 ticks per 1,804,806 us.
        {"tone.mus", "DMX MUS", 43_357L},
        {"tone.hmp", "HMI HMP", 44_100L},
        {"tone.hmi", "HMI MIDI", 44_100L},
        {"tone.gmf", "General MIDI Format (GMF)", 44_100L},
        {"tone.cmf", "Creative Music File", 44_100L},
        // 700 ticks of 1,428 us.
        {"tone.imf", "id Software Music File", 44_082L},
        {"tone.klm", "Wacky Wheels KLM", 44_100L},
        {"tone.rsxx.mus", "EA MUS (RSXX)", 44_100L}
    };

    private static byte[] resource(String name) throws IOException
    {
        try (InputStream input = AdlMidiTest.class.getResourceAsStream(name))
        {
            final ByteArrayOutputStream output = new ByteArrayOutputStream();
            final byte[] buffer = new byte[4096];
            int read;
            while ((read = input.read(buffer)) >= 0)
            {
                output.write(buffer, 0, read);
            }
            return output.toByteArray();
        }
    }

    /** Reads the current song to its end by chunks of frames. */
    private static short[] readAll(AdlMidi music, int chunk) throws IOException
    {
        final short[] buffer = new short[chunk * AdlMidi.CHANNELS];
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        int read;
        while ((read = music.read(buffer, 0, chunk)) > 0)
        {
            for (int i = 0; i < read * AdlMidi.CHANNELS; i++)
            {
                bytes.write(buffer[i] & 0xFF);
                bytes.write(buffer[i] >> 8 & 0xFF);
            }
        }
        assertEquals(0, music.read(buffer, 0, chunk));
        final byte[] raw = bytes.toByteArray();
        final short[] samples = new short[raw.length / 2];
        for (int i = 0; i < samples.length; i++)
        {
            samples[i] = (short) (raw[i * 2] & 0xFF | raw[i * 2 + 1] << 8);
        }
        return samples;
    }

    private static int peak(short[] samples)
    {
        int peak = 0;
        for (final short sample : samples)
        {
            peak = Math.max(peak, Math.abs(sample));
        }
        return peak;
    }

    /**
     * The extensions are those of the formats of libADLMIDI.
     */
    @Test
    void testExtensions()
    {
        assertEquals(Arrays.asList("cmf", "gmf", "hmi", "hmp", "imf", "kar", "klm", "mid", "midi", "mus", "rmi", "smf",
                                   "wlf", "xmi"),
                     AdlMidi.getExtensions());
        assertThrows(UnsupportedOperationException.class, () -> AdlMidi.getExtensions().add("wav"));
    }

    /**
     * Test the version.
     */
    @Test
    void testVersion()
    {
        assertTrue(AdlMidi.getVersion().contains("libADLMIDI v1.6.2.1"), AdlMidi.getVersion());
    }

    /**
     * The embedded banks, without those of unclear license.
     */
    @Test
    void testBanks()
    {
        assertEquals(79, AdlMidi.getBanks());
        assertTrue(AdlMidi.getBankName(AdlMidi.BANK_DEFAULT).contains("Fat Man"));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.getBankName(-1));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.getBankName(AdlMidi.getBanks()));
    }

    /**
     * Every format plays its tune, as long as measured, with each emulator, the same again on a replay.
     *
     * @throws IOException If error.
     */
    @Test
    void testFormats() throws IOException
    {
        for (final Object[] entry : MUSICS)
        {
            final String file = (String) entry[0];
            final long frames = ((Long) entry[2]).longValue();
            for (int emulator = AdlMidi.EMULATOR_NUKED; emulator <= AdlMidi.EMULATOR_OPAL; emulator++)
            {
                try (AdlMidi music = AdlMidi.open("music/" + file, resource(file), RATE, emulator,
                                                  AdlMidi.BANK_DEFAULT))
                {
                    assertEquals(entry[1], music.getFormat(), file);
                    assertEquals(RATE, music.getRate());
                    assertEquals(emulator, music.getEmulator());
                    assertEquals(AdlMidi.BANK_DEFAULT, music.getBank());
                    assertEquals(frames, music.getFrames(1), file);
                    final short[] samples = readAll(music, 1000);
                    assertEquals(frames * AdlMidi.CHANNELS, samples.length, file);
                    assertTrue(peak(samples) > 100, file);

                    music.play(1);
                    assertArrayEquals(samples, readAll(music, 333), file);
                }
            }
        }
    }

    /**
     * The songs of an XMIDI file.
     *
     * @throws IOException If error.
     */
    @Test
    void testSongs() throws IOException
    {
        try (AdlMidi music = AdlMidi.open("songs.xmi", resource("songs.xmi"), RATE))
        {
            assertEquals(2, music.getSongs());
            assertEquals(22_050L, music.getFrames(2));
            final short[] first = readAll(music, 1000);
            music.play(2);
            assertEquals(44_100L, music.getFrames(1));
            final short[] second = readAll(music, 1000);
            assertEquals(22_050 * AdlMidi.CHANNELS, second.length);
            assertTrue(peak(second) > 100);
            assertFalse(Arrays.equals(first, second));
            assertThrows(IllegalArgumentException.class, () -> music.play(0));
            assertThrows(IllegalArgumentException.class, () -> music.play(3));
            assertThrows(IllegalArgumentException.class, () -> music.getFrames(3));
        }
    }

    /**
     * The instruments of an embedded bank or of a bank file.
     *
     * @throws IOException If error.
     */
    @Test
    void testBankFile() throws IOException
    {
        final byte[] tone = resource("tone.mid");
        final byte[] organ = resource("organ.wopl");
        final short[] fatMan;
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_DOSBOX, AdlMidi.BANK_DEFAULT))
        {
            fatMan = readAll(music, 1000);
        }
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_DOSBOX, 2))
        {
            assertEquals(2, music.getBank());
            final short[] hmi = readAll(music, 1000);
            assertTrue(peak(hmi) > 100);
            assertFalse(Arrays.equals(fatMan, hmi));
        }
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_DOSBOX, organ))
        {
            assertEquals(AdlMidi.BANK_FILE, music.getBank());
            final short[] samples = readAll(music, 1000);
            assertEquals(44_100 * AdlMidi.CHANNELS, samples.length);
            assertTrue(peak(samples) > 100);
            assertFalse(Arrays.equals(fatMan, samples));
        }
        final IOException truncated = assertThrows(IOException.class,
                                                   () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_DOSBOX,
                                                                      Arrays.copyOf(organ, organ.length - 1)));
        assertTrue(truncated.getMessage().contains("cannot load the bank"), truncated.getMessage());
        assertThrows(IOException.class, () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_DOSBOX, tone));
    }

    /**
     * Every cut of a music is refused, and so is a music of another extension or no music.
     *
     * @throws IOException If error.
     */
    @Test
    void testRefused() throws IOException
    {
        for (final Object[] entry : MUSICS)
        {
            final String file = (String) entry[0];
            final byte[] data = resource(file);
            for (int cut = 1; cut < data.length; cut++)
            {
                final byte[] truncated = Arrays.copyOf(data, cut);
                assertThrows(IOException.class,
                             () -> AdlMidi.open(file, truncated, RATE, AdlMidi.EMULATOR_OPAL, AdlMidi.BANK_DEFAULT),
                             file + " cut at " + cut);
            }
        }
        final byte[] tone = resource("tone.mid");
        final IOException other = assertThrows(IOException.class, () -> AdlMidi.open("tone.xmi", tone, RATE));
        assertTrue(other.getMessage().contains("another extension"), other.getMessage());
        assertThrows(IOException.class, () -> AdlMidi.open("tone.txt", tone, RATE));
        assertThrows(IOException.class, () -> AdlMidi.open("tone", tone, RATE));
        final byte[] text = "Not a sound, only text.".getBytes(StandardCharsets.US_ASCII);
        assertThrows(IOException.class, () -> AdlMidi.open("text.mid", text, RATE));
        assertThrows(IOException.class, () -> AdlMidi.open("text.imf", text, RATE));
        try (AdlMidi music = AdlMidi.open("folder/TONE.MID", tone, RATE))
        {
            assertEquals("Standard MIDI File", music.getFormat());
        }
    }

    /**
     * The arguments are checked.
     *
     * @throws IOException If error.
     */
    @Test
    void testArguments() throws IOException
    {
        final byte[] tone = resource("tone.mid");
        final char[] longName = new char[AdlMidi.MAX_NAME + 1];
        Arrays.fill(longName, 'a');
        assertThrows(NullPointerException.class, () -> AdlMidi.open(null, tone, RATE));
        assertThrows(NullPointerException.class, () -> AdlMidi.open("tone.mid", null, RATE));
        assertThrows(NullPointerException.class,
                     () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_NUKED, (byte[]) null));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open("", tone, RATE));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open(new String(longName), tone, RATE));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open("tone.mid", new byte[0], RATE));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open("tone.mid", tone, AdlMidi.RATE_MIN - 1));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open("tone.mid", tone, AdlMidi.RATE_MAX + 1));
        assertThrows(IllegalArgumentException.class, () -> AdlMidi.open("tone.mid", tone, RATE, -1, 0));
        assertThrows(IllegalArgumentException.class,
                     () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_OPAL + 1, 0));
        assertThrows(IllegalArgumentException.class,
                     () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_NUKED, AdlMidi.BANK_FILE));
        assertThrows(IllegalArgumentException.class,
                     () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_NUKED, AdlMidi.getBanks()));
        assertThrows(IllegalArgumentException.class,
                     () -> AdlMidi.open("tone.mid", tone, RATE, AdlMidi.EMULATOR_NUKED, new byte[0]));
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, AdlMidi.RATE_MIN))
        {
            assertEquals(AdlMidi.RATE_MIN, music.getRate());
            assertEquals(AdlMidi.RATE_MIN, music.getFrames(1));
        }
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, AdlMidi.RATE_MAX))
        {
            assertEquals(AdlMidi.RATE_MAX, music.getFrames(1));
        }
    }

    /**
     * Reading is bounded, a closed music refuses everything but closing.
     *
     * @throws IOException If error.
     */
    @Test
    void testClose() throws IOException
    {
        final AdlMidi music = AdlMidi.open("tone.mid", resource("tone.mid"), RATE);
        final short[] target = new short[8];
        assertThrows(IndexOutOfBoundsException.class, () -> music.read(target, 0, 5));
        assertThrows(IndexOutOfBoundsException.class, () -> music.read(target, -1, 1));
        assertThrows(IndexOutOfBoundsException.class, () -> music.read(target, 0, -1));
        assertThrows(IndexOutOfBoundsException.class, () -> music.read(target, 9, 0));
        assertThrows(NullPointerException.class, () -> music.read(null, 0, 1));
        assertEquals(4, music.read(target, 0, 4));
        assertEquals(0, music.read(target, 8, 0));
        assertFalse(music.isClosed());
        music.close();
        assertTrue(music.isClosed());
        music.close();
        assertThrows(IllegalStateException.class, () -> music.read(target, 0, 1));
        assertThrows(IllegalStateException.class, music::getSongs);
        assertThrows(IllegalStateException.class, music::getRate);
        assertThrows(IllegalStateException.class, music::getEmulator);
        assertThrows(IllegalStateException.class, music::getBank);
        assertThrows(IllegalStateException.class, music::getFormat);
        assertThrows(IllegalStateException.class, () -> music.play(1));
        assertThrows(IllegalStateException.class, () -> music.getFrames(1));
    }

    /**
     * Instances decode in parallel threads as alone.
     *
     * @throws Exception If error.
     */
    @Test
    void testConcurrent() throws Exception
    {
        final byte[] tone = resource("tone.mid");
        final short[] expected;
        try (AdlMidi music = AdlMidi.open("tone.mid", tone, RATE))
        {
            expected = readAll(music, 1000);
        }
        final ExecutorService executor = Executors.newFixedThreadPool(4);
        try
        {
            final List<Future<short[]>> results = new ArrayList<>();
            for (int i = 0; i < 8; i++)
            {
                results.add(executor.submit(() ->
                {
                    try (AdlMidi music = AdlMidi.open("tone.mid", tone, RATE))
                    {
                        return readAll(music, 500);
                    }
                }));
            }
            for (final Future<short[]> result : results)
            {
                assertArrayEquals(expected, result.get());
            }
        }
        finally
        {
            executor.shutdownNow();
        }
        assertNotEquals(0, peak(expected));
    }
}
