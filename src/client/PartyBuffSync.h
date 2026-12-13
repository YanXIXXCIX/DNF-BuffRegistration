#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace buffreg::client::party {
constexpr std::size_t TailBytes=48,Capacity=1024;
constexpr std::uint32_t Magic=0x31475242;
enum class Kind:std::uint16_t {Give=7,LightEffect=0x8007};
enum class Status {Legacy,Valid,Invalid};
struct SnapshotIdentity {
 std::array<std::uint32_t,2> caster{};std::uint64_t session=0,cast=0;
 bool operator==(const SnapshotIdentity& other)const noexcept{return caster==other.caster && session==other.session && cast==other.cast;}
};
struct Snapshot {std::uint16_t level=0;std::array<float,3> values{};SnapshotIdentity identity{};};
constexpr std::size_t WarCryTailBytes=64;
struct WarCrySnapshot {Snapshot full{};std::array<std::int32_t,4> statics{};};
struct WarCryDecoded {Status status=Status::Invalid;std::size_t prefix=0;WarCrySnapshot snapshot{};};
struct Decoded {Status status=Status::Invalid;std::size_t prefix=0;Snapshot snapshot{};};
inline std::uint16_t U16(const unsigned char* p)noexcept{return static_cast<std::uint16_t>(p[0]|(p[1]<<8));}
inline std::uint32_t U32(const unsigned char* p)noexcept{return p[0]|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);}
inline void Put16(unsigned char* p,unsigned v)noexcept{p[0]=static_cast<unsigned char>(v);p[1]=static_cast<unsigned char>(v>>8);}
inline void Put32(unsigned char* p,std::uint32_t v)noexcept{for(unsigned i=0;i<4;++i)p[i]=static_cast<unsigned char>(v>>(i*8));}
inline bool ValidIdentity(const SnapshotIdentity& id)noexcept{return (id.caster[0] || id.caster[1]) && id.session && id.cast;}
inline void EncodeIdentity(const SnapshotIdentity& id,unsigned char* p)noexcept{
 Put32(p,id.caster[0]);Put32(p+4,id.caster[1]);
 Put32(p+8,static_cast<std::uint32_t>(id.session));Put32(p+12,static_cast<std::uint32_t>(id.session>>32));
 Put32(p+16,static_cast<std::uint32_t>(id.cast));Put32(p+20,static_cast<std::uint32_t>(id.cast>>32));
}
inline SnapshotIdentity DecodeIdentity(const unsigned char* p)noexcept{
 return {{U32(p),U32(p+4)},U32(p+8)|(std::uint64_t(U32(p+12))<<32),U32(p+16)|(std::uint64_t(U32(p+20))<<32)};
}
inline bool Valid(const Snapshot& s)noexcept{
 if(!s.level)return false;
 for(float v:s.values)if(!std::isfinite(v) || std::fabs(v)>2147483520.f)return false;
 return true;
}
inline bool EncodeTail(const Snapshot& s,Kind kind,std::array<unsigned char,TailBytes>& out)noexcept{
 if(!Valid(s) || !ValidIdentity(s.identity) || (kind!=Kind::Give && kind!=Kind::LightEffect))return false;
 Put32(out.data(),Magic);Put16(out.data()+4,2);Put16(out.data()+6,TailBytes);Put16(out.data()+8,s.level);Put16(out.data()+10,static_cast<unsigned>(kind));
 for(unsigned i=0;i<3;++i){std::uint32_t bits=0;std::memcpy(&bits,&s.values[i],4);Put32(out.data()+12+4*i,bits);}EncodeIdentity(s.identity,out.data()+24);return true;
}
inline Decoded DecodeTail(const unsigned char* p,std::size_t size,Kind kind)noexcept{
 Decoded r;if(!p || size!=TailBytes || U32(p)!=Magic || U16(p+4)!=2 || U16(p+6)!=TailBytes || U16(p+10)!=static_cast<unsigned>(kind))return r;
 r.snapshot.level=U16(p+8);for(unsigned i=0;i<3;++i){auto bits=U32(p+12+i*4);std::memcpy(&r.snapshot.values[i],&bits,4);}
 r.snapshot.identity=DecodeIdentity(p+24);
 if(Valid(r.snapshot) && ValidIdentity(r.snapshot.identity))r.status=Status::Valid;return r;
}
inline Decoded DecodeGive(const unsigned char* p,std::size_t size)noexcept{
 Decoded r;if(!p || size<2 || size>Capacity)return r;
 const std::size_t prefix=2+std::size_t(U16(p))*4;if(prefix>size)return r;
 r.prefix=prefix;if(size==prefix){r.status=Status::Legacy;return r;}
 if(size-prefix!=TailBytes)return r;
 r=DecodeTail(p+prefix,TailBytes,Kind::Give);r.prefix=prefix;return r;
}
inline bool AppendGive(const unsigned char* p,std::size_t size,const Snapshot& s,unsigned char* out,std::size_t capacity,std::size_t& used)noexcept{
 used=0;if(!out || size>Capacity-TailBytes || capacity<size+TailBytes || DecodeGive(p,size).status!=Status::Legacy)return false;
 std::array<unsigned char,TailBytes> tail{};if(!EncodeTail(s,Kind::Give,tail))return false;
 std::memmove(out,p,size);std::memcpy(out+size,tail.data(),tail.size());used=size+TailBytes;return true;
}
inline int ReadIndex(unsigned skill,std::uintptr_t caller,int column)noexcept{
 if(skill==30){if(caller==0x1ac1431 && column==0)return 0;if(caller==0x1ac170a && column==2)return 1;if(caller==0x1ac18bd && column==3)return 2;}
 if(skill==31){if(caller==0x542c055 && column==0)return 0;if(caller==0x204a638 && column==1)return 1;if(caller==0x545f9ea && column==2)return 2;}
 return -1;
}
inline std::size_t WarCryPrefix(const unsigned char* p,std::size_t size)noexcept{
 if(!p || size<8 || size>Capacity)return 0;
 std::size_t at=0;
 for(unsigned list=0;list<2;++list){
  if(size-at<4)return 0;const auto count=U32(p+at);at+=4;
  if(count>(size-at)/4)return 0;at+=std::size_t(count)*4;
 }return at;
}
inline WarCryDecoded DecodeWarCry(const unsigned char* p,std::size_t size)noexcept{
 WarCryDecoded r;r.prefix=WarCryPrefix(p,size);if(!r.prefix)return r;
 if(size==r.prefix){r.status=Status::Legacy;return r;}
 if(size-r.prefix!=WarCryTailBytes)return r;const auto* t=p+r.prefix;
 if(U32(t)!=Magic || U16(t+4)!=2 || U16(t+6)!=WarCryTailBytes || U16(t+10)!=8)return r;
 r.snapshot.full.level=U16(t+8);
 for(unsigned i=0;i<3;++i){auto bits=U32(t+12+4*i);std::memcpy(&r.snapshot.full.values[i],&bits,4);}
 for(unsigned i=0;i<4;++i){auto bits=U32(t+24+4*i);std::memcpy(&r.snapshot.statics[i],&bits,4);}
 r.snapshot.full.identity=DecodeIdentity(t+40);
 if(Valid(r.snapshot.full) && ValidIdentity(r.snapshot.full.identity))r.status=Status::Valid;return r;
}
inline bool AppendWarCry(const unsigned char* p,std::size_t size,const WarCrySnapshot& s,unsigned char* out,std::size_t capacity,std::size_t& used)noexcept{
 used=0;if(!out || !Valid(s.full) || !ValidIdentity(s.full.identity) || size>Capacity-WarCryTailBytes || capacity<size+WarCryTailBytes || DecodeWarCry(p,size).status!=Status::Legacy)return false;
 std::memmove(out,p,size);auto* t=out+size;
 Put32(t,Magic);Put16(t+4,2);Put16(t+6,WarCryTailBytes);Put16(t+8,s.full.level);Put16(t+10,8);
 for(unsigned i=0;i<3;++i){std::uint32_t bits=0;std::memcpy(&bits,&s.full.values[i],4);Put32(t+12+4*i,bits);}
 for(unsigned i=0;i<4;++i){std::uint32_t bits=0;std::memcpy(&bits,&s.statics[i],4);Put32(t+24+4*i,bits);}
 EncodeIdentity(s.full.identity,t+40);used=size+WarCryTailBytes;return true;
}
}
