#pragma once
#include "core/CastEquipment.h"
#include "inventory/NativeAttributeSnapshot.h"
#include <memory>
#include <functional>
#include <optional>
namespace buffreg::client {
// Explicit short native lookup access, not ownership of a retained raw pointer.
class NativeEventItemAccess {
public:
 virtual ~NativeEventItemAccess()=default;
 virtual bool Matches(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision,const ClientEquipmentCandidate&,std::uintptr_t expected)const noexcept=0;
 virtual std::uintptr_t Peek(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision)const noexcept=0;
};
bool IsNativeEventItemReadAllowed(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision)noexcept;
struct HeldEventItem {
 std::uintptr_t item=0,qualification=0,eventEntry=0;
 std::shared_ptr<const void> itemLease,qualificationLease,eventLease;
 std::uintptr_t countEntry=0,itemCondition=0;
 std::shared_ptr<const void> countLease,itemConditionLease;
 std::shared_ptr<const NativeEventItemAccess> access;
 std::uintptr_t calculationItem=0;std::shared_ptr<const void> calculationLease;
 std::optional<unsigned char> setActive;
 inventory::NativeAttributeSnapshot actionAttributes;
};
struct NativeEventProgram {
 std::uintptr_t entry=0;std::shared_ptr<const void> lease;
 explicit operator bool()const noexcept{return entry>=0x10000 && static_cast<bool>(lease);}
};
class NativeEventCalls {
public:
 virtual ~NativeEventCalls()=default;
 // Diagnostic only; never calls or retries a game event.
 virtual void Trace(const char*,unsigned,unsigned)const noexcept {}
 virtual bool PrepareSetActivity(std::uintptr_t,const std::array<std::uintptr_t,32>&,std::array<unsigned char,32>&)const noexcept{return false;}
 // Must validate actual job/grow, original skill and type6/type7 payload38, not a GUI setting.
 virtual bool Target(std::uintptr_t actor,std::uintptr_t event,std::uintptr_t sourceSkill,std::uint64_t revision)const noexcept=0;
 virtual bool Supported(std::uintptr_t item,const ClientEquipmentCandidate&)const noexcept=0;
 virtual std::uintptr_t ItemAt(std::uintptr_t actor,unsigned slot)const=0;
 // Zero entry forwards the ORIGINAL bridge/method, never the hooked entry.
 // Original count fallback is actor+718, distinct from event+728 and parameter+A58.
 virtual std::uintptr_t CountItemAt(std::uintptr_t actor,unsigned slot)const=0;
 // Native qualification lower predicate uses +A58, separate from +728/+718.
 virtual std::uintptr_t QualificationItemAt(std::uintptr_t actor,unsigned slot)const;
 virtual bool ItemCondition(std::uintptr_t entry,std::uintptr_t item)const=0;
 virtual bool Qualification(std::uintptr_t entry,std::uintptr_t actor,std::uintptr_t item)const=0;
 virtual void ItemEvent(std::uintptr_t entry,std::uintptr_t item,std::uintptr_t event)const=0;
 virtual std::uintptr_t Owner(std::uintptr_t item)const=0;
 virtual void Enumerate(std::uintptr_t entry,std::uintptr_t actor,std::uintptr_t event)const=0;
};
class NativeEventContext {
public:
 virtual ~NativeEventContext()=default;
 virtual void Enumerate(std::uintptr_t actor,std::uintptr_t event)const=0;
 // Executes exactly once, including original forwarding on rejection. True only
 // means the registered view was admitted and the original body returned. Never
 // call Enumerate again after a false result. Older contexts cannot certify it.
 virtual bool EnumerateForCast(std::uintptr_t actor,std::uintptr_t event)const{Enumerate(actor,event);return false;}
};
struct PreparedActorQualification {std::uintptr_t actor=0,entry=0;std::shared_ptr<const void> lease;bool nativeActorState=true;};
struct NativeEventConsumerResult {
 CastEquipmentSnapshot adjusted;std::shared_ptr<const NativeEventContext> context;
 bool ready=false;
};
// Caller supplies genuine stable item/actor/program lifetimes and isolated native
// qualification/event bodies. This factory cannot derive ownership from a pointer.
// Use adjusted for ALL later preparation; never combine with old unadjusted rows.
NativeEventConsumerResult BuildNativeEquipmentEventConsumer(CastEquipmentSnapshot,
 std::uintptr_t actor,std::uintptr_t sourceSkill,std::uint64_t revision,
 const std::array<HeldEventItem,::buffreg::RegistrationSlotCount>&,NativeEventProgram,std::shared_ptr<const NativeEventCalls>,PreparedActorQualification qualification={});
std::uintptr_t EventMixedGetterAddress()noexcept;
std::uintptr_t EventQualificationAddress()noexcept;
std::uintptr_t EventItemConsumerAddress()noexcept;
std::uintptr_t EventOwnerGetterAddress()noexcept;
// Adapter for a future normal-host owner-getter hook. originalGetter is a held,
// validated native trampoline, never a config address. No hook is installed here.
std::uintptr_t ReadNativeEventOwner(std::uintptr_t originalGetter,std::uintptr_t item);

// Run preparation AND the original cast with no inherited equipment-event view.
// A newly admitted event may establish its own independent source frame inside it.
// Restores the caller's frame on normal, C++ and native SEH exit; no allocation.
using NativeEventCastCallback=unsigned(__cdecl*)(void*);
unsigned InvokeNativeEventCastBoundary(NativeEventCastCallback,void*);

// Additional host notification work may use this explicit mask.
// A newly admitted event can still create its own independent scope inside it.
class NativeEventReadMask final {
 void* previous_=nullptr;bool armed_=true;
public:
 NativeEventReadMask()noexcept;
 ~NativeEventReadMask()noexcept;
 // Host must Restore/delete in its native finally on SEH paths (/EHsc).
 void Restore()noexcept;
 NativeEventReadMask(const NativeEventReadMask&)=delete;
 NativeEventReadMask& operator=(const NativeEventReadMask&)=delete;
};

std::uintptr_t ReadNativeEventSetCount(std::uintptr_t originalGetter,std::uintptr_t item);
std::uintptr_t EventCountAuxiliaryGetterAddress()noexcept;
std::uintptr_t EventCountConditionAddress()noexcept;

}

namespace buffreg::client {std::uintptr_t EventQualificationSourceGetterAddress()noexcept;}

namespace buffreg::client {
struct NativeEventActionSource {std::uintptr_t actor=0,skill=0,item=0,event=0;unsigned slot=32,skillId=0;};
NativeEventActionSource CurrentNativeEventActionSource()noexcept;
bool RememberNativeEventActionReply(unsigned templateId,unsigned row,unsigned parameter,unsigned eventType=6)noexcept;
std::uintptr_t SelectNativeEventActionReply(std::uintptr_t actor,unsigned slot,unsigned templateId,unsigned row,unsigned parameter,unsigned eventType=6)noexcept;
bool InvokeNativeEventActionReply(std::uintptr_t item,unsigned row,unsigned parameter,NativeEventCastCallback,void*,unsigned eventType=6);
void ClearNativeEventActionReplies()noexcept;
}

namespace buffreg::client {bool ReadNativeEventSetActive(std::uintptr_t originalGetter,std::uintptr_t item);}

namespace buffreg::client {std::uintptr_t ReadNativeEventSlot(std::uintptr_t originalGetter,std::uintptr_t item);}

namespace buffreg::client {
// Native action manager +2C is set by equipment-duration handlers. Only effect
// handlers that consume that flag are filtered; source metadata stays native.
bool ShouldSkipNativeBoundEquipmentAction(std::uintptr_t manager,unsigned actionType,bool equipmentBound)noexcept;
// Zero means a matching backpack action has no safe owned target: do not write back.
std::uintptr_t NativeEventActionAttributes(std::uintptr_t manager,unsigned actionType,std::uintptr_t original)noexcept;
}
