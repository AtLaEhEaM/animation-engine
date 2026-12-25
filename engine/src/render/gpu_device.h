#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include <blend2d/blend2d.h>

namespace ae {

struct GpuFrame;

// The GPU stopped working. Frames drawn so far must not be mixed with frames of the other backend.
struct GpuError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A graphics card, through SDL's GPU interface: Direct3D 12 or Vulkan. Open and close it on the main
// thread; draw from any.
class GpuDevice {
public:
    // Null, with the reason in `why_not`, if there is none. Drivers that only imitate a GPU on the CPU are
    // slower than Blend2D, so they count only if `allow_software` is set.
    static std::shared_ptr<GpuDevice> open(bool allow_software, std::string& why_not);
    ~GpuDevice();
    GpuDevice(const GpuDevice&) = delete;
    GpuDevice& operator=(const GpuDevice&) = delete;

    const std::string& name() const { return name_; }            // Such as "NVIDIA GeForce RTX 3060".
    const std::string& interface_name() const { return api_; }  // "direct3d12" or "vulkan".
    const std::string& driver() const { return driver_; }        // The version, if known.
    bool software() const { return software_; }

private:
    friend class GpuSession;
    struct State;
    GpuDevice();
    std::unique_ptr<State> state_;
    std::string name_;
    std::string api_;
    std::string driver_;
    bool software_ = false;
};

// Keep one at the start of every thread other than the main one that may draw. SDL remembers things for each thread,
// and gives that memory back only when told that the thread ends.
struct GraphicsThread {
    GraphicsThread() = default;
    ~GraphicsThread();
    GraphicsThread(const GraphicsThread&) = delete;
    GraphicsThread& operator=(const GraphicsThread&) = delete;
};

// One project's use of the GPU. Holds the project's artwork in graphics memory.
class GpuSession {
public:
    explicit GpuSession(std::shared_ptr<GpuDevice> device) : device_(std::move(device)) {}
    ~GpuSession();
    GpuSession(const GpuSession&) = delete;
    GpuSession& operator=(const GpuSession&) = delete;

    // Opaque 32-bit BGRX. Throws GpuError.
    BLImage draw(const GpuFrame& frame);
    const GpuDevice& device() const { return *device_; }

private:
    std::shared_ptr<GpuDevice> device_;
    std::mutex mutex_;
    std::map<const BLImage*, void*> textures_;
};

}  // namespace ae
