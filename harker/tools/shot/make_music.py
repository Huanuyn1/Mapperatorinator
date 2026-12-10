"""Fills build/shot/music with what the rack shows: a few .osz packages and a
few loose .wav files, enough for two columns."""
import os
import sys
import zipfile

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for name in os.listdir(out):
    os.remove(os.path.join(out, name))

osu = "osu file format v14\n\n[General]\nAudioFilename: audio.wav\nMode: 3\n\n[HitObjects]\n"
osu += "".join(f"64,192,{1000 + i * 200},1,0,0:0:0:0:\n" for i in range(60))
for name in ["夏影.osz", "千本桜.osz", "02 verse.osz", "04 bridge.osz", "06 interlude.osz", "08 coda.osz"]:
    with zipfile.ZipFile(os.path.join(out, name), "w") as z:
        z.writestr("song.osu", osu, compress_type=zipfile.ZIP_DEFLATED)
        z.writestr("audio.wav", b"RIFF" + b"\0" * 40, compress_type=zipfile.ZIP_STORED)
for name in ["君の名は.wav", "01 intro.wav", "03 chorus.wav", "05 outro.wav", "07 reprise.wav"]:
    open(os.path.join(out, name), "wb").close()
print("music:", len(os.listdir(out)), "files")
