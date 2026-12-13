#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <cstring>
namespace buffreg::client::stateinput {
// A21's 18B2340 decodes unsigned base128 with x86 32-bit shifts, without a
// canonical-length check. Metadata occupies only discarded high groups of the
// FIRST integer. Its final five groups retain the complete original uint32.
// Integer count/order/values and all later encoded bytes remain unchanged.
// Runtime wiring requires archived decoder/transport validation, separately.
constexpr std::size_t Capacity=255,Header=8,Checksum=4,MaxPayload=200;
constexpr std::uint32_t Magic=0x53475242;
enum class Status {Legacy,Invalid,Valid};
struct Decoded {Status status=Status::Legacy;std::size_t size=0,remainder=0;std::uint32_t first=0;std::array<unsigned char,MaxPayload> bytes{};};
inline std::uint32_t U32(const unsigned char* p)noexcept{return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);}
inline void Put32(unsigned char* p,std::uint32_t value)noexcept{for(unsigned i=0;i<4;++i)p[i]=static_cast<unsigned char>(value>>(8*i));}
inline std::uint32_t Hash(const unsigned char* p,std::size_t size)noexcept{std::uint32_t v=2166136261u;for(std::size_t i=0;i<size;++i)v=(v^p[i])*16777619u;return v;}
inline std::size_t PrefixSize(std::size_t payload)noexcept{return ((Header+payload+Checksum)*8+6)/7;}
inline std::size_t FirstSize(const unsigned char* p,std::size_t size)noexcept{
 if(!p)return 0;for(std::size_t i=0;i<size && i<5;++i)if(!(p[i]&128))return i+1;return 0;
}
inline Decoded Extract(const unsigned char* input,std::size_t size)noexcept{
 Decoded out;if(!input || !size || size>Capacity)return out;
 std::size_t end=0;while(end<size && (input[end]&128))++end;if(end==size)return out;
 ++end;if(end<=5)return out;out.status=Status::Invalid;
 const auto prefix=end-5;if((input[prefix]&127)>15)return out;
 std::array<unsigned char,Capacity> raw{};std::size_t count=0;unsigned bits=0,value=0;
 for(std::size_t i=0;i<prefix;++i){value=(value<<7)|(input[i]&127);bits+=7;if(bits>=8){bits-=8;raw[count++]=static_cast<unsigned char>(value>>bits);value&=(1u<<bits)-1;}}
 if(value || count<Header+Checksum || U32(raw.data())!=Magic || raw[4]!=1 || raw[5])return out;
 const auto length=std::size_t(raw[6])|(std::size_t(raw[7])<<8);
 if(length>MaxPayload || count!=Header+length+Checksum || prefix!=PrefixSize(length) || U32(raw.data()+Header+length)!=Hash(raw.data(),Header+length))return out;
 for(std::size_t i=prefix;i<end;++i)out.first=(out.first<<7)|(input[i]&127);
 out.status=Status::Valid;out.size=length;out.remainder=end;std::memcpy(out.bytes.data(),raw.data()+Header,length);return out;
}
inline bool Wrap(const unsigned char* original,std::size_t size,const unsigned char* metadata,std::size_t length,unsigned char* output,std::size_t capacity,std::size_t& used)noexcept{
 used=0;if(!original || !size || size>Capacity || !output || length>MaxPayload || (length && !metadata))return false;
 const auto first=FirstSize(original,size);if(!first || (first==5 && (original[0]&127)>15))return false;
 for(std::size_t i=0;i<size;){const auto n=FirstSize(original+i,size-i);if(!n)return false;i+=n;}
 const auto prefix=PrefixSize(length),total=prefix+5+size-first;if(total>Capacity || capacity<total)return false;
 std::array<unsigned char,Capacity> raw{};Put32(raw.data(),Magic);raw[4]=1;raw[6]=static_cast<unsigned char>(length);raw[7]=static_cast<unsigned char>(length>>8);
 if(length)std::memcpy(raw.data()+Header,metadata,length);Put32(raw.data()+Header+length,Hash(raw.data(),Header+length));
 std::uint32_t integer=0;for(std::size_t i=0;i<first;++i)integer=(integer<<7)|(original[i]&127);
 std::memmove(output+prefix+5,original+first,size-first);
 unsigned bits=0,value=0;std::size_t at=0;
 for(std::size_t i=0;i<Header+length+Checksum;++i){value=(value<<8)|raw[i];bits+=8;while(bits>=7){bits-=7;output[at++]=static_cast<unsigned char>(128|((value>>bits)&127));}value&=(1u<<bits)-1;}
 if(bits)output[at++]=static_cast<unsigned char>(128|(value<<(7-bits)));
 if(at!=prefix)return false;
 for(unsigned i=0;i<5;++i)output[prefix+i]=static_cast<unsigned char>(((integer>>(7*(4-i)))&127)|(i<4?128:0));
 used=total;return true;
}
}
