"""Render the seven original, cyclic 8-bar arrangements to 22.05 kHz PCM."""
from pathlib import Path
import wave
import numpy as np

OUTPUT = Path(__file__).resolve().parents[1] / "data" / "music"
RATE = 22050
# bpm, tonic (MIDI), chord roots in major-scale degrees, lead motif, groove
SCORES = {
    "dorm": (68, 57, [5, 3, 0, 4, 5, 1, 3, 4], [2, 4, 1, 0, 2, 1, 4, 0], "felt"),
    "canteen": (98, 60, [0, 1, 4, 0, 3, 1, 4, 0], [0, 2, 4, 2, 1, 3, 2, 0], "brush"),
    "store": (88, 55, [0, 5, 1, 4, 2, 5, 3, 4], [4, 2, 1, 2, 0, 1, 4, 2], "pluck"),
    "library": (62, 60, [3, 0, 1, 5, 3, 2, 1, 4], [2, 1, 0, 4, 2, 0, 1, 0], "felt"),
    "westgate": (92, 54, [5, 1, 4, 0, 5, 3, 1, 4], [4, 2, 0, 1, 3, 1, 2, 0], "brush"),
    "club": (104, 62, [0, 3, 5, 4, 1, 3, 4, 0], [0, 1, 4, 2, 3, 2, 1, 4], "pluck"),
    "stock": (84, 53, [5, 3, 1, 4, 5, 2, 3, 4], [0, 2, 1, 0, 3, 1, 2, 0], "pulse"),
}
SCALE = [0, 2, 4, 5, 7, 9, 11]

def render(name, score):
    bpm, tonic, chords, melody, groove = score
    beat = 60 / bpm
    size = round(32 * beat * RATE)
    mix = np.zeros(size)
    rng = np.random.default_rng(tonic * bpm)

    def pitch(degree):
        return tonic + 12 * (degree // 7) + SCALE[degree % 7]

    def play(start, note, beats, gain, voice):
        time = np.arange(round(beats * beat * RATE)) / RATE
        phase = 2 * np.pi * 440 * 2 ** ((note - 69) / 12) * time
        attack = .09 if voice == "pad" else .009
        envelope = np.minimum(time / attack, 1) * np.minimum((time[-1] - time) / .08, 1)
        tone = np.sin(phase)
        if voice == "lead":
            tone += .32 * np.sin(2 * phase) * np.exp(-4 * time) + .14 * np.sin(3 * phase)
        elif voice == "pad":
            tone = .6 * tone + .4 * np.sin(phase * 1.002)
        elif voice == "brush":
            noise = rng.normal(size=len(time))
            tone = (noise - np.roll(noise, 1)) * np.exp(-35 * time) * .32
        decay = .6 if voice == "pad" else 2.7
        values = gain * envelope * tone * np.exp(-decay * time)
        indices = (round(start * beat * RATE) + np.arange(len(time))) % size
        mix[indices] += values

    for bar, root in enumerate(chords):
        start = 4 * bar
        for i, interval in enumerate((0, 2, 4, 6)):
            play(start + .035 * i, pitch(root + interval), 4.4, .045, "pad")
        play(start, pitch(root) - 12, 2, .17, "bass")
        if groove != "felt":
            play(start + 2.5, pitch(root + 4) - 12, 1.2, .11, "bass")
        offsets = [0.5, 2.25] if groove == "felt" else [.5, 1.75, 3]
        for i, offset in enumerate(offsets):
            degree = root + melody[(2 * bar + i) % 8] + (7 if root < 3 else 0)
            play(start + offset, pitch(degree), 1.45, .16 if i == 0 else .11, "lead")
        if groove in ("brush", "pulse", "pluck"):
            for offset in (1, 3):
                play(start + offset, 60, .5, .055 if groove == "brush" else .028, "brush")
    # Circular reflections carry note tails smoothly across the loop boundary.
    mix += .19 * np.roll(mix, round(.27 * beat * RATE)) + .09 * np.roll(mix, round(.53 * beat * RATE))
    mix *= min(.75 / np.max(np.abs(mix)), .12 / np.sqrt(np.mean(mix ** 2)))
    with wave.open(str(OUTPUT / (name + ".wav")), "wb") as target:
        target.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        target.writeframes(np.round(mix * 32767).astype("<i2").tobytes())

if __name__ == "__main__":
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for name, score in SCORES.items():
        render(name, score)
