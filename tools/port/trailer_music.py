"""The trailers' own music, made of nothing but arithmetic: light tunes with marimba, flute and hand drums, or a synth band.

    uv run --no-project --with numpy --with scipy python tools/port/trailer_music.py spyro OUT.wav

Every title has its tune in TUNES: tempo, key, chords and melody, all written for these trailers. A track is 2 bars of
opening, 4 rounds of the four chords (the third without drums at its start), and a held last chord for the end card: 18 bars
and 3 more, of four beats. Plan 0294.
"""

import sys
import wave
from dataclasses import dataclass

import numpy as np
from scipy.signal import butter, sosfilt

SR = 48000
OPENING, ROUNDS, CARD = 2, 4, 3  # bars, rounds of four bars, bars
MAJOR, MINOR = (0, 4, 7), (0, 3, 7)


@dataclass(frozen=True)
class Tune:
    bpm: int
    key: int  # MIDI note of the bass's home, about 36 to 47
    chords: tuple[tuple[int, tuple[int, ...]], ...]  # semitones over the key, and the chord's shape
    first: tuple[tuple[float, int, float], ...]  # the melody: beat in the round, semitones over the key + 24, beats
    second: tuple[tuple[float, int, float], ...]
    bass: tuple[float, ...]  # beats of a bar the bass plays on
    swing: float  # how late the off-beat sixteenths come, in beats
    band: str = "wood"  # marimba, flute and hand drums; "synth" is two saws over a straight kit


TUNES = {
    # A minor with a raised sixth: a warm desert walk that skips.
    "spyro": Tune(116, 45, ((0, MINOR), (5, MAJOR), (-2, MAJOR), (0, MINOR)),
                  ((0, 12, .75), (.75, 10, .25), (1, 7, 1), (2.5, 10, .5), (3, 12, 1), (4, 14, .75), (4.75, 12, .25), (5, 9, 1.5),
                   (7, 5, .5), (7.5, 9, .5), (8, 10, .75), (8.75, 9, .25), (9, 5, 1), (10.5, 5, .5), (11, 7, 1), (12, 12, 2.5)),
                  ((0, 15, 1), (1, 14, .5), (1.5, 12, 1), (3, 7, 1), (4, 17, 1), (5, 14, .5), (5.5, 12, 1), (7, 9, 1),
                   (8, 14, 1), (9, 12, .5), (9.5, 10, 1), (11, 17, 1), (12, 19, 1.5), (13.5, 15, .5), (14, 12, 1.5)),
                  (0, .75, 1.5, 2.5, 3.25), .06),
    # F major, a hopping seaside tune.
    "tomba": Tune(132, 41, ((0, MAJOR), (-3, MINOR), (5, MAJOR), (7, MAJOR)),
                  ((0, 7, .5), (.5, 12, .5), (1, 16, .5), (1.5, 14, .5), (2, 12, 1), (3.5, 14, .5), (4, 16, .5), (4.5, 12, .5), (5, 9, 1),
                   (6.5, 9, .5), (7, 12, 1), (8, 14, .5), (8.5, 17, .5), (9, 21, .5), (9.5, 19, .5), (10, 17, 1), (12, 16, .5),
                   (12.5, 14, .5), (13, 11, 1), (14, 14, 1.5)),
                  ((0, 19, 1.5), (1.5, 16, .5), (2, 12, 1), (3, 16, 1), (4, 21, 1.5), (5.5, 19, .5), (6, 16, 1.5), (8, 17, .5), (8.5, 21, .5),
                   (9, 24, 1), (10, 21, 1), (12, 19, .5), (12.5, 17, .5), (13, 14, 1), (14, 11, .5), (14.5, 14, 1)),
                  (0, 1, 1.5, 2, 3, 3.5), 0.0),
    # D minor with a major fourth: a jungle run.
    "crash": Tune(138, 38, ((0, MINOR), (-2, MAJOR), (5, MAJOR), (0, MINOR)),
                  ((0, 12, .5), (.75, 12, .25), (1, 15, .5), (1.5, 12, .5), (2.5, 10, .5), (3, 7, 1), (4, 10, .5), (4.75, 10, .25), (5, 14, .5),
                   (5.5, 10, .5), (6.5, 5, 1), (8, 9, .5), (8.75, 9, .25), (9, 12, .5), (9.5, 17, 1), (10.5, 14, .5), (11, 12, 1),
                   (12, 15, .5), (12.5, 14, .5), (13, 12, 2)),
                  ((0, 19, 1), (1, 15, .5), (1.5, 17, .5), (2, 19, 1.5), (4, 17, 1), (5, 14, .5), (5.5, 15, .5), (6, 17, 1.5),
                   (8, 21, 1), (9, 17, .5), (9.5, 19, .5), (10, 21, .5), (10.5, 17, 1), (12, 19, .5), (12.5, 15, .5), (13, 12, 2)),
                  (0, .5, 1.5, 2, 2.75, 3.5), .03),
    # E minor over a falling and climbing bass: a charge.
    "mega-man-x4": Tune(140, 40, ((0, MINOR), (-4, MAJOR), (-2, MAJOR), (0, MINOR)),
                        ((0, 12, 1.5), (1.5, 14, .5), (2, 15, 1), (3, 19, 1), (4, 15, 1.5), (5.5, 12, .5), (6, 8, 1.5), (7.5, 10, .5),
                         (8, 14, 1.5), (9.5, 10, .5), (10, 14, 1), (11, 17, 1), (12, 15, .5), (12.5, 14, .5), (13, 12, 2.5)),
                        ((0, 24, 1), (1, 19, .5), (1.5, 15, .5), (2, 19, 1.5), (4, 20, 1), (5, 15, .5), (5.5, 12, .5), (6, 15, 1.5),
                         (8, 22, 1), (9, 17, .5), (9.5, 14, .5), (10, 17, 1), (11, 22, 1), (12, 24, 1), (13, 19, .5), (13.5, 24, 2)),
                        (0, .5, 1, 1.5, 2, 2.5, 3, 3.5), 0.0, "synth"),
    # G minor, lazily swung: over the roofs.
    "spider-man": Tune(116, 43, ((0, MINOR), (3, MAJOR), (5, MAJOR), (0, MINOR)),
                       ((.5, 7, .5), (1, 10, .5), (1.75, 12, 1), (3, 10, .5), (3.5, 7, .5), (4.5, 10, .5), (5, 15, .5), (5.75, 14, .25),
                        (6, 10, 1.5), (8.5, 9, .5), (9, 12, .5), (9.75, 17, 1), (11, 14, .5), (11.5, 12, .5), (12, 10, .5), (12.75, 7, 2)),
                       ((0, 19, 1), (1.5, 15, .5), (2, 12, 1.5), (4, 22, 1), (5.5, 19, .5), (6, 15, 1.5), (8, 21, 1), (9.5, 17, .5), (10, 12, 1),
                        (11, 14, 1), (12, 15, .75), (12.75, 14, .25), (13, 12, 2)),
                       (0, .75, 1.75, 2.5, 3.25), .08, "synth"),
    # G major leaning on its flat seventh: engines and a grin.
    "ctr": Tune(144, 43, ((0, MAJOR), (-2, MAJOR), (5, MAJOR), (0, MAJOR)),
                ((0, 7, .5), (.5, 10, .5), (1, 12, 1), (2.5, 12, .5), (3, 16, .5), (3.5, 12, .5), (4, 10, .5), (4.5, 14, .5), (5, 17, 1),
                 (6.5, 14, .5), (7, 10, 1), (8, 9, .5), (8.5, 12, .5), (9, 17, 1), (10.5, 16, .5), (11, 14, .5), (11.5, 12, .5), (12, 16, .5),
                 (12.5, 14, .5), (13, 12, 2)),
                ((0, 19, 1.5), (1.5, 16, .5), (2, 19, .5), (2.5, 22, 1), (4, 22, 1), (5, 17, .5), (5.5, 14, .5), (6, 17, 1.5), (8, 21, 1),
                 (9, 17, .5), (9.5, 21, .5), (10, 24, 1), (11, 21, .5), (11.5, 17, .5), (12, 19, 1), (13, 16, .5), (13.5, 12, 1.5)),
                (0, .5, 1.5, 2, 3, 3.5), .03, "synth"),
    # C major round a ragtime circle: a party that got out of hand.
    "crash-bash": Tune(126, 36, ((0, MAJOR), (-3, MAJOR), (2, MAJOR), (7, MAJOR)),
                       ((0, 12, .5), (.75, 16, .25), (1, 19, .5), (1.5, 16, .5), (2.5, 12, .5), (3, 14, .5), (3.5, 15, .5), (4, 16, .5),
                        (4.75, 13, .25), (5, 9, 1), (6.5, 13, .5), (7, 16, 1), (8, 14, .5), (8.75, 18, .25), (9, 21, .5), (9.5, 18, .5),
                        (10.5, 14, .5), (11, 16, .5), (11.5, 18, .5), (12, 19, .5), (12.5, 17, .5), (13, 14, .5), (13.5, 11, 1.5)),
                       ((0, 24, .5), (.5, 19, .5), (1, 16, .5), (1.5, 19, 1), (3, 24, .5), (3.5, 23, .5), (4, 21, .5), (4.5, 16, .5),
                        (5, 13, .5), (5.5, 16, 1), (7, 21, 1), (8, 18, .5), (8.5, 21, .5), (9, 26, 1), (10.5, 21, .5), (11, 18, 1),
                        (12, 23, .5), (12.5, 19, .5), (13, 14, .5), (13.5, 19, 1.5)),
                       (0, 1, 1.75, 2, 3, 3.75), .07),
    # F sharp minor with a real dominant: two fighters walk in.
    "tekken-3": Tune(130, 42, ((0, MINOR), (-4, MAJOR), (5, MINOR), (7, MAJOR)),
                     ((0, 12, .75), (.75, 12, .25), (1, 15, .5), (1.5, 12, .5), (2.5, 7, .5), (3, 10, 1), (4, 8, .75), (4.75, 12, .25),
                      (5, 15, 1.5), (7, 12, 1), (8, 17, .75), (8.75, 15, .25), (9, 12, .5), (9.5, 8, 1), (11, 12, 1), (12, 11, .75),
                      (12.75, 14, .25), (13, 19, 2)),
                     ((0, 24, 1), (1.5, 22, .5), (2, 19, 1), (3, 15, 1), (4, 20, 1.5), (5.5, 19, .5), (6, 15, 1.5), (8, 20, 1), (9, 17, .5),
                      (9.5, 20, .5), (10, 24, 1), (11, 20, 1), (12, 23, 1), (13, 19, .5), (13.5, 14, .5), (14, 19, 1.5)),
                     (0, .75, 1.5, 2, 2.75, 3.5), 0.0, "synth"),
    # B flat major on a soft swing: a toy box after bedtime.
    "toy-story-2": Tune(120, 46, ((0, MAJOR), (4, MINOR), (5, MAJOR), (7, MAJOR)),
                        ((0, 7, 1), (1, 12, .5), (1.75, 11, .25), (2, 12, 1), (3.5, 14, .5), (4, 16, 1), (5, 11, .5), (5.75, 14, .25),
                         (6, 11, 1.5), (8, 9, 1), (9, 12, .5), (9.75, 14, .25), (10, 17, 1), (11.5, 16, .5), (12, 14, 1), (13, 11, .5),
                         (13.75, 9, .25), (14, 7, 1.5)),
                        ((0, 16, .75), (.75, 14, .25), (1, 12, .5), (1.5, 16, 1), (3, 19, 1), (4, 19, .75), (4.75, 16, .25), (5, 11, .5),
                         (5.5, 16, 1), (7, 14, 1), (8, 17, .75), (8.75, 16, .25), (9, 12, .5), (9.5, 17, 1), (11, 21, 1), (12, 19, .75),
                         (12.75, 17, .25), (13, 14, .5), (13.5, 11, .5), (14, 14, 1.5)),
                        (0, 1, 2, 3), .08),
    # D minor, slow and heavy: a city after the war.
    "c-12": Tune(108, 38, ((0, MINOR), (-4, MAJOR), (5, MINOR), (-2, MAJOR)),
                 ((0, 12, 2), (2, 15, 1), (3, 14, .5), (3.5, 12, .5), (4, 15, 2), (6, 12, 1), (7, 8, 1), (8, 12, 1.5), (9.5, 8, .5),
                  (10, 5, 1.5), (12, 10, 1.5), (13.5, 14, .5), (14, 17, 1.5)),
                 ((0, 19, 1.5), (1.5, 15, .5), (2, 12, 1), (3, 19, 1), (4, 20, 1.5), (5.5, 19, .5), (6, 15, 1.5), (8, 20, 1.5), (9.5, 17, .5),
                  (10, 12, 1), (11, 17, 1), (12, 22, 1), (13, 17, .5), (13.5, 14, .5), (14, 17, 1.5)),
                 (0, .5, 1.5, 2, 2.5, 3.5), 0.0, "synth"),
    # F minor stepping down to its dominant: a dead town at dusk.
    "vagrant-story": Tune(100, 41, ((0, MINOR), (-2, MAJOR), (-4, MAJOR), (7, MAJOR)),
                          ((0, 12, 1.5), (1.5, 14, .5), (2, 15, 1.5), (3.5, 12, .5), (4, 14, 1.5), (5.5, 10, .5), (6, 5, 1.5), (8, 8, 1),
                           (9, 12, .5), (9.5, 15, 1.5), (11, 14, .5), (11.5, 12, .5), (12, 11, 1.5), (13.5, 14, .5), (14, 7, 1.5)),
                          ((0, 19, 1.5), (1.5, 17, .5), (2, 15, 1), (3, 12, 1), (4, 17, 1.5), (5.5, 14, .5), (6, 10, 1.5), (8, 15, 1),
                           (9, 20, 1), (10, 19, .5), (10.5, 15, 1), (12, 19, 1), (13, 17, .5), (13.5, 14, .5), (14, 11, 1.5)),
                          (0, 1.5, 2.5, 3), 0.0),
}


def hz(note: float) -> float:
    return 440 * 2 ** ((note - 69) / 12)


def span(seconds: float) -> np.ndarray:
    return np.arange(int(seconds * SR)) / SR


def cut(x: np.ndarray, kind: str, at, order: int = 2) -> np.ndarray:
    return sosfilt(butter(order, at, kind, fs=SR, output="sos"), x)


def marimba(note: float, rng) -> np.ndarray:
    t, f = span(0.9), hz(note)
    bar = np.sin(2 * np.pi * f * t) * np.exp(-t / 0.28) + 0.35 * np.sin(2 * np.pi * f * 3.93 * t) * np.exp(-t / 0.05)
    return bar + 0.12 * cut(rng.normal(size=len(t)), "low", 1800) * np.exp(-t / 0.006)


def plucked(note: float, seconds: float) -> np.ndarray:
    t, f = span(seconds + 0.12), hz(note)
    x = sum(np.sin(2 * np.pi * f * k * t) / k * np.exp(-t * (1.5 + 2.2 * k)) for k in range(1, 9))
    return x * np.minimum(t / 0.003, 1) * np.clip((seconds + 0.12 - t) / 0.1, 0, 1)


def flute(note: float, seconds: float, rng) -> np.ndarray:
    t = span(seconds + 0.18)
    swell = np.clip(t * 3 - 0.5, 0, 1)
    phase = 2 * np.pi * np.cumsum(hz(note) * (1 + 0.0045 * swell * np.sin(2 * np.pi * 5.2 * t))) / SR
    x = np.sin(phase) + 0.28 * np.sin(2 * phase) + 0.1 * np.sin(3 * phase)
    f = hz(note)
    x += 0.35 * cut(rng.normal(size=len(t)), "band", (f * 0.9, min(f * 2.4, 20000))) * (0.4 + np.exp(-t / 0.04))
    return x * np.minimum(t / 0.03, 1) * (0.8 + 0.2 * np.exp(-t / 0.2)) * np.clip((seconds + 0.18 - t) / 0.16, 0, 1)


def pulse(note: float, rng) -> np.ndarray:
    t = span(0.4)
    x = sum(2 * ((hz(note) * (1 + d) * t + rng.random()) % 1) - 1 for d in (-.003, .003))
    return 0.55 * (cut(x, "low", 1400) + cut(x, "low", 5000) * np.exp(-t / 0.03)) * np.minimum(t / 0.002, 1) * np.exp(-t / 0.13)


def saw(note: float, seconds: float, rng) -> np.ndarray:
    t = span(seconds + 0.12)
    phase = np.cumsum(hz(note) * (1 + 0.004 * np.clip(t * 3 - 0.6, 0, 1) * np.sin(2 * np.pi * 5.6 * t))) / SR
    x = sum(2 * ((phase * (1 + d) + rng.random()) % 1) - 1 for d in (-.004, 0, .005)) / 2.2
    return cut(x, "low", 3600) * np.minimum(t / 0.008, 1) * (0.7 + 0.3 * np.exp(-t / 0.25)) * np.clip((seconds + 0.12 - t) / 0.1, 0, 1)


def strings(note: float, seconds: float, rng, bright: float) -> np.ndarray:
    t = span(seconds + 0.4)
    x = sum(2 * ((hz(note) * (1 + d) * t + rng.random()) % 1) - 1 for d in (-.004, .0, .0045))
    return cut(x, "low", bright) * np.minimum(t / 0.12, 1) * np.clip((seconds + 0.4 - t) / 0.4, 0, 1)


def drums(rng) -> dict[str, np.ndarray]:
    def noise(t):
        return rng.normal(size=len(t))

    t = span(0.35)
    kick = np.sin(2 * np.pi * (52 * t + 5 * (1 - np.exp(-t / 0.03)))) * np.exp(-t / 0.13)
    kick += 0.1 * cut(noise(t), "low", 3000) * np.exp(-t / 0.004)
    clap = sum(np.roll(cut(noise(t), "band", (1000, 6000)) * np.exp(-t / (0.01 if k < 2 else 0.08)), int(k * 0.01 * SR)) for k in range(3))
    s = span(0.09)
    shaker = cut(noise(s), "high", 6000) * np.minimum(s / 0.02, 1) * np.exp(-s / 0.03)
    u = span(0.4)
    hand = {f"hand{i}": np.sin(2 * np.pi * (f * u + 1.2 * (1 - np.exp(-u / 0.015)))) * np.exp(-u / d) +
            0.15 * cut(noise(u), "band", (700, 4000)) * np.exp(-u / 0.008) for i, (f, d) in enumerate(((190, .12), (285, .09)))}
    v = span(2.4)
    cymbal = cut(noise(v), "high", 5000) * np.exp(-v / 0.6)
    return {"kick": kick, "clap": clap, "shaker": shaker, "cymbal": cymbal, **hand}


class Desk:
    def __init__(self, tune: Tune, bars: int) -> None:
        self.beat, self.swing = 60 / tune.bpm, tune.swing
        self.size = int(bars * 4 * self.beat * SR) + 2 * SR
        self.buses = {name: np.zeros((self.size, 2)) for name in ("drums", "bass", "chords", "bars", "lead")}

    def play(self, bus: str, beat: float, x: np.ndarray, gain: float, pan: float = 0.0) -> None:
        late = self.swing if round(beat * 4) % 2 else 0.0
        first = int((beat + late) * self.beat * SR)
        last = min(self.size, first + len(x))
        for side, share in enumerate((np.cos((pan + 1) * np.pi / 4), np.sin((pan + 1) * np.pi / 4))):
            self.buses[bus][first:last, side] += x[:last - first] * gain * share * 1.414


def room(x: np.ndarray, wet: float, rng) -> np.ndarray:
    n = int(1.4 * SR)
    out, size = x.copy(), len(x) + n
    for side in range(2):
        tail = cut(cut(rng.normal(size=n) * np.exp(-np.arange(n) / SR / 0.32), "high", 250), "low", 6500)
        tail /= np.sqrt((tail ** 2).sum())
        out[:, side] += wet * np.fft.irfft(np.fft.rfft(x[:, side], size) * np.fft.rfft(tail, size), size)[:len(x)]
    return out


def compose(tune: Tune) -> np.ndarray:
    rng = np.random.default_rng(tune.bpm)
    kit = drums(rng)
    synth = tune.band == "synth"
    ring = (lambda note: pulse(note, rng)) if synth else (lambda note: marimba(note, rng))
    sing = saw if synth else flute
    end = OPENING + ROUNDS * 4
    desk = Desk(tune, end + CARD)
    for bar in range(end):
        at, lap = bar * 4, (bar - OPENING) // 4
        root, shape = tune.chords[(bar - OPENING) % 4]
        opening, quiet, full = bar < OPENING, lap == 2 and (bar - OPENING) % 4 < 2, lap == ROUNDS - 1
        chord = [tune.key + 12 + root + n for n in (*shape, 12)]
        # The marimba climbs and falls through the chord in eighths, sixteenths in the last round.
        steps = 16 if full else 8
        for s in range(steps):
            note = chord[(0, 2, 1, 3, 2, 3, 1, 2)[s % 8]] + 12
            desk.play("bars", at + s * 4 / steps, ring(note), 0.3 if s % 4 else 0.42, 0.45 * (-1) ** s)
        if not opening:
            for note in chord[:3]:
                for side in (-1, 1):
                    desk.play("chords", at, strings(note + 12, 3.8 * desk.beat, rng, 2600 if full else 1700), 0.06, side * 0.8)
        for q in (0,) if opening or quiet else tune.bass:
            octave = 12 if q in tune.bass[-2:] else 0
            desk.play("bass", at + q, plucked(tune.key - 12 + root + octave, 0.34 if not (opening or quiet) else 1.6), 0.62)
        if not quiet:
            for q in (0, 2) if opening else (0, 1, 2, 3) if synth else (0, 2, 2.75 if bar % 2 else 1.75):
                desk.play("drums", at + q, kit["kick"], 0.75)
            for s in range(16):
                desk.play("drums", at + s / 4, kit["shaker"], (0.2, 0.09, 0.14, 0.09)[s % 4], 0.3)
            for q, which in () if synth else ((.5, 1), (1.25, 0), (1.5, 1), (2.5, 0), (3.25, 1), (3.75, 0)):
                desk.play("drums", at + q, kit[f"hand{which}"], 0.34, -0.4 if which else -0.15)
        if not (opening or quiet):
            for q in (1, 3):
                desk.play("drums", at + q, kit["clap"], 0.4 if synth else 0.24)
        if (bar - OPENING) % 4 == 3 or bar == OPENING - 1:
            for s in range(4):
                desk.play("drums", at + 3 + s / 4, kit[f"hand{s % 2}"], 0.3 + 0.08 * s, 0.2)
        if bar in (OPENING, OPENING + 4, OPENING + 12):
            desk.play("drums", at, kit["cymbal"], 0.16)
    for lap in range(ROUNDS):
        for q, note, beats in tune.second if lap % 2 else tune.first:
            x = sing(tune.key + 24 + note, beats * desk.beat, rng)
            desk.play("lead", (OPENING + lap * 4) * 4 + q, x, 0.26 if synth else 0.3, 0.1)
            if lap == ROUNDS - 1:  # an octave lower beside it
                desk.play("lead", (OPENING + lap * 4) * 4 + q, ring(tune.key + 12 + note), 0.4, -0.25)
    root, shape = tune.chords[0]
    for i, note in enumerate((-12, 0, *shape, *(n + 12 for n in shape), 24)):  # the last chord, rolled upwards
        desk.play("bars", end * 4 + i * 0.06, ring(tune.key + 12 + root + note), 0.5, 0.6 * (-1) ** i)
        desk.play("chords", end * 4, strings(tune.key + 12 + root + note, 5 * desk.beat, rng, 1800), 0.05, 0.7 * (-1) ** i)
    for name, gain in (("kick", 0.9), ("cymbal", 0.3), ("clap", 0.25)):
        desk.play("drums", end * 4, kit[name], gain)
    desk.play("bass", end * 4, plucked(tune.key - 12 + root, 2.5), 0.8)
    b = desk.buses
    mix = (room(b["drums"], 0.08, rng) * 0.95 + b["bass"] * 0.8 + room(b["chords"], 0.35, rng) * 0.8 + room(b["bars"], 0.2, rng) +
           room(b["lead"], 0.3, rng) * 0.95)
    mix = np.tanh(1.1 * mix / np.percentile(np.abs(mix), 99.7) * 0.75)
    return mix * 0.89 / np.abs(mix).max()


def main() -> None:
    mix = compose(TUNES[sys.argv[1]])
    with wave.open(sys.argv[2], "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(SR)
        out.writeframes((mix * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main()
