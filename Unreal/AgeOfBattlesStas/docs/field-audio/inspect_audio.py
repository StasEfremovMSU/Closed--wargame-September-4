import array
import math
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
RATE = 24000
RAW = ROOT / 'raw'
FFMPEG = shutil.which('ffmpeg') or 'ffmpeg'


def decode(src, filters='anull', start=None, dur=None):
    options = [] if start is None else ['-ss', str(start)]
    limits = [] if dur is None else ['-t', str(dur)]
    result = subprocess.run([FFMPEG, '-v', 'error', *options, '-i', str(src), *limits,
                             '-af', filters, '-ac', '1', '-ar', str(RATE), '-f', 's16le', '-'],
                            capture_output=True, check=True)
    return array.array('h', result.stdout)


def levels(audio, step=0.02):
    span = int(step * RATE)
    return [math.sqrt(sum(v*v for v in audio[i:i+span])/span) for i in range(0, len(audio), span)]


def visible_ranges(audio, floor, step=0.02, bridge=0.1):
    amplitude = levels(audio, step)
    result = []
    for i, current in enumerate(amplitude):
        if current < floor * max(amplitude):
            continue
        start = i * step
        if result and start - result[-1][1] <= bridge:
            result[-1][1] = round(start + step, 2)
        else:
            result.append([round(start, 2), round(start + step, 2)])
    return result


if __name__ == '__main__':
    for src in sorted(RAW.rglob('*')):
        if src.suffix.lower() not in {'.wav','.mp3','.ogg','.flac'} or src.stat().st_size == 0 or '__MACOSX' in src.parts:
            continue
        try:
            audio = decode(src, dur=65)
            result = visible_ranges(audio, 0.12)
            if src.name == 'Black Powder.wav':
                result = visible_ranges(audio, 0.3, bridge=0.03)
            print(src.relative_to(RAW), round(len(audio)/RATE,2), result)
        except (ValueError, subprocess.CalledProcessError) as error:
            print(str(error))
