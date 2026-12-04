# DOC ART STUDIO

DOC ART STUDIO is a personal Windows-first digital audio workstation project.

## Direction

The workflow and visual organization take strong inspiration from professional DAWs,
especially the Cubase family: project/arrange window, track inspector, lower-zone
MixConsole, audio and MIDI editing, automation, and VST3 plug-in hosting.

This is an independent implementation. It does not contain Cubase code or reuse
the earlier Claude implementation.

## Current milestone: 0.1.0 — interface foundation

This first milestone provides a JUCE desktop application shell with:
- A dark project/arrange workspace.
- Track lanes and a bar ruler.
- Add Audio and Add Instrument track controls.
- A lower-zone MixConsole layout that can be shown or hidden.
- A transport preview and zoom controls.

**Important:** the regions and mixer controls are currently visual placeholders.
There is not yet a working audio engine, recording, file import, plug-in hosting,
MIDI playback, or export. Those are subsequent development milestones.

## Build on Windows

Requirements:
- Visual Studio 2022 with the Desktop development with C++ workload.
- CMake 3.22 or newer.
- Git.
- An internet connection for the first configure, because CMake downloads JUCE 8.0.6.

From a Developer PowerShell in this folder:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The application executable will be produced in the build output directory.

## Planned milestones

1. **Interface foundation** — current.
2. **Audio engine** — device selection, audio I/O, playback, recording and monitoring.
3. **Project and media system** — create/open/save projects, import and arrange audio.
4. **MixConsole** — real channel routing, inserts, sends, EQ, meters and automation.
5. **VST3 hosting** — scan installed plug-ins, instantiate, display editor windows and save state.
6. **MIDI and instruments** — MIDI tracks, piano roll and instrument plug-ins.
7. **Editing and export** — non-destructive audio editing, fades, bounce and render.

## Licensing note

JUCE is used under its applicable licensing terms. Review the JUCE licence before
redistributing binaries or making the project public. This repository does not include
third-party commercial plug-ins; users must install and license their own plug-ins.
