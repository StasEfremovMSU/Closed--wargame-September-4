import array
import base64
import hashlib
import math
from pathlib import Path
import random
import re
import struct
import sys
import wave
import zipfile
import zlib

from inspect_audio import decode, visible_ranges

ROOT = Path(__file__).resolve().parent
RATE = 24000
RAW = ROOT / 'raw'
FINAL = ROOT / 'final'


def unpack(archive, directory, required):
    path = RAW / archive
    directory.mkdir(exist_ok=True)
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as source:
            entries = {Path(entry.filename).name: entry for entry in source.infolist()
                       if '__MACOSX' not in Path(entry.filename).parts}
            for name in required:
                (directory / name).write_bytes(source.read(entries[name]))
        return

    # For these sources the initial HTTP range may contain intact ZIP members
    # even when the central directory has not arrived.
    data = path.read_bytes()
    offset = 0
    missing = set(required)
    while missing and data[offset:offset+4] == b'PK\x03\x04':
        _, _, flags, method, _, _, crc, packed, size, name_len, extra_len = struct.unpack_from(
            '<IHHHHHIIIHH', data, offset)
        name = Path(data[offset+30:offset+30+name_len].decode('utf-8')).name
        start = offset + 30 + name_len + extra_len
        offset = start + packed
        if flags & 8 or offset > len(data):
            break
        if name in missing and method in (0, 8):
            chunk = data[start:offset]
            payload = zlib.decompress(chunk, wbits=-15) if method == 8 else chunk
            if len(payload) != size or zlib.crc32(payload) != crc:
                raise ValueError(f'Corrupt member {name} in {archive}')
            (directory / name).write_bytes(payload)
            missing.remove(name)
    if missing:
        raise ValueError(f'Incomplete source {archive}: {sorted(missing)}')


def envelope(samples, attack, release):
    for i in range(len(samples)):
        samples[i] *= min(1.0, i / (RATE * attack), (len(samples) - 1 - i) / (RATE * release))
    return samples


def pcm(samples, peak_db):
    peak = max(abs(value) for value in samples)
    gain = 32767 * (10 ** (peak_db / 20)) / peak
    return array.array('h', (round(value * gain) for value in samples)).tobytes()


def write_clip(name, samples, peak_db):
    data = pcm(samples, peak_db)
    with wave.open(str(FINAL / f'{name}.wav'), 'wb') as audio:
        audio.setparams((1, 2, RATE, 0, 'NONE', 'not compressed'))
        audio.writeframes(data)


def one_shot(name, file, *, start=None, duration=None, speed=1.0, high=70, low=9500, peak=-3,
             attack=0.009, release=0.065, automatic_trim=False):
    edit = f'highpass=f={high},lowpass=f={low}'
    if speed != 1.0:
        edit += f',aresample={RATE},asetrate={int(speed * RATE)}'
    samples = list(decode(RAW / file, edit, start, duration))
    if automatic_trim:
        ranges = visible_ranges(samples, 0.09)
        first = max(0, round((ranges[0][0] - 0.025) * RATE))
        last = round((ranges[-1][1] + 0.090) * RATE)
        samples = samples[first:last]
    write_clip(name, envelope(samples, attack, release), peak)


def river_loop():
    source = next(RAW / f for f in ('park_ambience_river.wav', 'river_excerpt.wav')
                  if (RAW / f).is_file() and (RAW / f).stat().st_size >= 2_500_000)
    recording = decode(source, 'highpass=f=120,lowpass=f=9200', 2, 8.5)
    overlap = RATE // 2
    mix = []
    for i in range(overlap):
        angle = math.pi * i / (2 * (overlap - 1))
        mix.append(recording[-overlap+i] * math.cos(angle) + recording[i] * math.sin(angle))
    loop = mix + list(recording[overlap:-overlap])
    seam = min(range(overlap, overlap + RATE // 5), key=lambda i: abs(loop[i] - loop[i-1]))
    write_clip('River_01', loop[seam:] + loop[:seam], -12)


def make_swirl(name, spell, speed):
    tone = decode(RAW / spell, 'highpass=f=130,lowpass=f=8800')
    wind = decode(RAW / 'sand-spell.flac', f'highpass=f=210,lowpass=f=7400,aresample={RATE},asetrate={int(speed * RATE)}')
    samples = [0.0] * max(len(tone) + RATE // 12, len(wind))
    tone_peak = max(abs(value) for value in tone)
    wind_peak = max(abs(value) for value in wind)
    for i, value in enumerate(tone):
        samples[i + RATE // 12] += 0.76 * value / tone_peak
    for i, value in enumerate(wind):
        samples[i] += 0.51 * value / wind_peak
    rng = random.Random(name)
    low = high = 0.0
    for i in range(len(samples)):
        progress = i / len(samples)
        breath = rng.uniform(-1, 1)
        low += (breath - low) * (0.32 - 0.20 * progress)
        high += (breath - high) * (0.040 - 0.019 * progress)
        swell = math.sin(math.pi * progress) ** 1.8
        rotation = 0.76 + 0.24 * math.sin(2 * math.pi * (1.3 * progress + progress**2))
        samples[i] += 0.34 * (low - high) * swell * rotation
    write_clip(name, envelope(samples, 0.015, 0.095), -5)


def make_musket(index, start):
    source = RAW / 'Black Powder.wav'
    crack = decode(source, 'highpass=f=78,lowpass=f=10800', start, 0.47)
    reflections = decode(source, 'highpass=f=58,lowpass=f=950', start, 0.36)
    crack_peak = max(abs(value) for value in crack)
    reflection_peak = max(abs(value) for value in reflections)
    trail = 0.69 + index * 0.025
    samples = [0.0] * round(RATE * trail)
    for i, value in enumerate(crack):
        samples[i] += value / crack_peak
    for milliseconds, level in [(13, 0.67), (69, 0.31), (152, 0.22), (245, 0.16), (365, 0.08)]:
        delay = round((milliseconds + index * 1.4) * RATE / 1000)
        for i, value in enumerate(reflections[:len(samples)-delay]):
            damping = math.exp(-i / (RATE * (0.063 + index * 0.002)))
            samples[delay+i] += level * damping * value / reflection_peak
    rng = random.Random(54521 + index)
    low = mid = 0.0
    onset = round((0.022 + 0.0015 * index) * RATE)
    for i in range(onset, len(samples)):
        t = (i - onset) / RATE
        noise = rng.uniform(-1, 1)
        mid += (noise - mid) * 0.135
        low += (noise - low) * 0.033
        rise = min(1.0, t / 0.025)
        tail = math.exp(-t / (0.135 + index * 0.009))
        boom = math.sin(2 * math.pi * ((86 + 3 * index) * t - 22 * t * t))
        samples[i] += rise * (0.39 * (mid - low) * tail + 0.19 * boom * math.exp(-t / 0.077))
    write_clip(f'Musket_{index:02}', envelope(samples, 0.003, 0.10), -2.5)


def create_clips():
    FINAL.mkdir(exist_ok=True)
    unpack('monster_sfx_pack.zip', RAW / 'ogre_clips', ['monster-1.wav', 'monster-8.wav'])
    unpack('all_orc_commander_audio_files_0.zip', RAW / 'orc_clips',
           ['ORC DIES.wav', 'ORC GROWL.wav', 'ORC GROWL 2.wav', 'ORC FIGHT.wav',
            'ORC FIGHT 2.wav', 'ORC FIGHT 3.wav', 'ORC GRUNT 4.wav', 'ORC GRUNT 5.wav'])
    one_shot('OrcDeath_01', 'orc_clips/ORC DIES.wav', start=4.21, duration=0.87,
             low=7600, peak=-3.5)
    one_shot('OrcDeath_02', 'orc_clips/ORC DIES.wav', start=2.04, duration=0.54,
             low=7600, peak=-3.5)
    for index, number, speed in [(3, 1, 0.94), (4, 8, 0.96)]:
        one_shot(f'OrcDeath_{index:02}', f'ogre_clips/monster-{number}.wav', speed=speed,
                 low=7400, peak=-3.5, automatic_trim=True)
    growls = [(1,'orc_clips/ORC GROWL.wav',0.02,0.99,1.10),
              (2,'orc_clips/ORC GROWL 2.wav',0.10,1.01,1.04),
              (3,'silent_beast_growl_1.mp3',0.015,0.93,0.93),
              (4,'silent_beast_growl_3.mp3',0.015,0.99,1.18)]
    for index, file, start, speed, duration in growls:
        one_shot(f'Growl_{index:02}', file, start=start, duration=duration, speed=speed, low=7900, peak=-5)
    for index, start, duration in [(1,0.49,1.54), (2,2.38,2.04), (3,8.85,2.25)]:
        one_shot(f'Horn_{index:02}', 'war_horns.mp3', start=start, duration=duration,
                 high=95, low=7900, attack=0.035, release=0.180, peak=-5)
    river_loop()
    for index, spell, speed in [(1,'magical_1_0.ogg',0.89), (2,'magical_3.ogg',0.81),
                                 (3,'magical_5.ogg',1.05), (4,'magical_7_0.ogg',1.10)]:
        make_swirl(f'Swirl_{index:02}', spell, speed)
    for index, start in enumerate((0.115, 0.807, 1.508, 2.212, 2.901, 3.464), 1):
        make_musket(index, start)
    for index, start, duration in [(1,0,1.84), (2,3.68,1.85), (3,7.37,1.84)]:
        one_shot(f'Drum_{index:02}', 'horde_war_drums_by_william_hector.wav', start=start,
                 duration=duration, high=38, low=9500, peak=-5, attack=0.003, release=0.075)
    shouts = [(1,'ORC FIGHT.wav',0.09,0.38,1.015), (2,'ORC FIGHT 2.wav',0.07,0.42,1.0),
              (3,'ORC FIGHT 3.wav',0.02,0.53,1.04), (4,'ORC GRUNT 4.wav',0.10,0.85,1.02),
              (5,'ORC GRUNT 5.wav',0.20,0.70,1.01)]
    for index, file, start, duration, speed in shouts:
        one_shot(f'Shout_{index:02}', f'orc_clips/{file}', start=start, duration=duration,
                 speed=speed, high=95, low=8200, peak=-4, attack=0.009, release=0.075)

    unpack('yelling sounds.zip', RAW / 'human_clips', ['1yell4.wav', '1yell11.wav'])
    for index, file, start, duration in [(1,'1yell4.wav',0.10,0.65), (2,'1yell11.wav',0.68,0.68)]:
        one_shot(f'HumanShout_{index:02}', f'human_clips/{file}', start=start, duration=duration,
                 high=100, low=8500, peak=-4, attack=0.009, release=0.070)


def audition():
    category_order = ['OrcDeath', 'Growl', 'Horn', 'River', 'Swirl', 'Musket', 'Drum', 'Shout', 'HumanShout']
    preview = bytearray(b'\x00' * (RATE * 2 // 5))
    for category in category_order:
        names = [f'{category}_01', f'{category}_02'] if category != 'River' else ['River_01']
        for name in names:
            with wave.open(str(FINAL / f'{name}.wav'), 'rb') as clip:
                if category == 'River':
                    excerpt = array.array('h', clip.readframes(3 * RATE))
                    faded = envelope(list(excerpt), 0.15, 0.25)
                    preview.extend(array.array('h', map(round, faded)).tobytes())
                else:
                    preview.extend(clip.readframes(clip.getnframes()))
            preview.extend(b'\x00' * (RATE // 2))
        preview.extend(b'\x00' * (RATE))
    with wave.open(str(ROOT / 'field-preview.wav'), 'wb') as audio:
        audio.setparams((1, 2, RATE, 0, 'NONE', 'not compressed'))
        audio.writeframes(preview)


def pack_clips():
    records = []
    all_audio = bytearray()
    results = ['name\tseconds\tpeak dBFS\tRMS dBFS\tPCM SHA256']
    for path in sorted(FINAL.glob('*.wav')):
        with wave.open(str(path), 'rb') as clip:
            assert (clip.getnchannels(), clip.getsampwidth(), clip.getframerate(), clip.getcomptype()) == (1, 2, RATE, 'NONE')
            frames = clip.getnframes()
            payload = clip.readframes(frames)
        values = array.array('h', payload)
        assert len(values) == frames and frames >= RATE * 0.25
        peak = max(abs(sample) for sample in values)
        rms = math.sqrt(sum(sample*sample for sample in values) / frames)
        if path.stem == 'River_01':
            assert abs(values[0]-values[-1]) <= 0.035 * peak, 'River loop splice discontinuity'
        else:
            assert values[0] == values[-1] == 0, f'{path.name} edge fades'
        assert 0.18 * 32767 <= peak <= 0.80 * 32767 and rms > 0.014 * 32767, path.name
        records.append((path.stem, len(all_audio), len(payload)))
        all_audio.extend(payload)
        results.append(f'{path.stem}\t{frames / RATE:.3f}\t{20*math.log10(peak/32767):.2f}\t'
                       f'{20*math.log10(rms/32767):.2f}\t{hashlib.sha256(payload).hexdigest()}')
    assert sum(p.stat().st_size for p in FINAL.glob('*.wav')) < 2_500_000
    encoded = base64.b64encode(all_audio).decode('ascii')
    chunks = [encoded[i:i+4096] for i in range(0, len(encoded), 4096)]
    include = ['// Generated by prepare_audio.py. See AUDIO-SOURCES.md for credits.',
               'static constexpr const ANSICHAR* const FieldRecordingChunks[] = {']
    include.extend(f'    "{chunk}",' for chunk in chunks)
    include.extend(['};', '', 'static constexpr struct FFieldRecording {',
                    '    const TCHAR* Name;', '    int32 OffsetBytes;', '    int32 SizeBytes;',
                    '} FieldRecordings[] = {'])
    include.extend(f'    {{TEXT("{name}"), {start}, {length}}},' for name, start, length in records)
    include.extend(['};', ''])
    target = ROOT / 'RegimentFieldRecordings.inl'
    target.write_text('\n'.join(include), encoding='ascii', newline='\n')
    written = target.read_text(encoding='ascii')
    readback = base64.b64decode(''.join(re.findall(r'^    "([\w+/=]+)",$', written, re.M)), validate=True)
    assert readback == all_audio
    table = re.findall(r'TEXT\("(\w+)"\), (\d+), (\d+)', written)
    assert [(name, int(start), int(size)) for name, start, size in table] == records
    for name, start, length in records:
        with wave.open(str(FINAL / f'{name}.wav'), 'rb') as clip:
            assert readback[start:start+length] == clip.readframes(clip.getnframes())
    results.append(f'\n{len(records)} files, {len(all_audio)} PCM bytes. C++ embedding round trip passed for all clips.')
    (ROOT / 'validation.tsv').write_text('\n'.join(results) + '\n', encoding='utf-8')
    print(results[-1].strip())


if __name__ == '__main__':
    if '--pack-only' not in sys.argv:
        create_clips()
    pack_clips()
    audition()
