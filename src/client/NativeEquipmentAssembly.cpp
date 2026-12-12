#include "../core/BuffSupportConfig.h"
#include "NativeEquipmentAssembly.h"
namespace buffreg::client {
namespace {
std::array<bool,::buffreg::RegistrationSlotCount> Registered(const CastEquipmentSnapshot& view){
 std::array<bool,::buffreg::RegistrationSlotCount> result{};for(std::size_t i=0;i<result.size();++i)result[i]=view.slots[i].source==CastEquipmentSource::Registered;return result;
}
void ClearFallbackAttributes(inventory::SavedCastEquipment& saved,const std::array<bool,::buffreg::RegistrationSlotCount>& before){
 for(std::size_t i=0;i<AllSlots.size();++i)if(saved.equipment.slots[i].source!=CastEquipmentSource::Registered){
  saved.attributes[i]={};saved.instances[i]={};saved.instanceOrigins[i]={};
  if(before[i]){++saved.reads[i].readFailures;saved.reads[i].lastFailure=inventory::FeatureReadCode::UnsupportedObject;}
 }
}
}
NativeEquipmentAssembly AssembleNativeEquipment(inventory::SavedCastEquipment saved,
 std::uintptr_t actor,std::uintptr_t sourceSkill,std::uint64_t revision,
 const std::array<HeldParameterItem,::buffreg::RegistrationSlotCount>& parameterItems,NativeParameterProgram parameterProgram,std::shared_ptr<const NativeParameterCalls> parameterCalls,
 const std::array<HeldEventItem,::buffreg::RegistrationSlotCount>& eventItems,NativeEventProgram eventProgram,std::shared_ptr<const NativeEventCalls> eventCalls,const std::vector<HeldOriginalParameterItem>& originals,PreparedActorQualification qualification){
 NativeEquipmentAssembly result;result.saved=std::move(saved);auto& current=result.saved;
 if(actor<0x10000 || sourceSkill<0x10000 || !revision || !current.equipment.valid || !current.attributesCaptured ||
  !RegistrationSkillEnabled(current.equipment.skill) || !parameterProgram || !parameterCalls || !eventProgram || !eventCalls)return result;
 // Freeze descriptor values and their leases before any Supported callback.
 const auto parameterSources=parameterItems;auto eventSources=eventItems;const auto originalSources=originals;
 // Event modifiers and parameter consumers must share this exact owned snapshot.
 for(std::size_t i=0;i<AllSlots.size();++i)eventSources[i].actionAttributes=current.attributes[i];
 auto before=Registered(current.equipment);
 for(std::size_t i=0;i<AllSlots.size();++i)if(before[i] && ParameterSourceItem(parameterSources[i])!=eventSources[i].item){
  auto& row=current.equipment.slots[i];row.source=CastEquipmentSource::Original;row.item.reset();row.failure=CastEquipmentFailure::ReadFailed;
  row.reason="Parameter/event original source observations differ; retain this slot's original native source in every consumer.";current.equipment.allConfiguredFound=false;
 }
 ClearFallbackAttributes(current,before);
 // Only removals are allowed. At mostAllSlots.size() slots can change; preparation invokes
 // no enumeration, qualification, event, RNG or material operation.
 for(unsigned pass=0;pass<=AllSlots.size();++pass){
  before=Registered(current.equipment);
  auto event=BuildNativeEquipmentEventConsumer(current.equipment,actor,sourceSkill,revision,eventSources,eventProgram,eventCalls,qualification);
  current.equipment=std::move(event.adjusted);ClearFallbackAttributes(current,before);
  if(!event.ready)return result;
  const auto eventView=Registered(current.equipment);
  auto parameter=BuildNativeEquipmentParameterConsumer(current,actor,sourceSkill,revision,parameterSources,parameterProgram,parameterCalls,originalSources);
  current=std::move(parameter.adjusted);
  if(!parameter.ready)return result;
  if(Registered(current.equipment)==eventView){
   result.parameters=std::move(parameter.binding);result.events=std::move(event.context);result.ready=true;return result;
  }
  // Parameter fallback removed sources after event preparation. Rebuild the
  // event descriptor from that reduced view before publishing either consumer.
 }
 current.equipment.valid=false;current.equipment.problem="Native equipment preparation did not converge before calculation.";return result;
}
}
