#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
namespace buffreg::client::inventory {
constexpr std::size_t NativeAttributeBytes=0x950;
enum class AttributeCall { Ok, CppFailure, NativeFault, UnsupportedSource };
class NativeAttributeOps {
public:
    virtual ~NativeAttributeOps()=default;
    virtual AttributeCall Construct(std::uintptr_t)=0;
    virtual AttributeCall Copy(std::uintptr_t target,std::uintptr_t source)=0;
    // Copy a live native20B vector into the empty target attribute568 list.
    // Clears only the copied 44C event skill-data vector; never the source.
    virtual AttributeCall ClearEventSkillRows(std::uintptr_t){return AttributeCall::UnsupportedSource;}
    virtual AttributeCall CopyLevelRows(std::uintptr_t,std::uintptr_t){return AttributeCall::UnsupportedSource;}
    virtual AttributeCall CopyModeAdjusted(std::uintptr_t,std::uintptr_t,std::uintptr_t,unsigned){return AttributeCall::UnsupportedSource;}
    virtual AttributeCall Destroy(std::uintptr_t)=0;
};
enum class AttributeCaptureCode { Ready, InvalidSource, WrongThread, Closed, Disabled, OutOfMemory, ConstructionFailed, CopyFailed, UnsupportedOwnership, NativeFault };
struct NativeAttributeSnapshot {
    std::uintptr_t address=0;
    std::shared_ptr<const void> lease;
    explicit operator bool() const noexcept {return address && static_cast<bool>(lease);}
};
struct AttributeCapture {AttributeCaptureCode code=AttributeCaptureCode::Disabled;NativeAttributeSnapshot snapshot;};
struct AttributeSnapshotDiagnostic {std::size_t live=0,retired=0,quarantined=0;bool closed=false,disabled=false;};
// Owner stays on the native thread until Stop succeeds. Leases may be released
// on other threads: no native call occurs there. Collect executes native cleanup.
class NativeAttributeSnapshotter {
public:
    explicit NativeAttributeSnapshotter(std::shared_ptr<NativeAttributeOps>);
    ~NativeAttributeSnapshotter();
    NativeAttributeSnapshotter(const NativeAttributeSnapshotter&)=delete;
    NativeAttributeSnapshotter& operator=(const NativeAttributeSnapshotter&)=delete;
    AttributeCapture Capture(std::uintptr_t source);
    AttributeCapture CreateDefault();
    AttributeCapture CaptureWithoutEventSkillRows(std::uintptr_t source);
    // Successful snapshot owns the captured rows at address+568. Publish as Rows,
    // not Attribute: only this list represents the temporary source stage.
    AttributeCapture CaptureLevelRows(std::uintptr_t sourceVector);
    // Copies first, applies original mode adjustment before publishing ownership.
    AttributeCapture CaptureModeAdjusted(std::uintptr_t source,std::uintptr_t item,unsigned tag);
    bool Collect() noexcept;
    bool Stop() noexcept;
    AttributeSnapshotDiagnostic Diagnostic() const noexcept;
private:
    enum class CopyKind {Attribute,Default,LevelRows,ModeAdjusted,WithoutEventSkillRows};
    AttributeCapture Make(std::uintptr_t source,CopyKind,std::uintptr_t item=0,unsigned tag=0);
struct State;std::shared_ptr<State> state_;
};
// Signature validation only; no constructor/copy/destructor call until Capture.
std::shared_ptr<NativeAttributeOps> OpenNativeAttributeOps();
}
