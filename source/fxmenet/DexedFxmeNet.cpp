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

#include "DexedFxmeNet.h"

#if DEXED_FXMENET

#include "PluginProcessor.h"
#include "parameter/Model.h"

namespace {

// Events, mirror -> source. The first byte is the kind, then the payload.
//   noteOn / noteOff: u8 MIDI channel (1..16), u8 note (0..127), f32 velocity (0..1)
enum EventKind : std::uint8_t { noteOnEvent = 1, noteOffEvent = 2 };

// The state is looked at 10 times a second in a mirror (see timerCallback()).
constexpr int stateSignatureHz = 10;

}  // namespace

//==============================================================================
DexedFxmeNet::DexedFxmeNet(DexedAudioProcessor &owner) : processor(owner) {
    // Telemetry, source -> mirror. The channel names are part of the protocol
    // between a source and a mirror of the same Dexed: do not rename them.
    auto &telemetry = bridge.telemetry();

    // The output VU meter: a float the audio thread writes and the editor reads
    // without any synchronisation, and so does this.
    telemetry.addScalar("vu", [this] { return processor.vuSignal; });

    // One level, one envelope position per operator, and the pitch envelope
    // position: what DexedAudioProcessorEditor::timerCallback() reads from
    // voiceStatus after peekVoiceStatus(). The server reads them the way the
    // editor does (from its message thread, which also prepares and releases
    // the plugin), once per value so that nothing is held between two reads.
    for (int i = 0; i < numOperators; ++i) {
        ampNames[(size_t) i] = "amp" + std::to_string(i);
        stepNames[(size_t) i] = "step" + std::to_string(i);

        telemetry.addScalar(ampNames[(size_t) i], [this, i] {
            processor.peekVoiceStatus();
            return (float) processor.voiceStatus.amp[i];
        });
        telemetry.addScalar(stepNames[(size_t) i], [this, i] {
            processor.peekVoiceStatus();
            return (float) processor.voiceStatus.ampStep[i];
        });
    }
    telemetry.addScalar("pitchStep", [this] {
        processor.peekVoiceStatus();
        return (float) processor.voiceStatus.pitchStep;
    });

    bridge.onEvent = [this](const std::uint8_t *data, std::size_t size) { handleEvent(data, size); };
}

DexedFxmeNet::~DexedFxmeNet() {
    if (mirrorActive) {
        stopTimer();
        processor.keyboardState.removeListener(this);
    }
}

//==============================================================================
void DexedFxmeNet::prepareToPlay() {
    // The role is set before prepareToPlay(), and prepared again when it changes.
    if (bridge.isMirror()) {
        if (!mirrorActive) {
            mirrorActive = true;
            processor.keyboardState.addListener(this);
            startTimerHz(stateSignatureHz);
        }
        lastSignature = stateSignature();
    } else if (mirrorActive) {
        mirrorActive = false;
        stopTimer();
        processor.keyboardState.removeListener(this);
    }
}

void DexedFxmeNet::readLevels(VoiceStatus &status, float &vu) const {
    const auto &telemetry = bridge.telemetry();

    for (int i = 0; i < numOperators; ++i) {
        status.amp[i] = (uint32_t) juce::jmax(0.0f, telemetry.scalar(ampNames[(size_t) i]));
        status.ampStep[i] = (char) juce::roundToInt(telemetry.scalar(stepNames[(size_t) i]));
    }
    status.pitchStep = (char) juce::roundToInt(telemetry.scalar("pitchStep"));
    vu = telemetry.scalar("vu");
}

//==============================================================================
// The keyboard. In a mirror the editor's keyboard changes the processor's
// keyboardState, which only an audio thread draining it into the MIDI input
// would turn into sound, and the mirror has none: the keys go to the source,
// which does the same with its own keyboardState.

void DexedFxmeNet::handleNoteOn(juce::MidiKeyboardState *, int channel, int note, float velocity) {
    postKey(noteOnEvent, channel, note, velocity);
}

void DexedFxmeNet::handleNoteOff(juce::MidiKeyboardState *, int channel, int note, float velocity) {
    postKey(noteOffEvent, channel, note, velocity);
}

// Only listened to in a mirror (prepareToPlay), on the message thread.
void DexedFxmeNet::postKey(std::uint8_t kind, int channel, int note, float velocity) {
    std::vector<std::uint8_t> event;
    fxme::net::ByteWriter writer(event);
    writer.u8(kind);
    writer.u8((std::uint8_t) channel);
    writer.u8((std::uint8_t) note);
    writer.f32(velocity);
    bridge.postEvent(event.data(), event.size());
}

// On the source, from a thread of the host (not the audio thread).
void DexedFxmeNet::handleEvent(const std::uint8_t *data, std::size_t size) {
    fxme::net::ByteReader reader(data, size);
    const auto kind = reader.u8();
    const int channel = juce::jlimit(1, 16, (int) reader.u8());
    const int note = reader.u8();
    const float velocity = juce::jlimit(0.0f, 1.0f, reader.f32());

    if (!reader.ok() || note > 127)
        return;

    // The same entry the editor's keyboard uses in a normal Dexed: processBlock()
    // drains keyboardState into the MIDI input.
    if (kind == noteOnEvent)
        processor.keyboardState.noteOn(channel, note, velocity);
    else if (kind == noteOffEvent)
        processor.keyboardState.noteOff(channel, note, velocity);
}

//==============================================================================
// State. The parameters (the voice, the controllers) travel by themselves.
// What the editor changes outside them is the cartridge, the program in it,
// the tuning and the MIDI CC mappings, and nothing says when: they are changed
// from many places (the editor, the cartridge manager, the store dialog). So
// the mirror looks at them ten times a second, and tells FxmeNet when they
// differ, which then sends the whole state (getStateInformation()) to the server.

juce::uint64 DexedFxmeNet::stateSignature() const {
    juce::uint64 hash = 1469598103934665603ULL;  // FNV-1a

    auto mix = [&hash](const void *data, size_t size) {
        auto bytes = static_cast<const std::uint8_t *>(data);
        for (size_t i = 0; i < size; ++i) {
            hash ^= bytes[i];
            hash *= 1099511628211ULL;
        }
    };
    auto mixString = [&mix](const juce::String &s) { mix(s.toRawUTF8(), s.getNumBytesAsUTF8()); };

    const int program = processor.getCurrentProgram();
    mix(&program, sizeof(program));
    mixString(processor.activeProgram.getName());  // the voice's name is not a parameter
    mix(processor.currentCart.getVoiceSysex(), SYSEX_SIZE);
    mix(processor.currentSCLData.data(), processor.currentSCLData.size());
    mix(processor.currentKBMData.data(), processor.currentKBMData.size());
    mixString(processor.parameters.rootVt.getChildWithName(IDs::profile)
                  .getChildWithName(IDs::midiCCMappings).toXmlString());
    return hash;
}

void DexedFxmeNet::timerCallback() {
    const auto signature = stateSignature();
    if (signature == lastSignature)
        return;

    lastSignature = signature;
    bridge.notifyStateChanged();
}

void DexedFxmeNet::stateReplaced() {
    // The state a mirror receives (the server's, when the editor opens) is no
    // edit of the user's: do not send it back.
    if (mirrorActive)
        lastSignature = stateSignature();
}

#endif  // DEXED_FXMENET
