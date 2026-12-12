#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "NativeFeatureEquipmentRead.h"
#include "NativeEquipmentConsumers.h"
#include <cstring>
#include <thread>
#include <limits>
namespace buffreg::client::inventory {
static_assert(sizeof(void*)==4,"A21 native reader is Win32 only");
namespace {
using ItemAt=void*(__cdecl*)(unsigned,unsigned);
constexpr std::uintptr_t InfoGetter=0x11ba6d0,TypeGetter=0x166f000;
bool Block(std::uintptr_t at,void* out,std::size_t size) noexcept {
    __try {std::memcpy(out,reinterpret_cast<const void*>(at),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ReadEmblems(std::uintptr_t item,std::uintptr_t table,NativeInstanceOrigin& origin)noexcept {
 std::uintptr_t setter=0;if(!Block(table+0x114,&setter,4))return false;
 origin.emblemsCaptured=setter==0x169f3d0;origin.emblemIds={};
 return !origin.emblemsCaptured || Block(item+0x2b2,origin.emblemIds.data(),8);
}
bool CompatibleConsumers(std::uintptr_t table)noexcept {
    if(!table || table>std::numeric_limits<std::uintptr_t>::max()-0x23c)return false;
    for(const auto& consumer:EquipmentConsumers){std::uintptr_t method=0;if(!Block(table+consumer.slot,&method,4) || method!=consumer.address)return false;}
    return true;
}
bool SameSelectedSource(std::uintptr_t item,std::uintptr_t table,const ClientEquipmentCandidate& expected)noexcept {
    std::uintptr_t nowTable=0,nowInfo=0,nowType=0;unsigned id=0,repeat=0,type=0;std::int32_t seed=0;
    return Block(item,&nowTable,4) && nowTable==table && CompatibleConsumers(nowTable) &&
        Block(nowTable+0x28,&nowInfo,4) && nowInfo==InfoGetter && Block(nowTable+0x144,&nowType,4) && nowType==TypeGetter &&
        Block(item+0x20,&id,4) && Block(item+0x2d0,&repeat,4) && id==expected.templateId && repeat==id &&
        Block(item+0x2d4,&seed,4) && seed==expected.qualitySeed &&
        Block(item+0x60c,&type,4) && type==static_cast<unsigned>(EquippedPosition(expected.slot));
}
bool LookupCpp(ItemAt call,unsigned list,unsigned position,void*& out) {try{out=call(list,position);return true;}catch(...){return false;}}
bool Lookup(ItemAt call,unsigned list,unsigned position,void*& out) noexcept {
    __try{return LookupCpp(call,list,position,out);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool WornCpp(const NativeWornItemGetter& get,std::uintptr_t actor,unsigned position,std::uintptr_t& out){try{out=get(actor,position);return true;}catch(...){return false;}}
bool WornLookup(const NativeWornItemGetter& get,std::uintptr_t actor,unsigned position,std::uintptr_t& out)noexcept{__try{return WornCpp(get,actor,position,out);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool UsableCpp(const NativeEquipmentUsability& check,std::uintptr_t actor,std::uintptr_t item,Slot slot,bool& accepted) {
    try{accepted=check && check(actor,item,slot);return true;}catch(...){return false;}
}
bool Usable(const NativeEquipmentUsability& check,std::uintptr_t actor,std::uintptr_t item,Slot slot,bool& accepted) noexcept {
    __try{return UsableCpp(check,actor,item,slot,accepted);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool Compatible() noexcept {
    const unsigned char itemAt[]{0x55,0x8b,0xec,0x8b,0x45,0x08,0x83,0xf8,0x03,0x74,0x0c,0x83,0xf8,0x11,0x75,0x26};
    const unsigned char type[]{0x8d,0x81,0x0c,0x06,0x00,0x00,0xc3};
    const unsigned char info[]{0x8d,0x41,0x08,0xc3};
    __try {return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))==0x400000 &&
        !std::memcmp(reinterpret_cast<const void*>(0x1648ba0),itemAt,sizeof(itemAt)) &&
        !std::memcmp(reinterpret_cast<const void*>(TypeGetter),type,sizeof(type)) &&
        !std::memcmp(reinterpret_cast<const void*>(InfoGetter),info,sizeof(info));}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
struct NativeFeatureEquipmentReader::Impl {
    const std::thread::id thread=std::this_thread::get_id();
    NativeReadValidation validate;NativeEquipmentUsability usable;void** actorLocation;ItemAt itemAt;
    Impl(NativeReadValidation v,NativeEquipmentUsability u,void** actor,ItemAt at):
        validate(std::move(v)),usable(std::move(u)),actorLocation(actor),itemAt(at){}
};
NativeFeatureEquipmentReader::NativeFeatureEquipmentReader(std::unique_ptr<Impl> impl):impl_(std::move(impl)){}
NativeFeatureEquipmentReader::~NativeFeatureEquipmentReader()=default;
bool NativeFeatureEquipmentReader::Supports(Slot slot) const noexcept {
    const auto position=EquippedPosition(slot);return position>=0 && position<32;
}
bool NativeFeatureEquipmentReader::IsCurrent(std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch) const noexcept {
    const auto& p=*impl_;std::uintptr_t now=0;
    return actor && std::this_thread::get_id()==p.thread && ValidateNativeRead(p.validate,roleEpoch,readEpoch) &&
        Block(reinterpret_cast<std::uintptr_t>(p.actorLocation),&now,4) && now==actor;
}
std::unique_ptr<NativeFeatureEquipmentReader> OpenNativeFeatureEquipmentReader(NativeReadValidation validate,NativeEquipmentUsability usable) {
    if(!validate || !usable || !Compatible())return {};
    return std::make_unique<NativeFeatureEquipmentReader>(std::make_unique<NativeFeatureEquipmentReader::Impl>(
        std::move(validate),std::move(usable),reinterpret_cast<void**>(0x3b3dfb8),reinterpret_cast<ItemAt>(0x1648ba0)));
}
FeatureReadCode NativeFeatureEquipmentReader::Read(Slot slot,std::uint32_t expectedTemplate,unsigned list,unsigned position,std::uintptr_t actor,
    std::uint64_t roleEpoch,std::uint64_t readEpoch,ClientEquipmentCandidate& out) {
    if(!expectedTemplate)return FeatureReadCode::InvalidArgument;
    return Observe(slot,expectedTemplate,list,position,actor,roleEpoch,readEpoch,nullptr,out);
}
FeatureReadCode NativeFeatureEquipmentReader::SnapshotNativeWorn(unsigned position,std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch,
    NativeAttributeSnapshotter& attributes,NativeInstanceSnapshotter& instances,const NativeWornItemGetter& get,NativeWornItemSnapshot& out){
    out={};
    if(std::this_thread::get_id()!=impl_->thread)return FeatureReadCode::WrongThread;
    if(position>=32 || !get || !actor)return FeatureReadCode::InvalidArgument;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    std::uintptr_t item=0,table=0,info=0,type=0;
    if(!WornLookup(get,actor,position,item))return FeatureReadCode::NativeFailure;
    if(!item)return FeatureReadCode::NoItem;
    if(!Block(item,&table,4) || !CompatibleConsumers(table) || !Block(table+0x28,&info,4) || !Block(table+0x144,&type,4) || info!=InfoGetter || type!=TypeGetter)return FeatureReadCode::UnsupportedObject;
    NativeWornItemSnapshot captured;captured.position=position;captured.origin.item=item;captured.origin.record=item+0xfd0;unsigned repeat=0;
    if(!Block(item+0x20,&captured.templateId,4) || !Block(item+0x2d0,&repeat,4) || !Block(item+0x2d4,&captured.qualitySeed,4) || !Block(item+0x60c,&captured.itemSlot,4) || !Block(item+0x64,&captured.origin.infoFlag5c,1) || !Block(item+0x2ba,captured.origin.supplement.data(),8))return FeatureReadCode::NativeFailure;
    if(!captured.templateId || captured.templateId>0x7fffffffu || captured.templateId!=repeat)return FeatureReadCode::InconsistentTemplate;
    if(!ReadEmblems(item,table,captured.origin))return FeatureReadCode::NativeFailure;
    captured.origin.constructionFieldsCaptured=true;
    auto base=attributes.Capture(item+0x680);if(!base.snapshot)return FeatureReadCode::NativeFailure;
    auto instance=instances.Capture(item+0xfd0);if(!instance.snapshot)return FeatureReadCode::NativeFailure;
    std::uintptr_t after=0;if(!WornLookup(get,actor,position,after))return FeatureReadCode::NativeFailure;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    NativeInstanceOrigin emblemAfter;if(!ReadEmblems(item,table,emblemAfter))return FeatureReadCode::NativeFailure;
    if(after!=item || emblemAfter.emblemsCaptured!=captured.origin.emblemsCaptured || emblemAfter.emblemIds!=captured.origin.emblemIds)return FeatureReadCode::ChangedDuringRead;
    captured.attributes=std::move(base.snapshot);captured.instance=std::move(instance.snapshot);out=std::move(captured);return FeatureReadCode::Observed;
}
FeatureReadCode NativeFeatureEquipmentReader::ReadWorn(Slot slot,std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch,ClientEquipmentCandidate& out){
    out={};
    if(!Supports(slot))return FeatureReadCode::UnsupportedSlot;
    return Observe(slot,0,3,static_cast<unsigned>(EquippedPosition(slot)),actor,roleEpoch,readEpoch,nullptr,out);
}
FeatureReadCode NativeFeatureEquipmentReader::SnapshotWorn(Slot slot,std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch,
    NativeAttributeSnapshotter& attributes,NativeInstanceSnapshotter& instances,NativeWornEquipmentSnapshot& out){
    out={};NativeWornEquipmentSnapshot captured;
    auto code=ReadWorn(slot,actor,roleEpoch,readEpoch,captured.item);if(code!=FeatureReadCode::Observed)return code;
    code=SnapshotSelectedAttributes(captured.item,attributes,actor,roleEpoch,readEpoch,captured.attributes);if(code!=FeatureReadCode::Observed)return code;
    code=SnapshotSelectedInstance(captured.item,instances,actor,roleEpoch,readEpoch,captured.instance,nullptr,&captured.origin);if(code!=FeatureReadCode::Observed)return code;
    out=std::move(captured);return FeatureReadCode::Observed;
}
FeatureReadCode NativeFeatureEquipmentReader::ConfirmSelected(const ClientEquipmentCandidate& selected,std::uintptr_t actor,
    std::uint64_t roleEpoch,std::uint64_t readEpoch,ClientEquipmentCandidate& out) {
    if(!selected.readSucceeded || !selected.eligible || selected.position<0)return FeatureReadCode::InvalidArgument;
    return Observe(selected.slot,selected.templateId,selected.nativeList,static_cast<unsigned>(selected.position),
        actor,roleEpoch,readEpoch,&selected,out);
}
FeatureReadCode NativeFeatureEquipmentReader::Observe(Slot slot,std::uint32_t expectedTemplate,unsigned list,unsigned position,std::uintptr_t actor,
    std::uint64_t roleEpoch,std::uint64_t readEpoch,const ClientEquipmentCandidate* selected,ClientEquipmentCandidate& out) {
    auto& p=*impl_;
    if(std::this_thread::get_id()!=p.thread)return FeatureReadCode::WrongThread;
    if(!Supports(slot))return FeatureReadCode::UnsupportedSlot;
    if(!actor || (!expectedTemplate && (list!=3 || selected)) || position>0x7fffffffu ||
        !ValidClientEquipmentSource(slot,list==3?ClientEquipmentPlace::Equipped:ClientEquipmentPlace::Backpack,list,static_cast<int>(position)))return FeatureReadCode::InvalidArgument;
    auto current=[&]{return IsCurrent(actor,roleEpoch,readEpoch);};
    if(!current())return FeatureReadCode::StaleContext;
    void* raw=nullptr;if(!Lookup(p.itemAt,list,position,raw))return FeatureReadCode::NativeFailure;
    if(!current())return FeatureReadCode::StaleContext;
    if(!raw)return FeatureReadCode::NoItem;
    const auto item=reinterpret_cast<std::uintptr_t>(raw);
    if(item>std::numeric_limits<std::uintptr_t>::max()-0x610)return FeatureReadCode::NativeFailure;
    std::uintptr_t table=0,info=0,type=0;
    if(!Block(item,&table,4) || !table || table>std::numeric_limits<std::uintptr_t>::max()-0x148 || !Block(table+0x28,&info,4) || !Block(table+0x144,&type,4))return FeatureReadCode::NativeFailure;
    if(info!=InfoGetter || type!=TypeGetter)return FeatureReadCode::UnsupportedObject;
    ClientEquipmentCandidate candidate;candidate.slot=slot;candidate.nativeList=list;candidate.position=static_cast<std::int32_t>(position);
    candidate.place=list==3?ClientEquipmentPlace::Equipped:ClientEquipmentPlace::Backpack;
    unsigned repeat=0,subtype=0;
    if(!Block(item+0x20,&candidate.templateId,4) || !Block(item+0x2d0,&repeat,4) ||
        !Block(item+0x2d4,&candidate.qualitySeed,4) || !Block(item+0x60c,&subtype,4))return FeatureReadCode::NativeFailure;
    if(!candidate.templateId || candidate.templateId>0x7fffffffu || candidate.templateId!=repeat)return FeatureReadCode::InconsistentTemplate;
    if(!current())return FeatureReadCode::StaleContext;
    if(expectedTemplate && candidate.templateId!=expectedTemplate)return FeatureReadCode::OtherTemplate;
    if(subtype!=static_cast<unsigned>(EquippedPosition(slot)))return FeatureReadCode::WrongSlot;
    candidate.eligible=true;
    if(selected) {
        if(candidate.qualitySeed!=selected->qualitySeed || candidate.place!=selected->place)return FeatureReadCode::ChangedDuringRead;
        if(!CompatibleConsumers(table))return FeatureReadCode::UnsupportedObject;
        if(!Usable(p.usable,actor,item,slot,candidate.eligible))return FeatureReadCode::NativeFailure;
    }
    if(!current())return FeatureReadCode::StaleContext;
    void* after=nullptr;if(!Lookup(p.itemAt,list,position,after))return FeatureReadCode::NativeFailure;
    if(!current())return FeatureReadCode::StaleContext;
    if(after!=raw || (selected && !SameSelectedSource(item,table,candidate)))return FeatureReadCode::ChangedDuringRead;
    out=candidate;return candidate.eligible?FeatureReadCode::Observed:FeatureReadCode::Unavailable;
}
FeatureReadCode NativeFeatureEquipmentReader::SnapshotSelectedAttributes(const ClientEquipmentCandidate& selected,
    NativeAttributeSnapshotter& snapshots,std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch,NativeAttributeSnapshot& out,std::optional<AttributeCaptureCode>* captureCode) {
    out={};if(captureCode)captureCode->reset();ClientEquipmentCandidate now;
    const auto read=Read(selected.slot,selected.templateId,selected.nativeList,static_cast<unsigned>(selected.position),actor,roleEpoch,readEpoch,now);
    if(read!=FeatureReadCode::Observed)return read;
    if(now.qualitySeed!=selected.qualitySeed || now.place!=selected.place)return FeatureReadCode::ChangedDuringRead;
    auto& p=*impl_;void* raw=nullptr;
    if(!Lookup(p.itemAt,selected.nativeList,static_cast<unsigned>(selected.position),raw))return FeatureReadCode::NativeFailure;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    if(!raw)return FeatureReadCode::NoItem;
    const auto item=reinterpret_cast<std::uintptr_t>(raw);
    if(item>std::numeric_limits<std::uintptr_t>::max()-0xfd0)return FeatureReadCode::NativeFailure;
    std::uintptr_t table=0,getter=0;unsigned id=0,subtype=0;std::int32_t seed=0;
    if(!Block(item,&table,4) || table>std::numeric_limits<std::uintptr_t>::max()-0x14c ||
        !Block(table+0x148,&getter,4) || !Block(item+0x20,&id,4) || !Block(item+0x2d4,&seed,4) || !Block(item+0x60c,&subtype,4))
        return FeatureReadCode::NativeFailure;
    if(getter!=0x166f010 || !CompatibleConsumers(table))return FeatureReadCode::UnsupportedObject;
    if(id!=selected.templateId || seed!=selected.qualitySeed || subtype!=static_cast<unsigned>(EquippedPosition(selected.slot)))return FeatureReadCode::ChangedDuringRead;
    // A bag item is virtually equipped afresh for each cast. Old action35 rows
    // belong to an earlier use, whereas static rows and action templates remain.
    auto captured=selected.place==ClientEquipmentPlace::Backpack?
        snapshots.CaptureWithoutEventSkillRows(item+0x680):snapshots.Capture(item+0x680);
    if(captureCode)*captureCode=captured.code;
    if(captured.code!=AttributeCaptureCode::Ready)return FeatureReadCode::NativeFailure;
    void* after=nullptr;
    if(!Lookup(p.itemAt,selected.nativeList,static_cast<unsigned>(selected.position),after))return FeatureReadCode::NativeFailure;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    if(after!=raw || !SameSelectedSource(item,table,selected))return FeatureReadCode::ChangedDuringRead;
    out=std::move(captured.snapshot);return FeatureReadCode::Observed;
}
FeatureReadCode NativeFeatureEquipmentReader::SnapshotSelectedInstance(const ClientEquipmentCandidate& selected,
    NativeInstanceSnapshotter& snapshots,std::uintptr_t actor,std::uint64_t roleEpoch,std::uint64_t readEpoch,NativeInstanceSnapshot& out,std::optional<AttributeCaptureCode>* captureCode,NativeInstanceOrigin* origin) {
    out={};if(origin)*origin={};if(captureCode)captureCode->reset();
    if(!selected.readSucceeded || !selected.eligible || selected.position<0)return FeatureReadCode::InvalidArgument;
    ClientEquipmentCandidate now;
    const auto read=Read(selected.slot,selected.templateId,selected.nativeList,static_cast<unsigned>(selected.position),actor,roleEpoch,readEpoch,now);
    if(read!=FeatureReadCode::Observed)return read;
    if(now.qualitySeed!=selected.qualitySeed || now.place!=selected.place)return FeatureReadCode::ChangedDuringRead;
    auto& p=*impl_;void* raw=nullptr;
    if(!Lookup(p.itemAt,selected.nativeList,static_cast<unsigned>(selected.position),raw))return FeatureReadCode::NativeFailure;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    if(!raw)return FeatureReadCode::NoItem;
    const auto item=reinterpret_cast<std::uintptr_t>(raw);
    if(item>std::numeric_limits<std::uintptr_t>::max()-0xfd0)return FeatureReadCode::NativeFailure;
    std::uintptr_t table=0,getter=0;unsigned id=0,subtype=0;std::int32_t seed=0;
    if(!Block(item,&table,4) || table>std::numeric_limits<std::uintptr_t>::max()-0x154 ||
        !Block(table+0x150,&getter,4) || !Block(item+0x20,&id,4) || !Block(item+0x2d4,&seed,4) || !Block(item+0x60c,&subtype,4))
        return FeatureReadCode::NativeFailure;
    if(getter!=0x166e880 || !CompatibleConsumers(table))return FeatureReadCode::UnsupportedObject;
    if(id!=selected.templateId || seed!=selected.qualitySeed || subtype!=static_cast<unsigned>(EquippedPosition(selected.slot)))return FeatureReadCode::ChangedDuringRead;
    NativeInstanceOrigin observed{item,item+0xfd0};
    if(!Block(item+0x64,&observed.infoFlag5c,1) || !Block(item+0x2ba,observed.supplement.data(),8))return FeatureReadCode::NativeFailure;
    if(!ReadEmblems(item,table,observed))return FeatureReadCode::NativeFailure;
    observed.constructionFieldsCaptured=true;
    auto captured=snapshots.Capture(item+0xfd0);
    if(captureCode)*captureCode=captured.code;
    if(captured.code!=AttributeCaptureCode::Ready)return FeatureReadCode::NativeFailure;
    void* after=nullptr;
    if(!Lookup(p.itemAt,selected.nativeList,static_cast<unsigned>(selected.position),after))return FeatureReadCode::NativeFailure;
    if(!IsCurrent(actor,roleEpoch,readEpoch))return FeatureReadCode::StaleContext;
    if(after!=raw || !SameSelectedSource(item,table,selected))return FeatureReadCode::ChangedDuringRead;
    unsigned char flagAfter=0;std::array<unsigned char,8> supplementAfter{};
    if(!Block(item+0x64,&flagAfter,1) || !Block(item+0x2ba,supplementAfter.data(),8))return FeatureReadCode::NativeFailure;
    NativeInstanceOrigin emblemAfter;if(!ReadEmblems(item,table,emblemAfter))return FeatureReadCode::NativeFailure;
    if(flagAfter!=observed.infoFlag5c || supplementAfter!=observed.supplement || emblemAfter.emblemsCaptured!=observed.emblemsCaptured || emblemAfter.emblemIds!=observed.emblemIds)return FeatureReadCode::ChangedDuringRead;
    out=std::move(captured.snapshot);if(origin)*origin=observed;return FeatureReadCode::Observed;
}
}
