#pragma once
#include "../core/BuffSupportConfig.h"
#include "BuffCastParameterSites.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include "NativeParameterContext.h"
namespace buffreg {struct CastEquipmentSnapshot;}
namespace buffreg::client {
class NativeEventContext;
// Binding owns the prepared executable entry and its frozen callback data.
// The full provider creates it only after source/condition/set inputs are ready.
struct EquipmentParameterBinding {
    std::uintptr_t actor=0,sourceSkill=0,entry=0;
    std::uint64_t revision=0;
    std::shared_ptr<const void> lease;
    std::shared_ptr<const NativeParameterContext> native;
    bool Matches(std::uintptr_t a,std::uintptr_t s,std::uint64_t r)const noexcept {
        return actor==a && sourceSkill==s && revision==r && r && entry>=0x10000 && static_cast<bool>(lease) && native && native->Entry()==entry && native->Matches(a,s,r);
    }
};
struct FrozenFeatureLevel {std::uintptr_t source=0;unsigned skill=0,level=0;};
struct Workset {
    FrozenFeatureLevel feature;
    // nativeSkill is the retained level-calculation object, not a parameter receiver.
    std::uintptr_t actor=0, sourceSkill=0, nativeSkill=0;
    std::uint64_t revision=0;
    std::uint64_t partyCast=0;
    std::uint32_t level=0;
    EquipmentParameterBinding equipmentParameters;
    std::shared_ptr<const NativeEventContext> equipmentEvents;
    // The adapter supplies an allocation or explicit process-lifetime pin.
    // This value does not authorize native destruction or certify all shared readers.
    std::shared_ptr<const void> nativeLease;
    std::shared_ptr<const CastEquipmentSnapshot> equipment;
    std::vector<std::shared_ptr<const void>> attributeLeases;
};
class Publisher {
    std::shared_ptr<const Workset> current_;
public:
    void Publish(const std::shared_ptr<const Workset>& value) {
        // Freeze the descriptor too: the producer may retain a mutable alias.
        std::shared_ptr<const Workset> frozen;
        if(value && value->actor && value->sourceSkill && value->nativeSkill && value->level && value->nativeLease)
            frozen=std::make_shared<const Workset>(*value);
        std::atomic_store_explicit(&current_,std::move(frozen),std::memory_order_release);
    }
    std::shared_ptr<const Workset> Capture() const noexcept {
        return std::atomic_load_explicit(&current_,std::memory_order_acquire);
    }
};
namespace detail {
struct Frame {
    std::shared_ptr<const Workset> work;
    std::uintptr_t actor=0, skill=0, root=0;
    SkillKey target;
    bool readRegistered=false;
};
struct Stack {
    std::array<Frame,16> frames{};
    unsigned depth=0, overflow=0;
    bool invalid=false;
};
inline thread_local Stack stack;
inline const BuffCastParameterSite* CurrentCastSite(std::uintptr_t caller) noexcept {
    if (stack.invalid || stack.overflow || !stack.depth) return nullptr;
    return FindBuffCastSite(stack.frames[stack.depth-1].target, caller);
}
}
class CastScope final {
    unsigned index_=0;
    bool overflow_=false;
public:
    CastScope(const Publisher& publisher,std::uintptr_t actor,std::uintptr_t skill,
        std::uint32_t job,std::uint32_t grow,std::uint32_t id,std::uintptr_t root) noexcept
        :CastScope(RegistrationRoleSkillEnabled(job,grow,id) && root?publisher.Capture():std::shared_ptr<const Workset>{},actor,skill,job,grow,id,root) {}
    CastScope(std::shared_ptr<const Workset> candidate,std::uintptr_t actor,std::uintptr_t skill,
        std::uint32_t job,std::uint32_t grow,std::uint32_t id,std::uintptr_t root) noexcept {
        auto& stack=detail::stack;
        if(stack.overflow || stack.depth==stack.frames.size()) {
            overflow_=true;++stack.overflow;return;
        }
        index_=stack.depth++;
        auto& frame=stack.frames[index_];frame={};
        frame.actor=actor;frame.skill=skill;frame.root=root;frame.target={job,id};
        if(RegistrationRoleSkillEnabled(job,grow,id) && root) {
            if(candidate && candidate->actor==actor && candidate->sourceSkill==skill)
                frame.work=std::move(candidate);
        }
    }
    bool Used() const noexcept {return !overflow_ && detail::stack.frames[index_].readRegistered;}
    ~CastScope() noexcept {
        auto& stack=detail::stack;
        if(overflow_) {if(stack.overflow)--stack.overflow;else stack.invalid=true;return;}
        if(stack.depth!=index_+1 || stack.overflow) {stack.invalid=true;return;}
        stack.frames[index_]={};--stack.depth;
    }
    CastScope(const CastScope&)=delete;
    CastScope& operator=(const CastScope&)=delete;
};
inline std::shared_ptr<const Workset> Read(std::uintptr_t actor,std::uintptr_t sourceSkill,
    std::uintptr_t root,std::uintptr_t returnAddress) noexcept {
    auto& stack=detail::stack;
    const auto* site=detail::CurrentCastSite(returnAddress);
    if(!site)return {};
    auto& frame=stack.frames[stack.depth-1];
    if(frame.skill!=sourceSkill || (frame.actor!=actor && !(site->withoutActor && !actor)))return {};
    if(frame.root!=root && !site->inEffectInitializer)return {};
    frame.readRegistered=static_cast<bool>(frame.work);
    return frame.work;
}
}
