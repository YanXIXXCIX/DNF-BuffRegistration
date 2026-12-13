// Scoped state13 handoff. No retained per-actor input cache, effects, events or
// game-state mutation; original state application and original give helpers run.
bool ReadPartyStateVector(Ptr vector,std::array<unsigned char,255>& bytes,std::size_t& used)noexcept{
 unsigned data[4]{};used=0;if(!vector || !IdentityBlock(vector,data,sizeof(data)) || !data[1] || data[2]<data[1] || data[3]<data[2] || data[2]-data[1]>255)return false;
 used=data[2]-data[1];return used && IdentityBlock(data[1],bytes.data(),used);
}
bool PartyStateHeader(unsigned char (&bytes)[12])noexcept{
 Ptr writer=0,header=0;return IdentityBlock(0x3a5c9b0,&writer,4) && writer && IdentityBlock(writer+0x10001c,&header,4) && header && IdentityBlock(header,bytes,sizeof(bytes)) && (bytes[0]==0 || bytes[0]==2) && party::U16(bytes+1)==5 && bytes[11]==13;
}



bool ComputePartyBookState(const std::shared_ptr<const Workset>& work,std::array<float,5>& values){
 const Ptr receiver=PartyNoticeSource(work->actor,41);if(!receiver)return false;auto* frame=BeginPartyCompute(work,receiver);bool okay=false;
 __try{if(frame->rootRead && frame->parameter.admitted){
  for(unsigned i=0;i<5;++i)values[i]=reinterpret_cast<Full>(fullHook.bridge)(reinterpret_cast<void*>(receiver),static_cast<int>(i),static_cast<int>(work->level),reinterpret_cast<void*>(work->actor),-1,-1,14,0,0,0);
  okay=true;
 }}__finally{EndPartyCompute(frame);}return okay;
}
bool PreparePartyState(Ptr actor,Ptr input,unsigned char* output,std::size_t& used){
 auto work=PartyCastWork();unsigned char header[12]{};
 if(!work || !work->equipment || work->actor!=actor || preparing || !PartyStateHeader(header) || !TargetCastIdentity(actor,work->sourceSkill))return false;
 const auto key=work->equipment->skill;
 if(!(key==buffreg::SkillKey{3,41}))return false;
 unsigned activeSkill=0;if(!PartyReadWord(actor+0x58c8,activeSkill) || activeSkill!=key.skillId)return false;
 std::array<unsigned char,255> original{};std::size_t originalSize=0;if(!ReadPartyStateVector(input,original,originalSize))return false;
 const auto first=stateinput::FirstSize(original.data(),originalSize);if(!first)return false;
 unsigned phase=0;for(std::size_t i=0;i<first;++i)phase=(phase<<7)|(original[i]&127);if(phase!=1)return false;
 party::state::Snapshot snapshot;snapshot.job=static_cast<std::uint16_t>(key.jobId);snapshot.skill=static_cast<std::uint16_t>(key.skillId);snapshot.level=static_cast<std::uint16_t>(work->level);
 if(!work->level || work->level>65535 || !PartyIdentityFor(actor,work->partyCast,snapshot.identity) || snapshot.identity.caster[0]!=party::U16(header+7) || snapshot.identity.caster[1]!=party::U16(header+9))return false;
 if(!ComputePartyBookState(work,snapshot.book))return false;
 std::array<unsigned char,200> metadata{};std::size_t size=0;
 if(!PartyWorkReady(work) || !party::state::Encode(snapshot,metadata.data(),metadata.size(),size))return false;
 return stateinput::Wrap(original.data(),originalSize,metadata.data(),size,output,255,used);
}
bool PreparePartyStateCpp(Ptr actor,Ptr input,unsigned char* output,std::size_t& used){try{return PreparePartyState(actor,input,output,used);}catch(...){return false;}}
bool PreparePartyStateGuard(Ptr actor,Ptr input,unsigned char* output,std::size_t& used)noexcept{
 __try{return PreparePartyStateCpp(actor,input,output,used);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool StorePartyStateBytes(Ptr output,const unsigned char* bytes,std::size_t used)noexcept{
 __try{
  auto* header=reinterpret_cast<Ptr*>(output);
  if(header[3]-header[1]<used)reinterpret_cast<void(__thiscall*)(void*,unsigned)>(0x425d10)(reinterpret_cast<void*>(output),static_cast<unsigned>(used));
  if(!header[1] || header[3]<header[1] || header[3]-header[1]<used)return false;
  std::memcpy(reinterpret_cast<void*>(header[1]),bytes,used);header[2]=header[1]+used;return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void __fastcall OnPartyStateEncode(void* output,void*,Ptr integers){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());
 // 18B6930 owns a transient byte vector. Keep the original uint32 vector and
 // its actor untouched; enlarge the byte vector before its iterators are made.
 reinterpret_cast<void(__thiscall*)(void*,Ptr)>(partyStateEncodeHook.bridge)(output,integers);
 if(!partyHooksReady.load(std::memory_order_acquire) || caller!=0x18b7230 || integers<0x784)return;
 std::array<unsigned char,255> bytes{};std::size_t used=0;
 if(PreparePartyStateGuard(integers-0x784,reinterpret_cast<Ptr>(output),bytes.data(),used) && StorePartyStateBytes(reinterpret_cast<Ptr>(output),bytes.data(),used))
  NativeRuntimeLog(module,"party_state_send",static_cast<unsigned>(used),PartyCastToken(),caller);
}
void __fastcall OnPartyStateDecode(void* input,void*,void* output){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress());
 if(partyState && partyState->allowed && caller==0x22ec021){
  partyState->valid=false;std::array<unsigned char,255> bytes{};std::size_t used=0;unsigned char header[12]{};
  // This exact native call is after payload decode/decompression and CRC.
  // Read the identity now, from the same normalized packet the native state
  // application will use; do not authorize encrypted/stale dispatch bytes.
  if(IdentityBlock(partyState->header,header,sizeof(header)) && (header[0]==0 || header[0]==2) && party::U16(header+1)==5 && header[11]==13 && ReadPartyStateVector(reinterpret_cast<Ptr>(input),bytes,used)){
   partyState->source={party::U16(header+7),party::U16(header+9)};
   const auto envelope=stateinput::Extract(bytes.data(),used);
   if(envelope.status==stateinput::Status::Valid && envelope.first==1){const auto decoded=party::state::Decode(envelope.bytes.data(),envelope.size);
    if(decoded.valid && decoded.snapshot.identity.caster==partyState->source){
     const auto actor=PartyFindRecipient(partyState->source[0]|(partyState->source[1]<<16));unsigned job=~0u;
     if(actor && PartyCasterMatches(actor,decoded.snapshot.identity) && IdentityBlock(actor+0x3880,&job,4) && job==decoded.snapshot.job){
      partyState->caster=actor;partyState->snapshot=decoded.snapshot;partyState->valid=true;
     }
    }
   }
  }
 }
 reinterpret_cast<void(__thiscall*)(void*,void*)>(partyStateDecodeHook.bridge)(input,output);
}
