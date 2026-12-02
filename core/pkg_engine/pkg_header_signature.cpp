#include "pkg_header_signature.h"
#include "pkg_digest_engine.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace ps4theme::pkg { namespace {
constexpr std::size_t kLimbs=64;
const char* kModulusHex =
"d212fc335f6ddb831609628b0356273782d477853529392d526b8c4c8cfb06c1845be7d4f7bcd24e6245cd2abbd77776453655273fb3f5f98eda4befaa59aeb3"
"9bea5498d206326a58312ae0d44f90b50a7decf43a9c52672d99318e0c43e682fe0746e12e50d41f2d2f7ed908ba06b3bf2e203f4e3ffe44ffaa504357916994"
"49158282e40f4c8d9d2cc95b1d64bf888bd4c594e76547841ee57910fb989347b97d8512a640982cf792bc951932ede890560d65c1aa78c62e54fd5f54a1f67e"
"e5e05f61c120b4b9b4330870e4df8956ed012946775f8cb8a9f51e2eb3b9bfe009b78d28d4a6c3b81e1f07ebb4120b95b88530fddc3913d07cdc8fedf9c9a3c1";
using Big = std::array<std::uint32_t,kLimbs>;
int hexval(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;}
std::array<std::uint8_t,256> modulus_bytes(){std::array<std::uint8_t,256> o{};for(size_t i=0;i<256;i++)o[i]=static_cast<uint8_t>((hexval(kModulusHex[i*2])<<4)|hexval(kModulusHex[i*2+1]));return o;}
Big from_be(const std::uint8_t* p){Big a{};for(size_t i=0;i<256;i++){size_t rev=255-i; a[rev/4]|=static_cast<uint32_t>(p[i])<<((rev%4)*8);}return a;}
std::array<std::uint8_t,256> to_be(const Big& a){std::array<std::uint8_t,256> o{};for(size_t i=0;i<256;i++){size_t rev=255-i;o[i]=static_cast<uint8_t>(a[rev/4]>>((rev%4)*8));}return o;}
int cmp(const Big&a,const Big&b){for(size_t i=kLimbs;i-->0;){if(a[i]<b[i])return -1;if(a[i]>b[i])return 1;}return 0;}
Big sub(const Big&a,const Big&b){Big o{};uint64_t borrow=0;for(size_t i=0;i<kLimbs;i++){uint64_t av=a[i],bv=static_cast<uint64_t>(b[i])+borrow;o[i]=static_cast<uint32_t>(av-bv);borrow=av<bv;}return o;}
Big add_mod(const Big&a,const Big&b,const Big&n){Big o{};uint64_t carry=0;for(size_t i=0;i<kLimbs;i++){uint64_t v=static_cast<uint64_t>(a[i])+b[i]+carry;o[i]=static_cast<uint32_t>(v);carry=v>>32;}if(carry||cmp(o,n)>=0)o=sub(o,n);return o;}
Big mul_mod(const Big&a,const Big&b,const Big&n){Big result{},cur=a;for(size_t i=0;i<kLimbs;i++){uint32_t word=b[i];for(unsigned bit=0;bit<32;bit++){if(word&1U)result=add_mod(result,cur,n);word>>=1U;cur=add_mod(cur,cur,n);}}return result;}
std::array<std::uint8_t,256> rsa_exp65537(const std::array<std::uint8_t,256>& input,const std::array<std::uint8_t,256>& modbytes){const Big n=from_be(modbytes.data());const Big base=from_be(input.data());Big x=base;for(int i=0;i<16;i++)x=mul_mod(x,x,n);x=mul_mod(x,base,n);return to_be(x);}
class MT {public: explicit MT(const std::array<uint32_t,8>& seed){mt_[0]=0x012BD6AAU;for(uint32_t i=1;i<624;i++)mt_[i]=i+0x6C078965U*(mt_[i-1]^(mt_[i-1]>>30));uint32_t si=1,sj=0;for(int len=std::max(624,8);len>0;--len){mt_[si]=(mt_[si]^((mt_[si-1]^(mt_[si-1]>>30))*0x0019660DU))+seed[sj]+sj;si++;sj++;if(si>=624){mt_[0]=mt_[623];si=1;}if(sj>=8)sj=0;}for(int len=0;len<623;len++){mt_[si]=(mt_[si]^((mt_[si-1]^(mt_[si-1]>>30))*0x5D588B65U))-si;si++;if(si>=624){mt_[0]=mt_[623];si=1;}}mt_[0]=0x80000000U;index_=624;}
uint32_t next(){uint32_t y;if(index_>=624){for(uint32_t k=0;k<227;k++){y=(mt_[k]&0x80000000U)|(mt_[k+1]&0x7fffffffU);mt_[k]=mt_[k+397]^(y>>1)^((y&1U)?0x9908B0DFU:0U);}for(uint32_t k=227;k<623;k++){y=(mt_[k]&0x80000000U)|(mt_[k+1]&0x7fffffffU);mt_[k]=mt_[k-227]^(y>>1)^((y&1U)?0x9908B0DFU:0U);}y=(mt_[623]&0x80000000U)|(mt_[0]&0x7fffffffU);mt_[623]=mt_[396]^(y>>1)^((y&1U)?0x9908B0DFU:0U);index_=0;}y=mt_[index_++];y^=(y>>11)&0x001fffffU;y^=(y<<7)&0x9D2C5680U;y^=(y<<15)&0xEFC60000U;y^=(y>>18)&0x00003FFFU;return y;}
private:std::array<uint32_t,624>mt_{};uint32_t index_=0;};
std::array<uint8_t,256> make_signature(const uint8_t hash[32]){const auto mod=modulus_bytes();std::array<uint8_t,288> seedbuf{};std::copy(mod.begin(),mod.end(),seedbuf.begin());std::copy(hash,hash+32,seedbuf.begin()+256);uint8_t first[32],second[32];sha256(seedbuf.data(),seedbuf.size(),first);sha256(first,32,second);std::array<uint32_t,8> seed{};for(size_t i=0;i<8;i++)seed[i]=(uint32_t(second[i*4])<<24)|(uint32_t(second[i*4+1])<<16)|(uint32_t(second[i*4+2])<<8)|second[i*4+3];MT mt(seed);std::array<uint8_t,256> padded{};padded[0]=0;padded[1]=2;padded[223]=0;std::copy(hash,hash+32,padded.begin()+224);size_t k=2;while(k<223){uint8_t source[48];for(size_t i=0;i<12;i++){uint32_t v=mt.next();source[i*4]=static_cast<uint8_t>(v>>24);source[i*4+1]=static_cast<uint8_t>(v>>16);source[i*4+2]=static_cast<uint8_t>(v>>8);source[i*4+3]=static_cast<uint8_t>(v);}uint8_t random[32];sha256(source,sizeof(source),random);for(uint8_t b:random){if(k>=223)break;if(b!=0)padded[k++]=b;}}return rsa_exp65537(padded,mod);}
} // namespace
HeaderSignatureReport finalize_pkg_header_signature(std::vector<std::uint8_t>& pkg_data) {
    HeaderSignatureReport r;
    if (pkg_data.size() < 0x1100) {
        r.error = "PKG buffer is shorter than the header digest/signature region";
        return r;
    }
    // LibOrbisPkg order: digest [0,0xFE0), store at 0xFE0, then hash
    // [0,0x1000) (which includes that digest) for deterministic RSA bytes.
    uint8_t header_digest[32];
    sha256(pkg_data.data(), 0xFE0, header_digest);
    std::copy(header_digest, header_digest + 32, pkg_data.begin() + 0xFE0);
    uint8_t signature_input[32];
    sha256(pkg_data.data(), 0x1000, signature_input);
    const auto signature = make_signature(signature_input);
    std::copy(signature.begin(), signature.end(), pkg_data.begin() + 0x1000);
    r = verify_pkg_header_signature_reproduction(pkg_data.data(), pkg_data.size());
    return r;
}

HeaderSignatureReport verify_pkg_header_signature_reproduction(const uint8_t* data,size_t size){HeaderSignatureReport r;if(!data||size<0x1100){r.error="PKG is null or shorter than the header digest/signature region";return r;}r.structure_valid=true;uint8_t header_digest[32];sha256(data,0xFE0,header_digest);r.header_digest_matches=std::equal(header_digest,header_digest+32,data+0xFE0);uint8_t signature_input[32];sha256(data,0x1000,signature_input);const auto reproduced=make_signature(signature_input);r.signature_reproduced=std::equal(reproduced.begin(),reproduced.end(),data+0x1000);return r;}
} // namespace ps4theme::pkg
