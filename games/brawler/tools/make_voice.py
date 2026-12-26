"""Speaks the announcer's lines with Piper. usage: make_voice.py <voice.onnx> <folder>

Needs `pip install piper-tts`, and the voice en_US-ljspeech-high, which was trained on recordings in
the public domain: https://huggingface.co/rhasspy/piper-voices. tools/deepen.sh then makes it an announcer.
"""
import pathlib
import sys
import wave

from piper import PiperVoice, SynthesisConfig

voice = PiperVoice.load(sys.argv[1])
for name, text in {"ready": "Get ready! Fight!", "go": "Go! Go!", "boss": "Warning! Here comes the boss!", "over": "Game over.",
                   "continue": "Continue?", "win": "Victory! The street is yours!"}.items():
    with wave.open(str(pathlib.Path(sys.argv[2]) / f"{name}.wav"), "wb") as file:
        voice.synthesize_wav(text, file, syn_config=SynthesisConfig(length_scale=0.8, noise_scale=0.6))
