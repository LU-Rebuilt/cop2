#include "device.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace cop2::gpu {
namespace {
#include "hsr.inc"
#include "lighting.inc"

void check(VkResult r,const char* operation) {
    if(r!=VK_SUCCESS) throw std::runtime_error(std::string("Vulkan ")+operation+" failed ("+std::to_string(r)+")");
}

template<class T> T proc(PFN_vkVoidFunction fn,const char* name) {
    if(!fn) throw Unsupported(std::string("Vulkan function unavailable: ")+name);
    return reinterpret_cast<T>(fn);
}

VkPipeline pipeline(Device& d,std::span<const std::uint32_t> code) {
    VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    shader.codeSize=code.size_bytes();
    shader.pCode=code.data();
    VkShaderModule module{};
    check(d.CreateShaderModule(d.device,&shader,nullptr,&module),"create shader");
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.layout=d.layout;
    info.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module=module;
    info.stage.pName="main";
    VkPipeline out{};
    auto status=d.CreateComputePipelines(d.device,VK_NULL_HANDLE,1,&info,nullptr,&out);
    d.DestroyShaderModule(d.device,module,nullptr);
    check(status,"create compute pipeline");
    return out;
}
}

void Device::init() {
#ifdef _WIN32
    auto dll=LoadLibraryExW(L"vulkan-1.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    library=dll;
    auto get=dll?reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(dll,"vkGetInstanceProcAddr")):nullptr;
#else
    library=dlopen("libvulkan.so.1",RTLD_NOW|RTLD_LOCAL);
    auto get=library?reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library,"vkGetInstanceProcAddr")):nullptr;
#endif
    if(!get) throw Unsupported("Vulkan loader not found");
#define INSTANCE(fn) proc<PFN_vk##fn>(get(instance,"vk" #fn),"vk" #fn)
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName="cop2";
    app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo=&app;
    auto init=INSTANCE(CreateInstance)(&ic,nullptr,&instance);
    if(init==VK_ERROR_INCOMPATIBLE_DRIVER || init==VK_ERROR_INITIALIZATION_FAILED)
        throw Unsupported("Vulkan 1.2 driver unavailable");
    check(init,"instance creation");
    destroy_instance=INSTANCE(DestroyInstance);
    auto enumerate=INSTANCE(EnumeratePhysicalDevices);
    std::uint32_t count=0;
    check(enumerate(instance,&count,nullptr),"enumerate adapters");
    std::vector<VkPhysicalDevice> adapters(count);
    check(enumerate(instance,&count,adapters.data()),"enumerate adapters");
    constexpr const char* required[]={VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,VK_KHR_RAY_QUERY_EXTENSION_NAME};
    VkPhysicalDevice chosen{};
    std::uint32_t family{};
    for(auto physical:adapters) {
        VkPhysicalDeviceProperties props{};
        INSTANCE(GetPhysicalDeviceProperties)(physical,&props);
        if(props.apiVersion<VK_API_VERSION_1_2 || props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU ||
           props.limits.maxPerStageDescriptorStorageBuffers<5 ||
           props.limits.maxDescriptorSetStorageBuffers<5) continue;
        auto enumerate_ext=INSTANCE(EnumerateDeviceExtensionProperties);
        check(enumerate_ext(physical,nullptr,&count,nullptr),"enumerate extensions");
        std::vector<VkExtensionProperties> extensions(count);
        check(enumerate_ext(physical,nullptr,&count,extensions.data()),"enumerate extensions");
        auto supports=[&](const char* name) {
            return std::any_of(extensions.begin(),extensions.end(),
                [&](auto& e){return std::strcmp(name,e.extensionName)==0;});
        };
        if(!std::all_of(std::begin(required),std::end(required),supports)) continue;

        VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
        VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,&rq};
        VkPhysicalDeviceBufferDeviceAddressFeatures address{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES,&as};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&address};
        INSTANCE(GetPhysicalDeviceFeatures2)(physical,&features);
        if(!features.features.shaderInt64 || !address.bufferDeviceAddress || !as.accelerationStructure || !rq.rayQuery) continue;
        auto queues=INSTANCE(GetPhysicalDeviceQueueFamilyProperties);
        queues(physical,&count,nullptr);
        std::vector<VkQueueFamilyProperties> q(count);
        queues(physical,&count,q.data());
        auto it=std::find_if(q.begin(),q.end(),[](auto& f){return (f.queueFlags&VK_QUEUE_COMPUTE_BIT)!=0;});
        if(it==q.end()) continue;
        family=static_cast<std::uint32_t>(it-q.begin());
        chosen=physical;
        if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) break;
    }
    if(!chosen)
        throw Unsupported("GPU requires Vulkan 1.2, compute, ray query, acceleration structures, buffer device address and shaderInt64");
    limits.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
    INSTANCE(GetPhysicalDeviceProperties2)(chosen,&props);
    properties=props.properties;
    INSTANCE(GetPhysicalDeviceMemoryProperties)(chosen,&memory);
    float priority=1;
    VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qc.queueFamilyIndex=family;
    qc.queueCount=1;
    qc.pQueuePriorities=&priority;
    VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    rq.rayQuery=VK_TRUE;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,&rq};
    as.accelerationStructure=VK_TRUE;
    VkPhysicalDeviceBufferDeviceAddressFeatures address{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES,&as};
    address.bufferDeviceAddress=VK_TRUE;
    VkPhysicalDeviceFeatures features{};
    features.shaderInt64=VK_TRUE;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&address};
    dc.pEnabledFeatures=&features;
    dc.queueCreateInfoCount=1;
    dc.pQueueCreateInfos=&qc;
    dc.enabledExtensionCount=std::size(required);
    dc.ppEnabledExtensionNames=required;
    check(INSTANCE(CreateDevice)(chosen,&dc,nullptr,&device),"create device");
    auto get_device=INSTANCE(GetDeviceProcAddr);
#undef INSTANCE
#define COP2_LOAD(fn) fn=proc<PFN_vk##fn>(get_device(device,"vk" #fn),"vk" #fn);
    COP2_DEVICE_PROCS(COP2_LOAD)
#undef COP2_LOAD
    GetDeviceQueue(device,family,0,&queue);
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex=family;
    check(CreateCommandPool(device,&pool,nullptr,&commands),"create command pool");
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool=commands;
    alloc.commandBufferCount=1;
    check(AllocateCommandBuffers(device,&alloc,&cmd),"allocate command buffer");

    std::array<VkDescriptorSetLayoutBinding,6> slots{};
    for(unsigned i=0;i<slots.size();++i) {
        auto type=i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        slots[i]={i,type,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    }
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount=slots.size();
    sl.pBindings=slots.data();
    check(CreateDescriptorSetLayout(device,&sl,nullptr,&bindings),"create set layout");
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Params)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount=1;
    pl.pSetLayouts=&bindings;
    pl.pushConstantRangeCount=1;
    pl.pPushConstantRanges=&range;
    check(CreatePipelineLayout(device,&pl,nullptr,&layout),"create pipeline layout");
    hsr=pipeline(*this,hsr_code);
    lighting=pipeline(*this,lighting_code);
    VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,5}};
    VkDescriptorPoolCreateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    ds.maxSets=1;
    ds.poolSizeCount=std::size(sizes);
    ds.pPoolSizes=sizes;
    check(CreateDescriptorPool(device,&ds,nullptr,&descriptors),"create descriptor pool");
    VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    da.descriptorPool=descriptors;
    da.descriptorSetCount=1;
    da.pSetLayouts=&bindings;
    check(AllocateDescriptorSets(device,&da,&set),"allocate descriptor set");
}

Device::~Device() {
    // Every submission has already finished before any resource is released.
    if(descriptors) DestroyDescriptorPool(device,descriptors,nullptr);
    if(hsr) DestroyPipeline(device,hsr,nullptr);
    if(lighting) DestroyPipeline(device,lighting,nullptr);
    if(layout) DestroyPipelineLayout(device,layout,nullptr);
    if(bindings) DestroyDescriptorSetLayout(device,bindings,nullptr);
    if(commands) DestroyCommandPool(device,commands,nullptr);
    if(device && DestroyDevice) DestroyDevice(device,nullptr);
    if(instance && destroy_instance) destroy_instance(instance,nullptr);
#ifdef _WIN32
    if(library) FreeLibrary(static_cast<HMODULE>(library));
#else
    if(library) dlclose(library);
#endif
}

void Device::begin() {
    check(ResetCommandPool(device,commands,0),"reset commands");
    VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    info.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(BeginCommandBuffer(cmd,&info),"begin commands");
}

void Device::submit() {
    check(EndCommandBuffer(cmd),"end commands");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&cmd;
    check(QueueSubmit(queue,1,&submit,VK_NULL_HANDLE),"submit");
    check(QueueWaitIdle(queue),"wait for compute queue");
}

void Device::barrier(VkPipelineStageFlags from,VkAccessFlags write,VkPipelineStageFlags to,VkAccessFlags read) {
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=write;
    barrier.dstAccessMask=read;
    CmdPipelineBarrier(cmd,from,to,0,1,&barrier,0,nullptr,0,nullptr);
}

void Device::dispatch(const Params& params,bool classify) {
    begin();
    auto stage=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,classify?hsr:lighting);
    CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
    CmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(params),&params);
    CmdDispatch(cmd,classify?params.count:(params.count+31)/32,1,1);
    barrier(stage,VK_ACCESS_SHADER_WRITE_BIT,stage|VK_PIPELINE_STAGE_HOST_BIT,
            VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_HOST_READ_BIT);
    submit();
}

Buffer::~Buffer() {
    if(data) d.UnmapMemory(d.device,memory);
    if(handle) d.DestroyBuffer(d.device,handle,nullptr);
    if(memory) {
        d.FreeMemory(d.device,memory,nullptr);
        d.allocated-=allocation;
    }
}

void Buffer::create(VkDeviceSize bytes,VkBufferUsageFlags usage,bool mapped,bool readback) {
    size=std::max<VkDeviceSize>(bytes,16);
    if((usage&VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) && size>d.properties.limits.maxStorageBufferRange)
        throw std::runtime_error("GPU storage buffer range exceeded");
    VkBufferCreateInfo create{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    create.size=size;
    create.usage=usage;
    check(d.CreateBuffer(d.device,&create,nullptr,&handle),"create buffer");
    VkMemoryRequirements req{};
    d.GetBufferMemoryRequirements(d.device,handle,&req);
    if(d.budget && req.size>d.budget-d.allocated)
        throw std::runtime_error("GPU memory budget exceeded");
    auto required=mapped?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT:
                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    auto prefer=readback?VK_MEMORY_PROPERTY_HOST_CACHED_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    if(usage&VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
        flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&flags};
    alloc.allocationSize=req.size;
    // Prefer coherent BAR uploads on discrete cards, but also try regular
    // coherent host memory if the aperture is too small for this model.
    for(bool preferred:{true,false}) {
        for(unsigned i=0;i<d.memory.memoryTypeCount;++i) {
            auto type=d.memory.memoryTypes[i];
            if(!(req.memoryTypeBits&(1u<<i)) || (type.propertyFlags&required)!=required ||
               bool(type.propertyFlags&prefer)!=preferred || d.memory.memoryHeaps[type.heapIndex].size<req.size) continue;
            alloc.memoryTypeIndex=i;
            VkDeviceMemory candidate{};
            auto status=d.AllocateMemory(d.device,&alloc,nullptr,&candidate);
            if(status==VK_ERROR_OUT_OF_DEVICE_MEMORY) continue;
            check(status,"allocate memory");
            memory=candidate;
            break;
        }
        if(memory) break;
    }
    if(!memory) throw std::runtime_error("GPU memory capacity or compatible memory type unavailable");
    allocation=req.size;
    d.allocated+=allocation;
    check(d.BindBufferMemory(d.device,handle,memory,0),"bind buffer");
    if(mapped) check(d.MapMemory(d.device,memory,0,size,0,&data),"map buffer");
}

VkDeviceAddress Buffer::address() const {
    VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    info.buffer=handle;
    return d.GetBufferDeviceAddress(d.device,&info);
}

Structure::~Structure() {
    if(handle) d.DestroyAccelerationStructureKHR(d.device,handle,nullptr);
}

void Structure::build(VkAccelerationStructureGeometryKHR geometry,std::uint32_t count) {
    bool top=geometry.geometryType==VK_GEOMETRY_TYPE_INSTANCES_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    build.type=top?VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR:VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    build.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    build.geometryCount=1;
    build.pGeometries=&geometry;
    VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    d.GetAccelerationStructureBuildSizesKHR(d.device,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&build,&count,&sizes);
    storage.create(sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR|
                   VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,false);
    VkAccelerationStructureCreateInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    info.buffer=storage.handle;
    info.type=build.type;
    info.size=sizes.accelerationStructureSize;
    check(d.CreateAccelerationStructureKHR(d.device,&info,nullptr,&handle),"create acceleration structure");
    Buffer scratch(d);
    auto pad=VkDeviceSize(d.limits.minAccelerationStructureScratchOffsetAlignment)-1;
    scratch.create(sizes.buildScratchSize+pad,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,false);
    build.scratchData.deviceAddress=(scratch.address()+pad)&~pad;
    build.dstAccelerationStructure=handle;
    VkAccelerationStructureBuildRangeInfoKHR range{count};
    const auto* ranges=&range;
    d.begin();
    d.CmdBuildAccelerationStructuresKHR(d.cmd,1,&build,&ranges);
    d.barrier(VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
              VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
              VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    d.submit();
}

void SceneBuffers::build(std::uint32_t vertex_count,std::uint32_t triangles) {
    VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    geometry.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    geometry.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;
    auto& tri=geometry.geometry.triangles;
    tri.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    tri.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;
    tri.vertexData.deviceAddress=vertices.address();
    tri.vertexStride=32;
    tri.maxVertex=vertex_count?vertex_count-1:0;
    tri.indexType=VK_INDEX_TYPE_UINT32;
    tri.indexData.deviceAddress=indices.address();
    VkAccelerationStructureInstanceKHR instance{};
    if(triangles) {
        bottom.build(geometry,triangles);
        VkAccelerationStructureDeviceAddressInfoKHR addr{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        addr.accelerationStructure=bottom.handle;
        instance.accelerationStructureReference=d.GetAccelerationStructureDeviceAddressKHR(d.device,&addr);
        instance.transform.matrix[0][0]=instance.transform.matrix[1][1]=instance.transform.matrix[2][2]=1;
        instance.mask=255;
    }
    Buffer instances(d);
    instances.create(sizeof(instance),VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|
                     VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
    std::memcpy(instances.data,&instance,sizeof(instance));
    VkAccelerationStructureGeometryKHR root{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    root.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;
    root.geometry.instances.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    root.geometry.instances.data.deviceAddress=instances.address();
    top.build(root,triangles?1:0);
}

void SceneBuffers::bind() {
    VkWriteDescriptorSetAccelerationStructureKHR as{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
    as.accelerationStructureCount=1;
    as.pAccelerationStructures=&top.handle;
    VkDescriptorBufferInfo info[]={{vertices.handle,0,vertices.size},{indices.handle,0,indices.size},
        {boxes.handle,0,boxes.size},{jobs.handle,0,jobs.size},{results.handle,0,results.size}};
    VkWriteDescriptorSet writes[6]{};
    for(unsigned i=0;i<6;++i) {
        auto& w=writes[i];
        w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet=d.set;
        w.dstBinding=i;
        w.descriptorCount=1;
        w.descriptorType=i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        if(i) w.pBufferInfo=&info[i-1];
        else w.pNext=&as;
    }
    d.UpdateDescriptorSets(d.device,6,writes,0,nullptr);
}
}
