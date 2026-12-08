#!/usr/bin/env python3
"""Decode a length-prefixed Opus .frames.bin ([u8 size][opus packet]...) to WAV."""
import sys, av, numpy as np
inp = sys.argv[1] if len(sys.argv) > 1 else "captured.frames.bin"
out = sys.argv[2] if len(sys.argv) > 2 else inp.rsplit(".",1)[0] + ".decoded.wav"
data = open(inp, "rb").read()
dec = av.CodecContext.create("libopus", "r")
dec.sample_rate = 16000; dec.format = "s16"; dec.layout = "mono"
pcm = []
rate = None  # actual decoder output rate (libopus emits 48k regardless of request)
off = 0; n = 0
while off < len(data):
    size = data[off]; off += 1
    if size == 0 or off+size > len(data): break
    pkt = av.packet.Packet(data[off:off+size]); off += size; n += 1
    try:
        for fr in dec.decode(pkt):
            if rate is None: rate = fr.sample_rate
            pcm.append(fr.to_ndarray())
    except Exception: pass
for fr in dec.decode(None):
    if rate is None: rate = fr.sample_rate
    pcm.append(fr.to_ndarray())
if pcm:
    rate = rate or 16000
    samples = np.concatenate([p.reshape(-1) for p in pcm])
    import wave
    w = wave.open(out, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(samples.astype("<i2").tobytes()); w.close()
    print(f"decoded {n} opus packets -> {out} ({len(samples)/rate:.1f}s @ {rate} Hz)")
else:
    print(f"no audio decoded from {n} packets")
