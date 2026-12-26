"""Speaks the pace notes with Piper. usage: make_voice.py <voice.onnx> <folder>

Needs `pip install piper-tts`, and the voice en_US-ljspeech-high, which was trained on recordings in
the public domain: https://huggingface.co/rhasspy/piper-voices
"""
import pathlib
import sys
import wave

from piper import PiperVoice, SynthesisConfig

voice = PiperVoice.load(sys.argv[1])
out = pathlib.Path(sys.argv[2])
grades = {"hairpin": "Hairpin", "1": "One", "2": "Two", "3": "Three", "4": "Four", "5": "Five", "6": "Six"}
lines = {"crest": "Over crest.", "jump": "Jump!", "finish": "Finish!", "over_crest": "Over crest", "three": "Three.",
         "two": "Two.", "one": "One.", "go": "Go! Go! Go!", "good": "Great time! That is a new record!",
         "done": "And stop. Well done.", "slow": "Careful!", "ready": "Okay, ready?", "again": "Come on, get it back on the road!"}
for key, word in grades.items():
    for side in ("left", "right"):
        for extra in ("", "long", "short"):
            lines["_".join(filter(None, (key, side, extra)))] = f"{word} {side}{', ' + extra if extra else ''}."
for distance, words in {30: "Thirty", 40: "Forty", 50: "Fifty", 60: "Sixty", 80: "Eighty", 100: "One hundred",
                        120: "One twenty", 150: "One fifty", 200: "Two hundred", 250: "Two fifty"}.items():
    lines[str(distance)] = words + "."
for name, text in lines.items():
    with wave.open(str(out / f"{name}.wav"), "wb") as file:
        voice.synthesize_wav(text, file, syn_config=SynthesisConfig(length_scale=0.82, noise_scale=0.5))
print(len(lines), "lines")
