# adlmidi

[![Build](https://github.com/b3dgs/adlmidi/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/b3dgs/adlmidi/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPL%20v3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

A small decoder of MIDI music to 16-bit stereo PCM on an emulated OPL3 chip (the FM synthesis of the AdLib and
Sound Blaster cards), built on [libADLMIDI](https://github.com/Wohlstand/libADLMIDI), for Java on desktop and
Android. It holds:

- the sources of libADLMIDI a decoder needs (the sequencer, the synthesizer, three OPL3 emulators, the embedded
  banks), pinned at one release;
- a C decoder API without any audio output and without file access
  ([`native/include/adlmidi_decoder.h`](native/include/adlmidi_decoder.h));
- its JNI binding, the Java class `com.b3dgs.adlmidi.AdlMidi`;
- the build of the native library for Linux (x64, arm64), macOS (universal), Windows (x64) and Android
  (arm64-v8a, armeabi-v7a, x86_64), published to Maven Central.

It reads every music format of libADLMIDI 1.6.2.1: Standard MIDI Files (MID, KAR, SMF) and their RIFF form (RMI),
XMIDI (XMI, several songs per file), DMX MUS (Doom) and EA MUS, HMI and HMP, GMF, Creative Music File (CMF), and the
raw OPL formats IMF (id Software, also WLF) and KLM (Wacky Wheels). It plays nothing itself: the caller sends the
PCM to its own audio output. [LionEngine](https://github.com/b3dgs/lionengine) uses it through its
`lionengine-audio-codec-adlmidi` module.

Version 2.0.0 replaces the 1.x line of this repository, a 2018 fork of libADLMIDI with a PortAudio player.

## Use

Maven coordinates: `com.b3dgs:adlmidi` (Java 11 or later), plus the native library of each target platform:

| Platform | Classifier |
|---|---|
| Linux x64 (glibc 2.28 or later) | `natives-linux` |
| Linux arm64 (glibc 2.28 or later) | `natives-linux-arm64` |
| macOS 11 or later (x64 and arm64) | `natives-macos` |
| Windows 10 or later, x64 (Universal C Runtime) | `natives-windows` |
| Android (API 26 or later) | `android`, type `aar` (holds the Java classes too) |

```xml
<dependency>
    <groupId>com.b3dgs</groupId>
    <artifactId>adlmidi</artifactId>
    <version>2.0.0</version>
</dependency>
<dependency>
    <groupId>com.b3dgs</groupId>
    <artifactId>adlmidi</artifactId>
    <version>2.0.0</version>
    <classifier>natives-linux</classifier>
    <scope>runtime</scope>
</dependency>
```

```groovy
// Android (Gradle)
implementation 'com.b3dgs:adlmidi:2.0.0:android@aar'
```

On desktop the library is extracted from the natives JAR once, to
`${java.io.tmpdir}/b3dgs-adlmidi-<version>-<platform>/`. The system property `com.b3dgs.adlmidi.library` gives the
path of a library to load instead. On Android the AAR puts it in the APK and `System.loadLibrary` loads it.

```java
byte[] data = Files.readAllBytes(Path.of("music.mid"));
try (AdlMidi music = AdlMidi.open("music.mid", data, 44100))   // the extension must be one of the format
{
    music.play(1);                                             // songs are 1 to getSongs()
    short[] pcm = new short[1024 * AdlMidi.CHANNELS];
    int frames;
    while ((frames = music.read(pcm, 0, 1024)) > 0)
    {
        // pcm holds frames * 2 samples, interleaved left and right
    }
}
```

- `open(name, data, rate)` reads the music from memory; the rate is 8000 to 96000 Hz. The format is detected from
  the bytes, as libADLMIDI does, and must be one of the formats of the extension of the name (`getExtensions()`):
  `mid`, `midi`, `kar`, `smf` and `rmi` take a Standard MIDI File or an RMI file, `mus` a DMX or an EA MUS,
  `hmi` and `hmp` an HMI or an HMP file, `imf` and `wlf` an IMF file; the others one format each.
- A truncated file is refused with an `IOException`, where libADLMIDI alone would play a shorter music: a chunk or
  a track that goes past the end of the file, or a track that reaches the end of the file before its end event (in
  the formats that have one). An IMF file of type 0 holds no length: a cut at a record boundary is not seen.
- `open(name, data, rate, emulator, bank)` chooses the emulator and the embedded bank of instruments:
  `EMULATOR_NUKED` (Nuked OPL3 1.8, the default: the most accurate, about 3 % of a desktop core at 44,100 Hz),
  `EMULATOR_DOSBOX` (DOSBox, the lightest, about 0.2 %) or `EMULATOR_OPAL` (Opal, about 1.3 %); the bank is one
  of the `getBanks()` embedded banks, `getBankName(bank)` names it, `BANK_DEFAULT` (0) is the AIL Fat Man set.
- `open(name, data, rate, emulator, bankFile)` takes the instruments from a bank file in the WOPL format of
  libADLMIDI (made with the [OPL3 Bank Editor](https://github.com/Wohlstand/OPL3BankEditor)).
- The first song is playing after opening. `play(song)` starts a song from its beginning on a fresh chip: the same
  samples on every play. An XMIDI file holds `getSongs()` songs; the other formats one.
- `read` returns fewer frames than asked only at the end of the song, then 0: at its end event (its loop points
  are ignored and nothing is played after it, the caller loops), or after `MAX_LENGTH`, 10 minutes. It throws
  `IOException` on a player failure.
- `getFrames(song)` gives the length of one play in frames, by running the sequencer without sound.
- The synthesizer runs with the settings of libADLMIDI: two chips, the four-operator channels the bank asks for,
  the volume model of the bank.
- An instance is not thread safe; distinct instances can decode in parallel.

The C API is the same (`adlmidi_decoder_open`, `_play`, `_read`, `_frames`, `_close`, `_extensions`, `_banks`,
...) for use without Java.

## Build

Needs CMake 3.16, a C99 and C++11 compiler and a JDK (for `jni.h`); Maven 3.9 and JDK 17 or later for the Java part.

```sh
scripts/build-native.sh natives/linux-x64                      # build/libadlmidi.so, runs the C test
mvn -B verify                                                   # Java tests on build/libadlmidi.so
```

- Options: `-DADLMIDI_JNI=OFF` (C library only), `-DADLMIDI_TESTS=OFF`.
- Android: add `-DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=<abi>
  -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static`.
- On macOS use `mvn -B verify -Pmacos`, on Windows `-Pwindows`, or give `-Dadlmidi.library=<path>`.
- `mvn -B package -Pnatives -Dnatives.dir=<folder>` packages the natives JARs, the AAR and the native sources
  from `<folder>/linux-x64/`, `linux-arm64/`, `macos/`, `windows-x64/` and `android/<abi>/`, as CI lays them out.
- The C++ runtime is linked statically everywhere but macOS: the library needs only the C and math libraries.

The test music (`src/test/resources/com/b3dgs/adlmidi`) is written by `tools/make-test-music.py`: one tune of this
project in every format, and a WOPL bank of its own instruments. No third-party music file is part of the
repository.

## Update libADLMIDI

The sources under [`third_party/libadlmidi`](third_party/libadlmidi) are the files of one release, unchanged, listed
by [`scripts/import-libadlmidi.sh`](scripts/import-libadlmidi.sh); its `REVISION` file holds the tag and its commit.
To move to another release (needs git):

```sh
scripts/import-libadlmidi.sh v<version>
```

Then build, run both test suites, and check what the release changed in the formats: the decoder detects the
formats and checks their structure in [`native/src/adlmidi_formats.cpp`](native/src/adlmidi_formats.cpp), as the
parsers of libADLMIDI read them.

libADLMIDI does not accept contributions written by AI agents: a defect found there is reported to the maintainer
of this repository, who reports it upstream.

## Quality

[`.github/workflows/sonar.yml`](.github/workflows/sonar.yml) builds the library, runs both test suites and sends the
Java binding, the C API and the decoder to [SonarCloud](https://sonarcloud.io/project/overview?id=b3dgs_adlmidi)
(settings in [`sonar-project.properties`](sonar-project.properties)). The imported code under `third_party/` is
excluded. Coverage comes from JaCoCo (`mvn -B verify -Pcoverage`, Java) and gcov through gcovr (C and C++, from the C test and
the Java tests running on a library built with `--coverage`). It needs the `SONAR_TOKEN` secret of the b3dgs organization; without it the analysis is skipped. The
SonarCloud project must not use "Automatic Analysis", which does not read C and C++.

## Release

CI builds every platform on each push and pull request. A push to `main` publishes a snapshot, a tag `vX.Y.Z`
publishes that release, both to Maven Central and signed. The secrets, shared by the b3dgs organization, are
`MAVEN_USERNAME` and `MAVEN_PASSWORD` (a Central Portal token), `GPG_B64` (the signing key) and `GPG_PASSPHRASE`.
Without them CI only builds.

## License

GPL-3.0-or-later. libADLMIDI (Vitaly Novichkov and its other authors, see
[`third_party/libadlmidi/AUTHORS`](third_party/libadlmidi/AUTHORS)) is licensed in its parts under the GPL-3.0-or-later
(the synthesizer), the LGPL-2.1-or-later (Nuked OPL3 and the chip interfaces), the GPL-2.0-or-later (DOSBox and
Nuked OPL2 Lite), the MIT license (the sequencer, the WOPL reader, the OPL models), the LGPL-2.0-or-later (the XMIDI
converter) and the Boost Software License 1.0 (`pl_list`); Opal is in the public domain. See
[`third_party/libadlmidi/README.md`](third_party/libadlmidi/README.md), "License".

The embedded banks are those of libADLMIDI without its "grey zone" banks, whose origin libADLMIDI lists as unclear:
`inst_db_no_grey.cpp` replaces them by the Fat Man set at the same numbers. The notices libADLMIDI holds for its
banks are in [`third_party/libadlmidi/fm_banks`](third_party/libadlmidi/fm_banks): the default bank, the Fat Man
set, is under the MIT license.
