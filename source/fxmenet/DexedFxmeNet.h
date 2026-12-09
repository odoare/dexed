/**
 *
 * Copyright (c) 2026 Olivier Doaré
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 *
 */

// Optional FxmeNet support, compiled only with -DDEXED_FXMENET=ON.
// How it works, what it does and what it leaves out: doc/FxmeNet.md.

#pragma once

#if DEXED_FXMENET

#include <FxmeTools/net/NetBridge.h>

#include <array>
#include <string>

class DexedAudioProcessor;
struct VoiceStatus;   // msfa/dx7note.h

/**
 * FxmeNet runs a plugin's audio on a server while its editor stays in the DAW.
 * It loads the same plugin twice: a "source" on the server, which plays, and a
 * "mirror" in the DAW, which shows the editor and never processes audio.
 * Parameters already travel between the two. This class carries the rest:
 *
 *  - source -> mirror, as telemetry: the six operator levels, the six envelope
 *    positions, the pitch envelope position and the output VU meter, which the
 *    editor reads from the processor;
 *  - mirror -> source, as events: the keys played on the editor's keyboard;
 *  - mirror -> source, as state: what the editor changes that is not a
 *    parameter (the program in the cartridge, the cartridge itself, the
 *    tuning, the MIDI CC mappings).
 *
 * Outside FxmeNet nothing of this runs: the bridge stays in its "local" role,
 * answers nobody, and no listener or timer is installed.
 */
class DexedFxmeNet : private juce::MidiKeyboardState::Listener,
                     private juce::Timer {
public:
    explicit DexedFxmeNet(DexedAudioProcessor &owner);
    ~DexedFxmeNet() override;

    /** What AudioProcessor::getVST3ClientExtensions() returns: how FxmeNet finds the bridge. */
    juce::VST3ClientExtensions *getVST3ClientExtensions() noexcept { return &bridge; }

    /** To be called at the end of prepareToPlay(): FxmeNet sets the role before it. */
    void prepareToPlay();

    /** True in the DAW's copy under FxmeNet, which never processes audio. */
    bool isMirror() const noexcept { return bridge.isMirror(); }

    /** Mirror only: the levels the server last sent, in the form the editor reads them. */
    void readLevels(VoiceStatus &status, float &vu) const;

    /** To be called when a state was just applied (setStateInformation): it is not an edit to report back. */
    void stateReplaced();

private:
    static constexpr int numOperators = 6;

    void handleNoteOn(juce::MidiKeyboardState *, int channel, int note, float velocity) override;
    void handleNoteOff(juce::MidiKeyboardState *, int channel, int note, float velocity) override;
    void timerCallback() override;

    void postKey(std::uint8_t kind, int channel, int note, float velocity);
    void handleEvent(const std::uint8_t *data, std::size_t size);
    juce::uint64 stateSignature() const;

    DexedAudioProcessor &processor;
    fxme::net::NetBridge bridge;

    std::array<std::string, numOperators> ampNames, stepNames;

    bool mirrorActive = false;       // the keyboard listener and the timer are installed
    juce::uint64 lastSignature = 0;  // of the state the mirror last reported or received
};

#endif  // DEXED_FXMENET
