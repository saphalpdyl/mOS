"""Minimal pcap reader (stdlib only): classic pcap, either byte order, us or ns timestamps."""

import struct

MAGICS = {
    0xA1B2C3D4: "<", 0xA1B23C4D: "<",  # written little-endian, us / ns
    0xD4C3B2A1: ">", 0x4D3CB2A1: ">",
}


def read_frames(path):
    with open(path, "rb") as f:
        hdr = f.read(24)
        if len(hdr) < 24:
            raise ValueError(f"{path}: not a pcap file")
        magic = struct.unpack("<I", hdr[:4])[0]
        if magic not in MAGICS:
            raise ValueError(f"{path}: unknown pcap magic {magic:#x} (pcapng is not supported)")
        endian = MAGICS[magic]

        frames = []
        while True:
            rec = f.read(16)
            if len(rec) < 16:
                return frames
            _, _, incl_len, _ = struct.unpack(endian + "IIII", rec)
            frames.append(f.read(incl_len))
