#!/bin/sh
# Turns the lines of make_voice.py into a deep announcer in a big hall. usage: deepen.sh <folder with lines> <project>
for file in "$1"/*.wav; do
    ffmpeg -loglevel error -y -i "$file" -af \
        "asetrate=22050*0.72,aresample=44100,atempo=1.12,bass=g=5:f=130,acompressor=threshold=0.1:ratio=5:makeup=3,aecho=0.8:0.6:55|90|140:0.35|0.25|0.18,volume=0.8,alimiter=limit=0.75" \
        "$2/sounds/say_$(basename "$file")"
done
