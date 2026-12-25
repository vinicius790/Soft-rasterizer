"""Golden FNV do projeto."""
FNV_OFF = 0xcbf29ce484222325
FNV_PRIME = 0x100000001b3

def fnv1a64(data: bytes) -> int:
    h = FNV_OFF
    for b in data:
        h ^= b
        h = (h * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h

def check_header(blob: bytes) -> bool:
    return blob.startswith(b"VEC1")
