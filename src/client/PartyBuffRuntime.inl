// Included in RuntimePlugin's private namespace after its cast/identity helpers.
// Receive inputs are bounded by a native notification invocation. Light135
// keeps a bounded source/cast binding until its native destructor; native
// effects retain ownership of their calculated values.
Detour partySendHook,partyDispatchHook,partyLightSerializeHook,partyLightParseHook,partyLightInitHook,partyLightDestroyHook;
std::atomic<bool> partyHooksReady{false};
struct PartyGiveFrame {PartyGiveFrame* previous=nullptr;Ptr actor=0,lightTemplate=0;unsigned job=1,skill=0;party::Snapshot snapshot{};std::array<std::int32_t,4> statics{};};
struct PartyReceiveFrame {PartyReceiveFrame* previous=nullptr;bool allowed=false;unsigned message=0;Ptr effect=0;party::Snapshot snapshot{};};

Detour partyStateEncodeHook,partyStateDecodeHook;
struct PartyStateFrame {
 PartyStateFrame* previous=nullptr;bool allowed=false,valid=false;Ptr caster=0,header=0;
 std::array<std::uint32_t,2> source{};party::state::Snapshot snapshot{};
};
thread_local PartyStateFrame* partyState=nullptr;
thread_local PartyGiveFrame* partyGive=nullptr;
thread_local PartyReceiveFrame* partyReceive=nullptr;
thread_local Ptr partyLightNoticeActor=0;
bool PartyWorkReady(const std::shared_ptr<const Workset>& work)noexcept{
 if(!work || !work->partyCast)return false;
 const auto pending=pendingCast.Snapshot();
 if(pending)return pending.get()==work.get() && pendingCast.PartySnapshotReady(work->partyCast,work->actor,work->sourceSkill);
 return lateNativeEffect.get()==work.get() && lateNativePartyReadyToken==work->partyCast;
}
std::shared_ptr<const Workset> PartyCastWork()noexcept{
 auto work=pendingCast.Snapshot();if(!work)work=lateNativeEffect;
 return PartyWorkReady(work)?work:std::shared_ptr<const Workset>{};
}
std::uint64_t PartyCastToken()noexcept{const auto work=PartyCastWork();return work?work->partyCast:0;}

bool PartyActorIdentity(Ptr actor,std::array<std::uint32_t,2>& identity)noexcept{
 Ptr table=0;unsigned methods[2]{};
 if(!actor || !IdentityBlock(actor,&table,4) || !IdentityBlock(table+0x48,methods,sizeof(methods)) || !methods[0] || !methods[1])return false;
 __try{
  identity[0]=reinterpret_cast<unsigned(__thiscall*)(void*)>(methods[0])(reinterpret_cast<void*>(actor));
  identity[1]=reinterpret_cast<unsigned(__thiscall*)(void*)>(methods[1])(reinterpret_cast<void*>(actor));
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 // Native target lists serialize these two identity components as WORDs.
 return (identity[0] || identity[1]) && identity[0]<=65535 && identity[1]<=65535;
}
std::uint64_t PartySession()noexcept{
 static const std::uint64_t value=[]()noexcept{FILETIME t{};GetSystemTimeAsFileTime(&t);const auto v=(std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;return (v^(std::uint64_t(GetCurrentProcessId())<<32))|1u;}();return value;
}
std::atomic<std::uint64_t> partyUnboundSequence{0};
bool PartyIdentityFor(Ptr actor,std::uint64_t cast,party::SnapshotIdentity& identity)noexcept{
 if(!cast || !PartyActorIdentity(actor,identity.caster))return false;
 identity.session=PartySession();identity.cast=cast;return true;
}
bool PartyCasterMatches(Ptr actor,const party::SnapshotIdentity& identity)noexcept{
 std::array<std::uint32_t,2> actual{};
 return party::ValidIdentity(identity) && PartyActorIdentity(actor,actual) && actual==identity.caster;
}
// Small, bounded ownership records for native 135 objects. They are removed at
// the original destructor, so address reuse cannot inherit an earlier cast.
struct PartyEffectBinding {Ptr effect=0;unsigned tag=0;party::Snapshot snapshot{};};
SRWLOCK partyBindingLock=SRWLOCK_INIT;
std::array<PartyEffectBinding,128> partyBindings{};
void PartyForgetEffect(Ptr effect)noexcept{
 AcquireSRWLockExclusive(&partyBindingLock);for(auto& item:partyBindings)if(item.effect==effect)item={};ReleaseSRWLockExclusive(&partyBindingLock);
}
bool PartyEffectCaster(Ptr effect,Ptr& caster,unsigned& tag)noexcept{
 return IdentityBlock(effect+0x24,&caster,4) && caster && IdentityBlock(effect+0x74,&tag,4);
}
bool PartyFindBinding(Ptr effect,party::Snapshot& snapshot)noexcept{
 PartyEffectBinding saved;AcquireSRWLockShared(&partyBindingLock);for(const auto& item:partyBindings)if(item.effect==effect){saved=item;break;}ReleaseSRWLockShared(&partyBindingLock);
 Ptr caster=0;unsigned tag=0;
 if(!saved.effect || !PartyEffectCaster(effect,caster,tag) || tag!=saved.tag || !PartyCasterMatches(caster,saved.snapshot.identity))return false;
 snapshot=saved.snapshot;return true;
}
bool PartyBindEffect(Ptr effect,const party::Snapshot& snapshot)noexcept{
 Ptr caster=0;unsigned tag=0;if(!party::Valid(snapshot) || !PartyEffectCaster(effect,caster,tag) || !PartyCasterMatches(caster,snapshot.identity))return false;
 PartyEffectBinding* slot=nullptr;AcquireSRWLockExclusive(&partyBindingLock);
 for(auto& item:partyBindings)if(item.effect==effect){slot=&item;break;}
 if(!slot)for(auto& item:partyBindings)if(!item.effect){slot=&item;break;}
 if(slot)*slot={effect,tag,snapshot};ReleaseSRWLockExclusive(&partyBindingLock);return slot!=nullptr;
}
unsigned __fastcall OnPartyLightDestroy(void* effect,void*){
 PartyForgetEffect(reinterpret_cast<Ptr>(effect));
 return reinterpret_cast<unsigned(__thiscall*)(void*)>(partyLightDestroyHook.bridge)(effect);
}
bool PartyReadWord(Ptr field,unsigned& value)noexcept{
 unsigned checked[2]{};if(!IdentityBlock(field,checked,sizeof(checked)))return false;
 constexpr Ptr entries[]{0x27bc0f0,0x27bc160,0x27bc1d0,0x27bc240,0x27bc390};
 const unsigned mode=(field&3)?4:static_cast<unsigned>((field&15)/4);
 __try{reinterpret_cast<void(__thiscall*)(void*,const void*,unsigned*)>(entries[mode])(reinterpret_cast<void*>(field),reinterpret_cast<void*>(field+4),&value);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool PartyWriteWord(Ptr field,unsigned value)noexcept{
 unsigned checked[2]{};if(!IdentityBlock(field,checked,sizeof(checked)))return false;
 constexpr Ptr entries[]{0x27bbbe0,0x27bbca0,0x27bbd50,0x27bbe10,0x27bba60};
 const unsigned mode=(field&3)?4:static_cast<unsigned>((field&15)/4);
 __try{reinterpret_cast<void(__thiscall*)(void*,const unsigned*,void*)>(entries[mode])(reinterpret_cast<void*>(field),&value,reinterpret_cast<void*>(field+4));return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool PartyMetadata(Ptr effect,unsigned& level)noexcept{
 Ptr table=0;unsigned fields[4]{};
 if(!IdentityBlock(effect,&table,4) || table!=0x33083a4 || !IdentityBlock(effect+0xd8,fields,sizeof(fields)) || fields[0]!=2 || fields[1]!=1 || fields[2]!=30 || !fields[3] || fields[3]>65535)return false;
 level=fields[3];return true;
}
bool PartyReadRatios(Ptr effect,party::Snapshot& snapshot)noexcept{
 unsigned level=0;if(!PartyMetadata(effect,level))return false;snapshot.level=static_cast<std::uint16_t>(level);
 constexpr unsigned offsets[]{0x144,0x14c,0x174};
 for(unsigned i=0;i<3;++i){unsigned bits=0;if(!PartyReadWord(effect+offsets[i],bits))return false;std::memcpy(&snapshot.values[i],&bits,4);}
 return party::Valid(snapshot);
}
bool PartyWriteRatios(Ptr effect,const party::Snapshot& snapshot)noexcept{
 unsigned level=0;if(!party::Valid(snapshot) || !PartyMetadata(effect,level) || level!=snapshot.level)return false;
 constexpr unsigned offsets[]{0x144,0x14c,0x174};unsigned old[3]{};
 for(unsigned i=0;i<3;++i)if(!PartyReadWord(effect+offsets[i],old[i]))return false;
 for(unsigned i=0;i<3;++i){unsigned bits=0;std::memcpy(&bits,&snapshot.values[i],4);if(!PartyWriteWord(effect+offsets[i],bits)){
   for(unsigned j=0;j<=i;++j)PartyWriteWord(effect+offsets[j],old[j]);return false;
 }}return true;
}
bool PartyPacketWord(void* packet,unsigned value)noexcept{
 __try{reinterpret_cast<void(__thiscall*)(void*,unsigned)>(0x119d290)(packet,value);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
unsigned __fastcall OnPartyLightSerialize(void* effect,void*,void* packet){
 const auto result=reinterpret_cast<unsigned(__thiscall*)(void*,void*)>(partyLightSerializeHook.bridge)(effect,packet);
 if(!partyHooksReady.load(std::memory_order_acquire))return result;
 const Ptr at=reinterpret_cast<Ptr>(effect);party::Snapshot snapshot,binding;unsigned fields[3]{};std::array<unsigned char,party::TailBytes> tail{};
 if(!PartyReadRatios(at,snapshot))return result;
 if(PartyFindBinding(at,binding) && binding.level==snapshot.level)snapshot.identity=binding.identity;
 else {Ptr caster=0;unsigned tag=0;
  if(!PartyEffectCaster(at,caster,tag) || !PartyIdentityFor(caster,++partyUnboundSequence,snapshot.identity))return result;
  snapshot.identity.session^=std::uint64_t(1)<<63;
  if(!PartyBindEffect(at,snapshot))return result;
 }
 if(!party::EncodeTail(snapshot,party::Kind::LightEffect,tail) ||
    !IdentityBlock(reinterpret_cast<Ptr>(packet),fields,sizeof(fields)) || fields[0]>party::Capacity || fields[2]>fields[0] || fields[0]-fields[2]<tail.size())return result;
 // Original writer uses capacity/base/write-offset. Every byte fits before any
 // write occurs; failures restore its visible write cursor (not native objects).
 for(unsigned i=0;i<tail.size();i+=4)if(!PartyPacketWord(packet,party::U32(tail.data()+i))){
  __try{*reinterpret_cast<unsigned*>(reinterpret_cast<Ptr>(packet)+8)=fields[2];}__except(EXCEPTION_EXECUTE_HANDLER){}break;
 }return result;
}
struct PartyDispatchInputs {
 CastScope cast;parameters::Token parameter;QigongGiveFrame* previousQigong;Ptr previousNotice;
 PartyDispatchInputs():cast(std::shared_ptr<const Workset>{},0,0,0,0,0,0),parameter(parameters::Push({},false)),previousQigong(qigongGive),previousNotice(partyLightNoticeActor){qigongGive=nullptr;partyLightNoticeActor=0;}
 ~PartyDispatchInputs(){parameters::End(parameter);qigongGive=previousQigong;partyLightNoticeActor=previousNotice;}
};
PartyDispatchInputs* BeginPartyDispatchInputs(void* storage){return new(storage) PartyDispatchInputs;}
void EndPartyDispatchInputs(PartyDispatchInputs* frame){frame->~PartyDispatchInputs();}
unsigned __fastcall OnPartyDispatch(void* self,void*,unsigned context,unsigned packet,unsigned size){
 PartyStateFrame state;state.previous=partyState;unsigned char stateHeader[7]{};
 if(partyHooksReady.load(std::memory_order_acquire) && size>=sizeof(stateHeader) && IdentityBlock(packet,stateHeader,sizeof(stateHeader)) && (stateHeader[0]==0 || stateHeader[0]==2)){
  const auto id=party::U16(stateHeader+1);
  // Payload identity is still scrambled here. For 9A the native decoder also
  // moves the whole inner packet to its scratch buffer before CRC validation.
  if(id==5 && size>=12){state.allowed=true;state.header=packet;}
  else if(id==0x9a && self && reinterpret_cast<Ptr>(self)<=0xffffffffu-0x10a02cu){state.allowed=true;state.header=reinterpret_cast<Ptr>(self)+0x10a020;}
 }partyState=&state;
 PartyReceiveFrame frame;frame.previous=partyReceive;unsigned char header[3]{};
 if(partyHooksReady.load(std::memory_order_acquire) && size>=7 && IdentityBlock(packet,header,sizeof(header))){const unsigned id=party::U16(header+1);frame.message=id;frame.allowed=header[0]==0 && (id==0x71 || id==0x90);}
 // Independent native receives must not borrow an enclosing cast's give input.
 auto* previousGive=partyGive;partyGive=nullptr;partyReceive=&frame;unsigned result=0;
 alignas(PartyDispatchInputs) unsigned char storage[sizeof(PartyDispatchInputs)];auto* isolation=frame.allowed?BeginPartyDispatchInputs(storage):nullptr;
 __try{result=reinterpret_cast<unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned)>(partyDispatchHook.bridge)(self,context,packet,size);}
 __finally{if(isolation)EndPartyDispatchInputs(isolation);partyReceive=frame.previous;partyGive=previousGive;partyState=state.previous;}
 return result;
}
unsigned __fastcall OnPartyLightParse(void* effect,void*,void* packet,unsigned mode){
 unsigned input[5]{};const bool bounded=partyReceive && partyReceive->allowed && IdentityBlock(reinterpret_cast<Ptr>(packet),input,sizeof(input)) &&
  input[0]<=party::Capacity && input[4]<=input[0] && input[0]-input[4]>=26;
 // Do not change unrelated native parser uses. In a verified receive invocation,
 // reject a truncated body before the original unchecked scalar readers run.
 if(partyReceive && partyReceive->allowed && !bounded)return 0;
 const auto result=reinterpret_cast<unsigned(__thiscall*)(void*,void*,unsigned)>(partyLightParseHook.bridge)(effect,packet,mode);
 if(!bounded)return result;
 unsigned after[5]{};std::array<unsigned char,party::TailBytes> tail{};
 if(!IdentityBlock(reinterpret_cast<Ptr>(packet),after,sizeof(after)) || after[0]!=input[0] || after[3]!=input[3] || after[4]<input[4] || after[4]>after[0] || after[0]-after[4]!=tail.size() || !IdentityBlock(after[3]+after[4],tail.data(),tail.size()))return result;
 const auto decoded=party::DecodeTail(tail.data(),tail.size(),party::Kind::LightEffect);unsigned level=0;
 if(decoded.status!=party::Status::Valid || !PartyMetadata(reinterpret_cast<Ptr>(effect),level) || level!=decoded.snapshot.level)return result;
 const Ptr at=reinterpret_cast<Ptr>(effect);
 if(partyReceive->message==0x90){party::Snapshot binding;
  if(!PartyFindBinding(at,binding) || !(binding.identity==decoded.snapshot.identity) || !PartyWriteRatios(at,decoded.snapshot))return result;
  PartyBindEffect(at,decoded.snapshot);
 }else{
  // 71 parses an unbound new effect. Validate its caster only after native bind.
  PartyForgetEffect(at);partyReceive->effect=at;partyReceive->snapshot=decoded.snapshot;
 }
 NativeRuntimeLog(module,"party_light_sync",decoded.snapshot.level,mode,static_cast<unsigned>(tail.size()));
 __try{*reinterpret_cast<unsigned*>(reinterpret_cast<Ptr>(packet)+0x10)=after[4]+static_cast<unsigned>(tail.size());}__except(EXCEPTION_EXECUTE_HANDLER){}
 return result;
}
Ptr PartyNoticeSource(Ptr actor,unsigned skill)noexcept{
 // +ACC/183A9A0 returns the per-mode notice clone, not the learned skill at
 // +3CF0. Read it after the original lazy lookup, without creating any clone.
 unsigned mode=0;Ptr source=0;
 if(!IdentityBlock(actor+0x54f0,&mode,4) || mode>2 ||
    !IdentityBlock(actor+0x44f0+mode*0x800+skill*4,&source,4))return 0;
 return source;
}
bool TryPartyBookFull(void* self,void* actor,Ptr caller,int column,float& value)noexcept{
 if(!partyState || !partyState->valid || !party::state::Book(partyState->snapshot) || partyState->caster!=reinterpret_cast<Ptr>(actor) || column<0 || column>4)return false;
 const auto* site=FindBuffCastSite({3,41},caller);if(!site || site->kind!=BuffReadKind::Full || !site->ReadsColumn(column))return false;
 Ptr learned=0;IdentityBlock(partyState->caster+0x3cf0+41*4,&learned,4);
 if(reinterpret_cast<Ptr>(self)!=PartyNoticeSource(partyState->caster,41) && (!learned || reinterpret_cast<Ptr>(self)!=learned))return false;
 value=partyState->snapshot.book[static_cast<unsigned>(column)];return true;
}







bool TryPartyFull(void* self,void* actor,Ptr caller,int column,float& value)noexcept{
 if(!partyGive)return false;
 const auto& frame=*partyGive;int index=-1;
 if(frame.job==1 && frame.skill!=36)index=party::ReadIndex(frame.skill,caller,column);
 else if(frame.job==1 && frame.skill==36 && column>=0 && column<=2)index=column;
 else if(frame.job==7 && frame.skill==31){
  if(caller==0x1e6f7e7 && column==0)index=0;
  if(caller==0x1e6f824 && column==1)index=1;
  if(caller==0x1e6f93e && column==2)index=2;
 }else if(frame.job==7 && frame.skill==36){
  if(caller==0x1e6f2e7 && column==0)index=0;
  if(caller==0x1e6f309 && column==1)index=1;
  if(caller==0x1e6f43d && column==2)index=2;
 }else if(frame.job==12 && frame.skill==41 && (caller==0x11f943d || caller==0x11f9472) && column>=0 && column<=2){
  index=column;
 }
 if(index<0 || frame.actor!=reinterpret_cast<Ptr>(actor))return false;
 const Ptr source=PartyNoticeSource(frame.actor,frame.skill);
 if((!source || reinterpret_cast<Ptr>(self)!=source) && !(frame.skill==30 && frame.lightTemplate && reinterpret_cast<Ptr>(self)==frame.lightTemplate))return false;
 value=frame.snapshot.values[static_cast<unsigned>(index)];
 // Only the actual caster's matching local work can be consumed. A recipient's
 // own unrelated registration must neither be used nor completed by this read.
 if(detail::stack.depth && !detail::stack.invalid && !detail::stack.overflow){auto& own=detail::stack.frames[detail::stack.depth-1];
  if(own.work && own.actor==frame.actor && own.skill==own.work->sourceSkill && own.target==buffreg::SkillKey{frame.job,frame.skill} && own.work->level==frame.snapshot.level && frame.snapshot.identity.session==PartySession() && frame.snapshot.identity.cast==own.work->partyCast && TargetCastIdentity(own.actor,own.skill)){
   own.readRegistered=true;MarkQigongRead(own.work.get(),caller,column);RememberRecordLevel(own.work.get());
  }
 }return true;
}
bool TryPartyStatic(void* self,void* actor,Ptr caller,int column,int& value)noexcept{
 if(!partyGive || partyGive->job!=12 || partyGive->skill!=41 || caller!=0x11f9379 || column<0 || column>3 || partyGive->actor!=reinterpret_cast<Ptr>(actor))return false;
 const Ptr source=PartyNoticeSource(partyGive->actor,41);
 if(!source || source!=reinterpret_cast<Ptr>(self))return false;
 value=partyGive->statics[static_cast<unsigned>(column)];return true;
}
unsigned __fastcall OnPartyLightInit(void* effect,void*){
 const Ptr at=reinterpret_cast<Ptr>(effect);unsigned oldLevel=0,grade=0,tag=0,metadata=0;Ptr caster=0;
 party::Snapshot snapshot;bool restore=false,bind=false;const bool receivingEffect=partyReceive && partyReceive->allowed;
 const bool source=PartyEffectCaster(at,caster,tag) && PartyMetadata(at,metadata);
 if(receivingEffect && partyReceive->effect==at){
  snapshot=partyReceive->snapshot;partyReceive->effect=0;
  restore=source && metadata==snapshot.level && PartyCasterMatches(caster,snapshot.identity);bind=restore;
 }else if(!receivingEffect && partyGive && partyGive->job==1 && partyGive->skill==30 && source && caster==partyGive->actor && PartyCasterMatches(caster,partyGive->snapshot.identity)){
  snapshot=partyGive->snapshot;grade=snapshot.level;bind=true;
 }else if(!receivingEffect && detail::stack.depth && !detail::stack.invalid && !detail::stack.overflow){const auto& own=detail::stack.frames[detail::stack.depth-1];
  if(source && own.target==buffreg::SkillKey{1,30} && own.work && parameters::Ready(*own.work) && caster==own.actor && TargetCastIdentity(own.actor,own.skill)){
   grade=own.work->level;bind=PartyIdentityFor(caster,own.work->partyCast,snapshot.identity);
  }
 }
 if(!bind && !receivingEffect && source && partyLightNoticeActor!=caster && PartyFindBinding(at,snapshot) && snapshot.level==metadata){restore=bind=true;}
 if(restore)grade=snapshot.level;
 if(!bind && (receivingEffect || partyLightNoticeActor==caster))PartyForgetEffect(at);
 if(grade && source && PartyReadWord(at+0x19c,oldLevel))PartyWriteWord(at+0x19c,grade);
 const auto result=reinterpret_cast<unsigned(__thiscall*)(void*)>(partyLightInitHook.bridge)(effect);
 if(restore){if(PartyWriteRatios(at,snapshot))PartyBindEffect(at,snapshot);}
 else if(bind){party::Snapshot final;if(PartyReadRatios(at,final)){final.identity=snapshot.identity;PartyBindEffect(at,final);}}
 return result;
}
Ptr PartyLightTemplate(){
 Ptr value=0;if(!IdentityBlock(0x3b37390,&value,4))return 0;
 if(!value){const auto loaded=reinterpret_cast<Ptr(__cdecl*)(unsigned,unsigned)>(0x19d2bc0)(1,30);if(!IdentityBlock(0x3b37390,&value,4) || value!=loaded)return 0;}
 return value;
}
unsigned PartyCastSpecialization(const Workset& work)noexcept{
 for(const auto& buff:buffreg::BuffSupportConfig)if(buff.skill==work.equipment->skill)return buff.specialization;return 0;
}
struct PartyComputeFrame {
 CastScope cast;parameters::Token parameter;Ptr previous=0;bool rootRead=false;PartyGiveFrame* previousGive=partyGive;PartyStateFrame* previousState=partyState;
  PartyComputeFrame(const std::shared_ptr<const Workset>& work,Ptr receiver):cast(work,work->actor,work->sourceSkill,work->equipment->skill.jobId,PartyCastSpecialization(*work),work->equipment->skill.skillId,1),parameter(parameters::Push(work,false,-1,receiver)){
  rootRead=IdentityBlock(0x51b1318,&previous,4);
  partyGive=nullptr;partyState=nullptr;
 }
 ~PartyComputeFrame(){
  if(rootRead){
   *reinterpret_cast<Ptr*>(0x51b1318)=previous;
  }parameters::End(parameter);partyGive=previousGive;partyState=previousState;
 }
};
void EndPartyCompute(PartyComputeFrame* frame){delete frame;}
PartyComputeFrame* BeginPartyCompute(const std::shared_ptr<const Workset>& work,Ptr receiver){return new PartyComputeFrame(work,receiver);}
bool PartyCompute(const std::shared_ptr<const Workset>& work,Ptr receiver,party::Snapshot& snapshot,std::array<std::int32_t,4>* statics=nullptr){
 if(!receiver || !work || !parameters::Ready(*work) || work->level>65535 || detail::stack.invalid || detail::stack.overflow || detail::stack.depth==detail::stack.frames.size())return false;
 auto* frame=BeginPartyCompute(work,receiver);bool okay=false;
 __try{
  if(frame->rootRead && frame->parameter.admitted){snapshot.level=static_cast<std::uint16_t>(work->level);const bool light=work->equipment->skill.skillId==30;const int columns[]{0,light?2:1,light?3:2};
   for(unsigned i=0;i<3;++i)snapshot.values[i]=reinterpret_cast<Full>(fullHook.bridge)(reinterpret_cast<void*>(receiver),columns[i],static_cast<int>(work->level),reinterpret_cast<void*>(work->actor),-1,-1,14,0,0,0);
   if(statics)for(unsigned i=0;i<4;++i)(*statics)[i]=reinterpret_cast<StaticParameter>(staticParameterHook.bridge)(reinterpret_cast<void*>(receiver),static_cast<int>(i),reinterpret_cast<void*>(work->actor));
   okay=party::Valid(snapshot);
  }
 }__finally{EndPartyCompute(frame);}return okay;
}
bool PartyPrepare(Ptr actor,unsigned skill,unsigned payload,unsigned size,unsigned char* output,std::size_t& used){
 if((skill!=30 && skill!=31 && skill!=36 && skill!=41) || preparing || !payload || size>party::Capacity-party::TailBytes)return false;
 auto work=PartyCastWork();
 unsigned job=~0u;
 if(!IdentityBlock(actor+0x3880,&job,4) || !((job==1 && (skill==30 || skill==31 || skill==36)) || (job==7 && (skill==31 || skill==36)) || (job==12 && skill==41)))return false;
 if(!work || !work->equipment || work->actor!=actor || !(work->equipment->skill==buffreg::SkillKey{job,skill}) || !TargetCastIdentity(actor,work->sourceSkill))return false;
 std::array<unsigned char,party::Capacity> original{};if(!IdentityBlock(payload,original.data(),size))return false;
 if(job==12){
  if(party::DecodeWarCry(original.data(),size).status!=party::Status::Legacy)return false;
  party::WarCrySnapshot snapshot;
  const Ptr receiver=PartyNoticeSource(actor,skill);
  if(!receiver || !PartyCompute(work,receiver,snapshot.full,&snapshot.statics) || !PartyWorkReady(work))return false;
  if(!PartyIdentityFor(actor,work->partyCast,snapshot.full.identity))return false;
  return party::AppendWarCry(original.data(),size,snapshot,output,party::Capacity,used);
 }
 if(party::DecodeGive(original.data(),size).status!=party::Status::Legacy)return false;
 const Ptr receiver=skill==30?PartyLightTemplate():PartyNoticeSource(actor,skill);party::Snapshot snapshot;
 if(!receiver || !PartyCompute(work,receiver,snapshot) || !PartyWorkReady(work))return false;
 if(!PartyIdentityFor(actor,work->partyCast,snapshot.identity))return false;
 return party::AppendGive(original.data(),size,snapshot,output,party::Capacity,used);
}
bool PartyPrepareCpp(Ptr actor,unsigned skill,unsigned payload,unsigned size,unsigned char* output,std::size_t& used){
 try{return PartyPrepare(actor,skill,payload,size,output,used);}catch(...){return false;}
}
bool PartyPrepareGuard(Ptr actor,unsigned skill,unsigned payload,unsigned size,unsigned char* output,std::size_t& used)noexcept{
 __try{return PartyPrepareCpp(actor,skill,payload,size,output,used);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
unsigned __fastcall OnPartySend(void* actor,void*,unsigned skill,unsigned payload,unsigned size,unsigned mode){
 // Only the actual female CBC send can acquire a registration snapshot. Other
 // callers/skills retain the original wrapper and native internal guard caller.
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());std::array<unsigned char,party::Capacity> buffer{};std::size_t used=0;
 const bool admitted=caller==0x1ea2fba || caller==0x1e282db || caller==0x1e2492c || caller==0xc135d0;
 if(partyHooksReady.load(std::memory_order_acquire) && admitted && PartyPrepareGuard(reinterpret_cast<Ptr>(actor),skill,payload,size,buffer.data(),used)){payload=reinterpret_cast<unsigned>(buffer.data());size=static_cast<unsigned>(used);NativeRuntimeLog(module,"party_snapshot_send",skill,PartyCastToken(),size);}
 return reinterpret_cast<unsigned(__thiscall*)(void*,unsigned,unsigned,unsigned,unsigned)>(partySendHook.bridge)(actor,skill,payload,size,mode);
}
bool RestorePartyHooks()noexcept{
 partyHooksReady.store(false,std::memory_order_release);
 const bool a=partySendHook.Restore(),b=partyDispatchHook.Restore(),c=partyLightSerializeHook.Restore(),d=partyLightParseHook.Restore(),e=partyLightInitHook.Restore(),f=partyLightDestroyHook.Restore();
 const bool g=partyStateEncodeHook.Restore(),h=partyStateDecodeHook.Restore();
 AcquireSRWLockExclusive(&partyBindingLock);partyBindings={};ReleaseSRWLockExclusive(&partyBindingLock);return a && b && c && d && e && f && g && h;
}
Ptr PartyFindRecipient(unsigned packed)noexcept{
 __try{return reinterpret_cast<Ptr(__cdecl*)(unsigned)>(0xfce2d0)(packed);}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
