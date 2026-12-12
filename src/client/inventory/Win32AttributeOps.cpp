#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>
#include "NativeAttributeSnapshot.h"
#include "NativeAttributeCopy.h"
#include "NativeLevelRowCopy.h"
namespace buffreg::client::inventory {
namespace {
static_assert(sizeof(void*)==4,"A21 attributes require Win32");
using Unary=void(__thiscall*)(void*);using Copy=void(__thiscall*)(void*,const void*);
AttributeCall UnaryCpp(std::uintptr_t fn,std::uintptr_t self) {
    try{reinterpret_cast<Unary>(fn)(reinterpret_cast<void*>(self));return AttributeCall::Ok;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall UnaryGuard(std::uintptr_t fn,std::uintptr_t self)noexcept {
    __try{return UnaryCpp(fn,self);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
AttributeCall CopyCpp(std::uintptr_t target,std::uintptr_t source) {
    try{reinterpret_cast<Copy>(0xa8cb80)(reinterpret_cast<void*>(target),reinterpret_cast<const void*>(source));return AttributeCall::Ok;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall CopyGuard(std::uintptr_t target,std::uintptr_t source)noexcept {
    __try{return CopyCpp(target,source);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
AttributeCall AppendLevelRowCpp(std::uintptr_t targetVector,std::uintptr_t sourceRow) {
    try{reinterpret_cast<Copy>(0x10883c0)(reinterpret_cast<void*>(targetVector),reinterpret_cast<const void*>(sourceRow));return AttributeCall::Ok;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall AppendLevelRow(std::uintptr_t targetVector,std::uintptr_t sourceRow)noexcept {
    __try{return AppendLevelRowCpp(targetVector,sourceRow);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
AttributeCall ModeCpp(std::uintptr_t item,std::uintptr_t target,unsigned tag) {
    try{reinterpret_cast<void(__thiscall*)(void*,void*,unsigned)>(0x16c8530)(reinterpret_cast<void*>(item),reinterpret_cast<void*>(target),tag);return AttributeCall::Ok;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall ModeGuard(std::uintptr_t item,std::uintptr_t target,unsigned tag)noexcept {
    __try{return ModeCpp(item,target,tag);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
bool CompatibleMode()noexcept {
    const unsigned char signature[]{0x55,0x8b,0xec,0x6a,0xff,0x68,0x2b,0x94,0xdc,0x02};
    __try{return !std::memcmp(reinterpret_cast<const void*>(0x16c8530),signature,sizeof(signature));}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ReadPointer(std::uintptr_t at,std::uintptr_t& out)noexcept {
    __try{out=*reinterpret_cast<const std::uintptr_t*>(at);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool WritePointer(std::uintptr_t at,std::uintptr_t value)noexcept {
    __try{*reinterpret_cast<std::uintptr_t*>(at)=value;return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
AttributeCall Construct(std::uintptr_t at){return UnaryGuard(0x29215a0,at);}
AttributeCall Destroy(std::uintptr_t at){return UnaryGuard(0x291cf80,at);}
AttributeCall AllocateCpp(std::size_t size,std::uintptr_t& out) {
    try{out=reinterpret_cast<std::uintptr_t>(reinterpret_cast<void*(__cdecl*)(std::size_t)>(0x423460)(size));return out?AttributeCall::Ok:AttributeCall::CppFailure;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall Allocate(std::size_t size,std::uintptr_t& out)noexcept {
    __try{return AllocateCpp(size,out);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
AttributeCall ReleaseCpp(std::uintptr_t at) {
    try{reinterpret_cast<void(__cdecl*)(void*)>(0x2c5f77e)(reinterpret_cast<void*>(at));return AttributeCall::Ok;}
    catch(...){return AttributeCall::CppFailure;}
}
AttributeCall Release(std::uintptr_t at)noexcept {
    __try{return ReleaseCpp(at);}__except(EXCEPTION_EXECUTE_HANDLER){return AttributeCall::NativeFault;}
}
class Win32AttributeOps final:public NativeAttributeOps {
public:
    AttributeCall Construct(std::uintptr_t target)override{return UnaryGuard(0x29215a0,target);}
    AttributeCall Copy(std::uintptr_t target,std::uintptr_t source)override {
        const AttributeCopyApi api{&::buffreg::client::inventory::Construct,&CopyGuard,&::buffreg::client::inventory::Destroy,&Allocate,&Release,&ReadPointer,&WritePointer};
        return CopyOwnedAttribute(api,target,source);
    }
    AttributeCall ClearEventSkillRows(std::uintptr_t target)override {
        return UnaryGuard(0xa81870,target+0x44c);
    }
    AttributeCall CopyLevelRows(std::uintptr_t target,std::uintptr_t source)override {
        return CopyNativeLevelRows({&ReadPointer,&AppendLevelRow},target+0x568,source);
    }
    AttributeCall CopyModeAdjusted(std::uintptr_t target,std::uintptr_t source,std::uintptr_t item,unsigned tag)override {
        if(!CompatibleMode())return AttributeCall::UnsupportedSource;
        const AttributeCopyApi api{&::buffreg::client::inventory::Construct,&CopyGuard,&::buffreg::client::inventory::Destroy,&Allocate,&Release,&ReadPointer,&WritePointer};
        return CopyModeAdjustedAttribute(api,&ModeGuard,target,source,item,tag);
    }
    AttributeCall Destroy(std::uintptr_t target)override{return UnaryGuard(0x291cf80,target);}
};
bool Compatible()noexcept {
    const unsigned char ctor[]{0x55,0x8b,0xec,0x6a,0xff,0x68,0xbe,0x3e,0xeb,0x02};
    const unsigned char copy[]{0x55,0x8b,0xec,0x83,0xec,0x20,0x53,0x8b,0x5d,0x08};
    const unsigned char dtor[]{0x55,0x8b,0xec,0x6a,0xff,0x68,0x7e,0x35,0xeb,0x02};
    const unsigned char allocate[]{0x55,0x8b,0xec,0x8b,0x45,0x08,0x83,0xec};
    const unsigned char append[]{0x55,0x8b,0xec,0x6a,0xff,0x68,0x92,0x8b,0xea,0x02};
    const unsigned char clear[]{0x55,0x8b,0xec,0x83,0xec,0x28,0x56,0x8d};
    const unsigned char release[]{0x53,0xe8,0xe2,0x37,0x0a,0x03,0xe8,0x8a};
    __try{return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))==0x400000 &&
        !std::memcmp(reinterpret_cast<const void*>(0x29215a0),ctor,sizeof(ctor)) &&
        !std::memcmp(reinterpret_cast<const void*>(0xa8cb80),copy,sizeof(copy)) &&
        !std::memcmp(reinterpret_cast<const void*>(0x291cf80),dtor,sizeof(dtor)) &&
        !std::memcmp(reinterpret_cast<const void*>(0x423460),allocate,sizeof(allocate)) &&
        !std::memcmp(reinterpret_cast<const void*>(0x2c5f77e),release,sizeof(release)) &&
        !std::memcmp(reinterpret_cast<const void*>(0x10883c0),append,sizeof(append)) &&
        !std::memcmp(reinterpret_cast<const void*>(0xa81870),clear,sizeof(clear));}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
std::shared_ptr<NativeAttributeOps> OpenNativeAttributeOps(){return Compatible()?std::make_shared<Win32AttributeOps>():nullptr;}
}
