#!/usr/bin/env python3
"""Turns real recordings into the seamless loops that the replay plays.

An engine recording changes pitch as the car speeds up and passes by. Each engine loop here has
that change taken out, so the player can set any pitch by playing the loop faster or slower.

    python tools/sound/build_loops.py <folder of recordings>

The folder holds one file per recording, named by its Freesound id (410894.ogg, ...). Needs numpy
and ffmpeg. The recordings, their authors and their licences are listed in THIRD_PARTY.md.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import wave
from dataclasses import dataclass
from pathlib import Path

import numpy as np

OUTPUT = Path(__file__).resolve().parents[2] / "src/web/static/sounds"
WORK_RATE = 48000
LOOP_RMS = 0.16
PEAK_LIMIT = 0.97
PRESENCE_HZ = 700
BAND_CENTRES_HZ = (125, 250, 500, 1000, 2000, 4000, 8000)
HARMONIC_WEIGHTS = ((1, 3), (2, 1.5), (3, 0.5), (4, 0.5))


@dataclass(frozen=True)
class Take:
    """A stretch of a recording, in seconds, with the engine note expected at its start."""

    recording: str
    start: float
    end: float
    note_hz: float = 0  # engines only


@dataclass(frozen=True)
class EngineLoop:
    name: str
    takes: tuple[Take, ...]
    seconds: float
    note_hz: float  # the note after its changes are taken out
    low_cut_hz: float = 0  # takes out hum and wind below the engine
    presence_db: float = 0  # brings back the top end that distance took from a recording


@dataclass(frozen=True)
class AmbienceLoop:
    name: str
    take: Take
    seconds: float
    rate: int
    low_cut_hz: float = 0


# F1: a V6 formula car for low and middling revs, 2014 V6 hybrids at Monza for high revs
F1_LOOPS = (
    EngineLoop("f1-low", (Take("185152", 18.75, 20.45, 213),), 1.2, 265, low_cut_hz=90, presence_db=8),
    EngineLoop("f1-mid", (Take("185152", 4.25, 5.62, 358),), 1.0, 358, low_cut_hz=90, presence_db=3),
    EngineLoop("f1-high", (Take("410894", 1.45, 5.6, 437),), 3.4, 437, low_cut_hz=90),
    EngineLoop("f1-close", (Take("410894", 18.2, 18.95, 722), Take("410894", 0.75, 1.4, 661)), 0.9, 560, low_cut_hz=90),
)
# A road-going V8: ticking over, and pulling hard through the gears
SAFETY_CAR_LOOPS = (
    EngineLoop("safety-idle", (Take("585215", 5.2, 7.8, 57),), 2.0, 57, presence_db=10),
    EngineLoop("safety-pull", (Take("585215", 10.1, 11.9, 349),), 1.4, 380, low_cut_hz=120, presence_db=8),
)
AMBIENCE_LOOPS = (
    AmbienceLoop("wind", Take("439242", 62, 74), 10, 24000, low_cut_hz=110),
    AmbienceLoop("rain", Take("572701", 20, 32), 10, 32000),
    AmbienceLoop("crowd", Take("360699", 14, 28), 12, 24000),
    AmbienceLoop("cheer", Take("730908", 29.5, 42.5), 11, 24000),
    AmbienceLoop("rotor", Take("345084", 14, 22), 6, 24000),
)


def decode(folder: Path, take: Take) -> np.ndarray:
    matches = sorted(folder.glob(f"{take.recording}.*"))
    if not matches:
        raise SystemExit(f"{folder} has no recording {take.recording}")
    command = ["ffmpeg", "-v", "error", "-i", str(matches[0]), "-ac", "1", "-ar", str(WORK_RATE), "-f", "f32le", "-"]
    samples = np.frombuffer(subprocess.run(command, check=True, capture_output=True).stdout, np.float32)
    return samples[int(take.start * WORK_RATE) : int(take.end * WORK_RATE)].astype(float)


def smooth(values: np.ndarray, width: int) -> np.ndarray:
    kernel = np.hanning(width + 2)[1:-1]
    padded = np.pad(values, (width // 2, width - 1 - width // 2), mode="reflect")
    return np.convolve(padded, kernel / kernel.sum(), mode="valid")


def track_note(samples: np.ndarray, start_hz: float) -> np.ndarray:
    """The engine note at every sample, followed from `start_hz` through its harmonics."""
    size, hop = 4096, 256
    padded = np.pad(samples, size // 2, mode="reflect")
    window = np.hanning(size)
    note, notes = start_hz, []
    for at in range(0, len(samples), hop):
        spectrum = np.abs(np.fft.rfft(padded[at : at + size] * window, size * 4))
        candidates = note * np.linspace(0.955, 1.045, 91)
        bins = candidates * size * 4 / WORK_RATE
        loudness = np.log(spectrum + 1e-6)
        score = sum(weight * np.interp(bins * multiple, np.arange(len(spectrum)), loudness) for multiple, weight in HARMONIC_WEIGHTS)
        # A small pull towards the last note keeps noise from dragging the track away
        note = candidates[np.argmax(score - 30 * np.abs(candidates / note - 1))]
        notes.append(note)
    track = smooth(np.array(notes), 23)
    return np.interp(np.arange(len(samples)), np.arange(len(notes)) * hop, track)


def hold_note(samples: np.ndarray, notes: np.ndarray, target_hz: float) -> np.ndarray:
    """Resamples so that the note, wherever it went, stays at `target_hz`."""
    elapsed = np.concatenate([[0], np.cumsum(notes[:-1] / target_hz)])
    even = np.arange(int(elapsed[-1]))
    positions = np.interp(even, elapsed, np.arange(len(samples)))
    fine = 8
    spectrum = np.fft.rfft(samples)
    dense = np.fft.irfft(np.pad(spectrum, (0, (fine - 1) * len(samples) // 2)), len(samples) * fine) * fine
    return np.interp(positions * fine, np.arange(len(dense)), dense)


def balance(samples: np.ndarray, low_cut_hz: float, presence_db: float = 0) -> np.ndarray:
    """Takes out what lies below `low_cut_hz` and lifts everything above PRESENCE_HZ."""
    frequencies = np.fft.rfftfreq(len(samples), 1 / WORK_RATE)
    lift = 1 / (1 + (PRESENCE_HZ / np.maximum(frequencies, 1)) ** 2)
    gain = 10 ** (presence_db / 20 * lift)
    if low_cut_hz:
        ratio = frequencies / low_cut_hz
        gain = gain * ratio**4 / np.sqrt(1 + ratio**8)
    return np.fft.irfft(np.fft.rfft(samples) * gain, len(samples))


def hold_level(samples: np.ndarray, seconds: float) -> np.ndarray:
    level = np.sqrt(smooth(samples**2, int(seconds * WORK_RATE)))
    return samples / np.maximum(level, level.max() * 0.05) * LOOP_RMS


def split_bands(samples: np.ndarray) -> list[np.ndarray]:
    """One signal per octave, with soft edges; added up they are the original again."""
    spectrum = np.fft.rfft(samples)
    octave = np.log2(np.maximum(np.fft.rfftfreq(len(samples), 1 / WORK_RATE), 1) / BAND_CENTRES_HZ[0])
    octave = np.clip(octave, 0, len(BAND_CENTRES_HZ) - 1)
    shares = [np.cos(np.clip(np.abs(octave - i), 0, 1) * np.pi / 2) ** 2 for i in range(len(BAND_CENTRES_HZ))]
    return [np.fft.irfft(spectrum * share, len(samples)) for share in shares]


def hold_tone(takes: list[np.ndarray], seconds: float) -> list[np.ndarray]:
    """Keeps every octave as loud throughout as it is on average, so that a short loop does not pulse."""
    ends = np.cumsum([len(take) for take in takes])[:-1]
    bands = [split_bands(take) for take in takes]
    held = np.zeros(sum(len(take) for take in takes))
    for band in range(len(BAND_CENTRES_HZ)):
        whole = np.concatenate([take[band] for take in bands])
        # Levels come from each take alone, so that one does not leak into the next
        level = np.concatenate([np.sqrt(smooth(take[band] ** 2, int(seconds * WORK_RATE))) for take in bands])
        typical = np.sqrt(np.mean(whole**2))
        held += whole * typical / np.maximum(level, typical * 0.1)
    return np.split(held, ends)


def crossfade(before: np.ndarray, after: np.ndarray) -> np.ndarray:
    """Blends `before` into `after` at constant loudness, however alike the two are."""
    alike = float(np.dot(before, after) / (np.linalg.norm(before) * np.linalg.norm(after) + 1e-12))
    angle = np.linspace(0, np.pi / 2, len(before))
    fade_out, fade_in = np.cos(angle), np.sin(angle)
    return (before * fade_out + after * fade_in) / np.sqrt(1 + 2 * max(alike, -0.5) * fade_out * fade_in)


def best_shift(tail: np.ndarray, head: np.ndarray, reach: int) -> int:
    """How far to move into `head` so that it continues `tail`'s wave."""
    size = len(tail)
    scores = [np.dot(tail, head[s : s + size]) / (np.linalg.norm(head[s : s + size]) + 1e-12) for s in range(reach)]
    return int(np.argmax(scores))


def join(parts: list[np.ndarray], fade: int, reach: int) -> np.ndarray:
    joined = parts[0]
    for part in parts[1:]:
        shift = best_shift(joined[-fade:], part, reach)
        joined = np.concatenate([joined[:-fade], crossfade(joined[-fade:], part[shift : shift + fade]), part[shift + fade :]])
    return joined


def close_loop(samples: np.ndarray, length: int, fade: int, reach: int) -> np.ndarray:
    """A loop of about `length` samples whose end runs into its start without a seam."""
    if len(samples) < length + fade + reach:
        raise SystemExit(f"need {length + fade + reach} samples for this loop, have {len(samples)}")
    lead_in = samples[:fade]
    ends = length + best_shift(lead_in, samples[length:], reach)
    return np.concatenate([samples[fade:ends], crossfade(samples[ends : ends + fade], lead_in)])


def settle_level(samples: np.ndarray) -> np.ndarray:
    even = samples - samples.mean()
    even = even * LOOP_RMS / np.sqrt(np.mean(even**2))
    return PEAK_LIMIT * np.tanh(even / PEAK_LIMIT)  # rounds off the odd high peak


def resample(samples: np.ndarray, rate: int) -> np.ndarray:
    """To another rate, treating the samples as a loop so that the seam stays clean."""
    size = round(len(samples) * rate / WORK_RATE)
    return np.fft.irfft(np.fft.rfft(samples)[: size // 2 + 1], size) * size / len(samples)


def write_wav(path: Path, samples: np.ndarray, rate: int) -> None:
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(rate)
        out.writeframes((np.clip(samples, -1, 1) * 32767).round().astype("<i2").tobytes())


def build_engine(folder: Path, loop: EngineLoop) -> dict:
    parts = []
    for take in loop.takes:
        samples = balance(decode(folder, take), loop.low_cut_hz, loop.presence_db)
        samples = hold_note(samples, track_note(samples, take.note_hz), loop.note_hz)
        parts.append(hold_level(samples, 0.12))
    parts = hold_tone(parts, 0.15)
    period = int(WORK_RATE / loop.note_hz)
    fade = int(0.1 * WORK_RATE)
    joined = join(parts, fade, period * 3)
    closed = settle_level(close_loop(joined, int(loop.seconds * WORK_RATE), fade, period * 6))
    write_wav(OUTPUT / f"{loop.name}.wav", closed, WORK_RATE)
    return {"file": f"{loop.name}.wav", "hz": loop.note_hz}


def build_ambience(folder: Path, loop: AmbienceLoop) -> str:
    samples = hold_level(balance(decode(folder, loop.take), loop.low_cut_hz), 1.5)
    closed = close_loop(samples, int(loop.seconds * WORK_RATE), int(0.6 * WORK_RATE), int(0.25 * WORK_RATE))
    write_wav(OUTPUT / f"{loop.name}.wav", settle_level(resample(closed, loop.rate)), loop.rate)
    return f"{loop.name}.wav"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("recordings", type=Path)
    folder = parser.parse_args().recordings
    OUTPUT.mkdir(parents=True, exist_ok=True)
    manifest = {
        "f1": [build_engine(folder, loop) for loop in F1_LOOPS],
        "safetyCar": [build_engine(folder, loop) for loop in SAFETY_CAR_LOOPS],
        "ambience": {loop.name: build_ambience(folder, loop) for loop in AMBIENCE_LOOPS},
    }
    (OUTPUT / "sounds.json").write_text(json.dumps(manifest, indent=2) + "\n")


if __name__ == "__main__":
    main()
