"""The little of pycryptodome's AES that extract_jobmods.py uses, in plain Python: AES-128 in ECB and CBC."""
import struct

MODE_ECB, MODE_CBC, block_size = 1, 2, 16


def _tables():
    p = q = 1
    sbox = [0] * 256
    while True:                                   # p runs through the field, q is its inverse
        p ^= (p << 1) & 0xFF ^ (0x1B if p & 0x80 else 0)
        q ^= q << 1; q ^= q << 2; q ^= q << 4; q &= 0xFF
        if q & 0x80:
            q ^= 0x09
        x = q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4)
        sbox[p] = (x ^ 0x63) & 0xFF
        if p == 1:
            break
    sbox[0] = 0x63
    return sbox


def _mul(a, b):
    r = 0
    while b:
        if b & 1:
            r ^= a
        a = (a << 1) ^ (0x11B if a & 0x80 else 0)
        b >>= 1
    return r


S = _tables()
I = [0] * 256
for _i, _v in enumerate(S):
    I[_v] = _i
_ror = lambda x, n: (x >> n | x << (32 - n)) & 0xFFFFFFFF
E0 = [_mul(s, 2) << 24 | s << 16 | s << 8 | _mul(s, 3) for s in S]
E1, E2, E3 = ([_ror(x, n) for x in E0] for n in (8, 16, 24))
D0 = [_mul(s, 14) << 24 | _mul(s, 9) << 16 | _mul(s, 13) << 8 | _mul(s, 11) for s in I]
D1, D2, D3 = ([_ror(x, n) for x in D0] for n in (8, 16, 24))


def _word(t, a, b, c, d):
    return t[a >> 24] << 24 | t[b >> 16 & 255] << 16 | t[c >> 8 & 255] << 8 | t[d & 255]


class _AES:
    def __init__(self, key, mode, iv):
        if len(key) != 16:
            raise ValueError("only AES-128")
        w = list(struct.unpack(">4I", key)); rcon = 1
        for i in range(4, 44):
            t = w[-1]
            if i % 4 == 0:
                t = _ror(t, 24)
                t = _word(S, t, t, t, t) ^ rcon << 24
                rcon = _mul(rcon, 2)
            w.append(w[i - 4] ^ t)
        self.w, self.mode, self.iv = w, mode, bytes(iv or bytes(16))
        inv = lambda x: D0[S[x >> 24]] ^ D1[S[x >> 16 & 255]] ^ D2[S[x >> 8 & 255]] ^ D3[S[x & 255]]
        self.d = w[40:44] + [inv(x) for r in range(9, 0, -1) for x in w[4 * r:4 * r + 4]] + w[0:4]

    def _enc(self, block):
        k = self.w
        a, b, c, d = (x ^ y for x, y in zip(struct.unpack(">4I", block), k))
        for r in range(4, 40, 4):
            a, b, c, d = (E0[a >> 24] ^ E1[b >> 16 & 255] ^ E2[c >> 8 & 255] ^ E3[d & 255] ^ k[r],
                          E0[b >> 24] ^ E1[c >> 16 & 255] ^ E2[d >> 8 & 255] ^ E3[a & 255] ^ k[r + 1],
                          E0[c >> 24] ^ E1[d >> 16 & 255] ^ E2[a >> 8 & 255] ^ E3[b & 255] ^ k[r + 2],
                          E0[d >> 24] ^ E1[a >> 16 & 255] ^ E2[b >> 8 & 255] ^ E3[c & 255] ^ k[r + 3])
        return struct.pack(">4I", _word(S, a, b, c, d) ^ k[40], _word(S, b, c, d, a) ^ k[41],
                           _word(S, c, d, a, b) ^ k[42], _word(S, d, a, b, c) ^ k[43])

    def _dec(self, block):
        k = self.d
        a, b, c, d = (x ^ y for x, y in zip(struct.unpack(">4I", block), k))
        for r in range(4, 40, 4):
            a, b, c, d = (D0[a >> 24] ^ D1[d >> 16 & 255] ^ D2[c >> 8 & 255] ^ D3[b & 255] ^ k[r],
                          D0[b >> 24] ^ D1[a >> 16 & 255] ^ D2[d >> 8 & 255] ^ D3[c & 255] ^ k[r + 1],
                          D0[c >> 24] ^ D1[b >> 16 & 255] ^ D2[a >> 8 & 255] ^ D3[d & 255] ^ k[r + 2],
                          D0[d >> 24] ^ D1[c >> 16 & 255] ^ D2[b >> 8 & 255] ^ D3[a & 255] ^ k[r + 3])
        return struct.pack(">4I", _word(I, a, d, c, b) ^ k[40], _word(I, b, a, d, c) ^ k[41],
                           _word(I, c, b, a, d) ^ k[42], _word(I, d, c, b, a) ^ k[43])

    def _run(self, data, one, chain):
        if len(data) % 16:
            raise ValueError("not whole blocks")
        out = bytearray()
        for i in range(0, len(data), 16):
            out += one(bytes(data[i:i + 16]))
        if chain:
            before = self.iv + bytes(data[:-16])
            out = (int.from_bytes(out, "big") ^ int.from_bytes(before[:len(out)], "big")).to_bytes(len(out), "big")
            self.iv = bytes(data[-16:]) or self.iv
        return bytes(out)

    def encrypt(self, data):
        if self.mode != MODE_ECB:
            raise NotImplementedError("only ECB encrypts here")
        return self._run(data, self._enc, False)

    def decrypt(self, data):
        return self._run(data, self._dec, self.mode == MODE_CBC)


def new(key, mode, iv=None):
    return _AES(key, mode, iv)
