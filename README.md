# voicechanger

Real-time voice conversion that appears as a normal microphone to every
application on the machine.

## Why the driver matters

Most voice changers are an application you route audio through, which means
every downstream program needs configuring and some refuse to cooperate at all.
This installs a virtual audio device instead, so Discord, OBS, a browser and a
game all just see another microphone in their dropdown and need no setup.

That integration is the interesting engineering here. The effects are the easy
part.

## Layout

| Path | What |
| --- | --- |
| `src/audio/` | Capture, playback, ring buffers, device enumeration |
| `src/dsp/` | Pitch and formant processing |
| `src/voice/` | Model inference and conversion |
| `src/ui/` | ImGui front end |
| `driver/` | Virtual audio device integration |

## Latency

The whole design is organised around keeping the capture-to-playback path short
enough that conversation stays natural. Anything above roughly 40 ms and people
start talking over each other.

## Build

```bash
cmake -B build -S .
cmake --build build --config Release
```

Model weights are not in this repository. See PUBLISH_CHECKLIST.md.
