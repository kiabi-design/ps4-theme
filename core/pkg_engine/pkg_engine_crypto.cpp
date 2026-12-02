#include "pkg_engine_crypto.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <ios>

namespace themepkg::crypto {
namespace {

constexpr std::array<uint32_t, 64> K = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

constexpr uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

uint32_t load_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
            static_cast<uint32_t>(p[3]);
}
void store_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v >> 24);
    p[1] = static_cast<uint8_t>(v >> 16);
    p[2] = static_cast<uint8_t>(v >> 8);
    p[3] = static_cast<uint8_t>(v);
}
void store_le32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}
void store_le64(uint8_t* p, uint64_t v) {
    for (unsigned i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (i * 8));
}

uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t out = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (b & 1u) out ^= a;
        const bool hi = (a & 0x80u) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1Bu;
        b = static_cast<uint8_t>(b >> 1);
    }
    return out;
}
uint8_t gf_pow(uint8_t a, unsigned n) {
    uint8_t out = 1;
    while (n) {
        if (n & 1u) out = gf_mul(out, a);
        a = gf_mul(a, a);
        n >>= 1;
    }
    return out;
}
uint8_t rotl8(uint8_t x, unsigned n) {
    return static_cast<uint8_t>((x << n) | (x >> (8 - n)));
}
const std::array<uint8_t, 256>& sbox() {
    static const std::array<uint8_t, 256> table = [] {
        std::array<uint8_t, 256> t{};
        for (unsigned i = 0; i < 256; ++i) {
            const uint8_t x = i == 0 ? 0 : gf_pow(static_cast<uint8_t>(i), 254);
            t[i] = static_cast<uint8_t>(x ^ rotl8(x,1) ^ rotl8(x,2) ^
                                        rotl8(x,3) ^ rotl8(x,4) ^ 0x63u);
        }
        return t;
    }();
    return table;
}
const std::array<uint8_t, 256>& inv_sbox() {
    static const std::array<uint8_t, 256> table = [] {
        std::array<uint8_t, 256> t{};
        const auto& forward = sbox();
        for (unsigned i = 0; i < 256; ++i) t[forward[i]] = static_cast<uint8_t>(i);
        return t;
    }();
    return table;
}

struct Aes128 {
    std::array<uint8_t, 176> round_keys{};

    explicit Aes128(const Key128& key) {
        std::copy(key.begin(), key.end(), round_keys.begin());
        unsigned generated = 16;
        uint8_t rcon = 1;
        uint8_t temp[4]{};
        while (generated < round_keys.size()) {
            for (unsigned i = 0; i < 4; ++i) temp[i] = round_keys[generated - 4 + i];
            if ((generated % 16) == 0) {
                const uint8_t first = temp[0];
                temp[0] = static_cast<uint8_t>(sbox()[temp[1]] ^ rcon);
                temp[1] = sbox()[temp[2]];
                temp[2] = sbox()[temp[3]];
                temp[3] = sbox()[first];
                rcon = gf_mul(rcon, 2);
            }
            for (unsigned i = 0; i < 4; ++i) {
                round_keys[generated] = static_cast<uint8_t>(round_keys[generated - 16] ^ temp[i]);
                ++generated;
            }
        }
    }

    void add_round_key(uint8_t* s, unsigned round) const {
        const size_t base = static_cast<size_t>(round) * 16;
        for (unsigned i = 0; i < 16; ++i) s[i] ^= round_keys[base + i];
    }
    static void sub_bytes(uint8_t* s) {
        const auto& box = sbox();
        for (unsigned i = 0; i < 16; ++i) s[i] = box[s[i]];
    }
    static void inv_sub_bytes(uint8_t* s) {
        const auto& box = inv_sbox();
        for (unsigned i = 0; i < 16; ++i) s[i] = box[s[i]];
    }
    static void shift_rows(uint8_t* s) {
        uint8_t t[16];
        for (unsigned r = 0; r < 4; ++r)
            for (unsigned c = 0; c < 4; ++c)
                t[r + 4*c] = s[r + 4*((c+r)&3u)];
        std::copy(t, t + 16, s);
    }
    static void inv_shift_rows(uint8_t* s) {
        uint8_t t[16];
        for (unsigned r = 0; r < 4; ++r)
            for (unsigned c = 0; c < 4; ++c)
                t[r + 4*c] = s[r + 4*((c+4-r)&3u)];
        std::copy(t, t + 16, s);
    }
    static void mix_columns(uint8_t* s) {
        for (unsigned c = 0; c < 4; ++c) {
            uint8_t* a = s + 4*c;
            const uint8_t x0=a[0], x1=a[1], x2=a[2], x3=a[3];
            a[0] = static_cast<uint8_t>(gf_mul(x0,2)^gf_mul(x1,3)^x2^x3);
            a[1] = static_cast<uint8_t>(x0^gf_mul(x1,2)^gf_mul(x2,3)^x3);
            a[2] = static_cast<uint8_t>(x0^x1^gf_mul(x2,2)^gf_mul(x3,3));
            a[3] = static_cast<uint8_t>(gf_mul(x0,3)^x1^x2^gf_mul(x3,2));
        }
    }
    static void inv_mix_columns(uint8_t* s) {
        for (unsigned c = 0; c < 4; ++c) {
            uint8_t* a = s + 4*c;
            const uint8_t x0=a[0], x1=a[1], x2=a[2], x3=a[3];
            a[0] = static_cast<uint8_t>(gf_mul(x0,14)^gf_mul(x1,11)^gf_mul(x2,13)^gf_mul(x3,9));
            a[1] = static_cast<uint8_t>(gf_mul(x0,9)^gf_mul(x1,14)^gf_mul(x2,11)^gf_mul(x3,13));
            a[2] = static_cast<uint8_t>(gf_mul(x0,13)^gf_mul(x1,9)^gf_mul(x2,14)^gf_mul(x3,11));
            a[3] = static_cast<uint8_t>(gf_mul(x0,11)^gf_mul(x1,13)^gf_mul(x2,9)^gf_mul(x3,14));
        }
    }
    void encrypt(uint8_t* block) const {
        add_round_key(block, 0);
        for (unsigned r = 1; r < 10; ++r) {
            sub_bytes(block); shift_rows(block); mix_columns(block); add_round_key(block, r);
        }
        sub_bytes(block); shift_rows(block); add_round_key(block, 10);
    }
    void decrypt(uint8_t* block) const {
        add_round_key(block, 10);
        for (int r = 9; r >= 1; --r) {
            inv_shift_rows(block); inv_sub_bytes(block); add_round_key(block, static_cast<unsigned>(r)); inv_mix_columns(block);
        }
        inv_shift_rows(block); inv_sub_bytes(block); add_round_key(block, 0);
    }
};

void sha_transform(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (unsigned i = 0; i < 16; ++i) w[i] = load_be32(block + 4*i);
    for (unsigned i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3);
        const uint32_t s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=state[0], b=state[1], c=state[2], d=state[3];
    uint32_t e=state[4], f=state[5], g=state[6], h=state[7];
    for (unsigned i = 0; i < 64; ++i) {
        const uint32_t S1=rotr(e,6)^rotr(e,11)^rotr(e,25);
        const uint32_t ch=(e&f)^(~e&g);
        const uint32_t t1=h+S1+ch+K[i]+w[i];
        const uint32_t S0=rotr(a,2)^rotr(a,13)^rotr(a,22);
        const uint32_t maj=(a&b)^(a&c)^(b&c);
        const uint32_t t2=S0+maj;
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    state[0]+=a; state[1]+=b; state[2]+=c; state[3]+=d;
    state[4]+=e; state[5]+=f; state[6]+=g; state[7]+=h;
}

} // namespace

Hash256 sha256(const uint8_t* data, size_t size) {
    uint32_t state[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                         0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    size_t offset = 0;
    while (size - offset >= 64) {
        sha_transform(state, data + offset);
        offset += 64;
    }
    uint8_t tail[128]{};
    const size_t remaining = size - offset;
    if (remaining) std::memcpy(tail, data + offset, remaining);
    tail[remaining] = 0x80;
    const size_t padded = remaining < 56 ? 64 : 128;
    const uint64_t bit_length = static_cast<uint64_t>(size) * 8u;
    for (unsigned i = 0; i < 8; ++i)
        tail[padded - 1 - i] = static_cast<uint8_t>(bit_length >> (8*i));
    sha_transform(state, tail);
    if (padded == 128) sha_transform(state, tail + 64);
    Hash256 out{};
    for (unsigned i = 0; i < 8; ++i) store_be32(out.data() + 4*i, state[i]);
    return out;
}

Hash256 hmac_sha256(const uint8_t* key, size_t key_size,
                    const uint8_t* data, size_t data_size) {
    std::array<uint8_t, 64> key_block{};
    if (key_size > key_block.size()) {
        const auto digest = sha256(key, key_size);
        std::copy(digest.begin(), digest.end(), key_block.begin());
    } else if (key_size) {
        std::copy(key, key + key_size, key_block.begin());
    }
    std::vector<uint8_t> inner(64 + data_size);
    std::vector<uint8_t> outer(64 + 32);
    for (size_t i = 0; i < 64; ++i) {
        inner[i] = static_cast<uint8_t>(key_block[i] ^ 0x36u);
        outer[i] = static_cast<uint8_t>(key_block[i] ^ 0x5cu);
    }
    if (data_size) std::copy(data, data + data_size, inner.begin() + 64);
    const Hash256 inner_hash = sha256(inner.data(), inner.size());
    std::copy(inner_hash.begin(), inner_hash.end(), outer.begin() + 64);
    return sha256(outer.data(), outer.size());
}

Hash256 derive_content_key(const std::string& content_id,
                           const std::string& passcode,
                           uint32_t index) {
    if (content_id.size() != 36)
        throw std::invalid_argument("Content ID must contain exactly 36 ASCII characters.");
    if (passcode.size() != 32)
        throw std::invalid_argument("Passcode must contain exactly 32 ASCII characters.");
    std::vector<uint8_t> id(48, 0);
    for (size_t i = 0; i < content_id.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(content_id[i]);
        if (c > 0x7f) throw std::invalid_argument("Content ID must be ASCII.");
        id[i] = c;
    }
    std::vector<uint8_t> index_be(4);
    index_be[0] = static_cast<uint8_t>(index >> 24);
    index_be[1] = static_cast<uint8_t>(index >> 16);
    index_be[2] = static_cast<uint8_t>(index >> 8);
    index_be[3] = static_cast<uint8_t>(index);
    const Hash256 h1 = sha256(index_be.data(), index_be.size());
    const Hash256 h2 = sha256(id.data(), id.size());
    std::vector<uint8_t> combined;
    combined.reserve(96);
    combined.insert(combined.end(), h1.begin(), h1.end());
    combined.insert(combined.end(), h2.begin(), h2.end());
    for (unsigned char c : passcode) {
        if (c > 0x7f) throw std::invalid_argument("Passcode must be ASCII.");
        combined.push_back(c);
    }
    return sha256(combined.data(), combined.size());
}

Hash256 derive_pfs_subkey(const Key256& ekpfs,
                          const std::array<uint8_t, 16>& seed,
                          uint32_t index) {
    std::array<uint8_t, 20> message{};
    store_le32(message.data(), index);
    std::copy(seed.begin(), seed.end(), message.begin() + 4);
    return hmac_sha256(ekpfs.data(), ekpfs.size(), message.data(), message.size());
}

void aes128_encrypt_block(const Key128& key, std::array<uint8_t, 16>& block) {
    Aes128 cipher(key);
    cipher.encrypt(block.data());
}
void aes128_decrypt_block(const Key128& key, std::array<uint8_t, 16>& block) {
    Aes128 cipher(key);
    cipher.decrypt(block.data());
}

XtsKeys derive_pfs_xts_keys(const Key256& ekpfs,
                            const std::array<uint8_t, 16>& seed) {
    const Hash256 key = derive_pfs_subkey(ekpfs, seed, 1);
    XtsKeys out;
    std::copy(key.begin(), key.begin() + 16, out.tweak_key.begin());
    std::copy(key.begin() + 16, key.begin() + 32, out.data_key.begin());
    return out;
}

Key256 derive_pfs_sign_key(const Key256& ekpfs,
                           const std::array<uint8_t, 16>& seed) {
    return derive_pfs_subkey(ekpfs, seed, 2);
}

void aes128_xts_crypt_sector(std::vector<uint8_t>& sector,
                             uint64_t sector_number,
                             const XtsKeys& keys,
                             bool encrypt) {
    if (sector.empty() || (sector.size() % 16u) != 0)
        throw std::invalid_argument("AES-XTS sector length must be a non-zero multiple of 16 bytes.");
    const Aes128 data_cipher(keys.data_key);
    const Aes128 tweak_cipher(keys.tweak_key);
    uint8_t tweak[16]{};
    store_le64(tweak, sector_number);
    tweak_cipher.encrypt(tweak);

    for (size_t offset = 0; offset < sector.size(); offset += 16) {
        uint8_t block[16];
        for (unsigned i = 0; i < 16; ++i)
            block[i] = static_cast<uint8_t>(sector[offset + i] ^ tweak[i]);
        if (encrypt) data_cipher.encrypt(block);
        else data_cipher.decrypt(block);
        for (unsigned i = 0; i < 16; ++i)
            sector[offset + i] = static_cast<uint8_t>(block[i] ^ tweak[i]);

        unsigned carry = 0;
        for (unsigned i = 0; i < 16; ++i) {
            const uint8_t old = tweak[i];
            tweak[i] = static_cast<uint8_t>((old << 1) | carry);
            carry = static_cast<unsigned>((old & 0x80u) >> 7);
        }
        if (carry) tweak[0] ^= 0x87u;
    }
}


namespace {
void write_le32(std::ostream& out, uint32_t v) {
    uint8_t b[4] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8),
                    static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 24)};
    out.write(reinterpret_cast<const char*>(b), 4);
}
void write_le64(std::ostream& out, uint64_t v) {
    uint8_t b[8];
    for (unsigned i = 0; i < 8; ++i) b[i] = static_cast<uint8_t>(v >> (i * 8));
    out.write(reinterpret_cast<const char*>(b), 8);
}
}

void write_pfsc_wrapper(const std::string& inner_pfs_path,
                        const std::string& output_pfsc_path) {
    constexpr uint64_t block_size = 0x10000;
    std::ifstream input(inner_pfs_path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open inner PFS input.");
    input.seekg(0, std::ios::end);
    const std::streamoff end = input.tellg();
    if (end <= 0) throw std::runtime_error("Inner PFS is empty or unreadable.");
    const uint64_t input_size = static_cast<uint64_t>(end);
    if ((input_size % block_size) != 0)
        throw std::runtime_error("Inner PFS size must be aligned to 64 KiB.");
    const uint64_t num_blocks = input_size / block_size;
    if (num_blocks > (std::numeric_limits<uint64_t>::max() - 8) / 8)
        throw std::runtime_error("PFSC block table size overflow.");

    const uint64_t pointer_table_size = 8 + num_blocks * 8;
    const uint64_t extra_blocks = pointer_table_size > 0xFC00
        ? (pointer_table_size - 0xFC00 + block_size - 1) / block_size
        : 0;
    const uint64_t header_size = block_size + extra_blocks * block_size;

    std::ofstream output(output_pfsc_path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Cannot create PFSC output.");
    // PFSC header. Magic is big-endian ASCII "PFSC"; remaining fields are little-endian.
    const uint8_t magic[4] = {'P','F','S','C'};
    output.write(reinterpret_cast<const char*>(magic), 4);
    write_le32(output, 0);
    write_le32(output, 6);
    write_le32(output, static_cast<uint32_t>(block_size));
    write_le64(output, block_size);
    write_le64(output, 0x400);
    write_le64(output, header_size);
    write_le64(output, num_blocks * block_size);

    output.seekp(0x400, std::ios::beg);
    for (uint64_t i = 0; i <= num_blocks; ++i)
        write_le64(output, header_size + i * block_size);

    output.seekp(static_cast<std::streamoff>(header_size), std::ios::beg);
    input.clear();
    input.seekg(0, std::ios::beg);
    std::array<char, 64 * 1024> buffer{};
    uint64_t remaining = input_size;
    while (remaining) {
        const size_t amount = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
        input.read(buffer.data(), static_cast<std::streamsize>(amount));
        if (input.gcount() != static_cast<std::streamsize>(amount))
            throw std::runtime_error("Unexpected EOF while copying inner PFS to PFSC.");
        output.write(buffer.data(), static_cast<std::streamsize>(amount));
        if (!output) throw std::runtime_error("Failed while writing PFSC data.");
        remaining -= amount;
    }
    output.flush();
    if (!output) throw std::runtime_error("Failed to finalize PFSC output.");
}


} // namespace themepkg::crypto
