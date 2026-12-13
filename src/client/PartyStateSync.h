#pragma once
#include "PartyBuffSync.h"
namespace buffreg::client::party::state {
struct Snapshot {std::uint16_t job=0,skill=0,level=0;SnapshotIdentity identity{};std::array<float,5> book{};};
struct Decoded {bool valid=false;Snapshot snapshot{};};
inline bool Book(const Snapshot& s)noexcept{return s.job==3 && s.skill==41;}
inline bool Valid(const Snapshot& s)noexcept{if(!Book(s) || !s.level || !ValidIdentity(s.identity) || s.identity.caster[0]>65535 || s.identity.caster[1]>65535)return false;for(float v:s.book)if(!std::isfinite(v) || std::fabs(v)>2147483520.f)return false;return true;}
inline Decoded Decode(const unsigned char* p,std::size_t size)noexcept{
 Decoded r;if(!p || size!=52 || U16(p+6)!=1)return r;auto& s=r.snapshot;s.job=U16(p);s.skill=U16(p+2);s.level=U16(p+4);s.identity=DecodeIdentity(p+8);
 for(unsigned i=0;i<5;++i){auto bits=U32(p+32+4*i);std::memcpy(&s.book[i],&bits,4);}r.valid=Valid(s);return r;
}
inline bool Encode(const Snapshot& s,unsigned char* out,std::size_t capacity,std::size_t& used)noexcept{
 used=0;if(!out || capacity<52 || !Valid(s))return false;Put16(out,s.job);Put16(out+2,s.skill);Put16(out+4,s.level);Put16(out+6,1);EncodeIdentity(s.identity,out+8);
 for(unsigned i=0;i<5;++i){std::uint32_t bits=0;std::memcpy(&bits,&s.book[i],4);Put32(out+32+4*i,bits);}used=52;return true;
}
}
