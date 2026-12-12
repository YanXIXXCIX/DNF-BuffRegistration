#include "NativeEquipmentEventConsumer.h"
#include "../core/BuffSupportConfig.h"
#include <thread>
#include <stdexcept>
#include <vector>
#include <optional>
namespace buffreg::client {
namespace {
class Consumer;
struct Frame {
 const Consumer* owner=nullptr;Frame* previous=nullptr;std::uintptr_t event=0;
 unsigned slot=32;std::uintptr_t pending=0;const HeldEventItem* selected=nullptr;bool qualified=false;
 std::uintptr_t auxiliaryItem=0;const HeldEventItem* auxiliarySource=nullptr;
 bool qualifying=false;bool nestedRead=false;std::uintptr_t currentItem=0;const HeldEventItem* currentSource=nullptr;
};
thread_local Frame* active=nullptr;
class Consumer final:public NativeEventContext,public std::enable_shared_from_this<Consumer> {
 const SkillKey target_;const std::uintptr_t actor_,skill_;const std::uint64_t revision_;
 const std::thread::id thread_=std::this_thread::get_id();
 const std::array<HeldEventItem,32> sources_;const std::array<bool,32> physicallyEquipped_;const NativeEventProgram program_;const PreparedActorQualification qualification_;const std::shared_ptr<const NativeEventCalls> calls_;
public:
 Consumer(SkillKey target,std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision,std::array<HeldEventItem,32> sources,NativeEventProgram program,std::shared_ptr<const NativeEventCalls> calls,PreparedActorQualification qualification,std::array<bool,32> physicallyEquipped):target_(target),actor_(actor),skill_(skill),revision_(revision),sources_(std::move(sources)),physicallyEquipped_(physicallyEquipped),program_(std::move(program)),qualification_(std::move(qualification)),calls_(std::move(calls)){}
 const HeldEventItem* At(unsigned slot)const noexcept{return slot<32 && sources_[slot].item?&sources_[slot]:nullptr;}
 std::uintptr_t Actor()const noexcept{return actor_;}
 SkillKey TargetSkill()const noexcept{return target_;}
 std::uintptr_t Skill()const noexcept{return skill_;}
 bool PhysicallyEquipped(unsigned slot)const noexcept{return slot<32 && physicallyEquipped_[slot];}
 unsigned SlotOf(const HeldEventItem* item)const noexcept{for(unsigned i=0;i<32;++i)if(&sources_[i]==item)return i;return 32;}
 std::uintptr_t LookupReply(unsigned slot)const{
  if(thread_!=std::this_thread::get_id() || !At(slot))return 0;
  Frame frame;frame.previous=active;frame.owner=this;frame.nestedRead=true;std::uintptr_t item=0;
  __try{active=&frame;item=Resolve(At(slot));}__finally{active=frame.previous;}return item;
 }
 bool ApplyReply(unsigned slot,std::uintptr_t item,NativeEventCastCallback callback,void* input)const{
  if(thread_!=std::this_thread::get_id() || !At(slot) || !callback)return false;
  Frame frame;frame.previous=active;frame.owner=this;frame.nestedRead=true;frame.currentItem=item;frame.currentSource=At(slot);bool applied=false;
  __try{active=&frame;if(Resolve(frame.currentSource)==item){callback(input);applied=true;}}
  __finally{active=frame.previous;}return applied;
 }
 bool Allows(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision)const noexcept{return actor==actor_ && skill==skill_ && revision==revision_ && thread_==std::this_thread::get_id();}
 std::uintptr_t Resolve(const HeldEventItem* source)const noexcept{return source?(source->access?source->access->Peek(actor_,skill_,revision_):source->item):0;}
 std::uintptr_t Qualification(const HeldEventItem* selected)const noexcept{
  // Male mage has a profession-specific native eligibility rule. A zero entry
  // selects the real caster virtual once, with the original item and game state.
  if(target_.jobId==8)return 0;
  return qualification_.entry?qualification_.entry:selected?selected->qualification:0;
 }
 const NativeEventCalls& Calls()const noexcept{return *calls_;}
 void Enumerate(std::uintptr_t actor,std::uintptr_t event)const override {(void)EnumerateForCast(actor,event);}
 bool EnumerateForCast(std::uintptr_t actor,std::uintptr_t event)const override {
  auto* hold=Retain();bool admitted=false;
  __try{admitted=(*hold)->Invoke(actor,event);}
  __finally{delete hold;}
  return admitted;
 }
 std::shared_ptr<const Consumer>* Retain()const{return new std::shared_ptr<const Consumer>(shared_from_this());}
 bool Invoke(std::uintptr_t actor,std::uintptr_t event)const {
  const bool admitted=revision_ && thread_==std::this_thread::get_id() && actor==actor_ && calls_->Target(actor,event,skill_,revision_);
  calls_->Trace("event_view",admitted?1u:0u,static_cast<unsigned>(revision_));
  Frame frame;frame.previous=active;frame.event=event;frame.owner=admitted?this:nullptr;
  // Even Original execution masks an outer event's registered read scope.
  __try{active=&frame;calls_->Enumerate(admitted?program_.entry:0,actor,event);}
  __finally{active=frame.previous;}
  return admitted;
 }
};
const Consumer& Current(){if(!active || !active->owner)throw std::runtime_error("Event read outside admitted target enumeration");return *active->owner;}
void* __fastcall Mixed(void* raw,void*,unsigned slot){
 const auto& c=Current();auto& f=*active;const auto actor=reinterpret_cast<std::uintptr_t>(raw);
 const auto* selected=actor==c.Actor()?c.At(slot):nullptr;
 const auto item=selected?c.Resolve(selected):c.Calls().ItemAt(actor,slot);
 if(selected && !f.nestedRead)c.Calls().Trace("event_source",slot,static_cast<unsigned>(item));
 if(!f.nestedRead){f.slot=actor==c.Actor()?slot:32;f.pending=item;f.selected=selected;f.qualified=false;}
 return reinterpret_cast<void*>(item);
}
void* __fastcall QualificationSource(void* raw,void*,unsigned slot){
 const auto& c=Current();const auto& f=*active;if(!f.qualifying)throw std::runtime_error("Qualification source read outside native qualification");
 const auto actor=reinterpret_cast<std::uintptr_t>(raw);const auto* selected=actor==c.Actor()?c.At(slot):nullptr;
 return reinterpret_cast<void*>(selected?c.Resolve(selected):c.Calls().QualificationItemAt(actor,slot));
}
bool __fastcall Qualify(void* raw,void*,void* object){
 const auto& c=Current();auto& f=*active;const auto actor=reinterpret_cast<std::uintptr_t>(raw),item=reinterpret_cast<std::uintptr_t>(object);
 if(actor!=c.Actor() || item!=f.pending || f.slot>=32)throw std::runtime_error("Event qualification missing its source token");
 const auto* selected=f.selected;if(!item || (selected && c.Resolve(selected)!=item)){f.qualified=false;return false;}const bool oldRead=f.nestedRead,oldQualifying=f.qualifying;const auto oldItem=f.currentItem;const auto* oldSource=f.currentSource;bool result=false;
 __try{f.nestedRead=true;f.qualifying=true;f.currentItem=item;f.currentSource=selected;result=c.Calls().Qualification(c.Qualification(selected),actor,item);}
 __finally{f.nestedRead=oldRead;f.qualifying=oldQualifying;f.currentItem=oldItem;f.currentSource=oldSource;}
 if(selected)c.Calls().Trace("event_qualify",f.slot,result?1u:0u);
 f.qualified=result;return result;
}
void __fastcall Dispatch(void* raw,void*,void* eventRaw){
 const auto& c=Current();auto& f=*active;const auto item=reinterpret_cast<std::uintptr_t>(raw),event=reinterpret_cast<std::uintptr_t>(eventRaw);
 if(event!=f.event || item!=f.pending || f.slot>=32 || (f.selected && !f.qualified))throw std::runtime_error("Event dispatch missing qualified frozen source");
 const auto* selected=f.selected;const auto slot=f.slot;f.slot=32;f.pending=0;f.selected=nullptr;f.qualified=false;
 if(selected && c.Resolve(selected)!=item){c.Calls().Trace("event_source_lost",slot,static_cast<unsigned>(item));return;}
 if(selected)c.Calls().Trace("event_dispatch",slot,static_cast<unsigned>(item));
 const bool oldRead=f.nestedRead;const auto oldItem=f.currentItem;const auto* oldSource=f.currentSource;
 __try{f.nestedRead=true;f.currentItem=item;f.currentSource=selected;c.Calls().ItemEvent(selected?selected->eventEntry:0,item,event);if(selected)c.Calls().Trace("event_return",slot,static_cast<unsigned>(item));}
 __finally{f.nestedRead=oldRead;f.currentItem=oldItem;f.currentSource=oldSource;}
}
void* __fastcall CountAuxiliary(void* raw,void*,unsigned slot){
 const auto& c=Current();auto& f=*active;const auto actor=reinterpret_cast<std::uintptr_t>(raw);
 const auto* selected=actor==c.Actor()?c.At(slot):nullptr;
 const auto item=selected?c.Resolve(selected):c.Calls().CountItemAt(actor,slot);
 f.auxiliaryItem=item;f.auxiliarySource=selected;return reinterpret_cast<void*>(item);
}
bool __fastcall CountCondition(void* raw,void*){
 const auto& c=Current();auto& f=*active;const auto item=reinterpret_cast<std::uintptr_t>(raw);
 if(item!=f.auxiliaryItem)throw std::runtime_error("Event count condition missing its auxiliary source token");
 const auto* selected=f.auxiliarySource;if(!item || (selected && c.Resolve(selected)!=item))return false;const bool oldRead=f.nestedRead;const auto oldItem=f.currentItem;const auto* oldSource=f.currentSource;bool result=false;
 __try{f.nestedRead=true;f.currentItem=item;f.currentSource=selected;result=c.Calls().ItemCondition(selected?selected->itemCondition:0,item);}
 __finally{f.nestedRead=oldRead;f.currentItem=oldItem;f.currentSource=oldSource;}
 return result;
}
void* __fastcall Owner(void* raw,void*){
 const auto& c=Current();const auto item=reinterpret_cast<std::uintptr_t>(raw);const auto& f=*active;
 return reinterpret_cast<void*>(f.currentItem==item && f.currentSource?c.Actor():c.Calls().Owner(item));
}
}
NativeEventConsumerResult BuildNativeEquipmentEventConsumer(CastEquipmentSnapshot snapshot,
 std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision,const std::array<HeldEventItem,::buffreg::RegistrationSlotCount>& held,NativeEventProgram program,std::shared_ptr<const NativeEventCalls> calls,PreparedActorQualification qualification){
 NativeEventConsumerResult result{std::move(snapshot),{},false};auto& view=result.adjusted;
 if(actor<0x10000 || skill<0x10000 || !revision || !program || !calls || !view.valid || !RegistrationSkillEnabled(view.skill))return result;
 if(qualification.entry && !qualification.nativeActorState){view.problem="Preparation-only qualification cannot be used for equipment event execution.";return result;}
 if((qualification.actor || qualification.entry || qualification.lease) && (qualification.actor!=actor || qualification.entry<0x10000 || !qualification.lease)){view.problem="Shared qualification program does not match this actor or has no ownership.";return result;}
 std::array<HeldEventItem,32> sources{};
 for(std::size_t index=0;index<AllSlots.size();++index){
  auto& row=view.slots[index];if(row.source!=CastEquipmentSource::Registered)continue;
  const auto slot=EquippedPosition(row.slot);const auto& source=held[index];bool duplicate=false;
  for(const auto& previous:sources)if(previous.item && (previous.item==source.item || previous.countEntry==source.countEntry || previous.itemCondition==source.itemCondition || previous.countEntry==source.itemCondition || previous.itemCondition==source.countEntry))duplicate=true;
  if(!duplicate && row.slot==AllSlots[index] && slot>=0 && slot<32 && row.item && row.item->slot==row.slot && row.item->readSucceeded && row.item->eligible && source.item>=0x10000 && source.qualification>=0x10000 && source.eventEntry>=0x10000 && (source.itemLease || source.access) && source.qualificationLease && source.eventLease && source.countEntry>=0x10000 && source.itemCondition>=0x10000 && source.countEntry!=source.itemCondition && source.countLease && source.itemConditionLease && (source.access?source.access->Matches(actor,skill,revision,*row.item,source.item):calls->Supported(source.item,*row.item)))sources[static_cast<unsigned>(slot)]=source;
  else{row.source=CastEquipmentSource::Original;row.failure=CastEquipmentFailure::ReadFailed;row.reason=duplicate?"Registered event instance/count/condition cache reused by another slot; retain this slot's native read.":"Native event source/qualification/body/count/condition ownership incomplete; retain this slot's native read.";row.item.reset();view.allConfiguredFound=false;}
 }
 view.hasReplacement=false;for(const auto& row:view.slots)if(row.source==CastEquipmentSource::Registered)view.hasReplacement=true;
 if(!view.hasReplacement)return result;
 std::array<std::uintptr_t,32> clones{};std::array<unsigned char,32> activity{};bool anyClone=false;
 for(unsigned i=0;i<32;++i)if(sources[i].item && sources[i].calculationItem && sources[i].calculationLease){clones[i]=sources[i].calculationItem;anyClone=true;}
 if(anyClone){const bool okay=calls->PrepareSetActivity(actor,clones,activity);calls->Trace("set_activity_ready",okay?1u:0u,0);if(okay)for(unsigned i=0;i<32;++i)if(clones[i]){sources[i].setActive=activity[i];calls->Trace("set_activity",i,activity[i]);}}
 std::array<bool,32> physicallyEquipped{};
 for(const auto& row:view.slots)if(row.source==CastEquipmentSource::Registered && row.item){const auto slot=EquippedPosition(row.slot);if(slot>=0 && slot<32)physicallyEquipped[slot]=row.item->place==ClientEquipmentPlace::Equipped;}
 result.context=std::make_shared<Consumer>(view.skill,actor,skill,revision,std::move(sources),std::move(program),std::move(calls),std::move(qualification),physicallyEquipped);result.ready=true;return result;
}
bool IsNativeEventItemReadAllowed(std::uintptr_t actor,std::uintptr_t skill,std::uint64_t revision)noexcept{return active && active->owner && active->owner->Allows(actor,skill,revision);}
std::uintptr_t EventMixedGetterAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&Mixed);}
std::uintptr_t EventQualificationAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&Qualify);}
std::uintptr_t EventItemConsumerAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&Dispatch);}
std::uintptr_t EventOwnerGetterAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&Owner);}
std::uintptr_t ReadNativeEventOwner(std::uintptr_t originalGetter,std::uintptr_t item){
 if(originalGetter<0x10000)throw std::runtime_error("Missing original native owner bridge");
 // No ownership field is written. The top event frame masks nested non-target
 // execution; only its current registered qualification/body can override.
 if(active && active->owner && active->currentSource && active->currentItem==item)
  return active->owner->Actor();
 return reinterpret_cast<std::uintptr_t(__thiscall*)(void*)>(originalGetter)(reinterpret_cast<void*>(item));
}

unsigned InvokeNativeEventCastBoundary(NativeEventCastCallback callback,void* input){
 if(!callback)throw std::invalid_argument("Missing native cast boundary callback");
 Frame* previous=active;
 __try{active=nullptr;return callback(input);}
 __finally{active=previous;}
}

NativeEventReadMask::NativeEventReadMask()noexcept:previous_(active){active=nullptr;}
NativeEventReadMask::~NativeEventReadMask()noexcept{Restore();}
void NativeEventReadMask::Restore()noexcept{if(armed_){active=static_cast<Frame*>(previous_);armed_=false;}}

std::uintptr_t ReadNativeEventSetCount(std::uintptr_t originalGetter,std::uintptr_t item){
 if(originalGetter<0x10000)throw std::runtime_error("Missing original native set-count bridge");
 const auto entry=active && active->owner && active->currentSource && active->currentItem==item?active->currentSource->countEntry:originalGetter;
 if(entry<0x10000)throw std::runtime_error("Missing isolated event set-count entry");
 const auto count=reinterpret_cast<std::uintptr_t(__thiscall*)(void*)>(entry)(reinterpret_cast<void*>(item));
 if(active && active->owner && active->currentSource && active->currentItem==item)active->owner->Calls().Trace("event_set_count",static_cast<unsigned>(count),static_cast<unsigned>(item));
 return count;
}
std::uintptr_t EventCountAuxiliaryGetterAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&CountAuxiliary);}
std::uintptr_t EventCountConditionAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&CountCondition);}

}

namespace buffreg::client {
std::uintptr_t EventQualificationSourceGetterAddress()noexcept{return reinterpret_cast<std::uintptr_t>(&QualificationSource);}
std::uintptr_t NativeEventCalls::QualificationItemAt(std::uintptr_t actor,unsigned slot)const{
 if(!actor)throw std::invalid_argument("Null native qualification actor");
 const auto table=*reinterpret_cast<const std::uintptr_t*>(actor);if(!table)throw std::runtime_error("Missing native qualification actor table");
 const auto entry=reinterpret_cast<const std::uintptr_t*>(table)[0xa58/4];if(!entry)throw std::runtime_error("Missing native qualification A58 getter");
 return reinterpret_cast<std::uintptr_t(__thiscall*)(void*,unsigned)>(entry)(reinterpret_cast<void*>(actor),slot);
}
}

namespace buffreg::client {
namespace {
struct ActionReply {std::shared_ptr<const Consumer> context;std::uintptr_t actor=0,item=0;unsigned slot=32,id=0,row=0,parameter=0,eventType=0;};
thread_local std::vector<ActionReply> actionReplies;
thread_local std::optional<ActionReply> selectedReply;
}
NativeEventActionSource CurrentNativeEventActionSource()noexcept{
 if(!active || !active->owner || !active->currentSource)return {};
 const auto& c=*active->owner;return {c.Actor(),c.Skill(),active->currentItem,active->event,c.SlotOf(active->currentSource),c.TargetSkill().skillId};
}
bool RememberNativeEventActionReply(unsigned id,unsigned row,unsigned parameter,unsigned eventType)noexcept{
 try{const auto source=CurrentNativeEventActionSource();if(source.slot>=32 || !source.item || !id || (eventType!=6 && eventType!=7))return false;
  if(actionReplies.size()==64)actionReplies.erase(actionReplies.begin());
  actionReplies.push_back({active->owner->shared_from_this(),source.actor,source.item,source.slot,id,row,parameter,eventType});
  active->owner->Calls().Trace("action_reply_saved",source.slot,id);active->owner->Calls().Trace("action_reply_saved_type",eventType,source.slot);return true;
 }catch(...){return false;}
}
std::uintptr_t SelectNativeEventActionReply(std::uintptr_t actor,unsigned slot,unsigned id,unsigned row,unsigned parameter,unsigned eventType)noexcept{
 try{selectedReply.reset();for(auto at=actionReplies.begin();at!=actionReplies.end();++at){
  if(at->actor!=actor || at->slot!=slot || at->id!=id || at->row!=row || at->parameter!=parameter || at->eventType!=eventType)continue;
  const auto item=at->context->LookupReply(slot);if(item!=at->item){actionReplies.erase(at);return 0;}
  selectedReply=*at;actionReplies.erase(at);selectedReply->context->Calls().Trace("action_reply_selected",slot,id);selectedReply->context->Calls().Trace("action_reply_selected_type",eventType,slot);return item;
 }return 0;}catch(...){return 0;}
}
bool InvokeNativeEventActionReply(std::uintptr_t item,unsigned row,unsigned parameter,NativeEventCastCallback callback,void* input,unsigned eventType){
 if(!selectedReply || selectedReply->item!=item || selectedReply->row!=row || selectedReply->parameter!=parameter || selectedReply->eventType!=eventType)return false;
 // Remove the receipt before calling native action code; it can never replay.
 auto* receipt=new ActionReply(std::move(*selectedReply));selectedReply.reset();bool applied=false;
 __try{applied=receipt->context->ApplyReply(receipt->slot,item,callback,input);receipt->context->Calls().Trace("action_reply_applied",receipt->slot,applied?1u:0u);receipt->context->Calls().Trace("action_reply_applied_type",receipt->eventType,applied?1u:0u);}
 __finally{delete receipt;}return applied;
}
void ClearNativeEventActionReplies()noexcept{selectedReply.reset();actionReplies.clear();}
}

namespace buffreg::client {
bool ReadNativeEventSetActive(std::uintptr_t originalGetter,std::uintptr_t item){
 if(active && active->owner && active->currentItem==item && active->currentSource && active->currentSource->setActive)return *active->currentSource->setActive!=0;
 return reinterpret_cast<bool(__thiscall*)(void*)>(originalGetter)(reinterpret_cast<void*>(item));
}
}

namespace buffreg::client {
std::uintptr_t ReadNativeEventSlot(std::uintptr_t originalGetter,std::uintptr_t item){
 if(active && active->owner && active->currentItem==item && active->currentSource)return active->owner->SlotOf(active->currentSource);
 return reinterpret_cast<std::uintptr_t(__thiscall*)(void*)>(originalGetter)(reinterpret_cast<void*>(item));
}
}

namespace buffreg::client {
bool ShouldSkipNativeBoundEquipmentAction(std::uintptr_t manager,unsigned actionType,bool equipmentBound)noexcept{
 if(!equipmentBound || !active || !active->owner || !active->currentSource || !active->currentItem || manager!=active->currentItem+0x4d8)return false;
 // Verified native handlers read manager+2C and bind their created effect back
 // to the equipment. Duration/target/modifier setters must continue running.
 switch(actionType){case 9:case 13:case 14:case 27:case 32:case 33:case 42:case 61:break;default:return false;}
 const auto slot=active->owner->SlotOf(active->currentSource);
 if(active->owner->PhysicallyEquipped(slot))return false;
 active->owner->Calls().Trace("bound_action_skipped",slot,actionType);return true;
}
}

namespace buffreg::client {
std::uintptr_t NativeEventActionAttributes(std::uintptr_t manager,unsigned actionType,std::uintptr_t original)noexcept{
 if(actionType!=35 || !active || !active->owner || !active->currentSource || !active->currentItem ||
    manager!=active->currentItem+0x4d8 || original!=active->currentItem+0x680)return original;
 const auto slot=active->owner->SlotOf(active->currentSource);
 if(active->owner->PhysicallyEquipped(slot))return original;
 const auto& target=active->currentSource->actionAttributes;
 const bool owned=target && target.address>=0x10000 && target.address!=original;
 active->owner->Calls().Trace(owned?"event_modifier_private":"event_modifier_rejected",slot,actionType);
 return owned?target.address:0;
}
}
