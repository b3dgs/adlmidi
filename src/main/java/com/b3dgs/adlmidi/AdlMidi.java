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

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Objects;

/**
 * A MIDI music decoded to 16-bit signed stereo PCM, interleaved left then right, on an emulated OPL3 chip.
 * <p>
 * A music is opened from the bytes of its file and its name with {@link #open(String, byte[], int)}: the format is
 * detected from the bytes and must be one of the formats of the extension of the name (see {@link #getExtensions()}).
 * A truncated file is refused. The instruments come from a bank: an embedded bank of libADLMIDI, chosen by its number
 * ({@link #getBanks()}, {@link #getBankName(int)}), or a WOPL bank file given by the caller. The first song is playing
 * after opening; {@link #play(int)} starts another one (an XMIDI file holds several songs), and
 * {@link #read(short[], int, int)} gives its frames until its end event (its loop points are ignored), or after
 * {@link #MAX_LENGTH} milliseconds. The decoder opens no sound device: the caller plays the PCM.
 * </p>
 * <p>
 * One instance is used by one thread at a time; different instances may be used by different threads. An instance
 * holds native memory until {@link #close()}.
 * </p>
 * <p>
 * The native library is loaded on the first opening, see {@link #load()}.
 * </p>
 *
 * @since 2.0.0
 */
public final class AdlMidi implements AutoCloseable
{
    /** Interleaved channels of a frame: left then right. */
    public static final int CHANNELS = 2;
    /** Lowest output rate in Hz. */
    public static final int RATE_MIN = 8000;
    /** Highest output rate in Hz. */
    public static final int RATE_MAX = 96000;
    /** Nuked OPL3 emulator (1.8): the most accurate, the most expensive. */
    public static final int EMULATOR_NUKED = 0;
    /** DOSBox OPL3 emulator: the lightest, less accurate. */
    public static final int EMULATOR_DOSBOX = 1;
    /** Opal OPL3 emulator (of Reality AdLib Tracker): between the two others in cost. */
    public static final int EMULATOR_OPAL = 2;
    /** The bank of the embedded instruments played by default: the AIL Fat Man set. */
    public static final int BANK_DEFAULT = 0;
    /** The bank of a music whose instruments come from a bank file, as {@link #getBank()} gives it. */
    public static final int BANK_FILE = -1;
    /** Longest play of a song in milliseconds: a song that has not ended by then ends there. */
    public static final int MAX_LENGTH = 600_000;
    /** Longest file name, in bytes of its UTF-8 encoding. */
    public static final int MAX_NAME = 255;

    /**
     * Loads the native library, once. Called by the opening; calling it first only moves the loading earlier.
     * <p>
     * Where the library comes from, in this order: the file named by the system property
     * {@value NativeLibrary#PROPERTY_PATH}; on Android, the library {@code adlmidi} of the application (from the AAR);
     * else the natives JAR of the running system on the class path, written to the temporary directory: to a new folder
     * of the user alone on Linux and macOS, deleted once the library is loaded, and once to a folder named after the
     * version on Windows.
     * </p>
     *
     * @throws UnsatisfiedLinkError if no library matches the running system.
     */
    public static void load()
    {
        NativeLibrary.load();
    }

    /**
     * Gives the version of the native library and of the libADLMIDI release it is built from.
     *
     * @return The version text.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static String getVersion()
    {
        load();
        return nativeVersion();
    }

    /**
     * Gives the file extensions of the formats the decoder plays, as it recognizes them in the name given to
     * {@link #open(String, byte[], int)}.
     *
     * @return The extensions in lowercase, without their dot, sorted (unmodifiable).
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static List<String> getExtensions()
    {
        load();
        return Collections.unmodifiableList(Arrays.asList(nativeExtensions().split(" ")));
    }

    /**
     * Gives the number of embedded banks.
     *
     * @return The number of banks, from 1.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static int getBanks()
    {
        load();
        return nativeBanks();
    }

    /**
     * Gives the name of an embedded bank (for example {@code AIL (The Fat Man 2op set, default AIL)}).
     *
     * @param bank The bank, from 0 to {@link #getBanks()} - 1.
     * @return The name.
     * @throws IllegalArgumentException If the bank is out of range.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static String getBankName(int bank)
    {
        checkBank(bank);
        return nativeBankName(bank);
    }

    /**
     * Opens a music with the instruments of {@link #BANK_DEFAULT} and the {@link #EMULATOR_NUKED} emulator, and starts
     * its first song.
     *
     * @param name The file name of the music with its extension, a folder before it ignored (must not be
     *            <code>null</code>).
     * @param data The bytes of the music (copied, must not be <code>null</code>).
     * @param rate The output rate in Hz, from {@link #RATE_MIN} to {@link #RATE_MAX}.
     * @return The open music.
     * @throws IOException If the data is not a music of the extension of its name, or it is truncated.
     * @throws IllegalArgumentException If an argument is out of range or the data is empty.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static AdlMidi open(String name, byte[] data, int rate) throws IOException
    {
        return open(name, data, rate, EMULATOR_NUKED, BANK_DEFAULT);
    }

    /**
     * Opens a music with the instruments of an embedded bank and starts its first song.
     *
     * @param name The file name of the music with its extension, a folder before it ignored (must not be
     *            <code>null</code>).
     * @param data The bytes of the music (copied, must not be <code>null</code>).
     * @param rate The output rate in Hz, from {@link #RATE_MIN} to {@link #RATE_MAX}.
     * @param emulator {@link #EMULATOR_NUKED}, {@link #EMULATOR_DOSBOX} or {@link #EMULATOR_OPAL}.
     * @param bank The embedded bank, from 0 to {@link #getBanks()} - 1.
     * @return The open music.
     * @throws IOException If the data is not a music of the extension of its name, or it is truncated.
     * @throws IllegalArgumentException If an argument is out of range or the data is empty.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static AdlMidi open(String name, byte[] data, int rate, int emulator, int bank) throws IOException
    {
        checkMusic(name, data, rate, emulator);
        checkBank(bank);
        return new AdlMidi(nativeOpen(name, data, bank, null, rate, emulator));
    }

    /**
     * Opens a music with the instruments of a bank file and starts its first song.
     *
     * @param name The file name of the music with its extension, a folder before it ignored (must not be
     *            <code>null</code>).
     * @param data The bytes of the music (copied, must not be <code>null</code>).
     * @param rate The output rate in Hz, from {@link #RATE_MIN} to {@link #RATE_MAX}.
     * @param emulator {@link #EMULATOR_NUKED}, {@link #EMULATOR_DOSBOX} or {@link #EMULATOR_OPAL}.
     * @param bankFile The bytes of a WOPL bank file (copied, must not be <code>null</code>).
     * @return The open music.
     * @throws IOException If the data is not a music of the extension of its name, it is truncated, or the bank file
     *             is not a WOPL bank.
     * @throws IllegalArgumentException If an argument is out of range or a file is empty.
     * @throws UnsatisfiedLinkError If the native library cannot be loaded.
     */
    public static AdlMidi open(String name, byte[] data, int rate, int emulator, byte[] bankFile) throws IOException
    {
        checkMusic(name, data, rate, emulator);
        Objects.requireNonNull(bankFile, "bankFile");
        if (bankFile.length == 0)
        {
            throw new IllegalArgumentException("empty bank file");
        }
        load();
        return new AdlMidi(nativeOpen(name, data, BANK_FILE, bankFile, rate, emulator));
    }

    private static void checkMusic(String name, byte[] data, int rate, int emulator)
    {
        Objects.requireNonNull(name, "name");
        Objects.requireNonNull(data, "data");
        final int length = name.getBytes(StandardCharsets.UTF_8).length;
        if (length < 1 || length > MAX_NAME)
        {
            throw new IllegalArgumentException("file name length " + length + " out of [1, " + MAX_NAME + "]");
        }
        if (data.length == 0)
        {
            throw new IllegalArgumentException("empty music: " + name);
        }
        if (rate < RATE_MIN || rate > RATE_MAX)
        {
            throw new IllegalArgumentException("rate " + rate + " out of [" + RATE_MIN + ", " + RATE_MAX + "]");
        }
        if (emulator < EMULATOR_NUKED || emulator > EMULATOR_OPAL)
        {
            throw new IllegalArgumentException("unknown emulator " + emulator);
        }
    }

    private static void checkBank(int bank)
    {
        final int banks = getBanks();
        if (bank < 0 || bank >= banks)
        {
            throw new IllegalArgumentException("bank " + bank + " out of [0, " + (banks - 1) + "]");
        }
    }

    private static native long nativeOpen(String name, byte[] data, int bank, byte[] bankFile, int rate, int emulator)
            throws IOException;

    private static native int nativeSongs(long handle);

    private static native int nativeRate(long handle);

    private static native int nativeEmulator(long handle);

    private static native int nativeBank(long handle);

    private static native String nativeFormat(long handle);

    private static native void nativePlay(long handle, int song) throws IOException;

    private static native int nativeRead(long handle, short[] target, int offset, int frames) throws IOException;

    private static native long nativeFrames(long handle, int song) throws IOException;

    private static native void nativeClose(long handle);

    private static native String nativeExtensions();

    private static native int nativeBanks();

    private static native String nativeBankName(int bank);

    private static native String nativeVersion();

    /** Native decoder, 0 once closed. */
    private long handle;

    private AdlMidi(long handle)
    {
        this.handle = handle;
    }

    /**
     * Gives the number of songs: the songs of an XMIDI file, 1 for the other formats.
     *
     * @return The number of songs, from 1.
     * @throws IllegalStateException If closed.
     */
    public int getSongs()
    {
        return nativeSongs(check());
    }

    /**
     * Gives the output rate.
     *
     * @return The rate in Hz.
     * @throws IllegalStateException If closed.
     */
    public int getRate()
    {
        return nativeRate(check());
    }

    /**
     * Gives the emulator.
     *
     * @return {@link #EMULATOR_NUKED}, {@link #EMULATOR_DOSBOX} or {@link #EMULATOR_OPAL}.
     * @throws IllegalStateException If closed.
     */
    public int getEmulator()
    {
        return nativeEmulator(check());
    }

    /**
     * Gives the bank of the instruments.
     *
     * @return The embedded bank, or {@link #BANK_FILE} for a bank file.
     * @throws IllegalStateException If closed.
     */
    public int getBank()
    {
        return nativeBank(check());
    }

    /**
     * Gives the format of the music (for example {@code Standard MIDI File}).
     *
     * @return The format.
     * @throws IllegalStateException If closed.
     */
    public String getFormat()
    {
        return nativeFormat(check());
    }

    /**
     * Gives the length of one play of a song, as {@link #read(short[], int, int)} gives it, by running its sequencer
     * without sound. The current song and its position are not changed.
     *
     * @param song The song, from 1 to {@link #getSongs()}.
     * @return The length in frames at the output rate, at most {@link #MAX_LENGTH} milliseconds.
     * @throws IOException If the player fails.
     * @throws IllegalArgumentException If the song is out of range.
     * @throws IllegalStateException If closed.
     */
    public long getFrames(int song) throws IOException
    {
        return nativeFrames(checkSong(song), song);
    }

    /**
     * Starts a song from its beginning, on a fresh chip; reading then gives this song only, once, and ends with it.
     *
     * @param song The song, from 1 to {@link #getSongs()}.
     * @throws IOException If the player cannot start the song.
     * @throws IllegalArgumentException If the song is out of range.
     * @throws IllegalStateException If closed.
     */
    public void play(int song) throws IOException
    {
        nativePlay(checkSong(song), song);
    }

    /**
     * Decodes the next frames of the current song.
     *
     * @param target The target, {@link #CHANNELS} samples per frame, interleaved (must not be <code>null</code>).
     * @param offset The first sample written in the target.
     * @param frames The number of frames wanted.
     * @return The number of frames written: fewer than wanted only at the end of the song, 0 after it.
     * @throws IOException If the player fails.
     * @throws IndexOutOfBoundsException If the frames do not fit in the target from the offset.
     * @throws IllegalStateException If closed.
     */
    public int read(short[] target, int offset, int frames) throws IOException
    {
        Objects.requireNonNull(target, "target");
        if (offset < 0 || frames < 0 || offset > target.length || frames > (target.length - offset) / CHANNELS)
        {
            throw new IndexOutOfBoundsException("offset " + offset + ", frames " + frames + ", length "
                                                + target.length);
        }
        return nativeRead(check(), target, offset, frames);
    }

    /**
     * Tells if this music is closed.
     *
     * @return <code>true</code> once {@link #close()} has been called.
     */
    public boolean isClosed()
    {
        return handle == 0L;
    }

    /**
     * Releases the native decoder. Closing again does nothing.
     */
    @Override
    public void close()
    {
        if (handle != 0L)
        {
            nativeClose(handle);
            handle = 0L;
        }
    }

    private long checkSong(int song)
    {
        final long current = check();
        final int songs = nativeSongs(current);
        if (song < 1 || song > songs)
        {
            throw new IllegalArgumentException("song " + song + " out of [1, " + songs + "]");
        }
        return current;
    }

    private long check()
    {
        if (handle == 0L)
        {
            throw new IllegalStateException("closed");
        }
        return handle;
    }
}
