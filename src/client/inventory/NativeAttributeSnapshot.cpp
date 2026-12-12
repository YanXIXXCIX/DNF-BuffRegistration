#include "NativeAttributeSnapshot.h"
#include <atomic>
#include <malloc.h>
#include <new>
#include <thread>
namespace buffreg::client::inventory {
struct NativeAttributeSnapshotter::State {
    struct Block {void* memory=nullptr;Block* next=nullptr;};
    const std::thread::id owner=std::this_thread::get_id();
    const std::shared_ptr<NativeAttributeOps> ops;
    unsigned activeOperations=0;
    struct Operation {State& state;explicit Operation(State& value):state(value){++state.activeOperations;}~Operation(){--state.activeOperations;}};
    std::atomic<Block*> retiredHead{nullptr};Block* quarantineHead=nullptr;
    std::atomic<std::size_t> live{0},retired{0},quarantined{0};
    std::atomic<bool> closed{false},disabled{false};
    explicit State(std::shared_ptr<NativeAttributeOps> value):ops(std::move(value)){if(!ops)disabled=true;}
    bool OnOwner()const noexcept{return std::this_thread::get_id()==owner;}
    void Retire(Block* block)noexcept {
        ++retired;auto head=retiredHead.load(std::memory_order_acquire);
        do {block->next=head;}while(!retiredHead.compare_exchange_weak(head,block,std::memory_order_release,std::memory_order_acquire));
        --live;
    }
    void Quarantine(Block* block)noexcept {
        disabled=true;block->next=quarantineHead;quarantineHead=block;++quarantined;
    }
    AttributeCall Construct(Block* block)noexcept {
        try{return ops->Construct(reinterpret_cast<std::uintptr_t>(block->memory));}catch(...){return AttributeCall::CppFailure;}
    }
    AttributeCall Copy(Block* block,std::uintptr_t source,CopyKind kind,std::uintptr_t item,unsigned tag)noexcept {
        const auto target=reinterpret_cast<std::uintptr_t>(block->memory);
        try{
            if(kind==CopyKind::ModeAdjusted)return ops->CopyModeAdjusted(target,source,item,tag);
            if(kind==CopyKind::LevelRows)return ops->CopyLevelRows(target,source);
            const auto copied=ops->Copy(target,source);
            return copied==AttributeCall::Ok && kind==CopyKind::WithoutEventSkillRows?ops->ClearEventSkillRows(target):copied;
        }catch(...){return AttributeCall::CppFailure;}
    }
    bool Destroy(Block* block)noexcept {
        AttributeCall code=AttributeCall::CppFailure;
        try{code=ops->Destroy(reinterpret_cast<std::uintptr_t>(block->memory));}catch(...){}
        if(code!=AttributeCall::Ok){Quarantine(block);return false;}
        _aligned_free(block->memory);delete block;return true;
    }
    bool Collect()noexcept {
        if(!OnOwner())return false;
        Operation operation(*this);
        auto list=retiredHead.exchange(nullptr,std::memory_order_acq_rel);
        while(list){auto block=list;list=list->next;--retired;Destroy(block);}
        return !disabled.load();
    }
    // No destructor invokes native code. The host must retain the owner until
    // Stop succeeds; a violated shutdown contract or quarantined native fault
    // conservatively retains native memory rather than releasing it unsafely.
};
NativeAttributeSnapshotter::NativeAttributeSnapshotter(std::shared_ptr<NativeAttributeOps> ops):state_(std::make_shared<State>(std::move(ops))){}
NativeAttributeSnapshotter::~NativeAttributeSnapshotter(){if(!Stop()){state_->disabled=true;state_->closed=true;}}
AttributeCapture NativeAttributeSnapshotter::Capture(std::uintptr_t source){return Make(source,CopyKind::Attribute);}
AttributeCapture NativeAttributeSnapshotter::CaptureWithoutEventSkillRows(std::uintptr_t source){return Make(source,CopyKind::WithoutEventSkillRows);}
AttributeCapture NativeAttributeSnapshotter::CreateDefault(){return Make(0,CopyKind::Default);}
AttributeCapture NativeAttributeSnapshotter::CaptureLevelRows(std::uintptr_t source){return Make(source,CopyKind::LevelRows);}
AttributeCapture NativeAttributeSnapshotter::CaptureModeAdjusted(std::uintptr_t source,std::uintptr_t item,unsigned tag){return Make(source,CopyKind::ModeAdjusted,item,tag);}
AttributeCapture NativeAttributeSnapshotter::Make(std::uintptr_t source,CopyKind kind,std::uintptr_t item,unsigned tag) {
    auto& state=*state_;
    if(!state.OnOwner())return {AttributeCaptureCode::WrongThread,{}};
    if(state.closed)return {AttributeCaptureCode::Closed,{}};
    if(state.disabled)return {AttributeCaptureCode::Disabled,{}};
    if((!source && kind!=CopyKind::Default) || (kind==CopyKind::ModeAdjusted && (!item || tag>0xffff)))return {AttributeCaptureCode::InvalidSource,{}};
    State::Operation operation(state);
    if(!state.Collect())return {AttributeCaptureCode::Disabled,{}};
    auto memory=_aligned_malloc(NativeAttributeBytes,16);
    if(!memory)return {AttributeCaptureCode::OutOfMemory,{}};
    auto block=new(std::nothrow) State::Block{memory};
    if(!block){_aligned_free(memory);return {AttributeCaptureCode::OutOfMemory,{}};}
    const auto construct=state.Construct(block);
    if(construct==AttributeCall::NativeFault){state.Quarantine(block);return {AttributeCaptureCode::NativeFault,{}};}
    if(construct!=AttributeCall::Ok){_aligned_free(memory);delete block;return {AttributeCaptureCode::ConstructionFailed,{}};}
    const auto copy=kind==CopyKind::Default?AttributeCall::Ok:state.Copy(block,source,kind,item,tag);
    if(copy==AttributeCall::NativeFault){state.Quarantine(block);return {AttributeCaptureCode::NativeFault,{}};}
    if(copy!=AttributeCall::Ok){const bool cleaned=state.Destroy(block);return {cleaned?(copy==AttributeCall::UnsupportedSource?AttributeCaptureCode::UnsupportedOwnership:AttributeCaptureCode::CopyFailed):AttributeCaptureCode::NativeFault,{}};}
    ++state.live;
    try {
        auto owner=state_;
        std::shared_ptr<const void> lease(memory,[owner,block](const void*)noexcept{owner->Retire(block);});
        return {AttributeCaptureCode::Ready,{reinterpret_cast<std::uintptr_t>(memory),std::move(lease)}};
    } catch(const std::bad_alloc&) {
        // shared_ptr invokes its supplied deleter when control-block allocation
        // fails; that queued this block and decremented live exactly once.
        state.Collect();return {AttributeCaptureCode::OutOfMemory,{}};
    }
}
bool NativeAttributeSnapshotter::Collect()noexcept{return state_->Collect();}
bool NativeAttributeSnapshotter::Stop()noexcept {
    auto& state=*state_;
    if(!state.OnOwner() || state.live.load()!=0 || state.activeOperations)return false;
    if(!state.Collect())return false;
    state.closed=true;return true;
}
AttributeSnapshotDiagnostic NativeAttributeSnapshotter::Diagnostic()const noexcept {
    const auto& state=*state_;return {state.live.load(),state.retired.load(),state.quarantined.load(),state.closed.load(),state.disabled.load()};
}
}
