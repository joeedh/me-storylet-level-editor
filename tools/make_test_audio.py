"""Makes the audio for tests/graphs/tali-audio.json (docs/plans/2026-11-30-voice-audio.md).

Writes into --out (build/baselines/tali-audio by default), which stays out of git, since
one file is cut from the game's own audio:

- vanilla.wem: Tali's line 600361, cut from the game's norhen_tali_relationship2_d_d_Int.afc
  (Vorbis, as Wwise 2019 wrote it).
- vorbis.wav and vorbis.wem: a line of Windows text-to-speech, converted by Wwise 2026's
  WwiseConsole (Vorbis Quality High). The `hash` chunk is left in; melevel strips it.
- pcm.wav: another line of speech, which melevel writes as a PCM WEM.

Needs Windows (System.Speech, through PowerShell), the game (--game) and Wwise (--wwise, or
WWISEROOT).
"""
import argparse
import os
import struct
import subprocess
import sys

# Where Tali's line 600361 is in its AFC: the WwiseStream's bulk data record in
# DLC_EXP_Pack001's BioD_Nor_405Engineering_LOC_INT.pcc.
VANILLA_AFC = "BioGame/CookedPCConsole/norhen_tali_relationship2_d_d_Int.afc"
VANILLA_AT, VANILLA_SIZE = 802923, 16003

SPEECH = {
    "vorbis": "Line three. This voice was converted by Wwise twenty twenty six, to Vorbis.",
    "pcm": "Line four. This voice is plain PCM, written by melevel.",
}


def speak(text, path):
    script = (
        "Add-Type -AssemblyName System.Speech; "
        "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer; "
        "$f = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(44100, "
        "[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, "
        "[System.Speech.AudioFormat.AudioChannel]::Mono); "
        f"$s.SetOutputToWaveFile('{path}', $f); $s.Speak('{text}'); $s.Dispose()")
    subprocess.run(["powershell", "-NoProfile", "-Command", script], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="the LE3 game folder (holding BioGame)")
    ap.add_argument("--wwise", default=os.environ.get("WWISEROOT"))
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "build",
                                                  "baselines", "tali-audio"))
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    with open(os.path.join(args.game, VANILLA_AFC), "rb") as f:
        f.seek(VANILLA_AT)
        wem = f.read(VANILLA_SIZE)
    if wem[:4] != b"RIFF" or struct.unpack("<I", wem[4:8])[0] != VANILLA_SIZE - 8:
        sys.exit("the vanilla line isn't where it was: the game's AFC differs")
    with open(os.path.join(out, "vanilla.wem"), "wb") as f:
        f.write(wem)

    for name, text in SPEECH.items():
        speak(text, os.path.join(out, name + ".wav"))

    if not args.wwise:
        sys.exit("no Wwise: give --wwise or set WWISEROOT")
    console = os.path.join(args.wwise, "Authoring", "x64", "Release", "bin", "WwiseConsole.exe")
    project = os.path.join(out, "wproj", "Convert", "Convert.wproj")
    if not os.path.exists(project):
        subprocess.run([console, "create-new-project", project, "--platform", "Windows"],
                       check=True)
    sources = os.path.join(out, "sources.wsources")
    with open(sources, "w", encoding="utf-8") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n'
                f'<ExternalSourcesList SchemaVersion="1" Root="{out}">\n'
                '  <Source Path="vorbis.wav" Conversion="Vorbis Quality High"/>\n'
                '</ExternalSourcesList>\n')
    converted = os.path.join(out, "converted")
    subprocess.run([console, "convert-external-source", project, "--platform", "Windows",
                    "--source-file", sources, "--output", converted], check=True)
    with open(os.path.join(converted, "Windows", "vorbis.wem"), "rb") as f:
        data = f.read()
    with open(os.path.join(out, "vorbis.wem"), "wb") as f:
        f.write(data)
    print("wrote", out)


if __name__ == "__main__":
    main()
