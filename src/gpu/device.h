#pragma once
#include "backend.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdexcept>

namespace cop2::gpu {
struct Unsupported : std::runtime_error { using std::runtime_error::runtime_error; };

struct Params {
    std::uint32_t count{},paths{},bounces{},boxes{},first{},end{},has_ground{};
    float ground{},distance{},strength{};
    std::uint32_t limit_queries{},query_limit{};
};
static_assert(sizeof(Params)==48);

// Keep the loader optional, including on Windows where linking the import
// library would prevent starting a CPU job without vulkan-1.dll.
#define COP2_DEVICE_PROCS(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(CreateCommandPool) X(DestroyCommandPool) \
    X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(ResetCommandPool) \
    X(CreateDescriptorPool) X(DestroyDescriptorPool) X(CreateDescriptorSetLayout) \
    X(DestroyDescriptorSetLayout) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
    X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreateComputePipelines) X(DestroyPipeline) X(CreateBuffer) X(DestroyBuffer) \
    X(GetBufferMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindBufferMemory) \
    X(MapMemory) X(UnmapMemory) X(GetBufferDeviceAddress) X(CreateAccelerationStructureKHR) \
    X(DestroyAccelerationStructureKHR) X(GetAccelerationStructureBuildSizesKHR) \
    X(GetAccelerationStructureDeviceAddressKHR) X(CmdBuildAccelerationStructuresKHR) \
    X(CmdPipelineBarrier) X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdPushConstants) \
    X(CmdDispatch) X(QueueSubmit) X(QueueWaitIdle)

struct Device {
    void* library{};
    VkInstance instance{};
    PFN_vkDestroyInstance destroy_instance{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandPool commands{};
    VkCommandBuffer cmd{};
    VkDescriptorPool descriptors{};
    VkDescriptorSetLayout bindings{};
    VkDescriptorSet set{};
    VkPipelineLayout layout{};
    VkPipeline hsr{},lighting{};
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{};
    VkDeviceSize allocated{}, budget{};

#define COP2_PROC(name) PFN_vk##name name{};
    COP2_DEVICE_PROCS(COP2_PROC)
#undef COP2_PROC

    Device()=default;
    Device(const Device&)=delete;
    ~Device();
    void init();
    void begin();
    void submit();
    void dispatch(const Params&,bool classify);
    void barrier(VkPipelineStageFlags from,VkAccessFlags write,VkPipelineStageFlags to,VkAccessFlags read);
};

struct Buffer {
    Device& d;
    VkBuffer handle{};
    VkDeviceMemory memory{};
    VkDeviceSize size{},allocation{};
    void* data{};
    explicit Buffer(Device& d):d(d) {}
    Buffer(const Buffer&)=delete;
    ~Buffer();
    void create(VkDeviceSize bytes,VkBufferUsageFlags usage,bool mapped=true,bool readback=false);
    VkDeviceAddress address() const;
};

struct Structure {
    Device& d;
    Buffer storage;
    VkAccelerationStructureKHR handle{};
    explicit Structure(Device& d):d(d),storage(d) {}
    ~Structure();
    void build(VkAccelerationStructureGeometryKHR geometry,std::uint32_t count);
};

struct SceneBuffers {
    Device& d;
    Buffer vertices,indices,boxes,jobs,results;
    Structure bottom,top;
    explicit SceneBuffers(Device& d):d(d),vertices(d),indices(d),boxes(d),jobs(d),results(d),bottom(d),top(d) {}
    void build(std::uint32_t vertex_count,std::uint32_t triangles);
    void bind();
};
}
