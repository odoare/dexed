FxmeNet support (optional)
==========================

[FxmeNet](https://github.com/odoare/FxmeNet) runs the audio of VST3 plugins on a server on the local
network while their editors stay in the DAW. This is useful to move a heavy session's synths and effects off the
DAW's computer, or to share one server between several musicians.

A plugin works under FxmeNet as it is, with generic controls. It can also be made *FxmeNet-aware*, so that
FxmeNet shows its own editor, which is what this change does for Dexed.

Dexed's basic functions already work under FxmeNet without this change: it plays on the server, and
its parameters (the voice, the controllers, the effects) can be edited and automated from the DAW.
What this change adds is what the editor needs beyond the parameters: the operator meters and the
VU meter, the on-screen keyboard, and the cartridge, program, tuning and MIDI CC mappings reaching
the server.

The support is **off by default**: nothing changes for a normal build, no source of FxmeNet is
downloaded and no code of it runs.

Building
--------

```
~/dexed/build $ cmake .. -DDEXED_FXMENET=ON
~/dexed/build $ cmake --build . --target Dexed_VST3
```

* The VST3 format is needed: FxmeNet only hosts VST3 plugins (`DEXED_SKIP_VST3` must stay off).
* CMake 3.18 or later. The option belongs to the CMake build only, not to the Projucer project.
* Only the headers of [FxmeTools](https://github.com/odoare/FxmeTools) are used. CMake fetches them at
  the pinned commit (no submodule: the sources are populated, nothing of FxmeTools is built). To use a
  checkout of your own, pass `-DFETCHCONTENT_SOURCE_DIR_FXMETOOLS=/path/to/FxmeTools`.

How FxmeNet sees Dexed
----------------------

FxmeNet loads the plugin twice, in two roles: the *source*, on the server, which plays, and the
*mirror*, in the DAW, which shows the editor and is never given audio to process. The parameters
(all of the voice, the controllers, the effects) already travel between the two. What does not travel
by itself is whatever the editor reads from the processor or changes outside the parameters. For
Dexed that is:

### Levels, source to mirror (telemetry)

The editor's timer reads the six operator levels and envelope positions, the pitch envelope position
and the output VU meter from the processor (`peekVoiceStatus()`, `voiceStatus`, `vuSignal`). The
server sends them back, about 30 times a second while the editor is open:

| Channel | Content |
| --- | --- |
| `amp0` … `amp5` | `VoiceStatus::amp[i]`, the level of operator *i* (the editor's bar) |
| `step0` … `step5` | `VoiceStatus::ampStep[i]`, its envelope stage (the editor's envelope cursor) |
| `pitchStep` | `VoiceStatus::pitchStep`, the pitch envelope stage |
| `vu` | `vuSignal`, the output VU meter |

In a mirror `peekVoiceStatus()` fills `voiceStatus` and `vuSignal` from these channels instead of
looking at voices that never play, so the editor is unchanged.

The channel names are the protocol between a source and a mirror of the same Dexed version: they
should not be renamed.

### The keyboard, mirror to source (events)

The editor's keyboard changes `keyboardState`, which only the audio thread would turn into sound
(`processBlock()` drains it into the MIDI input). The mirror has no audio thread, so while it is a
mirror, Dexed listens to `keyboardState` and sends each key down and key up to the source, which
applies it to its own `keyboardState`. The events are small, and reach the server within about
20 ms.

| Kind | Payload |
| --- | --- |
| `1` note on | MIDI channel (u8, 1 to 16), note (u8), velocity (f32, 0 to 1) |
| `2` note off | the same |

The listener only exists in a mirror (it is installed in `prepareToPlay()`, when FxmeNet has set the
role): in a normal run Dexed registers nothing on `keyboardState`.

### What the editor changes outside the parameters, mirror to source (state)

These are not parameters, and are only saved in the state (`getStateInformation()`): the cartridge,
the selected program in it, the voice name, the tuning (the `.scl` and `.kbm` data) and the MIDI CC
mappings. They are changed from several places (the main window, the cartridge manager, the store
dialog, the parameters dialog, the controls' context menus), and nothing is told when they change. So in a mirror, a timer looks
ten times a second at a hash of these, and tells FxmeNet when it moved. FxmeNet then sends the whole
state to the server, which applies it with `setStateInformation()`, as a host loading a project does.

A state a mirror receives itself (the server's, when its editor opens) is not sent back:
`setStateInformation()` takes the new reference.

Nothing is polled in a normal run: the timer is only started in a mirror.

What changed in the existing code
---------------------------------

All of it is between `#if DEXED_FXMENET` and `#endif`; new code is in `source/fxmenet/`.

| File | Change |
| --- | --- |
| `source/fxmenet/DexedFxmeNet.{h,cpp}` | new: the bridge, the telemetry, the events and the state check |
| `source/CMakeLists.txt` | the `DEXED_FXMENET` option; fetches FxmeTools, adds the new source file, the include paths and the definition |
| `source/PluginProcessor.h` | declares `getVST3ClientExtensions()` and owns a `DexedFxmeNet` |
| `source/PluginProcessor.cpp` | creates it; calls it at the end of `prepareToPlay()`; `peekVoiceStatus()` reads the server's levels in a mirror; `getVST3ClientExtensions()` hands the bridge to the VST3 wrapper |
| `source/parameter/State.cpp` | one call at the end of `setStateInformation()` |

Limits
------

* The keyboard of a mirror lights only the keys played on it. Notes that reach the server by MIDI are
  not shown there.
* A program change that reaches the server by MIDI moves the parameters, which a mirror follows, but not
  the selected program in the mirror's list until its editor is opened again.
* The sysex MIDI ports and channel, the zoom and the keyboard display are settings of each machine
  (`Dexed.xml`): the server has its own, and a sysex output goes to the server's MIDI interface.
* A key released while the connection to the server is down leaves its note sounding on the server until
  that key is played again.

Testing
-------

FxmeNet's `FxmeNetLoopback` tool loads a plugin as a source and as a mirror in one process and
connects them, without a network:

```
FxmeNetLoopback ~/.vst3/Dexed.vst3
```

The operator bars, their envelope cursors and the VU meter of the mirror's editor must follow what the
source plays (play a note on the keyboard of the mirror: it must sound, and the bars move). Under
FxmeNet itself, also load a cartridge and select programs in the mirror's editor, and save the project:
the program must come back.

Licensing
---------

FxmeTools is only fetched, and only when the option is on. Its FxmeNet bridge (`NetBridge.h`) is
AGPL-3.0-or-later (a commercial licence is also offered); the JUCE-free headers it builds on are
LGPL-3.0-or-later. A Dexed built with `DEXED_FXMENET=ON` combines them with Dexed's GPL v3 code; a
build without the option contains none of it.
