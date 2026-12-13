#pragma once
#include "../core/BuffSupportConfig.h"
#include "CastScope.h"
#include "NativeEquipmentEventConsumer.h"
#include "core/CastEquipment.h"
#include <limits>
namespace buffreg::client {
enum class Buff38PendingPhase {Empty,Preparing,Accepted,Casting,Completing,Consumed,Stopped};
// One local registered Buff cast, owned by the caller's game thread. Runtime stores
// it in TLS. This owns frozen preparation, not game item lifetime by itself.
class Buff38PendingCast {
 std::shared_ptr<const Workset> work_;
 std::uint64_t sequence_=0;
 Buff38PendingPhase phase_=Buff38PendingPhase::Empty;
 bool eventStarted_=false,eventCompleted_=false,useEventStarted_=false,useEventCompleted_=false;
 bool Matches(std::uintptr_t actor,std::uintptr_t skill)const noexcept{return work_ && work_->actor==actor && work_->sourceSkill==skill;}
public:
 bool CanBegin()const noexcept{return phase_==Buff38PendingPhase::Empty || phase_==Buff38PendingPhase::Accepted;}
 std::uint64_t Begin(const std::shared_ptr<const Workset>& input){
  if(!CanBegin() || !input || !input->actor || !input->sourceSkill || !input->nativeSkill ||
   !input->nativeLease || !input->level || !input->revision || !input->equipmentEvents ||
   !input->equipmentParameters.Matches(input->actor,input->sourceSkill,input->revision) ||
   !input->equipment || !input->equipment->valid || !input->equipment->hasReplacement ||
   !RegistrationSkillEnabled(input->equipment->skill))return 0;
  if(sequence_==std::numeric_limits<std::uint64_t>::max()){Stop();return 0;}
  try{
   auto frozen=std::make_shared<Workset>(*input);
   frozen->partyCast=sequence_+1;
   frozen->equipment=std::make_shared<const CastEquipmentSnapshot>(*input->equipment);
   work_=std::move(frozen);++sequence_;phase_=Buff38PendingPhase::Preparing;eventStarted_=eventCompleted_=useEventStarted_=useEventCompleted_=false;
   return sequence_;
  }catch(...){return 0;}
 }
 std::uint64_t Token()const noexcept{return work_?sequence_:0;}
 Buff38PendingPhase Phase()const noexcept{return phase_;}
 std::shared_ptr<const Workset> Snapshot()const noexcept{return work_;}
 std::shared_ptr<const NativeEventContext> BeginEvent(std::uint64_t token,std::uintptr_t actor,std::uintptr_t skill)noexcept{
  if(token!=Token() || !Matches(actor,skill) || eventStarted_ ||
   (phase_!=Buff38PendingPhase::Preparing && phase_!=Buff38PendingPhase::Accepted))return {};
  eventStarted_=true;return work_->equipmentEvents;
 }
 // Event6 is the ORIGINAL use-skill notification, distinct from event7.
 // Both consume the same frozen view once; never manufacture or replay an event.
 std::shared_ptr<const NativeEventContext> BeginUseEvent(std::uint64_t token,std::uintptr_t actor,std::uintptr_t skill)noexcept{
  if(!token || token!=Token() || !Matches(actor,skill) || useEventStarted_)return {};
  useEventStarted_=true;return work_->equipmentEvents;
 }
 void EndEvent(std::uint64_t token,bool admittedAndReturned)noexcept{
  if(token!=Token() || !eventStarted_ || eventCompleted_)return;
  if(!admittedAndReturned){Cancel();return;}eventCompleted_=true;
 }
 void EndUseEvent(std::uint64_t token,bool admittedAndReturned)noexcept{
  if(token && token==Token() && useEventStarted_)useEventCompleted_=admittedAndReturned;
 }
 bool PartySnapshotReady(std::uint64_t token,std::uintptr_t actor,std::uintptr_t skill)const noexcept{
  return token && token==Token() && Matches(actor,skill) && eventCompleted_ && useEventCompleted_;
 }
 void AcceptResult(std::uint64_t token,bool accepted)noexcept{
  if(!token || token!=Token())return;
  if(!accepted){Cancel();return;}
  if(phase_==Buff38PendingPhase::Preparing)phase_=Buff38PendingPhase::Accepted;
 }
 bool EnterCasting(std::uint64_t token,std::uintptr_t actor,std::uintptr_t skill,unsigned actualSkillId)noexcept{
  if(!token || token!=Token() || !Matches(actor,skill) || actualSkillId!=work_->equipment->skill.skillId ||
   (phase_!=Buff38PendingPhase::Preparing && phase_!=Buff38PendingPhase::Accepted))return false;
  phase_=Buff38PendingPhase::Casting;return true;
 }
 void LeaveCasting(std::uintptr_t actor,std::uintptr_t skill,unsigned nextState)noexcept{
  if(!Matches(actor,skill) || phase_!=Buff38PendingPhase::Casting)return;
  if(nextState!=0){Cancel();return;}phase_=Buff38PendingPhase::Completing;
 }
 std::shared_ptr<const Workset> TakeForCbc(std::uintptr_t actor,std::uintptr_t skill)noexcept{
  if(!Matches(actor,skill) || phase_!=Buff38PendingPhase::Completing || !eventCompleted_)return {};
  phase_=Buff38PendingPhase::Consumed;return work_;
 }
 std::shared_ptr<const Workset> TakeForInitialEffect(std::uintptr_t actor,SkillKey target)noexcept{
  if(!work_ || work_->actor!=actor || !(work_->equipment->skill==target) ||
     phase_==Buff38PendingPhase::Consumed)return {};
  phase_=Buff38PendingPhase::Consumed;
  return work_;
 }
 void EndCasting(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t expectedToken=0)noexcept{
  if(Matches(actor,skill) && (!expectedToken || expectedToken==Token()) &&
   (phase_==Buff38PendingPhase::Completing || phase_==Buff38PendingPhase::Consumed))Cancel();
 }
 void Cancel()noexcept{work_.reset();eventStarted_=eventCompleted_=useEventStarted_=useEventCompleted_=false;if(phase_!=Buff38PendingPhase::Stopped)phase_=Buff38PendingPhase::Empty;}
 bool Stop()noexcept{Cancel();phase_=Buff38PendingPhase::Stopped;return true;}
};
// Acceptance adapter only: verify the actual target first, then prepare once.
// Native state/event observers must supply the real notifications before CBC
// may consume it. Defining this API does not install those native observers.
std::uint64_t BeginBuff38Cast(std::uintptr_t actor,std::uint32_t requestedSkill,std::uintptr_t originalSkill);
}
