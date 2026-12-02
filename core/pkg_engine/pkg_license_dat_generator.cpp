#include "pkg_license_dat_generator.h"
#include "pkg_engine_crypto.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace themepkg::special {
namespace {
constexpr std::size_t kLicenseDatSize = 0x400;
constexpr std::size_t kSignedSize = 0x300;
constexpr std::size_t kSecretOffset = 0x270;
constexpr std::size_t kSecretSize = 0x90;
constexpr std::size_t kSignatureOffset = 0x300;
constexpr std::uint64_t kStartTime = 1364222275ull;
constexpr std::uint64_t kEndTime = 0x7FFFFFFFFFFFFFFFull;
constexpr std::uint16_t kLicenseTypeDebug0 = 0x0200;
constexpr std::uint16_t kDrmTypePs4 = 0x000F;
constexpr std::uint16_t kContentTypeAc = 0x001B;

using Big1024 = std::array<std::uint32_t, 32>;
using Big2048 = std::array<std::uint32_t, 64>;

// LibOrbisPkg Keys.rif_debug_key. This is a publicly documented debug key,
// not a Sony retail license key.
constexpr char kRifDebugAesKeyHex[] = "96C2268D69261C8B1E3B6BFF2FE04E12";

// LibOrbisPkg RSAKeyset.DebugRifKeyset, stored as big-endian hexadecimal.
constexpr char kRifDpHex[] =
    "CD9A61B0B8D5B4E4E4F6ABF727B756596BB911E7F483AFB973997F49A29CF0B5"
    "6D37821415F1048AD48EEB2E1FE281A9626EB1687562F30FFED491879878BF26"
    "B50758D0EE3F21E8C80F5FFA1C64744952EBE7EEDEBA23264AF69C1A093FB90B"
    "36261ABEA976E6F269DEFFAFCC0C9A6603860A1F49A410B6BCC37C88E8CE4BD9";
constexpr char kRifDqHex[] =
    "B373A359E697C0AB3B68FC39ACDB44B1B49E354DBEC536696C3DC5FCFE4B2FD"
    "C86804696401A0D6EFA8CE04791ACAD952B8E1FF20A45F8299570C6885F71039"
    "979BC8471BDE8848C0ED47B3074571A95E790198DAD8B4C4EC3E76B238601EE"
    "9BE02F15A22C4C39D3DF9C3901F18C444A1544DC51F722D77F417F68FAEE56E805";
constexpr char kRifQInvHex[] =
    "C03243D38C3DB4D2488C424124946C80C9C179367FACC3FF6A25EB2CFBD42BA"
    "0EBFE25E9C677CEFE2D23FED0F40FD97ED5A57D1FC0E8E8EC805BC7FDE2BD94"
    "A62BDD6A604554ABCA429C6A6CBF3C84F9A50E630C5158626D5AB73C3F491AD"
    "093B84F1A6C5FC5E5A975D4869EDF870F27B026784EFBC18A4A243F7F8F9A1251CB";
constexpr char kRifModulusHex[] =
    "C2D244BCDD843FD9C522AFF7FC888A3380ED8EE2CC81F7ECF81C79BF02BB128E"
    "6168291B15B65EC6F8BF5AE03B6A6CD9D6F575ABA06F3481349A5BADED31E3C"
    "6EA1AD11322BBB3DAB3B253BD457987AD0A017218102949F4417FD6470C72929E"
    "E9BB95A95D79EBE4307690454B9D9CCF9203608C4B6CB37A3A0539A066A935CF"
    "B9FAAD9CABEBE46A8CE93BCC72126263BD80C4EE372B3203A309F7A06157AD0D"
    "CF15989E4E49F8B5A35C27EE4504EAE44BBC8F87ED191E467563C45BD5BC092F"
    "0273193C585549664C11EC0F09FAA5560A5A6356ADA00D8608C1E6B61322492F"
    "7CDB4C56970EC2D92E87BC0E67C01B58BC642BC26EE2932EB56B70A4429F64C1";
constexpr char kRifPrime1Hex[] =
    "E562E17F9F8608E261D3D042E2C4B6A851091914A43A114C33A59C015E34B63F"
    "021ACA47F14F3B352A0720ECD8C115D9CA034FB8E809733F85B741D5513E7BE"
    "3532B488B8ECBBAF7E060F5350E6FB0D92A99D0FF6014ED40EAF8D70BC38D8CE"
    "881B3759315B37DF639601A00E7C327ADA433D53EA435486F22EF5DDD7D7B6105";
constexpr char kRifPrime2Hex[] =
    "D96CC20CF7AED1F33B3B491E9F129CA1781F351D98261371F909FDF0AD3855B7"
    "EE61047251872E0584B11D0C0DDBD4253E26EDEAB8F749FEA294E6F20892A785"
    "F530B98422BFCaf05FCB31203449167634CC7ACB96FE787A41FE9AA223F76880"
    "D6CE4A78A5B70577811FDE5EA86E3E87EC44D269C654916B5E138A038705318D";

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    throw std::invalid_argument("invalid hexadecimal RSA key material");
}

Big1024 parse_big1024(const char* hex) {
    const std::string s(hex);
    if (s.size() != 256) throw std::logic_error("RIF RSA CRT component must be 1024 bits");
    Big1024 out{};
    for (std::size_t i = 0; i < 128; ++i) {
        const auto byte = static_cast<std::uint8_t>((hex_nibble(s[2*i]) << 4) |
                                                     hex_nibble(s[2*i + 1]));
        const std::size_t reverse = 127 - i;
        out[reverse / 4] |= static_cast<std::uint32_t>(byte) << ((reverse % 4) * 8);
    }
    return out;
}

Big2048 parse_big2048(const char* hex) {
    const std::string s(hex);
    if (s.size() != 512) throw std::logic_error("RIF RSA modulus must be 2048 bits");
    Big2048 out{};
    for (std::size_t i = 0; i < 256; ++i) {
        const auto byte = static_cast<std::uint8_t>((hex_nibble(s[2*i]) << 4) |
                                                     hex_nibble(s[2*i + 1]));
        const std::size_t reverse = 255 - i;
        out[reverse / 4] |= static_cast<std::uint32_t>(byte) << ((reverse % 4) * 8);
    }
    return out;
}

std::uint8_t parse_hex_byte(const char* hex, std::size_t index) {
    return static_cast<std::uint8_t>((hex_nibble(hex[index * 2]) << 4) |
                                     hex_nibble(hex[index * 2 + 1]));
}

int compare(const Big1024& a, const Big1024& b) {
    for (std::size_t i = a.size(); i-- > 0;) {
        if (a[i] < b[i]) return -1;
        if (a[i] > b[i]) return 1;
    }
    return 0;
}

Big1024 subtract(const Big1024& a, const Big1024& b) {
    Big1024 out{};
    std::uint64_t borrow = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::uint64_t av = a[i];
        const std::uint64_t bv = static_cast<std::uint64_t>(b[i]) + borrow;
        out[i] = static_cast<std::uint32_t>(av - bv);
        borrow = av < bv ? 1u : 0u;
    }
    return out;
}

Big1024 add_mod(const Big1024& a, const Big1024& b, const Big1024& modulus) {
    Big1024 out{};
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::uint64_t value = static_cast<std::uint64_t>(a[i]) + b[i] + carry;
        out[i] = static_cast<std::uint32_t>(value);
        carry = value >> 32;
    }
    // a,b < modulus, therefore one subtraction is sufficient. When carry is
    // set, subtraction on the low 1024 bits is the wrapped 2^1024 operation.
    if (carry || compare(out, modulus) >= 0) out = subtract(out, modulus);
    return out;
}

Big1024 subtract_mod(const Big1024& a, const Big1024& b, const Big1024& modulus) {
    if (compare(a, b) >= 0) return subtract(a, b);
    return subtract(modulus, subtract(b, a));
}

Big1024 multiply_mod(const Big1024& a, const Big1024& b, const Big1024& modulus) {
    Big1024 result{};
    Big1024 current = a;
    for (std::size_t i = 0; i < b.size(); ++i) {
        std::uint32_t word = b[i];
        for (unsigned bit = 0; bit < 32; ++bit) {
            if (word & 1u) result = add_mod(result, current, modulus);
            word >>= 1u;
            current = add_mod(current, current, modulus);
        }
    }
    return result;
}

Big1024 power_mod(const Big1024& base, const Big1024& exponent, const Big1024& modulus) {
    Big1024 result{};
    result[0] = 1;
    for (std::size_t i = exponent.size(); i-- > 0;) {
        for (int bit = 31; bit >= 0; --bit) {
            result = multiply_mod(result, result, modulus);
            if ((exponent[i] >> bit) & 1u) result = multiply_mod(result, base, modulus);
        }
    }
    return result;
}

Big1024 reduce_2048(const std::array<std::uint8_t, 256>& value,
                    const Big1024& modulus) {
    Big1024 rem{};
    Big1024 one{};
    one[0] = 1;
    for (std::uint8_t byte : value) {
        for (int bit = 7; bit >= 0; --bit) {
            rem = add_mod(rem, rem, modulus);
            if ((byte >> bit) & 1u) rem = add_mod(rem, one, modulus);
        }
    }
    return rem;
}

Big2048 multiply_1024(const Big1024& a, const Big1024& b) {
    Big2048 out{};
    for (std::size_t i = 0; i < 32; ++i) {
        std::uint64_t carry = 0;
        for (std::size_t j = 0; j < 32; ++j) {
            const std::uint64_t value = static_cast<std::uint64_t>(a[i]) * b[j] +
                                        out[i + j] + carry;
            out[i + j] = static_cast<std::uint32_t>(value);
            carry = value >> 32;
        }
        std::size_t k = i + 32;
        while (carry && k < out.size()) {
            const std::uint64_t value = static_cast<std::uint64_t>(out[k]) + carry;
            out[k] = static_cast<std::uint32_t>(value);
            carry = value >> 32;
            ++k;
        }
        if (carry) throw std::logic_error("RSA CRT multiplication overflow");
    }
    return out;
}

void add_low_1024(Big2048& value, const Big1024& addend) {
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < 32; ++i) {
        const std::uint64_t sum = static_cast<std::uint64_t>(value[i]) + addend[i] + carry;
        value[i] = static_cast<std::uint32_t>(sum);
        carry = sum >> 32;
    }
    std::size_t i = 32;
    while (carry && i < value.size()) {
        const std::uint64_t sum = static_cast<std::uint64_t>(value[i]) + carry;
        value[i] = static_cast<std::uint32_t>(sum);
        carry = sum >> 32;
        ++i;
    }
    if (carry) throw std::logic_error("RSA CRT recombination overflow");
}

std::array<std::uint8_t, 256> to_be(const Big2048& value) {
    std::array<std::uint8_t, 256> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::size_t reverse = 255 - i;
        out[i] = static_cast<std::uint8_t>(value[reverse / 4] >> ((reverse % 4) * 8));
    }
    return out;
}

std::array<std::uint8_t, 256> rsa_debug_private_crt(
    const std::array<std::uint8_t, 256>& encoded_message) {
    const Big1024 p = parse_big1024(kRifPrime1Hex);
    const Big1024 q = parse_big1024(kRifPrime2Hex);
    const Big1024 dp = parse_big1024(kRifDpHex);
    const Big1024 dq = parse_big1024(kRifDqHex);
    const Big1024 qinv = parse_big1024(kRifQInvHex);
    const Big1024 mp_base = reduce_2048(encoded_message, p);
    const Big1024 mq_base = reduce_2048(encoded_message, q);
    const Big1024 mp = power_mod(mp_base, dp, p);
    const Big1024 mq = power_mod(mq_base, dq, q);

    // RSA CRT: h = (m1 - m2) * qInv mod p; result = m2 + q*h.
    // m2 can be >= p, so reduce it once (q and p are both 1024-bit primes).
    Big1024 mq_mod_p = mq;
    if (compare(mq_mod_p, p) >= 0) mq_mod_p = subtract(mq_mod_p, p);
    const Big1024 delta = subtract_mod(mp, mq_mod_p, p);
    const Big1024 h = multiply_mod(delta, qinv, p);
    Big2048 result = multiply_1024(q, h);
    add_low_1024(result, mq);

    const auto signature = to_be(result);
    // Verify the embedded CRT key is internally consistent with its modulus.
    // This catches accidental transcription errors before emitting a RIF.
    const Big2048 product = multiply_1024(p, q);
    if (product != parse_big2048(kRifModulusHex))
        throw std::logic_error("LibOrbisPkg debug RIF RSA key components do not match modulus");
    return signature;
}

std::array<std::uint8_t, 256> sign_sha256_debug(const themepkg::crypto::Hash256& hash) {
    // PKCS#1 v1.5 DigestInfo(SHA-256), followed by the debug RSA private op.
    constexpr char kDigestInfoHex[] = "3031300D060960864801650304020105000420";
    std::array<std::uint8_t, 256> encoded{};
    encoded[0] = 0x00;
    encoded[1] = 0x01;
    constexpr std::size_t digest_info_size = 19;
    constexpr std::size_t tail_size = digest_info_size + 32;
    constexpr std::size_t ps_size = encoded.size() - 3 - tail_size;
    std::fill(encoded.begin() + 2, encoded.begin() + 2 + ps_size, 0xFF);
    encoded[2 + ps_size] = 0x00;
    for (std::size_t i = 0; i < digest_info_size; ++i)
        encoded[3 + ps_size + i] = parse_hex_byte(kDigestInfoHex, i);
    std::copy(hash.begin(), hash.end(), encoded.begin() + 3 + ps_size + digest_info_size);
    return rsa_debug_private_crt(encoded);
}

void put_be16(std::uint8_t* out, std::uint16_t value) {
    out[0] = static_cast<std::uint8_t>(value >> 8);
    out[1] = static_cast<std::uint8_t>(value);
}
void put_be32(std::uint8_t* out, std::uint32_t value) {
    out[0] = static_cast<std::uint8_t>(value >> 24);
    out[1] = static_cast<std::uint8_t>(value >> 16);
    out[2] = static_cast<std::uint8_t>(value >> 8);
    out[3] = static_cast<std::uint8_t>(value);
}
void put_be64(std::uint8_t* out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        out[i] = static_cast<std::uint8_t>(value >> (56 - 8 * i));
}

themepkg::crypto::Key128 rif_debug_aes_key() {
    themepkg::crypto::Key128 key{};
    for (std::size_t i = 0; i < key.size(); ++i)
        key[i] = parse_hex_byte(kRifDebugAesKeyHex, i);
    return key;
}

std::array<std::uint8_t, kSecretSize> encrypt_secret_cbc(
    const std::array<std::uint8_t, kSecretSize>& plaintext,
    const themepkg::crypto::Key128& key,
    const themepkg::crypto::Key128& iv) {
    std::array<std::uint8_t, kSecretSize> out{};
    auto previous = iv;
    for (std::size_t offset = 0; offset < plaintext.size(); offset += 16) {
        std::array<std::uint8_t, 16> block{};
        for (std::size_t i = 0; i < 16; ++i)
            block[i] = static_cast<std::uint8_t>(plaintext[offset + i] ^ previous[i]);
        themepkg::crypto::aes128_encrypt_block(key, block);
        std::copy(block.begin(), block.end(), out.begin() + static_cast<std::ptrdiff_t>(offset));
        previous = block;
    }
    return out;
}

} // namespace

std::vector<std::uint8_t> generate_theme_license_dat(
    const std::string& content_id,
    const std::vector<std::uint8_t>& entitlement_key) {
    if (content_id.size() != 36)
        throw std::invalid_argument("PS4 Content ID must contain exactly 36 ASCII characters");
    for (unsigned char ch : content_id) {
        if (ch < 0x20 || ch > 0x7E)
            throw std::invalid_argument("PS4 Content ID must contain printable ASCII characters");
    }
    if (!entitlement_key.empty() && entitlement_key.size() != 16)
        throw std::invalid_argument("Entitlement key must be empty or exactly 16 bytes");

    std::vector<std::uint8_t> out(kLicenseDatSize, 0);
    out[0] = 'R'; out[1] = 'I'; out[2] = 'F'; out[3] = 0;
    put_be16(out.data() + 0x04, 1);                 // Version
    put_be16(out.data() + 0x06, 0xFFFF);            // Unknown = -1
    put_be64(out.data() + 0x08, 0);                 // PSN account ID
    put_be64(out.data() + 0x10, kStartTime);        // LibOrbisPkg debug timestamp
    put_be64(out.data() + 0x18, kEndTime);          // Int64.MaxValue
    std::copy(content_id.begin(), content_id.end(), out.begin() + 0x20);
    // 0x44..0x4F remains 12-byte NUL padding.
    put_be16(out.data() + 0x50, kLicenseTypeDebug0);
    put_be16(out.data() + 0x52, kDrmTypePs4);
    put_be16(out.data() + 0x54, kContentTypeAc);
    put_be16(out.data() + 0x56, 0);                 // SKU flag for AC themes
    put_be32(out.data() + 0x58, 0);                 // Flags
    put_be32(out.data() + 0x5C, 0);                 // Unknown
    put_be32(out.data() + 0x60, 0);                 // Unknown
    put_be32(out.data() + 0x64, 1);                 // Unknown
    put_be32(out.data() + 0x68, 0);                 // Unknown flag
    // 0x6C..0x23F remains zero-filled (reserved/padding).
    // 0x240..0x25F is a zero-filled DiscKey, matching LibOrbisPkg debug AC.

    std::array<std::uint8_t, 48> content_id_padded{};
    std::copy(content_id.begin(), content_id.end(), content_id_padded.begin());
    const auto content_hash = themepkg::crypto::sha256(content_id_padded.data(), content_id_padded.size());
    themepkg::crypto::Key128 secret_iv{};
    std::copy(content_hash.begin(), content_hash.begin() + 16, secret_iv.begin());
    std::copy(secret_iv.begin(), secret_iv.end(), out.begin() + 0x260);

    std::array<std::uint8_t, kSecretSize> secret_plain{};
    std::copy(content_hash.begin() + 16, content_hash.end(), secret_plain.begin());
    if (!entitlement_key.empty())
        std::copy(entitlement_key.begin(), entitlement_key.end(), secret_plain.begin() + 0x70);
    const auto secret_cipher = encrypt_secret_cbc(secret_plain, rif_debug_aes_key(), secret_iv);
    std::copy(secret_cipher.begin(), secret_cipher.end(), out.begin() + static_cast<std::ptrdiff_t>(kSecretOffset));

    const auto signed_hash = themepkg::crypto::sha256(out.data(), kSignedSize);
    const auto signature = sign_sha256_debug(signed_hash);
    std::copy(signature.begin(), signature.end(), out.begin() + static_cast<std::ptrdiff_t>(kSignatureOffset));
    return out;
}

} // namespace themepkg::special
