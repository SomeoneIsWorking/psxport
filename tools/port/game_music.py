"""Records a game's own music for its trailer (plan 0294): the sound of a level nobody plays, or of the title screen, and the beat to cut on.

    uv run --no-project --with numpy python tools/port/game_music.py EXE DISC OUT.wav [--warp "warp 1"] [--seconds 80]
        [--skip cross] [--set PSXPORT_SPIDER2_EFFECTS_VOLUME=0 ...] [--port 6191]

The effects are turned off through the title's own settings (--set: an environment variable, or in lower case a line of the settings
file). The recording starts at the warp; --skip is the button tapped until the level stands. A picture every 5 seconds says what is on the screen at that second of the recording. It prints the loudness of every second, so a loading gap or a voice shows, and the tempo with the time of its
first beat for `bpm` and `music_from` of trailer_shots.json. The track is raised to a peak of -1 dBFS.
"""

import argparse
import time
import wave
from pathlib import Path

import numpy as np

from film import FPS, Film

HOP = 0.01  # seconds of one loudness step


def seconds(path: Path) -> float:
    """The length of a recording still being written."""
    return max(path.stat().st_size - 44, 0) / (44100 * 4)


def samples(path: Path) -> tuple[np.ndarray, int]:
    with wave.open(str(path)) as sound:
        data = np.frombuffer(sound.readframes(sound.getnframes()), dtype="<i2")
        return data.reshape(-1, sound.getnchannels()).astype(float), sound.getframerate()


def beat(track: np.ndarray, rate: int) -> tuple[float, float]:
    """Beats per minute (80 to 160) and the second of the first beat: the comb that meets the most onsets."""
    hop = int(rate * HOP)
    mono = track.mean(axis=1)
    count = len(mono) // hop
    spectrum = np.abs(np.fft.rfft(mono[:count * hop].reshape(count, hop) * np.hanning(hop), axis=1))
    onset = np.maximum(np.diff(np.log1p(spectrum), axis=0), 0).sum(axis=1)
    onset -= np.convolve(onset, np.ones(100) / 100, "same")
    best = (-np.inf, 0.0, 0.0)
    for bpm in np.arange(80, 160, 0.1):
        step = 60 / bpm / HOP
        beats = np.arange(int((len(onset) - 1) / step) - 1) * step
        for start in range(int(step)):
            met = onset[np.round(beats + start).astype(int)].mean()
            if met > best[0]:
                best = (met, bpm, start * HOP)
    return best[1], best[2]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("executable", type=Path)
    parser.add_argument("disc")
    parser.add_argument("out", type=Path)
    parser.add_argument("--warp", help="none: the title screen, left alone")
    parser.add_argument("--seconds", type=int, default=80)
    parser.add_argument("--skip", default="cross")
    parser.add_argument("--set", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--port", type=int, default=6191)
    args = parser.parse_args()
    work = args.out.resolve().with_suffix("")
    heard = work / "heard.wav"
    chosen = dict(line.split("=", 1) for line in args.set)
    saved = {name: value for name, value in chosen.items() if name.islower()}
    environment = {"PSXPORT_NOPACE": "1", **{name: value for name, value in chosen.items() if name not in saved}}
    with Film(args.executable, work, disc=args.disc, settings={"fps60": "0", "ires": "1", **saved}, size=(640, 360), port=args.port,
              environment=environment) as game:
        for _ in range(60 if args.warp else 0):
            if "ok" in (reply := game.send(args.warp)):
                break
            game.send("tap start")
            time.sleep(1)
        else:
            if args.warp:
                raise RuntimeError(reply)
        game.send(f"wav {heard}")
        for _ in range(4 if args.warp else 0):
            game.wait(4 * FPS)
            game.send(f"tap {args.skip}")
        for at in range(0, args.seconds, 5):
            print(f"picture at-{at:03}: {seconds(heard):.0f} s")
            game.shot(f"at-{at:03}")
            game.wait(5 * FPS)
        game.send(f"wav {work / 'rest.wav'}")
    track, rate = samples(heard)
    print("rms/s", *(int(np.sqrt((track[at:at + rate] ** 2).mean())) for at in range(0, len(track) - rate, rate)))
    track *= 0.89 * 32767 / max(np.abs(track).max(), 1)
    with wave.open(str(args.out), "wb") as sound:
        sound.setnchannels(track.shape[1])
        sound.setsampwidth(2)
        sound.setframerate(rate)
        sound.writeframes(track.astype("<i2").tobytes())
    print("bpm %.1f, first beat at %.2f s" % beat(track, rate))


if __name__ == "__main__":
    main()
