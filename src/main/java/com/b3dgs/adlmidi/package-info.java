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

/**
 * Java binding of the libADLMIDI decoder: {@link com.b3dgs.adlmidi.AdlMidi} decodes MIDI music (the formats of
 * libADLMIDI: MID, RMI, XMI, MUS, HMI, HMP, GMF, CMF, IMF, KLM) into 16-bit signed stereo PCM on an emulated OPL3
 * chip, through the native library of this project loaded by {@link com.b3dgs.adlmidi.AdlMidi#load()}.
 */
package com.b3dgs.adlmidi;
