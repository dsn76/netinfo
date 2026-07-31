#!/usr/bin/env python3
"""Minimal authoritative DNS stub for netinfo integration tests."""

import socket
import struct
import sys
import threading

# name -> list of TXT strings (each string is one character-string)
ZONE = {
    "_netinfo.example.com": [
        "title=Example Inc",
        "children=services,contacts",
    ],
    "_netinfo.services.example.com": [
        "title=Public services",
        "children=api,git",
    ],
    "_netinfo.api.example.com": [
        "title=REST API",
        "version=3",
        "protocol=https",
    ],
    "_netinfo.git.example.com": [
        "title=Git Repository",
        "protocol=ssh",
    ],
    "_netinfo.contacts.example.com": [
        "children=admin",
    ],
    "_netinfo.admin.example.com": [
        "email=admin@example.com",
    ],
}


def encode_name(name: str) -> bytes:
    out = bytearray()
    if name.endswith("."):
        name = name[:-1]
    for label in name.split("."):
        b = label.encode()
        out.append(len(b))
        out.extend(b)
    out.append(0)
    return bytes(out)


def decode_name(data: bytes, offset: int):
    labels = []
    jumped = False
    start = offset
    while True:
        if offset >= len(data):
            raise ValueError("bad name")
        lab = data[offset]
        if lab == 0:
            offset += 1
            break
        if (lab & 0xC0) == 0xC0:
            if not jumped:
                start = offset + 2
            ptr = struct.unpack("!H", data[offset:offset + 2])[0] & 0x3FFF
            offset = ptr
            jumped = True
            continue
        offset += 1
        labels.append(data[offset:offset + lab].decode())
        offset += lab
    end = start if jumped else offset
    return ".".join(labels).lower(), end


def build_txt_rr(name: str, texts):
    rdata = bytearray()
    for t in texts:
        b = t.encode()
        if len(b) > 255:
            raise ValueError("txt too long")
        rdata.append(len(b))
        rdata.extend(b)
    # name pointer to question name at offset 12
    rr = struct.pack("!HHHIH", 0xC00C, 16, 1, 60, len(rdata)) + rdata
    return rr


def handle_query(data: bytes) -> bytes:
    if len(data) < 12:
        return b""
    tid, flags, qd, an, ns, ar = struct.unpack("!HHHHHH", data[:12])
    if qd < 1:
        return b""
    name, off = decode_name(data, 12)
    qtype, qclass = struct.unpack("!HH", data[off:off + 4])
    question = data[12:off + 4]

    records = ZONE.get(name)
    if qtype != 16 or records is None:
        # NXDOMAIN
        resp_flags = 0x8183  # QR RD RA NXDOMAIN
        return struct.pack("!HHHHHH", tid, resp_flags, 1, 0, 0, 0) + question

    resp_flags = 0x8180  # QR RD RA NOERROR
    answers = b"".join(build_txt_rr(name, [t]) for t in records)
    # one RR per TXT string to match "one key per TXT RR"
    return struct.pack("!HHHHHH", tid, resp_flags, 1, len(records), 0, 0) + question + answers


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 5353
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", port))
    print(f"mock dns on 127.0.0.1:{port}", flush=True)
    while True:
        data, addr = sock.recvfrom(65535)
        try:
            resp = handle_query(data)
            if resp:
                sock.sendto(resp, addr)
        except Exception as exc:
            print("error:", exc, file=sys.stderr)


if __name__ == "__main__":
    main()
