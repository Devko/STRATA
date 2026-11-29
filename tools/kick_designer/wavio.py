"""WAV read/write in plain numpy (no scipy): PCM 16/24/32, float 32/64, WAVE_FORMAT_EXTENSIBLE.

read() returns (mono float64, rate) unless keep_channels; write() writes 16-bit PCM with TPDF
dither off by default (renders are deterministic) and hard-limits to +-1."""
import struct
import numpy as np


def read(path, keep_channels=False):
    data = open(path, "rb").read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a WAV file")
    pos, fmt, ch, sr, bits, raw = 12, None, 1, 48000, 16, b""
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        size = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch, sr = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
            if fmt == 0xFFFE:
                fmt = struct.unpack("<H", body[24:26])[0]
        elif cid == b"data":
            raw = body
        pos += 8 + size + (size & 1)
    if fmt == 3:
        dt = np.float32 if bits == 32 else np.float64
        w = bits // 8
        x = np.frombuffer(raw[:len(raw) // w * w], dtype=dt).astype(np.float64)
    elif bits == 16:
        x = np.frombuffer(raw[:len(raw) // 2 * 2], dtype="<i2") / 32768.0
    elif bits == 24:
        b = np.frombuffer(raw[:len(raw) // 3 * 3], dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v / float(1 << 23)
    elif bits == 32:
        x = np.frombuffer(raw[:len(raw) // 4 * 4], dtype="<i4") / 2147483648.0
    elif bits == 8:
        x = (np.frombuffer(raw, dtype=np.uint8).astype(np.float64) - 128) / 128.0
    else:
        raise ValueError(f"{path}: {bits}-bit not supported")
    x = x[:len(x) // ch * ch].reshape(-1, ch)
    if not keep_channels:
        x = x.mean(axis=1)
    return x, sr


def write(path, x, sr=48000):
    """Mono (or (n, ch)) float -> 16-bit PCM WAV. Values beyond +-1 are clipped."""
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 1:
        x = x[:, None]
    ch = x.shape[1]
    pcm = np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2").tobytes()
    hdr = b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, ch, sr, sr * ch * 2, ch * 2, 16)
    hdr += b"data" + struct.pack("<I", len(pcm))
    with open(path, "wb") as f:
        f.write(hdr + pcm)


def load48(path):
    """Mono float at 48 kHz (band-limited FFT resample if the file has another rate)."""
    x, sr = read(path)
    if sr != 48000:
        from dsp import resample
        x = resample(x, sr, 48000)
    return x
