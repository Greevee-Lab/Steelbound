"""W210: validate local clip artifacts without publishing paths or game pixels.
Usage: python scripts/clip_check.py <package-directory> [--fallback] [--removed]
ffprobe + full ffmpeg decode if installed; otherwise MP4 mvhd/tkhd container check.
"""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess


def boxes(data, start=0, end=None):
    end = len(data) if end is None else end
    while start + 8 <= end:
        size, kind = struct.unpack_from('>I4s', data, start)
        head = 8
        if size == 1:
            size = struct.unpack_from('>Q', data, start + 8)[0]
            head = 16
        if size == 0:
            size = end - start
        assert size >= head and start + size <= end, 'Invalid MP4 box'
        yield kind, data[start + head:start + size]
        start += size
    assert start == end, 'Trailing incomplete MP4 box'


def check(package, fallback=False, removed=False, synthetic=False):
    mp4 = package / 'clip.mp4'
    jpgs = sorted(package.glob('clip_*.jpg'))
    if removed:
        assert not mp4.exists() and not jpgs and not (package / 'clip.txt').exists()
        return {'removed': True}
    if fallback:
        from PIL import Image
        assert not mp4.exists() and len(jpgs) == 50
        dimensions = set()
        for i, path in enumerate(jpgs):
            assert path.name == f'clip_{i:03d}.jpg'
            with Image.open(path) as im:
                dimensions.add(im.size)
                im.verify()
        assert len(dimensions) == 1
        w, h = dimensions.pop()
        size = sum(p.stat().st_size for p in jpgs)
        note = (package / 'clip.txt').read_text()
        assert 'MP4 unavailable' in note and '100 ms' in note
        result = dict(format='JPG', frames=50, duration=5.0, width=w, height=h, bytes=size)
    else:
        assert mp4.exists() and not jpgs, 'MP4 missing or safety JPGs not removed'
        data = mp4.read_bytes()
        top = dict(boxes(data))
        assert b'ftyp' in top and b'moov' in top and b'mdat' in top
        moov = dict(boxes(top[b'moov']))
        mvhd = moov[b'mvhd']
        if mvhd[0] == 1:
            scale, duration = struct.unpack_from('>IQ', mvhd, 20)
        else:
            scale, duration = struct.unpack_from('>II', mvhd, 12)
        trak = dict(boxes(moov[b'trak']))
        w, h = struct.unpack_from('>II', trak[b'tkhd'], len(trak[b'tkhd']) - 8)
        result = dict(format='MP4', duration=duration / scale, width=w >> 16, height=h >> 16, bytes=len(data))
        assert b'avc1' in top[b'moov'], 'No AVC track'
        if shutil.which('ffprobe'):
            probe = subprocess.run(['ffprobe', '-v', 'error', '-show_streams', '-of', 'json', str(mp4)], capture_output=True, check=True)
            streams = json.loads(probe.stdout)['streams']
            assert len(streams) == 1 and streams[0]['codec_name'] == 'h264'
            assert streams[0]['nb_frames'] == '150' and streams[0]['r_frame_rate'] == '30/1'
            result['frames'] = 150
        if shutil.which('ffmpeg'):
            decoded = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(mp4), '-f', 'null', '-'], capture_output=True)
            assert decoded.returncode == 0 and not decoded.stderr, 'Full video decode failed'
            result['decoded'] = True
    if synthetic:
        if fallback:
            from PIL import Image
            with Image.open(jpgs[0]) as im:
                first = im.convert('RGB').getpixel((0, 0))
            with Image.open(jpgs[-1]) as im:
                last = im.convert('RGB').getpixel((0, 0))
        else:
            # Decode the small synthetic test to 1x1 RGB frames. No game pixels printed.
            proc = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(mp4), '-vf', 'scale=1:1',
                                   '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], capture_output=True, check=True)
            assert len(proc.stdout) == 150 * 3
            first, last = proc.stdout[:3], proc.stdout[-3:]
        assert first[2] > 200 and first[0] < 50 and 40 < first[1] < 90, 'First frame color'
        assert last[0] > 200 and last[2] < 50 and 40 < last[1] < 90, 'Last frame color'
        result['synthetic_colors_without_marker'] = True
    assert 0 < result['bytes'] < 9500000
    assert 0 < result['width'] <= 1280 and 0 < result['height'] <= 720
    assert abs(result['duration'] - 5.0) < 0.001
    return result


def _decode(mp4, w, h, fmt, bpp):
    proc = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(mp4), '-vf', f'scale={w}:{h}:flags=area',
                           '-f', 'rawvideo', '-pix_fmt', fmt, '-'], capture_output=True, check=True)
    n = w * h * bpp
    return [proc.stdout[i:i + n] for i in range(0, len(proc.stdout) - n + 1, n)]


def cadence(package, sawtooth=False, same_thr=0.1):
    """W551: Clip-Takt. Only numbers leave this function (no pixels, no paths).
    sawtooth: clip_selftest 'cadence' (red = 32 per 1/30 s, mod 256) -> step per clip frame, repeats, back steps.
    otherwise (game clip): mean absolute luma difference between neighbouring frames at 96x54 -> distinct frames
    per second; 'back' = frame equals the one two before while differing from its predecessor (A-B-A).
    same_thr: a repeated picture decodes to ~0.01 mean difference, a fresh one (slow film motion) to >= 0.3."""
    mp4 = package / 'clip.mp4'
    out = {}
    if sawtooth:
        frames = _decode(mp4, 1, 1, 'rgb24', 3)
        reds = [f[0] for f in frames]
        steps = [(reds[i] - reds[i - 1]) % 256 for i in range(1, len(reds))]
        rep = sum(1 for s in steps if s < 8 or s > 248)
        back = sum(1 for s in steps if 128 <= s <= 248)
        fwd = [s for s in steps if 8 <= s < 128]
        out.update(frames=len(reds), repeats=rep, back=back,
                   step_min=min(fwd) if fwd else 0, step_max=max(fwd) if fwd else 0,
                   step_avg=round(sum(fwd) / len(fwd), 1) if fwd else 0)
        return out
    frames = _decode(mp4, 96, 54, 'gray', 1)

    def d(a, b):
        return sum(abs(x - y) for x, y in zip(a, b)) / len(a)

    diffs = [d(frames[i], frames[i - 1]) for i in range(1, len(frames))]
    distinct = [1 if x > same_thr else 0 for x in diffs]  # distinct[i - 1]: frame i differs from frame i - 1
    per_sec = []
    for s in range(5):
        lo, hi = s * 30, s * 30 + 30
        per_sec.append(sum(distinct[i - 1] for i in range(max(1, lo), hi)) + (1 if s == 0 else 0))
    back = 0
    for i in range(2, len(frames)):
        if diffs[i - 1] > 4 * same_thr and d(frames[i], frames[i - 2]) < same_thr:
            back += 1
    srt = sorted(diffs)
    out.update(frames=len(frames), distinct_per_s=per_sec, distinct_total=1 + sum(distinct), back_aba=back,
               diff_p10=round(srt[len(srt) // 10], 2), diff_p50=round(srt[len(srt) // 2], 2),
               diff_max=round(srt[-1], 2), same_thr=same_thr)
    return out


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('package', type=Path)
    ap.add_argument('--fallback', action='store_true')
    ap.add_argument('--removed', action='store_true')
    ap.add_argument('--synthetic', action='store_true')
    ap.add_argument('--cadence', action='store_true', help='W551: distinct frames per second, back steps (game clip)')
    ap.add_argument('--sawtooth', action='store_true', help='W551: with --cadence, clip_selftest "cadence" pattern')
    ap.add_argument('--same-thr', type=float, default=0.1, help='W551: mean luma difference below = same picture')
    args = ap.parse_args()
    try:
        if args.cadence:
            print(json.dumps(cadence(args.package, args.sawtooth, args.same_thr), sort_keys=True))
            raise SystemExit(0)
        print(json.dumps(check(args.package, args.fallback, args.removed, args.synthetic), sort_keys=True))
    except Exception as exc:
        # Do not echo user paths or decoder stderr in shareable evidence.
        print('CLIP CHECK FAILED: ' + type(exc).__name__)
        raise SystemExit(1)
