/*
 * \brief  SHA-256 (FIPS 180-4), used as fingerprint of the saved original
 */

#ifndef _W1__SHA256_H_
#define _W1__SHA256_H_

#include <w1/base.h>

namespace W1 {

	struct Sha256
	{
		char hex[65] { };

		static u32 _rot(u32 x, unsigned n) { return (x >> n) | (x << (32 - n)); }

		static void _block(u32 *h, u8 const *b)
		{
			static u32 const k[64] = {
				0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
				0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
				0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
				0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
				0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
				0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
				0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
				0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
				0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
				0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
				0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
			u32 w[64];
			for (unsigned i = 0; i < 16; i++)
				w[i] = u32(b[i*4]) << 24 | u32(b[i*4+1]) << 16
				     | u32(b[i*4+2]) << 8 | u32(b[i*4+3]);
			for (unsigned i = 16; i < 64; i++)
				w[i] = w[i-16] + w[i-7]
				     + (_rot(w[i-15],7) ^ _rot(w[i-15],18) ^ (w[i-15] >> 3))
				     + (_rot(w[i-2],17) ^ _rot(w[i-2],19) ^ (w[i-2] >> 10));
			u32 v[8];
			for (unsigned i = 0; i < 8; i++) v[i] = h[i];
			for (unsigned i = 0; i < 64; i++) {
				u32 const t1 = v[7] + (_rot(v[4],6) ^ _rot(v[4],11) ^ _rot(v[4],25))
				             + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
				u32 const t2 = (_rot(v[0],2) ^ _rot(v[0],13) ^ _rot(v[0],22))
				             + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
				for (unsigned j = 7; j; j--) v[j] = v[j-1];
				v[4] += t1;
				v[0] = t1 + t2;
			}
			for (unsigned i = 0; i < 8; i++) h[i] += v[i];
		}

		explicit Sha256(Str const &data)
		{
			u32 h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
			             0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
			size_t i = 0;
			for (; data.n - i >= 64; i += 64)
				_block(h, reinterpret_cast<u8 const *>(data.p + i));

			u8 tail[128] { };
			size_t const rest = data.n - i;
			for (size_t j = 0; j < rest; j++) tail[j] = data.at(i + j);
			tail[rest] = 0x80;
			size_t const len = rest < 56 ? 64 : 128;
			u64 const bits = u64(data.n)*8;
			for (unsigned j = 0; j < 8; j++) tail[len - 1 - j] = u8(bits >> (8*j));
			_block(h, tail);
			if (len == 128) _block(h, tail + 64);

			for (unsigned j = 0; j < 64; j++)
				hex[j] = "0123456789abcdef"[(h[j/8] >> (28 - 4*(j%8))) & 15];
		}
	};
}

#endif /* _W1__SHA256_H_ */
