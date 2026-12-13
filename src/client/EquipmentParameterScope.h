#pragma once
#include "CastScope.h"
namespace buffreg::client::parameters {
inline bool Ready(const Workset& work)noexcept {
 return work.actor && work.sourceSkill && work.nativeSkill && work.level && work.nativeLease &&
  work.equipmentParameters.Matches(work.actor,work.sourceSkill,work.revision) && work.equipmentParameters.native->CastEligible();
}
struct Frame {
 std::shared_ptr<const Workset> work;
 unsigned castDepth=0;std::uintptr_t actor=0,source=0,root=0,receiver=0;bool simple=false;int column=-1;
};
struct State {std::array<Frame,16> frames{};unsigned depth=0,blocked=0;bool invalid=false;};
inline thread_local State state;
struct Token {unsigned index=0;bool overflow=false,reused=false,admitted=false;};
struct Plan {Token token;std::uintptr_t self=0;int level=0;};
inline bool SameCast(const Frame& frame)noexcept {
 const auto& cast=detail::stack;
 if(cast.invalid || cast.overflow || !cast.depth || cast.depth!=frame.castDepth)return false;
 const auto& now=cast.frames[cast.depth-1];
 return now.actor==frame.actor && now.skill==frame.source && now.root==frame.root && now.work.get()==frame.work.get();
}
inline Token Push(std::shared_ptr<const Workset> work,bool simple,int column=-1,std::uintptr_t receiver=0)noexcept {
 if(state.blocked || state.depth==state.frames.size()){++state.blocked;return {0,true,false,false};}
 const auto index=state.depth++;auto& frame=state.frames[index];frame={};frame.simple=simple;frame.column=column;
 const auto& cast=detail::stack;
 if(!state.invalid && work && Ready(*work) && !cast.invalid && !cast.overflow && cast.depth){
  const auto& current=cast.frames[cast.depth-1];
  if(current.work.get()==work.get() && current.actor==work->actor && current.skill==work->sourceSkill){
   frame.work=std::move(work);frame.castDepth=cast.depth;frame.actor=current.actor;frame.source=current.skill;frame.root=current.root;frame.receiver=receiver?receiver:current.skill;
  }
 }
 return {index,false,false,static_cast<bool>(frame.work)};
}
inline void End(Token token)noexcept {
 if(token.reused)return;
 if(token.overflow){if(state.blocked)--state.blocked;else state.invalid=true;return;}
 if(state.blocked || state.depth!=token.index+1){state.invalid=true;return;}
 state.frames[token.index]={};--state.depth;
}
inline const Workset* Current()noexcept {
 if(state.invalid || state.blocked || !state.depth)return nullptr;
 const auto& frame=state.frames[state.depth-1];return frame.work && Ready(*frame.work) && SameCast(frame)?frame.work.get():nullptr;
}
// The original object may also be read by unrelated native paths. Only the
// four direct enumeration calls in the admitted full parameter getter inherit.
inline bool NativeEnumerationCaller(std::uintptr_t caller)noexcept {
 return caller==0x19ba0f2 || caller==0x19ba19e || caller==0x19b8d6e || caller==0x19b8e02 || caller==0x19beba1 || caller==0x19bec41 || caller==0x19bf3e2 || caller==0x19bf627 || caller==0x52ab694 || caller==0x528ec5b;
}
inline const Workset* ForEnumeration(std::uintptr_t skill,std::uintptr_t actor)noexcept {
 const auto* work=Current();return work && state.frames[state.depth-1].receiver==skill && work->actor==actor?work:nullptr;
}
inline bool IsLightTemplateCall(std::uintptr_t caller,int column)noexcept {
 return (caller==0x1ac1431 && column==0) || (caller==0x1ac170a && column==2) || (caller==0x1ac18bd && column==3);
}
inline Plan Full(std::shared_ptr<const Workset> view,std::uintptr_t self,int level,std::uintptr_t actor,std::uintptr_t caller,int column,std::uintptr_t verifiedTemplate=0)noexcept {
 // Keep the original native skill object; only admitted input levels/gear change.
 // The sole implicit continuation is the actual +effective-level float wrapper.
 // Other nested parameter calls push an empty frame and mask the outer view.
 const auto* parent=Current();
 if(caller==0x19bfe69 && parent && state.frames[state.depth-1].simple && state.frames[state.depth-1].column==column && state.frames[state.depth-1].receiver==self && parent->actor==actor)
  return {{0,false,true,true},self,static_cast<int>(parent->level)};
 const auto* site=detail::CurrentCastSite(caller);
 const bool owned=site && site->kind==BuffReadKind::Full && site->ReadsColumn(column);
 const bool lightTemplate=verifiedTemplate && self==verifiedTemplate && view && view->equipment && view->equipment->skill==SkillKey{1,30} && IsLightTemplateCall(caller,column);
 if(!owned || !view || (view->actor!=actor && !(site->withoutActor && !actor)) || (view->sourceSkill!=self && !lightTemplate))view.reset();
 auto token=Push(view,false,-1,self);return {token,self,token.admitted?static_cast<int>(view->level):level};
}
// Runtime admits these only within the corresponding original give callback.
// Canonical caster/source, primary key and initial fields remain mandatory.
inline Plan QigongGiveFull(std::shared_ptr<const Workset> view,std::uintptr_t self,int level,std::uintptr_t actor,int column,std::uintptr_t verifiedMode=0)noexcept {
 if(!view || !view->equipment || !(view->equipment->skill==SkillKey{1,36} || view->equipment->skill==SkillKey{7,31} || view->equipment->skill==SkillKey{7,36}) ||
    view->actor!=actor || (view->sourceSkill!=self && (!verifiedMode || self!=verifiedMode)) || column<0 || column>2)view.reset();
 auto token=Push(view,false,-1,self);return {token,self,token.admitted?static_cast<int>(view->level):level};
}
inline Plan WarCryNoticeClone(std::shared_ptr<const Workset> view,std::uintptr_t self,std::uintptr_t actor,std::uintptr_t verifiedClone,int column,BuffReadKind kind)noexcept {
 if(!verifiedClone || self!=verifiedClone || !view || !view->equipment || !(view->equipment->skill==SkillKey{12,41}) || view->actor!=actor)view.reset();
 auto token=Push(view,kind==BuffReadKind::Simple,kind==BuffReadKind::Full?-1:column,self);
 return {token,self,token.admitted?static_cast<int>(view->level):0};
}
inline Plan Static(std::shared_ptr<const Workset> view,std::uintptr_t self,std::uintptr_t actor,std::uintptr_t caller,int column)noexcept {
 const auto* site=detail::CurrentCastSite(caller);
 if(!site || site->kind!=BuffReadKind::Static || !site->ReadsColumn(column) || !view || view->actor!=actor || view->sourceSkill!=self)view.reset();
 auto token=Push(view,false,column);return {token,self,0};
}
inline Plan Simple(std::shared_ptr<const Workset> view,std::uintptr_t self,std::uintptr_t actor,std::uintptr_t caller,int column)noexcept {
 const auto* site=detail::CurrentCastSite(caller);
 if(!site || site->kind!=BuffReadKind::Simple || !site->ReadsColumn(column) || !view || view->actor!=actor || view->sourceSkill!=self)view.reset();
 auto token=Push(view,true,column);return {token,self,0};
}
}
