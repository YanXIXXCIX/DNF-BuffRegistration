#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "ui/WindowHotkey.h"
#include <intrin.h>
#include <cstring>
#include <string>
#include "CastScope.h"
#include "BuffRecordLevel.h"
#include "BuffRecordLevelSites.h"
#include "Buff38PendingCast.h"
#include "NativeBuff38StateHooks.h"
#include "NativeEquipmentEventConsumer.h"
#include "CastInputProvider.h"
#include "EquipmentParameterScope.h"
#include "Win32SkillOps.h"
#include "NativeSignatures.h"
#include "NativeBuff38CastRead.h"
#include "NativeRebuildCapture.h"
#include "NativeBuff38CodeSeeds.h"
#include "NativeBuff38Runtime.h"
#include "NativeGameMessageHost.h"
#include "NativeRuntimeLog.h"
#include "PartyBuffSync.h"
#include "PartyStateSync.h"
#include "StateInputEnvelope.h"
#include <new>
#include "Detour.h"
using namespace buffreg::client;
namespace {
using Ptr=std::uintptr_t;
using Cast=unsigned(__thiscall*)(void*,void*,int);
using Accept=unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned,unsigned);
using EquipmentEvent=void(__thiscall*)(void*,void*);
using NativeLevel=unsigned(__thiscall*)(void*,unsigned);
using Full=float(__thiscall*)(void*,int,int,void*,int,int,int,int,int,int);
using Simple=float(__thiscall*)(void*,int,void*);
using StaticParameter=int(__thiscall*)(void*,int,void*);
Detour staticParameterHook,itemCostHook,maleFighterNoticeHook,waveMarkHook;
using EquipmentParameters=float(__thiscall*)(void*,void*,float,unsigned,unsigned,unsigned,unsigned);
using Record=unsigned(__thiscall*)(void*,unsigned,Ptr,unsigned,unsigned,Ptr,Ptr);
Detour fallingSoulStateHook,assassinCreedEffectHook,warCryNoticeHook,thoughtStartHook,thoughtEffectHook,lancerReleaseHook,auraLanceInitialHook;
Detour frenzyStatsHook,frenzyEndHook,buffIconAddHook,ammoMpHook,ammoCooldownHook,ammoWeaponKindHook;
Detour elementalLampsHook,demonFrenzyHook,demonSwordHook,fighterNoticeHook,gunnerAmmoStateHook;
HMODULE module=nullptr;Publisher publication;Win32SkillOps native(false);Detour manaBurnEffectHook,iceFieldEffectHook,mageStateHook;Detour maleFighterStateHook,femaleFighterCastHook;Detour commonAcceptHook,swordMasterEffectHook,fiveQiEffectHook;Detour castHook,fullHook,simpleHook,recordHook,equipmentParameterHook,acceptHook,eventHook,levelHook,eventOwnerHook,eventSetCountHook,actionSendHook,actionReplySelectHook,actionReplyApplyHook,eventSetActiveHook,eventSlotHook,equipmentActionDispatchHook;
std::shared_ptr<const Buff38EquipmentCodeSeeds> nativeCodeSeeds;
Buff38NativePrograms nativePrograms;std::unique_ptr<NativeBuff38Runtime> nativeRuntime;
bool EnsureBuff38Runtime();
thread_local bool preparing=false;
thread_local Buff38PendingCast pendingCast;
// Male mage CBC forwards to generic dispatch; its control component can read later.
// Hold the same cast inputs until that read, without opening an equipment scope.
thread_local std::shared_ptr<const Workset> deferredMageEffect,lateNativeEffect;
thread_local std::uint64_t lateNativePartyReadyToken=0;
bool ExtraQigongKey(buffreg::SkillKey key)noexcept{return key==buffreg::SkillKey{1,36} || key==buffreg::SkillKey{7,31} || key==buffreg::SkillKey{7,36};}
bool IsLateNativeBuff(buffreg::SkillKey key)noexcept{return ExtraQigongKey(key) || key==buffreg::SkillKey{3,41} || key==buffreg::SkillKey{1,30} || key==buffreg::SkillKey{1,31} || key==buffreg::SkillKey{11,32} || key==buffreg::SkillKey{11,35};}
struct QigongProgress {Ptr actor=0,source=0;std::uint64_t revision=0;unsigned fields=0;};
thread_local QigongProgress qigongProgress;
struct QigongGiveFrame {QigongGiveFrame* previous=nullptr;const Workset* work=nullptr;};
thread_local QigongGiveFrame* qigongGive=nullptr;
bool ExtraQigongComplete(const Workset* w)noexcept{
 if(!w || !w->equipment || !ExtraQigongKey(w->equipment->skill) || w->actor!=qigongProgress.actor || w->sourceSkill!=qigongProgress.source || w->revision!=qigongProgress.revision)return false;
 const unsigned wanted=w->equipment->skill.skillId==36?15u:7u;return (qigongProgress.fields&wanted)==wanted;
}
void MarkQigongRead(const Workset* w,Ptr caller,int column)noexcept{
 if(!w || !w->equipment || !ExtraQigongKey(w->equipment->skill))return;
 unsigned bit=0;
 if(qigongGive && qigongGive->work==w && column>=0 && column<=2)bit=1u<<column;
 else if(column==3 && ((w->equipment->skill==buffreg::SkillKey{1,36} && caller==0x1e939eb) || (w->equipment->skill==buffreg::SkillKey{7,36} && caller==0x1e24968)))bit=8;
 if(!bit)return;
 if(qigongProgress.actor!=w->actor || qigongProgress.source!=w->sourceSkill || qigongProgress.revision!=w->revision)qigongProgress={w->actor,w->sourceSkill,w->revision,0};
 qigongProgress.fields|=bit;
}
struct ThoughtInitial {std::shared_ptr<const Workset> work;Ptr context=0;std::uint64_t token=0;unsigned done=0;};
thread_local ThoughtInitial thoughtInitial;
struct FrenzySpeed {std::shared_ptr<const Workset> work;Ptr context=0;};
thread_local FrenzySpeed frenzySpeed;
void ClearFrenzySpeed()noexcept{frenzySpeed.work.reset();frenzySpeed.context=0;}
thread_local BuffRecordLevels recordLevels;
std::atomic<bool> nativeIdentityProfileMatched{false};
volatile LONG running=0,preparationThread=0,stopRequested=0;std::atomic<std::uint64_t> revision{0};
bool SignatureMatch(){
 __try {
  if(reinterpret_cast<Ptr>(GetModuleHandleW(nullptr))!=0x400000)return false;
  for(const auto& entry:Signatures)if(std::memcmp(reinterpret_cast<void*>(entry.address),entry.bytes,entry.size)!=0)return false;
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void PrepareCpp(Ptr actor,Ptr skill){
 publication.Publish(nullptr);
 if(preparing || !running)return;
 preparing=true;
 try{const LONG thread=static_cast<LONG>(GetCurrentThreadId());const LONG owner=InterlockedCompareExchange(&preparationThread,thread,0);if((!owner || owner==thread) && EnsureBuff38Runtime()){
  PreparationRequest input;const auto attempt=++revision;
  if(ReadCastInput(actor,skill,attempt,input)){auto ready=PrepareLevelWorkset(native,input);if(ready.status==PrepareStatus::Ready)publication.Publish(ready.work);NativeRuntimeLog(module,"workset",static_cast<unsigned>(ready.status),attempt,ready.work?ready.work->level:0);}
  else if(nativeRuntime)NativeRuntimeLog(module,"prepare_rejected",static_cast<unsigned>(nativeRuntime->Host().Diagnostic().code),attempt,nativeRuntime->Host().Diagnostic().preparation.attempts);
 }}
 catch(...){NativeRuntimeLog(module,"prepare_exception");publication.Publish(nullptr);}
 if((nativeRuntime && !nativeRuntime->Collect()) || !native.CollectControlSkills())publication.Publish(nullptr);
 preparing=false;
}
void ClearPublication(){publication.Publish(nullptr);}
void Prepare(Ptr actor,Ptr skill){
 __try{PrepareCpp(actor,skill);}__except(EXCEPTION_EXECUTE_HANDLER){native.AbandonControlSkills();preparing=false;ClearPublication();}
}
bool IdentityBlock(Ptr at,void* out,std::size_t count)noexcept{
 __try{std::memcpy(out,reinterpret_cast<const void*>(at),count);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool PrepareBuff38Code(){
 nativeCodeSeeds.reset();nativePrograms={};
 try{auto code=std::make_shared<Buff38EquipmentCodeSeeds>();if(CaptureNativeBuff38CodeSeeds(&IdentityBlock,*code)!=Buff38CodeSeedReadCode::Ready || !CaptureBuff38NativePrograms(&IdentityBlock,nativePrograms))return false;nativeCodeSeeds=std::move(code);return true;}
 catch(...){return false;}
}
bool EnsureBuff38Runtime(){
 if(nativeRuntime)return nativeRuntime->Bind();
 wchar_t path[MAX_PATH]{};const auto size=GetModuleFileNameW(module,path,MAX_PATH);if(!size || size>=MAX_PATH)return false;
 const auto directory=std::filesystem::path(path).parent_path();
 NativeBuff38RuntimeOptions options;options.profiles=directory/L"BuffRegistrationProfiles";options.layout=directory/L"BuffRegistration.xui";options.realm="local";options.account="default";
 options.diagnostic=[](const char* event,unsigned code,unsigned detail){NativeRuntimeLog(module,event,code,0,detail);};
 options.block=&IdentityBlock;options.observed=&ReadObservedNativeRebuild;options.code=nativeCodeSeeds;options.programs=nativePrograms;
 options.parameterBridge=reinterpret_cast<Ptr>(equipmentParameterHook.bridge);options.parameterBridgeLease=equipmentParameterHook.bridgeLease;
 options.eventBridge=reinterpret_cast<Ptr>(eventHook.bridge);options.eventBridgeLease=eventHook.bridgeLease;
 static thread_local bool rejected=false;auto next=NativeBuff38Runtime::Open(std::move(options),native);if(!next || !next->Bind()){if(!rejected)NativeRuntimeLog(module,"host_rejected");rejected=true;return false;}rejected=false;nativeRuntime=std::move(next);NativeRuntimeLog(module,"host_ready");return true;
}
bool TargetCastIdentity(Ptr actor,Ptr skill)noexcept{
 return nativeIdentityProfileMatched.load(std::memory_order_acquire) && ReadNativeBuff38CastIdentity(&IdentityBlock,actor,skill)==NativeBuff38CastReadCode::Target;
}
void CompleteRegisteredCost(const Workset& work)noexcept;
void RememberRecordLevel(const Workset* work)noexcept{
 if(!detail::stack.invalid && !detail::stack.overflow && work && parameters::Ready(*work)){recordLevels.Remember(*work);CompleteRegisteredCost(*work);}
}
unsigned RecordedLevel(Ptr actor,buffreg::SkillKey key)noexcept{
 const auto& stack=detail::stack;
 if(stack.invalid || stack.overflow)return 0;
 if(stack.depth){
  if(stack.invalid || stack.overflow || !stack.depth)return 0;
  const auto& w=stack.frames[stack.depth-1].work;
  if(!w || !w->equipment || w->actor!=actor || !(w->equipment->skill==key) || !parameters::Ready(*w) || !TargetCastIdentity(actor,w->sourceSkill))return 0;
  return w->level;
 }
 const auto work=pendingCast.Snapshot();
 if(work && work->equipment && work->actor==actor && work->equipment->skill==key && parameters::Ready(*work) && TargetCastIdentity(actor,work->sourceSkill))return work->level;
 const auto* saved=recordLevels.Find(actor,key);
 return saved && TargetCastIdentity(actor,saved->source)?saved->level:0;
}
struct LampDisplayValue {Ptr actor=0,effect=0,source=0;unsigned level=0;};
thread_local LampDisplayValue lampDisplay;
bool DisplaySkill(buffreg::SkillKey key)noexcept{return key==buffreg::SkillKey{1,30} || key==buffreg::SkillKey{1,31} || ExtraQigongKey(key) || key==buffreg::SkillKey{3,29};}
bool WriteDisplayGrade(Ptr effect,Ptr icon,unsigned level)noexcept{
 __try{if(effect)*reinterpret_cast<unsigned*>(effect+0xe4)=level;if(icon)*reinterpret_cast<unsigned*>(icon+0x2c)=level;return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool DisplayEffect(Ptr effect,Ptr actor,buffreg::SkillKey key,unsigned& grade)noexcept{
 unsigned metadata[4]{};Ptr recipient=0,caster=0,root=0;
 if(!effect || !actor || !DisplaySkill(key) || !IdentityBlock(0x3b3dfb8,&root,4) || root!=actor ||
    !IdentityBlock(effect+4,&recipient,4) || recipient!=actor || !IdentityBlock(effect+0x24,&caster,4) || caster!=actor ||
    !IdentityBlock(effect+0xd8,metadata,sizeof(metadata)) || metadata[0]!=2 || metadata[1]!=key.jobId || metadata[2]!=key.skillId)return false;
 grade=metadata[3];return true;
}
void SyncVisibleBuffGrade(Ptr actor,buffreg::SkillKey key,unsigned level)noexcept{
 if(!level || !DisplaySkill(key))return;
 Ptr manager=0,window=0,head=0,node=0;
 if(!IdentityBlock(0x3a5c9b8,&manager,4) || !manager || !IdentityBlock(manager+0x48,&window,4) || !window ||
    !IdentityBlock(window+0xe50,&head,4) || !head || !IdentityBlock(head+4,&node,4))return;
 // Native std::map<actor, vector<84-byte icon record>>. No insert/erase, duration
 // reset, event synthesis or native UI calls; only the matching grade fields.
 for(unsigned depth=0;node && node!=head && depth<64;++depth){
  Ptr words[10]{};if(!IdentityBlock(node,words,sizeof(words)) || (words[9]&0xff00))return;
  if(words[3]!=actor){node=words[actor<words[3]?0:2];continue;}
  const Ptr first=words[5],last=words[6];
  if(!first || last<first || (last-first)%0x54 || (last-first)/0x54>128)return;
  for(Ptr row=first;row<last;row+=0x54){
   unsigned record[12]{};if(!IdentityBlock(row,record,sizeof(record)))return;
   if(record[1]!=2 || record[9]!=key.jobId || record[10]!=key.skillId)continue;
   unsigned grade=0;if(!DisplayEffect(record[0],actor,key,grade))continue;
   if(((!(key==buffreg::SkillKey{3,29}) && grade!=level) || record[11]!=level) && WriteDisplayGrade(key==buffreg::SkillKey{3,29}?0:record[0],row,level))NativeRuntimeLog(module,"visible_grade",key.skillId,record[11],level);
  }
  return;
 }
}
unsigned __fastcall OnBuffIconAdd(void* window,void*,void* effect){
 unsigned metadata[4]{};Ptr actor=0;const Ptr at=reinterpret_cast<Ptr>(effect);
 if(IdentityBlock(at+0xd8,metadata,sizeof(metadata)) && metadata[0]==2 && DisplaySkill({metadata[1],metadata[2]}) && !(buffreg::SkillKey{metadata[1],metadata[2]}==buffreg::SkillKey{3,29}) && IdentityBlock(at+0x24,&actor,4)){
  const buffreg::SkillKey key{metadata[1],metadata[2]};unsigned grade=0;
  if(DisplayEffect(at,actor,key,grade)){const auto level=RecordedLevel(actor,key);if(level && grade!=level)WriteDisplayGrade(at,0,level);}
 }
 const auto result=reinterpret_cast<unsigned(__thiscall*)(void*,void*)>(buffIconAddHook.bridge)(window,effect);
 // Burn's native effect identity is already registered. Change only the copied
 // UI grade, after the original bind, never E4 or its native dirty flag.
 if(lampDisplay.effect==at && lampDisplay.level && TargetCastIdentity(lampDisplay.actor,lampDisplay.source)){
  Ptr live=0;if(IdentityBlock(lampDisplay.actor+0x68a4,&live,4) && live==at)SyncVisibleBuffGrade(lampDisplay.actor,{3,29},lampDisplay.level);
 }
 return result;
}
bool AmmoKey(buffreg::SkillKey key)noexcept;
struct AmmoCooldownValue {Ptr actor=0,source=0;buffreg::SkillKey key{};std::uint64_t token=0;unsigned milliseconds=0;bool completed=false;std::uint64_t revision=0;};
thread_local AmmoCooldownValue ammoCooldown;
void ClearAmmoCooldown()noexcept{ammoCooldown={};}
void CompleteRegisteredCost(const Workset& work)noexcept{if(ammoCooldown.token && work.equipment && ammoCooldown.actor==work.actor && ammoCooldown.source==work.sourceSkill && ammoCooldown.key==work.equipment->skill && ammoCooldown.revision==work.revision)ammoCooldown.completed=true;}
void CompleteAmmoCooldown(Ptr actor,Ptr source,std::uint64_t token,bool success)noexcept{
 if(ammoCooldown.token && ammoCooldown.token==token && ammoCooldown.actor==actor && ammoCooldown.source==source){if(success)ammoCooldown.completed=true;else ClearAmmoCooldown();}
}
struct AcceptanceFrame {AcceptanceFrame* previous=nullptr;Ptr actor=0,skill=0;std::uint64_t token=0;};
thread_local AcceptanceFrame* activeAcceptance=nullptr;
struct AcceptanceInvocation {void* actor;unsigned skill,a,b,c;void* original=nullptr;};
void BeginAcceptance(AcceptanceFrame& frame,const AcceptanceInvocation& in){
 frame.previous=activeAcceptance;frame.actor=reinterpret_cast<Ptr>(in.actor);activeAcceptance=&frame;
 if(frame.previous || !nativeIdentityProfileMatched.load(std::memory_order_acquire) ||
  ReadNativeBuff38AcceptanceIdentity(&IdentityBlock,frame.actor,in.skill,frame.skill)!=NativeBuff38CastReadCode::Target)return;
 frame.token=BeginBuff38Cast(frame.actor,in.skill,frame.skill);
}
unsigned __cdecl RunAcceptance(void* raw){
 const auto& in=*static_cast<const AcceptanceInvocation*>(raw);AcceptanceFrame frame;unsigned result=0;
 __try{BeginAcceptance(frame,in);result=reinterpret_cast<Accept>(in.original?in.original:acceptHook.bridge)(in.actor,in.skill,in.a,in.b,in.c);}
 __finally{if(AbnormalTermination() || !(result&0xff))CompleteAmmoCooldown(frame.actor,frame.skill,frame.token,false);pendingCast.AcceptResult(frame.token,AbnormalTermination()==FALSE && (result&0xff)!=0);activeAcceptance=frame.previous;}
 return result;
}
unsigned __fastcall OnAccept(void* actor,void*,unsigned id,unsigned a,unsigned b,unsigned c){
 AcceptanceInvocation in{actor,id,a,b,c};return InvokeNativeEventCastBoundary(&RunAcceptance,&in);
}
unsigned __fastcall OnCommonAccept(void* actor,void*,unsigned id,unsigned a,unsigned b,unsigned c){
 if(activeAcceptance || !buffreg::RegistrationSkillIdEnabled(id))
  return reinterpret_cast<Accept>(commonAcceptHook.bridge)(actor,id,a,b,c);
 AcceptanceInvocation in{actor,id,a,b,c,commonAcceptHook.bridge};
 return InvokeNativeEventCastBoundary(&RunAcceptance,&in);
}

// These callbacks belong to the game's own Buff effect and receive its context
// as this. The owner at +24 is the caster passed by the native parameter calls.
using FourArgumentEffect=unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned,unsigned);
using NoArgumentEffect=unsigned(__thiscall*)(void*);
struct EffectInvocation {
 void* context;
 const buffreg::BuffSupport* buff;
 Detour* entry;
 unsigned args[13];
 unsigned argumentCount;
 bool actorStateCallback=false;
 unsigned ownerOffset=0x24;
 bool cdeclState=false;
};
CastScope* BeginInitialEffect(const EffectInvocation& in,void* storage,Ptr& actor,Ptr& source,std::uint64_t& token){
 actor=0;source=0;token=0;
 std::shared_ptr<const Workset> work;
 if(in.actorStateCallback){
  actor=reinterpret_cast<Ptr>(in.context);
  auto pending=pendingCast.Snapshot();
  if(pending && pending->actor==actor && in.buff && pending->equipment->skill==in.buff->skill){
   work=std::move(pending);source=work->sourceSkill;token=pendingCast.Token();
  }
  if(!work && in.buff && lateNativeEffect && lateNativeEffect->actor==actor && lateNativeEffect->equipment->skill==in.buff->skill && TargetCastIdentity(actor,lateNativeEffect->sourceSkill))work=lateNativeEffect;
  if(work)source=work->sourceSkill;
 }else if(in.buff && IdentityBlock(reinterpret_cast<Ptr>(in.context)+in.ownerOffset,&actor,sizeof(actor))){
  if(in.buff->skill.jobId==8){
   // This is a recurring control callback, including ordinary no-read ticks.
   work=pendingCast.Snapshot();
   if(work && (pendingCast.Phase()==Buff38PendingPhase::Consumed || work->actor!=actor || !(work->equipment->skill==in.buff->skill)))work.reset();
   if(work)token=pendingCast.Token();
   if(!work && deferredMageEffect && deferredMageEffect->actor==actor && deferredMageEffect->equipment->skill==in.buff->skill &&
      TargetCastIdentity(actor,deferredMageEffect->sourceSkill))work=deferredMageEffect;
  }else if(IsLateNativeBuff(in.buff->skill)){
   work=pendingCast.Snapshot();
   if(work && (work->actor!=actor || !(work->equipment->skill==in.buff->skill) || pendingCast.Phase()==Buff38PendingPhase::Consumed))work.reset();
   if(work)token=pendingCast.Token();
   if(!work && lateNativeEffect && lateNativeEffect->actor==actor && lateNativeEffect->equipment->skill==in.buff->skill && TargetCastIdentity(actor,lateNativeEffect->sourceSkill))work=lateNativeEffect;
  }else {work=pendingCast.TakeForInitialEffect(actor,in.buff->skill);if(work)token=pendingCast.Token();}
  if(work)source=work->sourceSkill;
 }
 if(in.entry==&demonFrenzyHook){ClearFrenzySpeed();if(work && TargetCastIdentity(actor,source)){frenzySpeed.work=work;frenzySpeed.context=reinterpret_cast<Ptr>(in.context);}}
 if(in.cdeclState && work && !TargetCastIdentity(actor,source)){work.reset();source=0;token=0;}
 if(in.buff && actor && in.buff->skill.jobId!=8 && (!IsLateNativeBuff(in.buff->skill) || !work))recordLevels.Forget(actor,in.buff->skill);
 return new(storage) CastScope(std::move(work),actor,source,in.buff?in.buff->skill.jobId:~0u,
  in.buff?in.buff->specialization:0u,in.buff?in.buff->skill.skillId:0u,1);
}
unsigned __cdecl RunInitialEffect(void* raw){
 const auto& in=*static_cast<EffectInvocation*>(raw);
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];
 Ptr actor=0,source=0;std::uint64_t token=0;
 auto* scope=BeginInitialEffect(in,storage,actor,source,token);
 QigongGiveFrame give;give.previous=qigongGive;
 if(in.buff && ((in.entry==&fighterNoticeHook && in.buff->skill==buffreg::SkillKey{1,36}) || (in.entry==&maleFighterNoticeHook && (in.buff->skill==buffreg::SkillKey{7,31} || in.buff->skill==buffreg::SkillKey{7,36}))) && detail::stack.depth && !detail::stack.overflow)give.work=detail::stack.frames[detail::stack.depth-1].work.get();
 qigongGive=&give;
 unsigned result=0;
 __try{
  if(in.cdeclState)result=reinterpret_cast<unsigned(__cdecl*)(void*,unsigned,Ptr)>(in.entry->bridge)(in.context,in.args[0],in.args[1]);
  else if(in.argumentCount==1)result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned)>(in.entry->bridge)(in.context,in.args[0]);
  else if(in.argumentCount==2)result=reinterpret_cast<unsigned(__thiscall*)(void*,Ptr,int)>(in.entry->bridge)(in.context,in.args[0],static_cast<int>(in.args[1]));
  else if(in.argumentCount==3)result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned)>(in.entry->bridge)(in.context,in.args[0],in.args[1],in.args[2]);
  else if(in.argumentCount==13){
   using Thirteen=unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
   result=reinterpret_cast<Thirteen>(in.entry->bridge)(in.context,in.args[0],in.args[1],in.args[2],in.args[3],in.args[4],in.args[5],in.args[6],in.args[7],in.args[8],in.args[9],in.args[10],in.args[11],in.args[12]);
  }
  else if(in.argumentCount==4)result=reinterpret_cast<FourArgumentEffect>(in.entry->bridge)(in.context,in.args[0],in.args[1],in.args[2],in.args[3]);
  else result=reinterpret_cast<NoArgumentEffect>(in.entry->bridge)(in.context);
 }__finally{
  const bool used=scope->Used();
  if(in.buff && buffreg::UsesRegisteredEquipmentEvents(in.buff->skill))CompleteAmmoCooldown(actor,source,token,!AbnormalTermination() && used);
  if(in.entry==&demonFrenzyHook && AbnormalTermination())ClearFrenzySpeed();
  if(!AbnormalTermination() && used && detail::stack.depth && !detail::stack.overflow)RememberRecordLevel(detail::stack.frames[detail::stack.depth-1].work.get());
  qigongGive=give.previous;
  const bool complete=!in.buff || !ExtraQigongKey(in.buff->skill) || ExtraQigongComplete(give.work?give.work:(detail::stack.depth?detail::stack.frames[detail::stack.depth-1].work.get():nullptr));
  scope->~CastScope();
  if(in.buff && IsLateNativeBuff(in.buff->skill)){
   if((used && complete) || AbnormalTermination()){
    if(token && token==pendingCast.Token())pendingCast.Cancel();
    if(lateNativeEffect && lateNativeEffect->actor==actor && lateNativeEffect->sourceSkill==source)lateNativeEffect.reset();
   }
  }else if(in.buff && in.buff->skill.jobId==8){
   if(used || AbnormalTermination()){
    if(token && token==pendingCast.Token())pendingCast.Cancel();
    if(deferredMageEffect && deferredMageEffect->actor==actor && deferredMageEffect->sourceSkill==source)deferredMageEffect.reset();
   }
  }else if(token && in.actorStateCallback){if(used && token==pendingCast.Token())pendingCast.Cancel();}
  else if(token)pendingCast.EndCasting(actor,source,token);
 }
 return result;
}
unsigned __fastcall OnSwordMasterEffect(void* context,void*,unsigned a,unsigned b,unsigned c,unsigned d){
 EffectInvocation in{context,buffreg::FindRegistrationBuff(11,1),&swordMasterEffectHook,{a,b,c,d},4};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnAssassinCreedEffect(void* context,void*,unsigned a,unsigned b,unsigned c,unsigned d){
 NativeRuntimeLog(module,"creed_initial",static_cast<unsigned>(pendingCast.Phase()),pendingCast.Token(),0);
 EffectInvocation in{context,buffreg::FindRegistrationBuff(6,4,101),&assassinCreedEffectHook,{a,b,c,d},4};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
#include "PartyBuffRuntime.inl"
#include "PartyStateRuntime.inl"
unsigned OnWarCryNoticeBody(void* context,unsigned id,unsigned a,unsigned b){
 if(id==41)NativeRuntimeLog(module,"warcry_notice",static_cast<unsigned>(pendingCast.Phase()),pendingCast.Token(),id);
 EffectInvocation in{context,id==41?buffreg::FindRegistrationBuff(12,1,41):nullptr,&warCryNoticeHook,{id,a,b},3};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnWarCryNotice(void* actor,void*,unsigned id,unsigned payload,unsigned size){
 PartyGiveFrame frame;frame.previous=partyGive;unsigned forwarded=size;
 if(partyHooksReady.load(std::memory_order_acquire) && id==41 && size>=8 && size<=party::Capacity){
  std::array<unsigned char,party::Capacity> bytes{};unsigned job=~0u;
  if(IdentityBlock(payload,bytes.data(),size)){
   const auto decoded=party::DecodeWarCry(bytes.data(),size);
   if(decoded.prefix && size>decoded.prefix)forwarded=static_cast<unsigned>(decoded.prefix);
   if(decoded.status==party::Status::Valid && IdentityBlock(reinterpret_cast<Ptr>(actor)+0x3880,&job,4) && job==12 && PartyCasterMatches(reinterpret_cast<Ptr>(actor),decoded.snapshot.full.identity)){
    frame.actor=reinterpret_cast<Ptr>(actor);frame.job=12;frame.skill=41;frame.snapshot=decoded.snapshot.full;frame.statics=decoded.snapshot.statics;
   }
  }
 }
 partyGive=frame.actor?&frame:nullptr;unsigned result=0;
 __try{result=OnWarCryNoticeBody(actor,id,payload,forwarded);}
 __finally{partyGive=frame.previous;}
 return result;
}
unsigned __fastcall OnLancerRelease(void* context,void*,unsigned a,unsigned b,unsigned c,unsigned d,unsigned e,unsigned f,unsigned g,unsigned h,unsigned i,unsigned j,unsigned k,unsigned l,unsigned m){
 NativeRuntimeLog(module,"remaining_initial",56,pendingCast.Token(),static_cast<unsigned>(pendingCast.Phase()));
 EffectInvocation in{context,buffreg::FindRegistrationBuff(13,1,56),&lancerReleaseHook,{a,b,c,d,e,f,g,h,i,j,k,l,m},13};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnAuraLanceInitial(void* context,void*){
 NativeRuntimeLog(module,"remaining_initial",11,pendingCast.Token(),static_cast<unsigned>(pendingCast.Phase()));
 EffectInvocation in{context,buffreg::FindRegistrationBuff(13,2,11),&auraLanceInitialHook,{},0};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
// Brain Storm has two native callbacks on one primary state object. Retain
// only this initialization's immutable inputs until both benefit groups read.
struct ThoughtInvocation {void* context;unsigned args[4];bool start;};
CastScope* BeginThoughtInitial(const ThoughtInvocation& in,void* storage,Ptr& primary){
 primary=reinterpret_cast<Ptr>(in.context)-(in.start?4:0);Ptr actor=0,source=0;
 std::shared_ptr<const Workset> work;
 if(primary && IdentityBlock(primary+0x24,&actor,4)){
  auto candidate=pendingCast.Snapshot();
  if(candidate && candidate->actor==actor && candidate->equipment->skill==buffreg::SkillKey{12,80} && TargetCastIdentity(actor,candidate->sourceSkill)){
   if(!thoughtInitial.work)thoughtInitial={candidate,primary,pendingCast.Token(),0};
  }
  if(thoughtInitial.work && thoughtInitial.context==primary && thoughtInitial.work->actor==actor && TargetCastIdentity(actor,thoughtInitial.work->sourceSkill))work=thoughtInitial.work;
 }
 if(work)source=work->sourceSkill;
 return new(storage) CastScope(std::move(work),actor,source,12,2,80,1);
}
void EndThoughtInitial(CastScope* scope,const Workset* work,Ptr primary,bool start,bool abnormal){
  const bool used=scope->Used();
  if(!abnormal && used)RememberRecordLevel(work);
  scope->~CastScope();
  if(work && thoughtInitial.work.get()==work && thoughtInitial.context==primary){
   if(abnormal)thoughtInitial.done=3;
   else if(used)thoughtInitial.done|=start?1u:2u;
   if(thoughtInitial.done==3){if(thoughtInitial.token==pendingCast.Token())pendingCast.Cancel();thoughtInitial={};}
  }
}
unsigned __cdecl RunThoughtInitial(void* raw){
 const auto& in=*static_cast<ThoughtInvocation*>(raw);Ptr primary=0;
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];
 auto* scope=BeginThoughtInitial(in,storage,primary);
 const Workset* work=detail::stack.depth && !detail::stack.overflow?detail::stack.frames[detail::stack.depth-1].work.get():nullptr;
 unsigned result=0;
 NativeRuntimeLog(module,"thought_initial",in.start?1u:2u,pendingCast.Token(),work?work->level:0);
 __try{
  if(in.start)result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned)>(thoughtStartHook.bridge)(in.context,in.args[0]);
  else result=reinterpret_cast<FourArgumentEffect>(thoughtEffectHook.bridge)(in.context,in.args[0],in.args[1],in.args[2],in.args[3]);
 }__finally{EndThoughtInitial(scope,work,primary,in.start,AbnormalTermination()!=FALSE);}

 return result;
}
unsigned __fastcall OnThoughtStart(void* context,void*,unsigned arg){ThoughtInvocation in{context,{arg},true};return InvokeNativeEventCastBoundary(&RunThoughtInitial,&in);}
unsigned __fastcall OnThoughtEffect(void* context,void*,unsigned a,unsigned b,unsigned c,unsigned d){ThoughtInvocation in{context,{a,b,c,d},false};return InvokeNativeEventCastBoundary(&RunThoughtInitial,&in);}
unsigned __fastcall OnFiveQiEffect(void* context,void*){
 EffectInvocation in{context,buffreg::FindRegistrationBuff(11,4),&fiveQiEffectHook,{},0};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
const buffreg::BuffSupport* PendingTarget(Ptr actor,unsigned job)noexcept{
 auto work=pendingCast.Snapshot();
 if(!work && lateNativeEffect && lateNativeEffect->equipment && IsLateNativeBuff(lateNativeEffect->equipment->skill) && TargetCastIdentity(actor,lateNativeEffect->sourceSkill))work=lateNativeEffect;
 if(!work || work->actor!=actor || work->equipment->skill.jobId!=job)return nullptr;
 for(const auto& buff:buffreg::BuffSupportConfig)
  if(buff.enabled && buff.skill==work->equipment->skill)return &buff;
 return nullptr;
}
// Native state callback takes actor, nextState and state-data (cdecl). Its
// state13 body creates effects without requiring a generic Casting receipt.
unsigned __cdecl OnFallingSoulState(void* actor,unsigned state,Ptr data){
 if(state==13)NativeRuntimeLog(module,"falling_state",static_cast<unsigned>(pendingCast.Phase()),pendingCast.Token(),state);
 EffectInvocation in{actor,state==13?buffreg::FindRegistrationBuff(4,4,131):nullptr,&fallingSoulStateHook,{state,data},2,true};in.cdeclState=true;
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnMaleFighterState(void* actor,void*,unsigned a,unsigned b,unsigned c,unsigned d){
 EffectInvocation in{actor,PendingTarget(reinterpret_cast<Ptr>(actor),7),&maleFighterStateHook,{a,b,c,d},4,true};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnManaBurnEffect(void* context,void*,unsigned a){
 EffectInvocation in{context,buffreg::FindRegistrationBuff(8,1),&manaBurnEffectHook,{a},1,false,0x20};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnIceFieldEffect(void* context,void*){
 EffectInvocation in{context,buffreg::FindRegistrationBuff(8,2),&iceFieldEffectHook,{},0};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnMageState(void* actor,void*,unsigned a,unsigned b,unsigned c,unsigned d){
 EffectInvocation in{actor,PendingTarget(reinterpret_cast<Ptr>(actor),3),&mageStateHook,{a,b,c,d},4,true};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}

// Scope only the native speed contribution of this active Frenzy instance.
// Other attacks/skills and unrelated character property callbacks stay live.
struct FrenzyStatsInvocation {void* context;Ptr effect,attributes;};
CastScope* BeginFrenzyStats(const FrenzyStatsInvocation& in,void* storage){
 Ptr actor=0;const auto context=reinterpret_cast<Ptr>(in.context);
 std::shared_ptr<const Workset> work;
 if(frenzySpeed.context==context && frenzySpeed.work && IdentityBlock(context+0x20,&actor,sizeof(actor)) && actor==frenzySpeed.work->actor && TargetCastIdentity(actor,frenzySpeed.work->sourceSkill))work=frenzySpeed.work;
 const auto source=work?work->sourceSkill:0;
 return new(storage) CastScope(std::move(work),actor,source,11,3,32,1);
}
unsigned __cdecl RunFrenzyStats(void* raw){
 const auto& in=*static_cast<FrenzyStatsInvocation*>(raw);
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];auto* scope=BeginFrenzyStats(in,storage);unsigned result=0;
 __try{result=reinterpret_cast<unsigned(__thiscall*)(void*,Ptr,Ptr)>(frenzyStatsHook.bridge)(in.context,in.effect,in.attributes);}
 __finally{scope->~CastScope();}
 return result;
}
unsigned __fastcall OnFrenzyStats(void* context,void*,Ptr effect,Ptr attributes){FrenzyStatsInvocation in{context,effect,attributes};return InvokeNativeEventCastBoundary(&RunFrenzyStats,&in);}
unsigned __fastcall OnFrenzyEnd(void* context,void*,unsigned value){
 if(frenzySpeed.context==reinterpret_cast<Ptr>(context))ClearFrenzySpeed();
 return reinterpret_cast<unsigned(__thiscall*)(void*,unsigned)>(frenzyEndHook.bridge)(context,value);
}
unsigned __fastcall OnDemonFrenzy(void* context,void*,unsigned value){
 NativeRuntimeLog(module,"demon_start",32,pendingCast.Token(),static_cast<unsigned>(pendingCast.Phase()));
 EffectInvocation in{context,buffreg::FindRegistrationBuff(11,3,32),&demonFrenzyHook,{value},1,false,0x20};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
unsigned __fastcall OnDemonSword(void* context,void*,unsigned value){
 NativeRuntimeLog(module,"demon_start",35,pendingCast.Token(),static_cast<unsigned>(pendingCast.Phase()));
 EffectInvocation in{context,buffreg::FindRegistrationBuff(11,3,35),&demonSwordHook,{value},1,false,0x20};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
LONG TraceFighterNoticeFault(EXCEPTION_POINTERS* error,const EffectInvocation& in)noexcept{
 if(in.entry!=&fighterNoticeHook || (in.args[0]!=30 && in.args[0]!=31) || !error || !error->ExceptionRecord || !error->ContextRecord)return EXCEPTION_CONTINUE_SEARCH;
 const auto* record=error->ExceptionRecord;const auto* c=error->ContextRecord;
 if(record->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION && record->ExceptionCode!=EXCEPTION_ILLEGAL_INSTRUCTION && record->ExceptionCode!=EXCEPTION_INT_DIVIDE_BY_ZERO)return EXCEPTION_CONTINUE_SEARCH;
 const unsigned bad=record->NumberParameters>1?static_cast<unsigned>(record->ExceptionInformation[1]):0;
 NativeRuntimeLog(module,"light_fault",record->ExceptionCode,c->Eip,bad);
 NativeRuntimeLog(module,"light_fault_mod",reinterpret_cast<unsigned>(module),0,in.args[0]);
 NativeRuntimeLog(module,"light_fault_regs1",c->Eax,c->Ebx,c->Ecx);
 NativeRuntimeLog(module,"light_fault_regs2",c->Edx,c->Esi,c->Edi);
 NativeRuntimeLog(module,"light_fault_regs3",c->Ebp,c->Esp,c->EFlags);
 for(unsigned i=0;i<12;++i){unsigned word=0;bool read=false;__try{word=*(reinterpret_cast<const unsigned*>(c->Esp)+i);read=true;}__except(EXCEPTION_EXECUTE_HANDLER){}if(read)NativeRuntimeLog(module,"light_fault_stack",i,c->Esp+i*4,word);}
 // Diagnostics must never swallow, retry or convert a game exception.
 return EXCEPTION_CONTINUE_SEARCH;
}
unsigned __cdecl RunTracedFighterNotice(void* raw){
 __try{return RunInitialEffect(raw);}__except(TraceFighterNoticeFault(GetExceptionInformation(),*static_cast<const EffectInvocation*>(raw))){return 0;}
}
unsigned OnFighterNoticeBody(void* actor,unsigned id,unsigned payload,unsigned dataKind){
 if(id==30 || id==31 || id==36){NativeRuntimeLog(module,"fighter_notice",id,pendingCast.Token(),static_cast<unsigned>(pendingCast.Phase()));NativeRuntimeLog(module,"fighter_payload",id,payload,dataKind);NativeRuntimeLog(module,"fighter_actor",reinterpret_cast<unsigned>(actor),0,lateNativeEffect?1u:0u);}
 const auto* target=PendingTarget(reinterpret_cast<Ptr>(actor),1);
 if(target && target->skill.skillId!=id)target=nullptr;
 if(!target && (id==30 || id==31 || id==36) && lateNativeEffect && lateNativeEffect->actor==reinterpret_cast<Ptr>(actor) && lateNativeEffect->equipment->skill==buffreg::SkillKey{1,id} && TargetCastIdentity(lateNativeEffect->actor,lateNativeEffect->sourceSkill))target=buffreg::FindRegistrationBuff(1,1,id);
 // The second argument is serialized native data, not a skill grade.
 // Registered grades enter only through Full/Simple/record read scopes.
 EffectInvocation in{actor,target,&fighterNoticeHook,{id,payload,dataKind},3,true};
 if(id==30 || id==31 || id==36)NativeRuntimeLog(module,"fighter_forward",id,payload,target?1u:0u);
 const auto result=InvokeNativeEventCastBoundary(&RunTracedFighterNotice,&in);
 if(id==30 || id==31 || id==36)SyncVisibleBuffGrade(reinterpret_cast<Ptr>(actor),{1,id},RecordedLevel(reinterpret_cast<Ptr>(actor),{1,id}));
 return result;
}
bool PreparePartyQigongReceive(PartyGiveFrame& frame,void* actor,unsigned job,unsigned id,unsigned payload,unsigned dataKind,unsigned& forwarded){
 frame.previous=partyGive;forwarded=dataKind;
 if(partyHooksReady.load(std::memory_order_acquire) && ((job==1 && (id==30 || id==31 || id==36)) || (job==7 && (id==31 || id==36))) && dataKind>=party::TailBytes+2 && dataKind<=party::Capacity){
  std::array<unsigned char,party::Capacity> bytes{};
  const bool extension=IdentityBlock(payload,bytes.data(),dataKind) && party::U32(bytes.data()+dataKind-party::TailBytes)==party::Magic;
  const auto decoded=extension?party::DecodeGive(bytes.data(),dataKind):party::Decoded{};
  if(extension && !decoded.prefix)return false;if(extension)forwarded=static_cast<unsigned>(decoded.prefix);
  if(decoded.status==party::Status::Valid){unsigned actualJob=~0u;
   if(IdentityBlock(reinterpret_cast<Ptr>(actor)+0x3880,&actualJob,4) && actualJob==job && PartyCasterMatches(reinterpret_cast<Ptr>(actor),decoded.snapshot.identity)){
    frame.actor=reinterpret_cast<Ptr>(actor);frame.job=job;frame.skill=id;frame.snapshot=decoded.snapshot;if(job==1 && id==30)frame.lightTemplate=PartyLightTemplate();
    NativeRuntimeLog(module,"party_snapshot_receive",id,decoded.snapshot.level,forwarded);
   }
  }
 }
 return true;
}
unsigned __fastcall OnFighterNotice(void* actor,void*,unsigned id,unsigned payload,unsigned dataKind){
 PartyGiveFrame frame;unsigned forwarded=dataKind;
 if(!PreparePartyQigongReceive(frame,actor,1,id,payload,dataKind,forwarded))return 0;
 const Ptr previousNotice=partyLightNoticeActor;partyLightNoticeActor=id==30?reinterpret_cast<Ptr>(actor):0;
 partyGive=frame.actor?&frame:nullptr;unsigned result=0;
 __try{result=OnFighterNoticeBody(actor,id,payload,forwarded);}
 __finally{partyGive=frame.previous;partyLightNoticeActor=previousNotice;}
 return result;
}
unsigned OnMaleFighterNoticeBody(void* actor,unsigned id,unsigned payload,unsigned dataKind){
 // Other native notifications keep their existing outer cast scope, including
 // non-Qigong skills, but cannot inherit a Qigong give authorization.
 if(id!=31 && id!=36){QigongGiveFrame mask;mask.previous=qigongGive;qigongGive=&mask;unsigned result=0;
  __try{result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned)>(maleFighterNoticeHook.bridge)(actor,id,payload,dataKind);}
  __finally{qigongGive=mask.previous;}return result;
 }
 const auto* target=PendingTarget(reinterpret_cast<Ptr>(actor),7);
 // Some native notifications run inside the still-admitted outer cast after
 // pending has ended. Preserve that exact frozen scope instead of masking it.
 if(!target && detail::stack.depth && !detail::stack.invalid && !detail::stack.overflow){
  const auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& work=frame.work;
  if(work && work->equipment && work->equipment->skill==buffreg::SkillKey{7,id} && frame.target==work->equipment->skill && frame.actor==reinterpret_cast<Ptr>(actor) && frame.actor==work->actor && frame.skill==work->sourceSkill && parameters::Ready(*work) && TargetCastIdentity(frame.actor,frame.skill)){
   QigongGiveFrame give;give.previous=qigongGive;give.work=work.get();qigongGive=&give;unsigned result=0;
   __try{result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned)>(maleFighterNoticeHook.bridge)(actor,id,payload,dataKind);}
   __finally{qigongGive=give.previous;}
   return result;
  }
 }
 if(target && target->skill.skillId!=id)target=nullptr;
 if(!target && (id==31 || id==36) && lateNativeEffect && lateNativeEffect->actor==reinterpret_cast<Ptr>(actor) && lateNativeEffect->equipment->skill==buffreg::SkillKey{7,id} && TargetCastIdentity(lateNativeEffect->actor,lateNativeEffect->sourceSkill))target=buffreg::FindRegistrationBuff(7,1,id);
 EffectInvocation in{actor,target,&maleFighterNoticeHook,{id,payload,dataKind},3,true};
 const auto result=InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
 if(id==31 || id==36)SyncVisibleBuffGrade(reinterpret_cast<Ptr>(actor),{7,id},RecordedLevel(reinterpret_cast<Ptr>(actor),{7,id}));
 return result;
}
unsigned __fastcall OnMaleFighterNotice(void* actor,void*,unsigned id,unsigned payload,unsigned dataKind){
 PartyGiveFrame frame;unsigned forwarded=dataKind;
 if(!PreparePartyQigongReceive(frame,actor,7,id,payload,dataKind,forwarded))return 0;
 partyGive=frame.actor?&frame:nullptr;unsigned result=0;
 __try{result=OnMaleFighterNoticeBody(actor,id,payload,forwarded);}
 __finally{partyGive=frame.previous;}
 return result;
}
unsigned __fastcall OnGunnerAmmoState(void* actor,void*,unsigned a,unsigned b,unsigned c,unsigned d){
 auto* target=PendingTarget(reinterpret_cast<Ptr>(actor),2);if(!target)target=PendingTarget(reinterpret_cast<Ptr>(actor),5);
 if(target && target->skill.skillId!=1 && target->skill.skillId!=2 && target->skill.skillId!=52)target=nullptr;
 EffectInvocation in{actor,target,&gunnerAmmoStateHook,{a,b,c,d},4,true};
 return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
}
struct LampInvocation {LampInvocation* previous=nullptr;Ptr actor=0;bool prepared=false;unsigned readLevel=0;std::shared_ptr<const Workset> burn,rune,previousPublication;};
thread_local LampInvocation* activeLamps=nullptr;
void SyncLampRecordLevel(const LampInvocation& frame){
 unsigned level=frame.readLevel;
 if(!level && frame.burn && frame.burn->equipment && frame.burn->equipment->skill==buffreg::SkillKey{3,29} && frame.burn->actor==frame.actor)level=frame.burn->level;
 if(!level)return;
 Ptr effect=0,owner=0;unsigned record[4]{};
 if(!IdentityBlock(frame.actor+0x68a4,&effect,sizeof(effect)) || !effect ||
    !IdentityBlock(effect+0x24,&owner,sizeof(owner)) || owner!=frame.actor ||
    !IdentityBlock(effect+0xd8,record,sizeof(record)) || record[0]!=2 || record[1]!=3 || record[2]!=29)return;
 // E4 and +28 belong to the native effect's identity/lifecycle. Existing
 // effects must retain those bytes; the icon's detached grade is sufficient.
 Ptr source=frame.burn?frame.burn->sourceSkill:0;
 if(!source)IdentityBlock(frame.actor+0x3cf0+29*4,&source,4);
 if(source && TargetCastIdentity(frame.actor,source)){
  if(lampDisplay.actor!=frame.actor || lampDisplay.effect!=effect || lampDisplay.level!=level)NativeRuntimeLog(module,"lamp_display",29,record[3],level);
  lampDisplay={frame.actor,effect,source,level};
 }else lampDisplay={};
 if(!frame.burn)recordLevels.Forget(frame.actor,{3,29});
 SyncVisibleBuffGrade(frame.actor,{3,29},level);
}
LampInvocation* BeginElementalLamps(void* actor){
 auto* frame=new LampInvocation;frame->previous=activeLamps;frame->actor=reinterpret_cast<Ptr>(actor);frame->previousPublication=publication.Capture();activeLamps=frame;return frame;
}
void EndElementalLamps(LampInvocation* frame){activeLamps=frame->previous;publication.Publish(frame->previousPublication);delete frame;}
unsigned __cdecl RunElementalLamps(void* raw){
 auto* actor=static_cast<void*>(raw);auto* frame=BeginElementalLamps(actor);
 unsigned result=0;
 __try{result=reinterpret_cast<NoArgumentEffect>(elementalLampsHook.bridge)(actor);SyncLampRecordLevel(*frame);}
 __finally{EndElementalLamps(frame);}
 return result;
}
unsigned __fastcall OnElementalLamps(void* actor,void*){return InvokeNativeEventCastBoundary(&RunElementalLamps,actor);}
// Every native production attempt owns a fresh snapshot, including a full queue.
// Do not consume the pending cast of the skill which happened to generate a mark.
using WaveProduce=unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned);
struct WaveProductionFrame {
 WaveProductionFrame* previous=nullptr;Ptr actor=0,source=0;
 std::shared_ptr<const Workset> work,publicationBefore;
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];CastScope* scope=nullptr;
};
thread_local WaveProductionFrame* waveProduction=nullptr;
WaveProductionFrame* BeginWaveProduction(void* actor){
 auto frame=std::make_unique<WaveProductionFrame>();frame->previous=waveProduction;frame->actor=reinterpret_cast<Ptr>(actor);frame->publicationBefore=publication.Capture();
 if(!preparing && buffreg::RegistrationSkillEnabled({0,47}) && IdentityBlock(frame->actor+0x3cf0+47*4,&frame->source,4) && TargetCastIdentity(frame->actor,frame->source)){
  Prepare(frame->actor,frame->source);auto work=publication.Capture();
  if(work && work->equipment && work->equipment->skill==buffreg::SkillKey{0,47} && work->actor==frame->actor && work->sourceSkill==frame->source && parameters::Ready(*work))frame->work=std::move(work);
 }
 publication.Publish(frame->publicationBefore);
 frame->scope=new(frame->storage) CastScope(frame->work,frame->actor,frame->source,0,4,47,1);
 waveProduction=frame.get();return frame.release();
}
void EndWaveProduction(WaveProductionFrame* frame)noexcept{
 frame->scope->~CastScope();waveProduction=frame->previous;delete frame;
}
struct WaveProductionInvocation {void* actor;unsigned count,mode,notify;};
unsigned __cdecl RunWaveProduction(void* raw){
 const auto& in=*static_cast<WaveProductionInvocation*>(raw);auto* frame=BeginWaveProduction(in.actor);unsigned result=0;
 __try{result=reinterpret_cast<WaveProduce>(waveMarkHook.bridge)(in.actor,in.count,in.mode,in.notify);}
 __finally{EndWaveProduction(frame);}
 return result;
}
unsigned __fastcall OnWaveProduction(void* actor,void*,unsigned count,unsigned mode,unsigned notify){
 WaveProductionInvocation in{actor,count,mode,notify};return InvokeNativeEventCastBoundary(&RunWaveProduction,&in);
}
CastScope* EnterWaveIntervalRead(void* storage,Ptr actor,Ptr source,Ptr caller,int column){
 if(caller!=0x20b67b0 || column!=2 || preparing || !TargetCastIdentity(actor,source))return nullptr;
 // The timer belongs to the opening action, not the next production snapshot.
 auto work=pendingCast.Snapshot();
 if(!work || !work->equipment || !(work->equipment->skill==buffreg::SkillKey{0,47}) || work->actor!=actor || work->sourceSkill!=source || !parameters::Ready(*work))return nullptr;
 const auto phase=pendingCast.Phase();
 if(phase!=Buff38PendingPhase::Preparing && phase!=Buff38PendingPhase::Accepted && phase!=Buff38PendingPhase::Casting && phase!=Buff38PendingPhase::Completing)return nullptr;
 return new(storage) CastScope(std::move(work),actor,source,0,4,47,1);
}
CastScope* EnterLampRead(void* storage,Ptr actor,Ptr source,Ptr caller,int column,BuffReadKind kind){
 auto* frame=activeLamps;
 if(!frame || frame->actor!=actor)return nullptr;
 const bool burn=(caller==0x1fac05f && kind==BuffReadKind::Full && column>=2 && column<=5) || (caller==0x1fa8228 && kind==BuffReadKind::Simple && column>=6 && column<=9);
 const bool rune=caller==0x8e2229 && kind==BuffReadKind::Full && column==5;
 if(!burn && !rune)return nullptr;
 if(!frame->prepared){
  frame->prepared=true;
  // Prepare only after the original lamp-count comparison reaches a real read.
  // No event is synthesized and no pending cast is consumed or replaced.
  if(caller!=0x1fac05f || !TargetCastIdentity(actor,source))return nullptr;
  Prepare(actor,source);frame->burn=publication.Capture();ClearPublication();
 }
 auto work=frame->burn;
 if(rune && work){
  if(!frame->rune){const auto* previous=frozenDependencySources;frozenDependencySources=work->equipment.get();Prepare(actor,source);frozenDependencySources=previous;frame->rune=publication.Capture();ClearPublication();}
  work=frame->rune;
 }
 const auto key=rune?buffreg::SkillKey{3,33}:buffreg::SkillKey{3,29};
 if(!work || work->actor!=actor || work->sourceSkill!=source || !(work->equipment->skill==key))return nullptr;
 return new(storage) CastScope(std::move(work),actor,source,3,1,key.skillId,1);
}


CastScope* EnterAmmoDependencyRead(void* storage,Ptr actor,Ptr source,Ptr caller,int column){
 const auto work=pendingCast.Snapshot();
 if(!work || !work->equipment || work->actor!=actor)return nullptr;
 const auto key=work->equipment->skill;
 const bool snake=key==buffreg::SkillKey{11,35};
 if(!snake && ((key.jobId!=2 && key.jobId!=5) || (key.skillId!=1 && key.skillId!=2 && key.skillId!=52)))return nullptr;
 unsigned dependent=0;
 if(snake && caller==0x19bb7e5 && column==0)dependent=39;
 if(caller==0x1f60835 && key.jobId==2 && (column==2 || column==3))dependent=112;
 if(caller==0x1ef0029 && key.jobId==5 && (column==2 || column==3))dependent=31;
 if(caller==0x1ef008a && key.skillId!=52 && (column==5 || column==6))dependent=114;
 const auto* expected=snake && dependent==39?&buffreg::SnakeSwordLevelDependency:buffreg::FindAmmoLevelDependency({key.jobId,dependent});if(!expected)return nullptr;
 const buffreg::BuffSupport* dependency=nullptr;
 if(ReadNativeBuff38CastIdentity(&IdentityBlock,actor,source,&dependency)!=NativeBuff38CastReadCode::Target || dependency!=expected)return nullptr;
 const auto old=publication.Capture();const auto* previous=frozenDependencySources;frozenDependencySources=work->equipment.get();
 Prepare(actor,source);auto selected=publication.Capture();frozenDependencySources=previous;publication.Publish(old);
 if(!selected || selected->actor!=actor || selected->sourceSkill!=source || !(selected->equipment->skill==expected->skill))return nullptr;
 return new(storage) CastScope(std::move(selected),actor,source,key.jobId,expected->specialization,dependent,1);
}

unsigned __fastcall OnAmmoWeaponKind(void* actor,void*){
 if(reinterpret_cast<Ptr>(_ReturnAddress())==0x1ef1f30 && !preparing && !detail::stack.invalid && !detail::stack.overflow && detail::stack.depth){
  const auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& work=frame.work;unsigned kind=0;
  if(work && work->equipment && frame.actor==reinterpret_cast<Ptr>(actor) && work->actor==frame.actor &&
     (work->equipment->skill.jobId==2 || work->equipment->skill.jobId==5) && (work->equipment->skill.skillId==1 || work->equipment->skill.skillId==2 || work->equipment->skill.skillId==52) &&
     parameters::Ready(*work) && TargetCastIdentity(work->actor,work->sourceSkill) && work->equipmentParameters.native->WeaponKind(kind))return kind;
 }
 return reinterpret_cast<unsigned(__thiscall*)(void*)>(ammoWeaponKindHook.bridge)(actor);
}
PVOID runtimeFaultHandler=nullptr;volatile LONG runtimeFaultActive=0;
thread_local bool tracingRuntimeFault=false;
volatile LONG runtimeFaultCount=0;
LONG CALLBACK TraceRuntimeFault(EXCEPTION_POINTERS* error)noexcept{
 if(tracingRuntimeFault || !error || !error->ExceptionRecord || !error->ContextRecord)return EXCEPTION_CONTINUE_SEARCH;
 const auto* r=error->ExceptionRecord;const auto* c=error->ContextRecord;
 if(r->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION && r->ExceptionCode!=EXCEPTION_ILLEGAL_INSTRUCTION && r->ExceptionCode!=EXCEPTION_INT_DIVIDE_BY_ZERO)return EXCEPTION_CONTINUE_SEARCH;
 if(InterlockedIncrement(&runtimeFaultCount)>4096)return EXCEPTION_CONTINUE_SEARCH;
 tracingRuntimeFault=true;InterlockedIncrement(&runtimeFaultActive);
 __try{
  const unsigned bad=r->NumberParameters>1?static_cast<unsigned>(r->ExceptionInformation[1]):0;
  NativeRuntimeLog(module,"runtime_fault",r->ExceptionCode,c->Eip,bad);
  NativeRuntimeLog(module,"runtime_fault_mod",reinterpret_cast<unsigned>(module),static_cast<unsigned>(pendingCast.Phase()),detail::stack.depth);
  NativeRuntimeLog(module,"runtime_fault_regs1",c->Eax,c->Ebx,c->Ecx);
  NativeRuntimeLog(module,"runtime_fault_regs2",c->Edx,c->Esi,c->Edi);
  NativeRuntimeLog(module,"runtime_fault_regs3",c->Ebp,c->Esp,c->EFlags);
  Ptr root=0;unsigned role[5]{};if(IdentityBlock(0x3b3dfb8,&root,4) && root && IdentityBlock(root+0x3880,role,sizeof(role)))NativeRuntimeLog(module,"runtime_fault_role",root,role[0],role[3]);
  for(unsigned i=0;i<20;++i){unsigned word=0;if(IdentityBlock(c->Esp+i*4,&word,4))NativeRuntimeLog(module,"runtime_fault_stack",i,c->Esp+i*4,word);}
 }__finally{InterlockedDecrement(&runtimeFaultActive);tracingRuntimeFault=false;}
 return EXCEPTION_CONTINUE_SEARCH;
}
struct CostReadInvocation {void* source;void* actor;int level;Detour* entry;Ptr caller=0;};
bool AmmoKey(buffreg::SkillKey key)noexcept{return (key.jobId==2 || key.jobId==5) && (key.skillId==1 || key.skillId==2 || key.skillId==52);}
unsigned CostSpecialization(const std::shared_ptr<const Workset>& work)noexcept{if(work && work->equipment)for(const auto& buff:buffreg::BuffSupportConfig)if(buff.enabled && buff.skill==work->equipment->skill)return buff.specialization;return 0;}
struct CostReadScope {
 CastScope cast;parameters::Token parameter;int level;
 AmmoCooldownValue authority{};std::uint64_t revision=0;
 CostReadScope(std::shared_ptr<const Workset> work,Ptr actor,Ptr source,int original):
  cast(work,actor,source,work?work->equipment->skill.jobId:~0u,CostSpecialization(work),work?work->equipment->skill.skillId:0u,1),
  parameter(parameters::Push(work,false)),level(parameter.admitted?static_cast<int>(work->level):original){
  const auto pending=pendingCast.Snapshot();
  if(parameter.admitted && work && work->equipment && buffreg::UsesRegisteredEquipmentEvents(work->equipment->skill) && pending && pending->equipment && pendingCast.Token() &&
     work->actor==actor && work->sourceSkill==source && pending->actor==actor && pending->sourceSkill==source &&
     pending->revision==work->revision && pending->equipment->skill==work->equipment->skill){
   authority={actor,source,work->equipment->skill,pendingCast.Token(),0,false,work->revision};revision=work->revision;
  }
 }
 ~CostReadScope(){parameters::End(parameter);}
};
bool CaptureAmmoCooldown(const CostReadInvocation& in,const CostReadScope& scope,unsigned milliseconds)noexcept{
 if(in.entry!=&ammoCooldownHook || in.caller!=0x1898fb1 || !scope.parameter.admitted)return false;
 const auto saved=scope.authority;const auto pending=pendingCast.Snapshot();
 // Native callbacks may rebind the temporary root. Use entry authorization,
 // never a parameter context queried after returning from the native getter.
 if(!saved.token || !pending || !pending->equipment || pendingCast.Token()!=saved.token ||
    saved.actor!=reinterpret_cast<Ptr>(in.actor) || saved.source!=reinterpret_cast<Ptr>(in.source) ||
    pending->actor!=saved.actor || pending->sourceSkill!=saved.source || pending->revision!=scope.revision || !(pending->equipment->skill==saved.key)){
  NativeRuntimeLog(module,"ammo_cd_reject",1,saved.token,milliseconds);return false;
 }
 ammoCooldown=saved;ammoCooldown.milliseconds=milliseconds;
 NativeRuntimeLog(module,"ammo_cd_capture",milliseconds,saved.token,saved.key.skillId);return true;
}
bool ReadAmmoCooldown(const CostReadInvocation& in,unsigned& result)noexcept{
 if(in.entry!=&ammoCooldownHook || in.caller!=0x156a2ac || preparing)return false;
 const Ptr actor=reinterpret_cast<Ptr>(in.actor),source=reinterpret_cast<Ptr>(in.source);const auto receipt=ammoCooldown;
 NativeRuntimeLog(module,"ammo_cd_receipt",receipt.completed?2u:(receipt.token?1u:0u),receipt.token,static_cast<unsigned>(pendingCast.Phase()));
 if(!receipt.token || receipt.actor!=actor || receipt.source!=source)return false;
 // This is the original source's exact cooldown setter, carrying a scalar
 // result. It does not redirect equipment reads or require a cast root to live.
 if(!TargetCastIdentity(actor,source)){ClearAmmoCooldown();return false;}
 const auto pending=pendingCast.Snapshot();bool after=false;
 if(pending){if(pendingCast.Token()!=receipt.token || pending->actor!=actor || pending->sourceSkill!=source || !pending->equipment || !(pending->equipment->skill==receipt.key))return false;}
 else{if(!receipt.completed){ClearAmmoCooldown();return false;}after=true;}
 result=receipt.milliseconds;if(after)ClearAmmoCooldown();
 NativeRuntimeLog(module,"ammo_cd_apply",result,receipt.token,after?2u:1u);return true;
}
CostReadScope* BeginCostRead(void* storage,const CostReadInvocation& in){
 const Ptr actor=reinterpret_cast<Ptr>(in.actor),source=reinterpret_cast<Ptr>(in.source);std::shared_ptr<const Workset> work;
 if(!preparing && !detail::stack.invalid && !detail::stack.overflow){
  if(detail::stack.depth){const auto& frame=detail::stack.frames[detail::stack.depth-1];if(frame.actor==actor && frame.skill==source)work=frame.work;}
  else if(activeAcceptance && activeAcceptance->actor==actor && activeAcceptance->skill==source && activeAcceptance->token==pendingCast.Token())work=pendingCast.Snapshot();
 }
 if(!work || !work->equipment || !buffreg::UsesRegisteredEquipmentEvents(work->equipment->skill) || work->actor!=actor || work->sourceSkill!=source || !parameters::Ready(*work) || !TargetCastIdentity(actor,source))work.reset();
 return new(storage) CostReadScope(std::move(work),actor,source,in.level);
}
struct ItemCostInvocation {void* source;void* actor;void* output;int level;unsigned maximum;Ptr caller;};
unsigned __cdecl RunItemCostRead(void* raw){
 const auto& in=*static_cast<const ItemCostInvocation*>(raw);
 CostReadInvocation query{in.source,in.actor,in.level,&itemCostHook,in.caller};alignas(CostReadScope) unsigned char storage[sizeof(CostReadScope)];auto* scope=BeginCostRead(storage,query);
 __try{reinterpret_cast<void(__thiscall*)(void*,void*,void*,int,unsigned)>(itemCostHook.bridge)(in.source,in.actor,in.output,scope->level,in.maximum);}
 __finally{scope->~CostReadScope();}
 return 0;
}
void __fastcall OnItemCost(void* source,void*,void* actor,void* output,int level,unsigned maximum){ItemCostInvocation in{source,actor,output,level,maximum,reinterpret_cast<Ptr>(_ReturnAddress())};InvokeNativeEventCastBoundary(&RunItemCostRead,&in);}
bool TraceCostRead(const CostReadInvocation& in,const CostReadScope& scope)noexcept{
 buffreg::SkillKey key{};const Ptr actor=reinterpret_cast<Ptr>(in.actor),source=reinterpret_cast<Ptr>(in.source);
 const auto* current=parameters::Current();
 if(scope.parameter.admitted && current && current->equipment)key=current->equipment->skill;
 else{const buffreg::BuffSupport* target=nullptr;if(ReadNativeBuff38CastIdentity(&IdentityBlock,actor,source,&target)!=NativeBuff38CastReadCode::Target || !target)return false;key=target->skill;}
 if(!AmmoKey(key))return false;
 const auto token=pendingCast.Token();
 struct Seen {Ptr actor=0,source=0,caller=0;};thread_local std::array<Seen,64> seen{};
 if(!scope.parameter.admitted && !token && in.caller!=0x1898fb1 && in.caller!=0x186814c){
  bool stored=false;for(auto& old:seen){if(old.actor==actor && old.source==source && old.caller==in.caller)return false;if(!old.actor){old={actor,source,in.caller};stored=true;break;}}
  if(!stored)return false;
 }
 const bool cd=in.entry==&ammoCooldownHook;
 NativeRuntimeLog(module,cd?"ammo_cd_query":"ammo_mp_query",in.caller,static_cast<unsigned>(scope.level),scope.parameter.admitted?1u:0u);
 NativeRuntimeLog(module,cd?"ammo_cd_source":"ammo_mp_source",key.skillId,actor,source);
 NativeRuntimeLog(module,cd?"ammo_cd_context":"ammo_mp_context",static_cast<unsigned>(pendingCast.Phase()),token,detail::stack.depth);
 return true;
}
unsigned __cdecl RunCostRead(void* raw){
 const auto& in=*static_cast<const CostReadInvocation*>(raw);alignas(CostReadScope) unsigned char storage[sizeof(CostReadScope)];auto* scope=BeginCostRead(storage,in);const bool traced=TraceCostRead(in,*scope);unsigned result=0;
 __try{result=reinterpret_cast<unsigned(__thiscall*)(void*,void*,int)>(in.entry->bridge)(in.source,in.actor,scope->level);CaptureAmmoCooldown(in,*scope,result);if(traced)NativeRuntimeLog(module,in.entry==&ammoCooldownHook?"ammo_cd_result":"ammo_mp_result",result,in.caller,scope->parameter.admitted?1u:0u);}
 __finally{scope->~CostReadScope();}
 return result;
}
unsigned __fastcall OnAmmoMp(void* source,void*,void* actor,int level){CostReadInvocation in{source,actor,level,&ammoMpHook,reinterpret_cast<Ptr>(_ReturnAddress())};return InvokeNativeEventCastBoundary(&RunCostRead,&in);}
unsigned __fastcall OnAmmoCooldown(void* source,void*,void* actor,int level){CostReadInvocation in{source,actor,level,&ammoCooldownHook,reinterpret_cast<Ptr>(_ReturnAddress())};unsigned value=0;if(ReadAmmoCooldown(in,value))return value;return InvokeNativeEventCastBoundary(&RunCostRead,&in);}
struct EventInvocation {std::uint64_t token=0;std::shared_ptr<const NativeEventContext> context;bool useSkill=false;};
EventInvocation* BeginEventInvocation(void* storage,Ptr actor,Ptr event,Ptr caller){
 const bool useSkill=caller==0x1867eed;
 if(!useSkill && caller!=0x1898cf8)return nullptr;
 unsigned level=0;
 auto work=pendingCast.Snapshot();
 if(!work || !buffreg::UsesRegisteredEquipmentEvents(work->equipment->skill))return nullptr;
 if(!ReadNativeBuff38EventIdentity(&IdentityBlock,event,level,useSkill?6u:7u,work->equipment->skill.skillId))return nullptr;
 if(useSkill)NativeRuntimeLog(module,"use_event_pending",static_cast<unsigned>(pendingCast.Phase()),pendingCast.Token(),work?1u:0u);
 if(!work || work->actor!=actor || !TargetCastIdentity(actor,work->sourceSkill))return nullptr;
 const auto token=pendingCast.Token();
 if(!useSkill){const auto* frame=activeAcceptance;if(!frame || frame->token!=token || actor!=frame->actor || level!=work->level)return nullptr;}
 auto context=useSkill?pendingCast.BeginUseEvent(token,actor,work->sourceSkill):pendingCast.BeginEvent(token,actor,work->sourceSkill);
 if(!context)return nullptr;
 return new(storage) EventInvocation{token,std::move(context),useSkill};
}
void __fastcall OnEquipmentEvent(void* actor,void*,void* event){
 alignas(EventInvocation) unsigned char storage[sizeof(EventInvocation)];
 auto* in=BeginEventInvocation(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(event),reinterpret_cast<Ptr>(_ReturnAddress()));
 if(!in){reinterpret_cast<EquipmentEvent>(eventHook.bridge)(actor,event);return;}
 bool admitted=false;
 __try{admitted=in->context->EnumerateForCast(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(event));}
 __finally{if(!in->useSkill)pendingCast.EndEvent(in->token,admitted && AbnormalTermination()==FALSE);else{pendingCast.EndUseEvent(in->token,admitted && AbnormalTermination()==FALSE);NativeRuntimeLog(module,"use_event_return",admitted && AbnormalTermination()==FALSE?1u:0u,in->token,0);}in->~EventInvocation();}
}
// Native item bodies call these original entry points directly. Override only
// the current registered event source; scoped helpers forward every other read
// to the held original bridge, without writing the physical owner or set cache.
Ptr __fastcall OnEventOwner(void* item,void*){
 return ReadNativeEventOwner(reinterpret_cast<Ptr>(eventOwnerHook.bridge),reinterpret_cast<Ptr>(item));
}
Ptr __fastcall OnEventSetCount(void* item,void*){
 return ReadNativeEventSetCount(reinterpret_cast<Ptr>(eventSetCountHook.bridge),reinterpret_cast<Ptr>(item));
}
// Native type6/type7 actions send notify39, then the native reply looks up the
// source AGAIN by worn slot/template. Preserve only sources of actual sends.
using ActionSend=unsigned(__cdecl*)(unsigned,void*);
using ActionApply=void(__thiscall*)(void*,void*);
void RememberActionSend()noexcept{
 const auto source=CurrentNativeEventActionSource();unsigned level=0,id=0,row=0,parameter=0,eventType=0;
 if(!source.item || !TargetCastIdentity(source.actor,source.skill) || !IdentityBlock(source.event,&eventType,4) || (eventType!=6 && eventType!=7) || !ReadNativeBuff38EventIdentity(&IdentityBlock,source.event,level,eventType,source.skillId))return;
 if(IdentityBlock(source.item+0x20,&id,4) && IdentityBlock(source.item+0x450,&row,4) && IdentityBlock(source.item+0x458,&parameter,4))RememberNativeEventActionReply(id,row,parameter,eventType);
}
unsigned __cdecl OnActionSend(unsigned channel,void* actor){
 if(reinterpret_cast<Ptr>(_ReturnAddress())==0xe9784b)RememberActionSend();
 return reinterpret_cast<ActionSend>(actionSendHook.bridge)(channel,actor);
}
Ptr __cdecl SelectActionReply(Ptr actor,Ptr frame)noexcept{
 unsigned id=0;unsigned char type=0,slot=0,row=0,parameter=0;
 if(frame<0x3000 || !IdentityBlock(frame-0x1b1f,&type,1) || (type!=6 && type!=7) ||
  !IdentityBlock(frame-0x1b8b,&slot,1) || !IdentityBlock(frame-0x1d54,&id,4) ||
  !IdentityBlock(frame-0x1b8d,&row,1) || !IdentityBlock(frame-0x1b59,&parameter,1))return 0;
 return SelectNativeEventActionReply(actor,slot,id,row,parameter,type);
}
Ptr actionReplySelectedResume=0x22f4b86,actionReplyApplyResume=0x22f4c3e;
void* actionReplySelectOriginal=nullptr;
__declspec(naked) void OnActionReplySelect(){__asm {
 pushfd
 pushad
 push ebp
 push ebx
 call SelectActionReply
 add esp,8
 test eax,eax
 jz originalLookup
 mov dword ptr[esp],eax
 popad
 popfd
 jmp dword ptr[actionReplySelectedResume]
originalLookup:
 popad
 popfd
 jmp dword ptr[actionReplySelectOriginal]
}}
struct ActionApplication {void* item;void* record;};
unsigned __cdecl ApplyActionBody(void* raw){const auto& in=*static_cast<ActionApplication*>(raw);reinterpret_cast<ActionApply>(0x16d12d0)(in.item,in.record);return 0;}
void __fastcall OnActionReplyApply(void* item,void*,void* record){
 unsigned row=0,parameter=0,eventType=0;ActionApplication input{item,record};
 if(IdentityBlock(reinterpret_cast<Ptr>(record),&row,4) && IdentityBlock(reinterpret_cast<Ptr>(record)+8,&parameter,4) &&
  IdentityBlock(reinterpret_cast<Ptr>(record)+12,&eventType,4) &&
  InvokeNativeEventActionReply(reinterpret_cast<Ptr>(item),row,parameter,&ApplyActionBody,&input,eventType))return;
 ApplyActionBody(&input);
}
// Replace the native CALL at this one reply site, not the action method globally.
// Its saved bridge contains a relative CALL and is intentionally never executed.
__declspec(naked) void OnActionReplyApplyCall(){__asm {
 call OnActionReplyApply
 jmp dword ptr[actionReplyApplyResume]
}}
// One native per-action callback site, shared by event6/event7 applications.
// Keep setters and every non-registration invocation exactly native.
using NativeEquipmentAction=void(__thiscall*)(void*,void*,void*);
void __fastcall OnEquipmentActionDispatch(void* manager,unsigned actionType,NativeEquipmentAction action,void* record,void* attributes){
 const auto source=CurrentNativeEventActionSource();unsigned char bound=0;
 if(source.item && reinterpret_cast<Ptr>(manager)==source.item+0x4d8 && IdentityBlock(reinterpret_cast<Ptr>(manager)+0x2c,&bound,1) &&
  ShouldSkipNativeBoundEquipmentAction(reinterpret_cast<Ptr>(manager),actionType,bound!=0))return;
 const auto target=NativeEventActionAttributes(reinterpret_cast<Ptr>(manager),actionType,reinterpret_cast<Ptr>(attributes));
 // Other native actions may legitimately receive a null attribute block.
 if(target || !attributes)action(manager,record,reinterpret_cast<void*>(target));
}
Ptr equipmentActionDispatchResume=0xea4187;
// Replaces CALL EAX + JMP next action. The saved relative bridge is not run.
__declspec(naked) void OnEquipmentActionDispatchCall(){__asm {
 push dword ptr[esp+4]
 push dword ptr[esp+4]
 push eax
 mov edx,edi
 call OnEquipmentActionDispatch
 add esp,8
 jmp dword ptr[equipmentActionDispatchResume]
}}
Ptr __fastcall OnEventSlot(void* item,void*){return ReadNativeEventSlot(reinterpret_cast<Ptr>(eventSlotHook.bridge),reinterpret_cast<Ptr>(item));}
bool __fastcall OnEventSetActive(void* item,void*){return ReadNativeEventSetActive(reinterpret_cast<Ptr>(eventSetActiveHook.bridge),reinterpret_cast<Ptr>(item));}
unsigned RegisteredAmmoLevel(Ptr source,unsigned index,Ptr caller,Ptr origin,unsigned original){
 // Native actor+A90 (18350A0) is shared by every profession. Admit only the
 // initial ammunition save in 1F60610, never ordinary skill-panel queries.
 if(index!=1 || caller!=0x183510f || origin!=0x1f6065e)return original;
 if(detail::stack.depth && (detail::stack.overflow || detail::stack.invalid || !detail::stack.frames[detail::stack.depth-1].work))return original;
 const auto work=pendingCast.Snapshot();
 if(!work || !work->equipment || work->sourceSkill!=source || !parameters::Ready(*work))return original;
 const auto key=work->equipment->skill;
 if((key.jobId!=2 && key.jobId!=5) || (key.skillId!=1 && key.skillId!=2 && key.skillId!=52) || !TargetCastIdentity(work->actor,source))return original;
 return work->level;
}
unsigned __fastcall OnNativeLevel(void* skill,void*,unsigned index){
 if(index==1 && waveProduction && waveProduction->work && !preparing && !detail::stack.invalid && !detail::stack.overflow && detail::stack.depth){
  const auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& work=waveProduction->work;
  if(frame.work.get()==work.get() && frame.actor==work->actor && frame.skill==work->sourceSkill && reinterpret_cast<Ptr>(skill)==work->sourceSkill && TargetCastIdentity(work->actor,work->sourceSkill))return work->level;
 }
 if(index==1)if(const auto* work=parameters::Current()){
  const auto* dependency=work->equipment?buffreg::FindBuffFeatureDependency(work->equipment->skill):nullptr;
  Ptr current=0;
  if(dependency && work->feature.source==reinterpret_cast<Ptr>(skill) && work->feature.skill==dependency->skill.skillId &&
   IdentityBlock(work->actor+0x3cf0+dependency->skill.skillId*4,&current,4) && current==work->feature.source && TargetCastIdentity(work->actor,work->sourceSkill))return work->feature.level;
 }
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());Ptr origin=0;
 // 18350A0 saves EBP/EBX/ESI/EDI and leaves the level index on the stack;
 // its caller's return is six DWORDs above this hook's native return slot.
 if(caller==0x183510f && IdentityBlock(reinterpret_cast<Ptr>(_AddressOfReturnAddress())+24,&origin,sizeof(origin))){
  const auto level=RegisteredAmmoLevel(reinterpret_cast<Ptr>(skill),index,caller,origin,0);if(level)return level;
 }
 const auto* frame=activeAcceptance;
 if(reinterpret_cast<Ptr>(_ReturnAddress())==0x18985e3 && index==1 && frame && frame->token && frame->token==pendingCast.Token() && frame->skill==reinterpret_cast<Ptr>(skill)){
  const auto work=pendingCast.Snapshot();
  if(work && buffreg::UsesRegisteredEquipmentEvents(work->equipment->skill) && TargetCastIdentity(frame->actor,frame->skill))return work->level;
 }
 return reinterpret_cast<NativeLevel>(levelHook.bridge)(skill,index);
}
void __cdecl ObserveBuff38NativeState(NativeBuff38StatePhase phase,Ptr actor,Ptr argument)noexcept{
 auto work=pendingCast.Snapshot();if(!work || work->actor!=actor)return;
 if(!TargetCastIdentity(actor,work->sourceSkill)){pendingCast.Cancel();return;}
 if(phase==NativeBuff38StatePhase::Entered){
  if(activeAcceptance && (!activeAcceptance->token || activeAcceptance->token!=pendingCast.Token()))return;
  std::array<std::uint32_t,4> vector{};unsigned id=0;
  if(argument<0x10000 || argument>0xffffffefu || !IdentityBlock(argument,vector.data(),16) || vector[1]<0x10000 || vector[1]>0xfffffffbu || vector[2]<vector[1] || vector[2]-vector[1]<4 || !IdentityBlock(vector[1],&id,4))return;
  if(id!=work->equipment->skill.skillId){pendingCast.Cancel();return;}
  pendingCast.EnterCasting(pendingCast.Token(),actor,work->sourceSkill,id);
 }else if(phase==NativeBuff38StatePhase::Leaving){
  unsigned id=0;if(!IdentityBlock(actor+0x59a8,&id,4) || id!=work->equipment->skill.skillId){pendingCast.Cancel();return;}
  pendingCast.LeaveCasting(actor,work->sourceSkill,static_cast<unsigned>(argument));
 }else {
  if(work->equipment->skill.jobId==8 && pendingCast.Phase()==Buff38PendingPhase::Completing)deferredMageEffect=work;
  if(IsLateNativeBuff(work->equipment->skill) && pendingCast.Phase()==Buff38PendingPhase::Completing){
   lateNativePartyReadyToken=pendingCast.PartySnapshotReady(pendingCast.Token(),actor,work->sourceSkill)?work->partyCast:0;
   lateNativeEffect=work;
  }
  pendingCast.EndCasting(actor,work->sourceSkill);
 }
}
CastScope* Enter(Ptr actor,Ptr skill,void* storage,std::uint64_t& consumed,const buffreg::BuffSupport* initial=nullptr){
 const bool target=TargetCastIdentity(actor,skill);
 std::shared_ptr<const Workset> frozen;
 if(target){
  if(initial){
   auto candidate=pendingCast.Snapshot();
   if(candidate && candidate->sourceSkill==skill)frozen=pendingCast.TakeForInitialEffect(actor,initial->skill);
  }else frozen=pendingCast.TakeForCbc(actor,skill);
 }
 consumed=frozen?pendingCast.Token():0;
 // Non-target casts must mask an outer registration without preparing,
 // republishing, or making successful heap allocation a condition of isolation.
 const buffreg::BuffSupport* buff=nullptr;
 if(frozen)for(const auto& row:buffreg::BuffSupportConfig){
  if(row.enabled && row.skill==frozen->equipment->skill){buff=&row;break;}
 }
 return new(storage) CastScope(std::move(frozen),actor,skill,buff?buff->skill.jobId:~0u,buff?buff->specialization:0u,buff?buff->skill.skillId:0u,1);
}
void __cdecl BindRoot(Ptr root){auto& stack=detail::stack;if(stack.depth && !stack.overflow)stack.frames[stack.depth-1].root=root;}
__declspec(naked) unsigned __cdecl InvokeOriginal(Ptr,Ptr,int,void*){
 __asm {
  push ebp
  mov ebp,esp
  push dword ptr[ebp+16]
  push dword ptr[ebp+12]
  lea eax,[esp-8]
  push eax
  call BindRoot
  add esp,4
  mov ecx,[ebp+8]
  call dword ptr[ebp+20]
  pop ebp
  ret
 }
}
struct CastInvocation {void* actor;void* skill;int level;void* original=nullptr;const buffreg::BuffSupport* target=nullptr;};
unsigned __cdecl RunCast(void* raw){
 const auto& input=*static_cast<const CastInvocation*>(raw);
 void* actor=input.actor;void* skill=input.skill;int level=input.level;
 alignas(CastScope) unsigned char scopeStorage[sizeof(CastScope)];
 std::uint64_t consumed=0;
 CastScope* scope=Enter(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(skill),scopeStorage,consumed,input.target);unsigned result=0;
 if(consumed && detail::stack.depth && !detail::stack.overflow){const auto* work=detail::stack.frames[detail::stack.depth-1].work.get();if(work)level=static_cast<int>(work->level);}
 __try{result=InvokeOriginal(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(skill),level,input.original?input.original:castHook.bridge);}
 __finally{if(consumed)CompleteAmmoCooldown(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(skill),consumed,!AbnormalTermination() && scope->Used());scope->~CastScope();if(consumed)pendingCast.EndCasting(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(skill),consumed);}
 return result;
}
unsigned __fastcall OnCast(void* actor,void*,void* skill,int level){
 CastInvocation input{actor,skill,level};
 return InvokeNativeEventCastBoundary(&RunCast,&input);
}
unsigned __fastcall OnFemaleFighterCast(void* actor,void*,void* skill,int level){
 const auto* target=PendingTarget(reinterpret_cast<Ptr>(actor),1);
 if(target && (target->skill.skillId==30 || target->skill.skillId==31 || target->skill.skillId==36)){
  EffectInvocation in{actor,target,&femaleFighterCastHook,{reinterpret_cast<Ptr>(skill),static_cast<unsigned>(level)},2,true};return InvokeNativeEventCastBoundary(&RunInitialEffect,&in);
 }
 CastInvocation in{actor,skill,level,femaleFighterCastHook.bridge,target};
 return InvokeNativeEventCastBoundary(&RunCast,&in);
}
std::shared_ptr<const Workset> Select(void* self,void* actor,Ptr caller,Ptr root){return Read(reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),root,caller);}
std::shared_ptr<const Workset> QigongGiveView(void* self,void* actor,int column){
 if(!self || !qigongGive || !qigongGive->work || column<0 || column>2 || detail::stack.invalid || detail::stack.overflow || !detail::stack.depth)return {};
 auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& w=frame.work;
 if(!w || w.get()!=qigongGive->work || !w->equipment || !ExtraQigongKey(w->equipment->skill) || w->actor!=reinterpret_cast<Ptr>(actor) || !TargetCastIdentity(w->actor,w->sourceSkill))return {};
 if(w->sourceSkill!=reinterpret_cast<Ptr>(self) && PartyNoticeSource(w->actor,w->equipment->skill.skillId)!=reinterpret_cast<Ptr>(self))return {};
 return w;
}
CastScope* EnterQigongOwnRead(void* storage,Ptr actor,Ptr receiver,Ptr caller,int column){
 if(!receiver || detail::stack.depth || (column!=0 && column!=3))return nullptr;
 auto w=pendingCast.Snapshot();if(!w)w=lateNativeEffect;
 if(!w || !w->equipment || w->equipment->skill.skillId!=36 || (w->equipment->skill.jobId!=1 && w->equipment->skill.jobId!=7) || w->actor!=actor || !parameters::Ready(*w) || !TargetCastIdentity(actor,w->sourceSkill))return nullptr;
 const auto* site=FindBuffCastSite(w->equipment->skill,caller);
 if(!site || site->kind!=BuffReadKind::Full || !site->ReadsColumn(column) || (receiver!=w->sourceSkill && PartyNoticeSource(actor,36)!=receiver))return nullptr;
 const auto job=w->equipment->skill.jobId;const auto source=w->sourceSkill;
 return new(storage) CastScope(std::move(w),actor,source,job,1,36,1);
}
std::shared_ptr<const Workset> OwnModeParameterView(void* self,void* actor,Ptr caller,int column){
 if(!self || detail::stack.invalid || detail::stack.overflow || !detail::stack.depth)return {};
 const auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& work=frame.work;
 if(!work || !work->equipment || !(frame.target==work->equipment->skill) || frame.actor!=work->actor || frame.skill!=work->sourceSkill || work->actor!=reinterpret_cast<Ptr>(actor) || !parameters::Ready(*work) || !TargetCastIdentity(frame.actor,frame.skill))return {};
 const auto key=work->equipment->skill;
 const bool sun=key.skillId==36 && (key.jobId==1 || key.jobId==7) && (column==0 || column==3);
 const bool book=key==buffreg::SkillKey{3,41} && column>=0 && column<=4;
 const auto* site=(sun || book)?FindBuffCastSite(key,caller):nullptr;
 if(!site || site->kind!=BuffReadKind::Full || !site->ReadsColumn(column) || (reinterpret_cast<Ptr>(self)!=work->sourceSkill && PartyNoticeSource(frame.actor,key.skillId)!=reinterpret_cast<Ptr>(self)))return {};
 return work;
}
std::shared_ptr<const Workset> WarCryNoticeCloneView(void* self,void* actor,Ptr caller,int column,BuffReadKind kind){
 if(column<0 || column>(kind==BuffReadKind::Static?3:2) || detail::stack.invalid || detail::stack.overflow || !detail::stack.depth)return {};
 auto& frame=detail::stack.frames[detail::stack.depth-1];const auto& work=frame.work;
 const auto* site=FindBuffCastSite({12,41},caller);
 if(!(frame.target==buffreg::SkillKey{12,41}) || !work || !work->equipment || !(work->equipment->skill==frame.target) || !site || site->kind!=kind || !site->ReadsColumn(column) ||
    frame.actor!=reinterpret_cast<Ptr>(actor) || frame.actor!=work->actor || frame.skill!=work->sourceSkill || !parameters::Ready(*work) ||
    PartyNoticeSource(frame.actor,41)!=reinterpret_cast<Ptr>(self) || !TargetCastIdentity(frame.actor,frame.skill))return {};
 frame.readRegistered=true;return work;
}
parameters::Plan FullParameterPlan(void* self,void* actor,Ptr caller,Ptr root,int column,int level){
 auto own=OwnModeParameterView(self,actor,caller,column);
 if(own){auto token=parameters::Push(own,false,-1,reinterpret_cast<Ptr>(self));if(token.admitted)detail::stack.frames[detail::stack.depth-1].readRegistered=true;return {token,reinterpret_cast<Ptr>(self),token.admitted?static_cast<int>(own->level):level};}
 auto war=WarCryNoticeCloneView(self,actor,caller,column,BuffReadKind::Full);
 if(war)return parameters::WarCryNoticeClone(std::move(war),reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),column,BuffReadKind::Full);
 auto give=QigongGiveView(self,actor,column);if(give){auto plan=parameters::QigongGiveFull(std::move(give),reinterpret_cast<Ptr>(self),level,reinterpret_cast<Ptr>(actor),column,reinterpret_cast<Ptr>(self));if(plan.token.admitted)detail::stack.frames[detail::stack.depth-1].readRegistered=true;return plan;}
 auto view=Select(self,actor,caller,root);Ptr verifiedTemplate=0;
 if(!view && parameters::IsLightTemplateCall(caller,column) && detail::stack.depth && !detail::stack.invalid && !detail::stack.overflow){
  const auto& frame=detail::stack.frames[detail::stack.depth-1];Ptr global=0;
  // Original 19D2BC0(job1,skill30) caches its shared parameter template here.
  // Verify that receiver; never substitute a private grade-control object.
  if(frame.target==buffreg::SkillKey{1,30} && frame.work && frame.actor==reinterpret_cast<Ptr>(actor) &&
   TargetCastIdentity(frame.actor,frame.skill) && IdentityBlock(0x3b37390,&global,4) && global && global==reinterpret_cast<Ptr>(self) && global!=frame.work->nativeSkill){
   verifiedTemplate=global;view=Read(frame.actor,frame.skill,root,caller);
  }
 }
 return parameters::Full(std::move(view),reinterpret_cast<Ptr>(self),level,reinterpret_cast<Ptr>(actor),caller,column,verifiedTemplate);
}
parameters::Plan SimpleParameterPlan(void* self,void* actor,Ptr caller,Ptr root,int column){
 auto war=WarCryNoticeCloneView(self,actor,caller,column,BuffReadKind::Simple);
 if(war)return parameters::WarCryNoticeClone(std::move(war),reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),column,BuffReadKind::Simple);
 return parameters::Simple(Select(self,actor,caller,root),reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),caller,column);
}
// Gunner reads at cast completion. Priest, Thief, Knight and Lancer can also
// read during casting. Each read borrows the same work until native cast exit.
CastScope* EnterCompletionRead(void* storage,Ptr actor,Ptr source,Ptr caller,int column,BuffReadKind kind=BuffReadKind::Full){
 if(detail::stack.depth)return nullptr;
 const auto phase=pendingCast.Phase();
 auto work=pendingCast.Snapshot();
 if(!work || work->actor!=actor || work->sourceSkill!=source)return nullptr;
 const auto key=work->equipment->skill;
 // 2011AC0 is the original shadow-effect initializer, including the native
 // request path before generic state17 notifications. Admit only its real
 // multiplier read; other skills/sites retain their existing phase gates.
 const bool shadowInitial=key==buffreg::SkillKey{4,35} && ((caller==0x2011bba && column==3 && kind==BuffReadKind::Simple) || (kind==BuffReadKind::Static && ((caller==0x2011c59 && column==4) || (caller==0x2011c74 && column==0) || (caller==0x2011db6 && column==3)))) &&
  (phase==Buff38PendingPhase::Preparing || phase==Buff38PendingPhase::Accepted);
 if(!shadowInitial && phase!=Buff38PendingPhase::Casting && phase!=Buff38PendingPhase::Completing)return nullptr;
 const auto* target=PendingTarget(actor,key.jobId);
 if(!target)return nullptr;
 switch(key.jobId){
 case 2: case 5:
  if(phase!=Buff38PendingPhase::Completing)return nullptr;
  break;
 case 1: case 4: case 6: case 7: case 11: case 12: case 13:
  break;
 default:return nullptr;
 }
 const auto* site=FindBuffCastSite(key,caller);
 if(!site || !site->inEffectInitializer || site->kind!=kind || !site->ReadsColumn(column))return nullptr;
 return new(storage) CastScope(std::move(work),actor,source,key.jobId,target->specialization,key.skillId,1);
}
float __fastcall OnFull(void* self,void*,int column,int level,void* actor,int a,int b,int c,int d,int e,int f){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());const Ptr root=*(reinterpret_cast<const Ptr*>(_AddressOfReturnAddress())-1);
 float stateValue=0;if(TryPartyBookFull(self,actor,caller,column,stateValue))return stateValue;
 float received=0;if(TryPartyFull(self,actor,caller,column,received))return received;
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];
 auto* completion=EnterLampRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column,BuffReadKind::Full);
 if(!completion)completion=EnterWaveIntervalRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column);
 if(!completion)completion=EnterQigongOwnRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column);
 if(!completion)completion=EnterAmmoDependencyRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column);
 if(!completion)completion=EnterCompletionRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column);
 const auto plan=FullParameterPlan(self,actor,caller,root,column,level);float result=0;
 if(activeLamps && caller==0x1fac05f && activeLamps->actor==reinterpret_cast<Ptr>(actor) && plan.level>0)activeLamps->readLevel=static_cast<unsigned>(plan.level);
 unsigned lateCode=0;
 if(detail::stack.depth && !detail::stack.overflow){const auto key=detail::stack.frames[detail::stack.depth-1].target;const auto* site=FindBuffCastSite(key,caller);if(IsLateNativeBuff(key) && site && site->kind==BuffReadKind::Full && site->ReadsColumn(column))lateCode=key.skillId*100+static_cast<unsigned>(column);}
 if(!lateCode && parameters::IsLightTemplateCall(caller,column))lateCode=3000+static_cast<unsigned>(column);
 if(!lateCode && ((caller==0x542c055 && column==0) || (caller==0x545f9ea && column==2)))lateCode=3100+static_cast<unsigned>(column);
 if(lateCode)NativeRuntimeLog(module,"late_read",lateCode,pendingCast.Token(),plan.token.admitted && parameters::Current()?parameters::Current()->level:0);
 const bool falling=detail::stack.depth && detail::stack.frames[detail::stack.depth-1].target==buffreg::SkillKey{4,131} &&
  ((caller==0x14c40c3 && column==4) || (caller==0x19d3f45 && column==0));
 if(falling){const auto* current=parameters::Current();NativeRuntimeLog(module,"falling_read",static_cast<unsigned>(column),pendingCast.Token(),plan.token.admitted && current?current->level:0);}
 __try{result=reinterpret_cast<Full>(fullHook.bridge)(reinterpret_cast<void*>(plan.self),column,plan.level,actor,a,b,c,d,e,f);if(plan.token.admitted){RememberRecordLevel(parameters::Current());MarkQigongRead(parameters::Current(),caller,column);}}
 __finally{parameters::End(plan.token);if(completion)completion->~CastScope();}
 if(!detail::stack.depth && lateNativeEffect && ExtraQigongComplete(lateNativeEffect.get()))lateNativeEffect.reset();
 if(lateCode){unsigned bits=0;std::memcpy(&bits,&result,4);NativeRuntimeLog(module,"late_value",lateCode,0,bits);}
 if(falling){unsigned bits=0;std::memcpy(&bits,&result,4);NativeRuntimeLog(module,"falling_value",static_cast<unsigned>(column),0,bits);}
 return result;
}
float __fastcall OnSimple(void* self,void*,int column,void* actor){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());const Ptr root=*(reinterpret_cast<const Ptr*>(_AddressOfReturnAddress())-1);
 float received=0;if(TryPartyFull(self,actor,caller,column,received))return received;
 const auto initialPhase=pendingCast.Phase();
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];
 auto* completion=EnterLampRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column,BuffReadKind::Simple);
 if(!completion)completion=EnterCompletionRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column,BuffReadKind::Simple);
 const auto plan=SimpleParameterPlan(self,actor,caller,root,column);float result=0;
 const bool frenzy=(caller==0xd54730 && column==0) || (caller==0xd54898 && column==1);
 if(frenzy)NativeRuntimeLog(module,"frenzy_speed",static_cast<unsigned>(column),0,plan.token.admitted && parameters::Current()?parameters::Current()->level:0);
 const bool warcry=detail::stack.depth && detail::stack.frames[detail::stack.depth-1].target==buffreg::SkillKey{12,41} && caller==0x11f9472 && (column==1 || column==2);
 if(warcry)NativeRuntimeLog(module,"warcry_read",static_cast<unsigned>(column),pendingCast.Token(),plan.token.admitted?parameters::Current()->level:0);
 const bool creed=detail::stack.depth && detail::stack.frames[detail::stack.depth-1].target==buffreg::SkillKey{6,101} && caller==0x11f9472 && (column==0 || column==1);
 if(creed)NativeRuntimeLog(module,"creed_read",static_cast<unsigned>(column),pendingCast.Token(),plan.token.admitted?parameters::Current()->level:0);
 if(caller==0x2011bba && column==3)NativeRuntimeLog(module,"shadow_initial",static_cast<unsigned>(initialPhase),pendingCast.Token(),plan.token.admitted?parameters::Current()->level:0);
 __try{result=reinterpret_cast<Simple>(simpleHook.bridge)(reinterpret_cast<void*>(plan.self),column,actor);if(plan.token.admitted)RememberRecordLevel(parameters::Current());}
 __finally{parameters::End(plan.token);if(completion)completion->~CastScope();}
 if(frenzy){unsigned bits=0;std::memcpy(&bits,&result,4);NativeRuntimeLog(module,"frenzy_speed_value",static_cast<unsigned>(column),0,bits);}
 if(warcry){unsigned bits=0;std::memcpy(&bits,&result,4);NativeRuntimeLog(module,"warcry_value",static_cast<unsigned>(column),0,bits);}
 if(creed){unsigned bits=0;std::memcpy(&bits,&result,4);NativeRuntimeLog(module,"creed_value",static_cast<unsigned>(column),0,bits);}
 if(caller==0x2011bba && column==3){unsigned bits=0;std::memcpy(&bits,&result,sizeof(bits));NativeRuntimeLog(module,"shadow_multiplier",plan.token.admitted?1u:0u,0,bits);}
 return result;
}
parameters::Plan StaticParameterPlan(void* self,void* actor,Ptr caller,Ptr root,int column){
 auto war=WarCryNoticeCloneView(self,actor,caller,column,BuffReadKind::Static);
 if(war)return parameters::WarCryNoticeClone(std::move(war),reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),column,BuffReadKind::Static);return parameters::Static(Select(self,actor,caller,root),reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),caller,column);}
int __fastcall OnStaticParameter(void* self,void*,int column,void* actor){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress()),root=*(reinterpret_cast<const Ptr*>(_AddressOfReturnAddress())-1);
 int received=0;if(TryPartyStatic(self,actor,caller,column,received))return received;
 alignas(CastScope) unsigned char storage[sizeof(CastScope)];auto* completion=EnterCompletionRead(storage,reinterpret_cast<Ptr>(actor),reinterpret_cast<Ptr>(self),caller,column,BuffReadKind::Static);
 const auto plan=StaticParameterPlan(self,actor,caller,root,column);int result=0;
 __try{result=reinterpret_cast<StaticParameter>(staticParameterHook.bridge)(reinterpret_cast<void*>(plan.self),column,actor);if(plan.token.admitted)RememberRecordLevel(parameters::Current());}
 __finally{parameters::End(plan.token);if(completion)completion->~CastScope();}
 return result;
}
Ptr RecordActor(void* effect,buffreg::SkillKey key,Ptr caller,Ptr nativeEsi,Ptr nativeEbx,Ptr nativeEdi)noexcept{
 for(const auto& site:BuffRecordLevelSites)if(site.skill==key && site.returnAddress==caller){
  const Ptr parent=site.reg==RecordActorRegister::Esi?nativeEsi:site.reg==RecordActorRegister::Ebx?nativeEbx:nativeEdi;
  Ptr actor=parent,child=0;
  if(!parent || (site.ownerOffset && !IdentityBlock(parent+site.ownerOffset,&actor,sizeof(actor))) ||
   (site.childOffset && (!IdentityBlock(parent+site.childOffset,&child,sizeof(child)) || child!=reinterpret_cast<Ptr>(effect))))return 0;
  return actor;
 }
 Ptr owner=0;return IdentityBlock(reinterpret_cast<Ptr>(effect)+0x24,&owner,sizeof(owner))?owner:0;
}
__declspec(noinline) unsigned __fastcall OnRecordCaptured(void* effect,Ptr caller,unsigned type,Ptr context,unsigned skill,unsigned level,Ptr refA,Ptr refB,Ptr nativeEsi,Ptr nativeEbx,Ptr nativeEdi,Ptr root){
 const auto& stack=detail::stack;
 if(stack.depth && !stack.overflow){const auto& frame=stack.frames[stack.depth-1];const auto view=Read(frame.actor,frame.skill,root,caller);if(view && parameters::Ready(*view) && caller==0x2081b0b && type==2 && skill==38)level=view->level;}
 const buffreg::SkillKey key{static_cast<unsigned>(context),skill};
 if(type==2 && !(key==buffreg::SkillKey{3,29}) && buffreg::UsesRegisteredEquipmentEvents(key)){
  Ptr actor=RecordActor(effect,key,caller,nativeEsi,nativeEbx,nativeEdi);
  // The notification decoder records metadata before recipient binding. At
  // this exact call the effect's +24 is not a caster; use the scoped sender.
  if(caller==0x19fe5ad && (key==buffreg::SkillKey{1,30} || key==buffreg::SkillKey{1,31} || ExtraQigongKey(key)) && stack.depth && !stack.overflow && !stack.invalid){
   const auto& frame=stack.frames[stack.depth-1];
   if(frame.target==key && frame.work && frame.actor==frame.work->actor && frame.skill==frame.work->sourceSkill)actor=frame.actor;
  }
  const auto registered=RecordedLevel(actor,key);if(registered)level=registered;
 }
 if(partyState && partyState->valid && type==2 && key==buffreg::SkillKey{3,41} && party::state::Book(partyState->snapshot)){
  const auto* site=FindBuffCastSite(key,caller);Ptr table=0;
  if(site && site->kind==BuffReadKind::Record && RecordActor(effect,key,caller,nativeEsi,nativeEbx,nativeEdi)==partyState->caster &&
     IdentityBlock(reinterpret_cast<Ptr>(effect),&table,4) && table==0x33043ac)level=partyState->snapshot.level;
 }
 if(partyGive && type==2 && key==buffreg::SkillKey{partyGive->job,partyGive->skill}){Ptr table=0;
  if(IdentityBlock(reinterpret_cast<Ptr>(effect),&table,4) && table==(skill==30?0x33083a4u:0x33043acu))level=partyGive->snapshot.level;
 }

 if(caller==0x19fe5ad && (key==buffreg::SkillKey{1,30} || key==buffreg::SkillKey{1,31} || ExtraQigongKey(key)))NativeRuntimeLog(module,"fighter_record",skill,caller,level);
 if(key==buffreg::SkillKey{4,131} && caller==0xdd051a)NativeRuntimeLog(module,"falling_record",static_cast<unsigned>(pendingCast.Phase()),pendingCast.Token(),level);
 return reinterpret_cast<Record>(recordHook.bridge)(effect,type,context,skill,level,refA,refB);
}
// Capture caller nonvolatile registers before a C++ prologue can reuse them.
// Keep the original thiscall Record ABI and its six stack arguments unchanged.
__declspec(naked) unsigned __fastcall OnRecord(void*,void*,unsigned,Ptr,unsigned,unsigned,Ptr,Ptr){__asm{
 push ebp
 mov ebp,esp
 push dword ptr[ebp]
 push edi
 push ebx
 push esi
 push dword ptr[ebp+28]
 push dword ptr[ebp+24]
 push dword ptr[ebp+20]
 push dword ptr[ebp+16]
 push dword ptr[ebp+12]
 push dword ptr[ebp+8]
 mov edx,dword ptr[ebp+4]
 call OnRecordCaptured
 pop ebp
 ret 24
}}

float __fastcall OnEquipmentParameters(void* self,void*,void* actor,float value,unsigned column,unsigned job,unsigned skill,unsigned phase){
 const auto caller=reinterpret_cast<Ptr>(_ReturnAddress());
 const auto* work=parameters::NativeEnumerationCaller(caller)?parameters::ForEnumeration(reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor)):nullptr;
 if(work && (caller==0x52ab694 || caller==0x528ec5b) && (!buffreg::UsesRegisteredEquipmentEvents(work->equipment->skill) || column || job!=3 || skill!=work->equipment->skill.skillId || phase!=(caller==0x52ab694?1u:0u)))work=nullptr;
 if(work)return work->equipmentParameters.native->Enumerate(reinterpret_cast<Ptr>(self),reinterpret_cast<Ptr>(actor),value,column,job,skill,phase);
 return reinterpret_cast<EquipmentParameters>(equipmentParameterHook.bridge)(self,actor,value,column,job,skill,phase);
}
bool TryStopBuff38Runtime()noexcept{
 if(!stopRequested)return false;
 if(preparing || activeAcceptance || detail::stack.depth || detail::stack.overflow || pendingCast.Token() || partyGive || partyReceive || partyState)return false;
 ClearPublication();pendingCast.Stop();deferredMageEffect.reset();lateNativeEffect.reset();thoughtInitial={};qigongProgress={};ClearFrenzySpeed();recordLevels.Clear();lampDisplay={};ClearAmmoCooldown();ClearNativeEventActionReplies();
 if(nativeRuntime && !nativeRuntime->Stop())return false;
 if(runtimeFaultHandler){if(!RemoveVectoredExceptionHandler(runtimeFaultHandler))return false;runtimeFaultHandler=nullptr;}
 if(runtimeFaultActive)return false;
 if(!native.StopControlSkills())return false;
 bool restored=RestorePartyHooks();restored=StopNativeBuff38StateHooks() && restored;
 const bool iconRestored=buffIconAddHook.Restore(),mpRestored=ammoMpHook.Restore(),cooldownRestored=ammoCooldownHook.Restore(),weaponRestored=ammoWeaponKindHook.Restore();restored=restored && iconRestored && mpRestored && cooldownRestored && weaponRestored;
 const bool speedA=frenzyStatsHook.Restore(),speedB=frenzyEndHook.Restore();restored=restored && speedA && speedB;
 const bool waveRestored=waveMarkHook.Restore();restored=restored && waveRestored;
 const bool extraA=elementalLampsHook.Restore(),extraB=demonFrenzyHook.Restore(),extraC=demonSwordHook.Restore(),extraD=fighterNoticeHook.Restore(),extraE=gunnerAmmoStateHook.Restore(),extraF=maleFighterNoticeHook.Restore();
 restored=restored && extraA && extraB && extraC && extraD && extraE && extraF;
 const bool mageA=manaBurnEffectHook.Restore(),mageB=iceFieldEffectHook.Restore(),mageC=mageStateHook.Restore();
 restored=restored && mageA && mageB && mageC;
 const bool fighterA=maleFighterStateHook.Restore(),fighterB=femaleFighterCastHook.Restore(),falling=fallingSoulStateHook.Restore();
 restored=restored && fighterA && fighterB && falling;
 const bool thoughtA=thoughtStartHook.Restore(),thoughtB=thoughtEffectHook.Restore(),lancerA=lancerReleaseHook.Restore(),lancerB=auraLanceInitialHook.Restore();restored=restored && thoughtA && thoughtB && lancerA && lancerB;
 const bool creed=assassinCreedEffectHook.Restore(),warcry=warCryNoticeHook.Restore();restored=restored && creed && warcry;
 const bool femaleA=swordMasterEffectHook.Restore(),femaleB=fiveQiEffectHook.Restore(),common=commonAcceptHook.Restore();
 restored=restored && femaleA && femaleB && common;
 const bool a=acceptHook.Restore(),b=eventHook.Restore(),c=eventSetCountHook.Restore(),d=eventOwnerHook.Restore(),e=levelHook.Restore(),f=castHook.Restore(),g=recordHook.Restore(),h=simpleHook.Restore(),i=fullHook.Restore(),j=equipmentParameterHook.Restore();
 const bool replyA=actionSendHook.Restore(),replyB=actionReplySelectHook.Restore(),replyC=actionReplyApplyHook.Restore(),replyD=equipmentActionDispatchHook.Restore();
 restored=StopNativeRebuildCapture() && staticParameterHook.Restore() && itemCostHook.Restore() && restored && a && b && c && d && e && f && g && h && i && j && replyA && replyB && replyC && replyD && eventSetActiveHook.Restore() && eventSlotHook.Restore();
 if(!restored)return false;
 nativeRuntime.reset();nativeCodeSeeds.reset();nativePrograms={};nativeIdentityProfileMatched=false;InterlockedExchange(&running,0);NativeRuntimeLog(module,"stopped");return true;
}
NativeGameMessageResult OnGameMessage(bool toggle,bool stopping)noexcept{
 if(!running)return {false,true};
 if(preparing || activeAcceptance || detail::stack.depth || detail::stack.overflow)return {};
 const LONG thread=static_cast<LONG>(GetCurrentThreadId());const LONG owner=InterlockedCompareExchange(&preparationThread,thread,0);if(owner && owner!=thread)return {};
 try{
  if(auto work=pendingCast.Snapshot();work && !TargetCastIdentity(work->actor,work->sourceSkill))pendingCast.Cancel();
  if(deferredMageEffect && !TargetCastIdentity(deferredMageEffect->actor,deferredMageEffect->sourceSkill))deferredMageEffect.reset();
  if(lateNativeEffect && (!TargetCastIdentity(lateNativeEffect->actor,lateNativeEffect->sourceSkill) || ExtraQigongComplete(lateNativeEffect.get())))lateNativeEffect.reset();
  if(frenzySpeed.work && !TargetCastIdentity(frenzySpeed.work->actor,frenzySpeed.work->sourceSkill))ClearFrenzySpeed();
  if(thoughtInitial.work && !TargetCastIdentity(thoughtInitial.work->actor,thoughtInitial.work->sourceSkill))thoughtInitial={};
  if(ammoCooldown.actor && !TargetCastIdentity(ammoCooldown.actor,ammoCooldown.source))ClearAmmoCooldown();
  if(lampDisplay.actor){Ptr live=0;if(!TargetCastIdentity(lampDisplay.actor,lampDisplay.source) || !IdentityBlock(lampDisplay.actor+0x68a4,&live,4) || live!=lampDisplay.effect)lampDisplay={};}
  if(stopping || stopRequested)return {false,TryStopBuff38Runtime()};
  if(!EnsureBuff38Runtime())return {};
  const bool available=nativeRuntime->TickUi(toggle);if(toggle)NativeRuntimeLog(module,"ui_toggle",static_cast<unsigned>(nativeRuntime->UiStatus()),0,available?1u:0u);const auto diagnostic=ui::RegistrationWindowDiagnostic();
  static ui::WindowStatus previousUi=ui::WindowStatus::Dormant;
  if(diagnostic.status!=previousUi){previousUi=diagnostic.status;NativeRuntimeLog(module,"ui_state",static_cast<unsigned>(diagnostic.status),static_cast<unsigned>(diagnostic.stage),static_cast<unsigned>(diagnostic.controlId));}
  nativeRuntime->Collect();native.CollectControlSkills();return {toggle && available,false};
 }catch(...){return {};}
}
UINT WindowHotkey(){
 wchar_t path[MAX_PATH]{};const auto size=GetModuleFileNameW(module,path,MAX_PATH);if(!size || size>=MAX_PATH)return VK_F11;
 auto ini=std::filesystem::path(path).parent_path()/L"BuffRegistration.ini";wchar_t value[64]{};GetPrivateProfileStringW(L"BuffRegistration",L"WindowHotkey",L"F11",value,64,ini.c_str());
 return buffreg::client::ui::ParseWindowHotkey(value);
}
}
namespace buffreg::client {
std::uint64_t BeginBuff38Cast(std::uintptr_t actor,std::uint32_t requestedSkill,std::uintptr_t skill){
 if(stopRequested || !RegistrationSkillIdEnabled(requestedSkill) || !TargetCastIdentity(actor,skill))return 0;
 deferredMageEffect.reset();lateNativeEffect.reset();lateNativePartyReadyToken=0;thoughtInitial={};qigongProgress={};
 if(!pendingCast.CanBegin())return 0;
 ClearAmmoCooldown();
 pendingCast.Cancel(); // A new valid attempt must not reuse an older accepted plan if preparation is empty.
 recordLevels.Forget(actor,skill);
 Prepare(actor,skill);
 const auto prepared=publication.Capture();
 // Transfer this preparation out of the staging publisher. Cancellation and
 // completion must not leave an otherwise unreferenced native workset pinned.
 ClearPublication();
 if(!prepared || !prepared->equipment || prepared->equipment->skill.skillId!=requestedSkill || prepared->actor!=actor || prepared->sourceSkill!=skill || !TargetCastIdentity(actor,skill))return 0;
 return pendingCast.Begin(prepared);
}
}
extern "C" BOOL __cdecl ClientPatchPluginInit(){
 if(running)return TRUE;if(stopRequested)return FALSE;NativeRuntimeLog(module,"init_begin");if(!SignatureMatch()){NativeRuntimeLog(module,"signature_rejected");return FALSE;}
 // Capture every affected original body before the first patch. The second
 // signature check rejects entry changes observed during allocation/validation.
 if(!PrepareBuff38Code() || !SignatureMatch()){NativeRuntimeLog(module,"program_rejected");nativeCodeSeeds.reset();nativePrograms={};return FALSE;}
 HMODULE pinned=nullptr;if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&ClientPatchPluginInit),&pinned)){nativeCodeSeeds.reset();nativePrograms={};return FALSE;}
 native=Win32SkillOps(true);
 const bool okay=InstallNativeRebuildCapture() && equipmentParameterHook.Install(0x19b87a0,reinterpret_cast<void*>(&OnEquipmentParameters),5)
  && ammoWeaponKindHook.Install(0x1842690,reinterpret_cast<void*>(&OnAmmoWeaponKind),7)
  && ammoMpHook.Install(0x528f709,reinterpret_cast<void*>(&OnAmmoMp),6)
  && ammoCooldownHook.Install(0x19bef90,reinterpret_cast<void*>(&OnAmmoCooldown),6)
  && buffIconAddHook.Install(0x1371650,reinterpret_cast<void*>(&OnBuffIconAdd),5)
  && staticParameterHook.Install(0x19b9f50,reinterpret_cast<void*>(&OnStaticParameter),6)
  && itemCostHook.Install(0x19b8ae0,reinterpret_cast<void*>(&OnItemCost),6)
  && fullHook.Install(0x19be970,reinterpret_cast<void*>(&OnFull),6)
  && partySendHook.Install(0x18a8190,reinterpret_cast<void*>(&OnPartySend),6)
  && partyDispatchHook.Install(0x22ea7b0,reinterpret_cast<void*>(&OnPartyDispatch),5)
  && partyStateEncodeHook.Install(0x18b6930,reinterpret_cast<void*>(&OnPartyStateEncode),5)
  && partyStateDecodeHook.Install(0x18b2340,reinterpret_cast<void*>(&OnPartyStateDecode),6)
  && partyLightSerializeHook.Install(0x1ac3210,reinterpret_cast<void*>(&OnPartyLightSerialize),5)
  && partyLightParseHook.Install(0x1ac0af0,reinterpret_cast<void*>(&OnPartyLightParse),7)
  && partyLightInitHook.Install(0x1ac10d0,reinterpret_cast<void*>(&OnPartyLightInit),6)
  && partyLightDestroyHook.Install(0x1ac4b90,reinterpret_cast<void*>(&OnPartyLightDestroy),5)
  && simpleHook.Install(0x19bfe40,reinterpret_cast<void*>(&OnSimple),6)
  && recordHook.Install(0x19fdf90,reinterpret_cast<void*>(&OnRecord),5)
  && castHook.Install(0x2081980,reinterpret_cast<void*>(&OnCast),5)
  && levelHook.Install(0x19ae100,reinterpret_cast<void*>(&OnNativeLevel),6)
  && eventOwnerHook.Install(0x166f300,reinterpret_cast<void*>(&OnEventOwner),6)
  && eventSetCountHook.Install(0x16a6160,reinterpret_cast<void*>(&OnEventSetCount),6)
  && eventSlotHook.Install(0x166f6d0,reinterpret_cast<void*>(&OnEventSlot),6)
  && eventSetActiveHook.Install(0x166ea10,reinterpret_cast<void*>(&OnEventSetActive),6)
  && actionSendHook.Install(0x22e56f0,reinterpret_cast<void*>(&OnActionSend),6)
  && actionReplySelectHook.Install(0x22f4b32,reinterpret_cast<void*>(&OnActionReplySelect),7)
  && (actionReplySelectOriginal=actionReplySelectHook.bridge)!=nullptr
  && actionReplyApplyHook.Install(0x22f4c39,reinterpret_cast<void*>(&OnActionReplyApplyCall),5)
  && equipmentActionDispatchHook.Install(0xea40ac,reinterpret_cast<void*>(&OnEquipmentActionDispatchCall),7)
  && eventHook.Install(0x17b2a40,reinterpret_cast<void*>(&OnEquipmentEvent),6)
  && waveMarkHook.Install(0x2082760,reinterpret_cast<void*>(&OnWaveProduction),5)
  && elementalLampsHook.Install(0x1fabf90,reinterpret_cast<void*>(&OnElementalLamps),6)
  && frenzyStatsHook.Install(0xd54660,reinterpret_cast<void*>(&OnFrenzyStats),6)
  && frenzyEndHook.Install(0xd54b70,reinterpret_cast<void*>(&OnFrenzyEnd),6)
  && demonFrenzyHook.Install(0xd54a70,reinterpret_cast<void*>(&OnDemonFrenzy),6)
  && demonSwordHook.Install(0xd95280,reinterpret_cast<void*>(&OnDemonSword),9)
  && maleFighterNoticeHook.Install(0x1e6ce50,reinterpret_cast<void*>(&OnMaleFighterNotice),5)
  && fighterNoticeHook.Install(0x1eeb1f0,reinterpret_cast<void*>(&OnFighterNotice),5)
  && gunnerAmmoStateHook.Install(0x1f61e00,reinterpret_cast<void*>(&OnGunnerAmmoState),5)
  && manaBurnEffectHook.Install(0x728480,reinterpret_cast<void*>(&OnManaBurnEffect),5)
  && iceFieldEffectHook.Install(0x6984c0,reinterpret_cast<void*>(&OnIceFieldEffect),5)
  && mageStateHook.Install(0x1fe0ec0,reinterpret_cast<void*>(&OnMageState),5)
  && thoughtStartHook.Install(0xbbc350,reinterpret_cast<void*>(&OnThoughtStart),6)
  && thoughtEffectHook.Install(0xbbc580,reinterpret_cast<void*>(&OnThoughtEffect),5)
  && lancerReleaseHook.Install(0x56c700,reinterpret_cast<void*>(&OnLancerRelease),5)
  && auraLanceInitialHook.Install(0x5604c0,reinterpret_cast<void*>(&OnAuraLanceInitial),5)
  && warCryNoticeHook.Install(0xc13750,reinterpret_cast<void*>(&OnWarCryNotice),5)
  && assassinCreedEffectHook.Install(0x8516d0,reinterpret_cast<void*>(&OnAssassinCreedEffect),5)
  && fallingSoulStateHook.Install(0xdd02a0,reinterpret_cast<void*>(&OnFallingSoulState),5)
  && maleFighterStateHook.Install(0x1e211c0,reinterpret_cast<void*>(&OnMaleFighterState),5)
  && femaleFighterCastHook.Install(0x1ea2ca0,reinterpret_cast<void*>(&OnFemaleFighterCast),5)
  && commonAcceptHook.Install(0x1565910,reinterpret_cast<void*>(&OnCommonAccept),5)
  && swordMasterEffectHook.Install(0xd5bc80,reinterpret_cast<void*>(&OnSwordMasterEffect),5)
  && fiveQiEffectHook.Install(0xd28850,reinterpret_cast<void*>(&OnFiveQiEffect),5)
  && acceptHook.Install(0x1314660,reinterpret_cast<void*>(&OnAccept),6)
  && InstallNativeBuff38StateHooks(&ObserveBuff38NativeState)
  && (runtimeFaultHandler=AddVectoredExceptionHandler(0,&TraceRuntimeFault))!=nullptr;
 if(!okay)RestorePartyHooks();
 if(!okay){staticParameterHook.Restore();itemCostHook.Restore();if(runtimeFaultHandler){RemoveVectoredExceptionHandler(runtimeFaultHandler);runtimeFaultHandler=nullptr;}ammoWeaponKindHook.Restore();ammoMpHook.Restore();ammoCooldownHook.Restore();buffIconAddHook.Restore();frenzyStatsHook.Restore();frenzyEndHook.Restore();ClearFrenzySpeed();thoughtStartHook.Restore();thoughtEffectHook.Restore();lancerReleaseHook.Restore();auraLanceInitialHook.Restore();warCryNoticeHook.Restore();assassinCreedEffectHook.Restore();fallingSoulStateHook.Restore();waveMarkHook.Restore();elementalLampsHook.Restore();demonFrenzyHook.Restore();demonSwordHook.Restore();maleFighterNoticeHook.Restore();fighterNoticeHook.Restore();gunnerAmmoStateHook.Restore();manaBurnEffectHook.Restore();iceFieldEffectHook.Restore();mageStateHook.Restore();maleFighterStateHook.Restore();femaleFighterCastHook.Restore();swordMasterEffectHook.Restore();fiveQiEffectHook.Restore();commonAcceptHook.Restore();equipmentActionDispatchHook.Restore();eventSlotHook.Restore();eventSetActiveHook.Restore();actionSendHook.Restore();actionReplySelectHook.Restore();actionReplyApplyHook.Restore();NativeRuntimeLog(module,"hooks_rejected");StopNativeBuff38StateHooks();acceptHook.Restore();eventHook.Restore();eventSetCountHook.Restore();eventOwnerHook.Restore();levelHook.Restore();castHook.Restore();recordHook.Restore();simpleHook.Restore();fullHook.Restore();equipmentParameterHook.Restore();StopNativeRebuildCapture();nativeCodeSeeds.reset();nativePrograms={};return FALSE;}
 nativeIdentityProfileMatched.store(true,std::memory_order_release);
 InterlockedExchange(&running,1);
 partyHooksReady.store(true,std::memory_order_release);
 if(!StartNativeGameMessageHost(module,WindowHotkey(),&OnGameMessage,&stopRequested)){NativeRuntimeLog(module,"message_host_rejected");InterlockedExchange(&stopRequested,1);TryStopBuff38Runtime();return FALSE;}NativeRuntimeLog(module,"running");return TRUE;
}
extern "C" BOOL __cdecl ClientPatchPluginStop(){if(!running)return NativeGameMessageHostIdle()?TRUE:FALSE;if(!InterlockedExchange(&stopRequested,1))NativeRuntimeLog(module,"stop_requested");WakeNativeGameMessageHost();return running==0 && NativeGameMessageHostIdle()?TRUE:FALSE;}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){module=instance;DisableThreadLibraryCalls(instance);}return TRUE;}
