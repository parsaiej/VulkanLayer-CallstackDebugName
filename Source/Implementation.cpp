#include <vulkan/utility/vk_dispatch_table.h>
#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

#include <assert.h>
#include <string.h>

#include <map>
#include <mutex>

#define BACKWARD_HAS_BFD       0
#define BACKWARD_HAS_DW        0
#define BACKWARD_HAS_DW        0
#define BACKWARD_HAS_BACKTRACE 0

#include <backward.hpp>
using namespace backward;

// single global lock, for simplicity
std::mutex                          global_lock;
typedef std::lock_guard<std::mutex> scoped_lock;

#if defined(WIN32)
#define VK_LAYER_EXPORT extern "C" __declspec(dllexport)
#else
#define VK_LAYER_EXPORT extern "C"
#endif

template <typename DispatchableType>
void* GetKey(DispatchableType inst)
{
    return *(void**)inst;
}

std::map<void*, VkuInstanceDispatchTable> sDispatchTableInstance;
std::map<void*, VkuDeviceDispatchTable>   sDispatchTableDevice;

#include <Windows.h>

VK_LAYER_EXPORT VkResult VKAPI_CALL CreateInstance(const VkInstanceCreateInfo*  pCreateInfo,
                                                   const VkAllocationCallbacks* pAllocator,
                                                   VkInstance*                  pInstance)
{

    VkLayerInstanceCreateInfo* layerCreateInfo = (VkLayerInstanceCreateInfo*)pCreateInfo->pNext;

    // step through the chain of pNext until we get to the link info
    while (layerCreateInfo &&
           (layerCreateInfo->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO || layerCreateInfo->function != VK_LAYER_LINK_INFO))
    {
        layerCreateInfo = (VkLayerInstanceCreateInfo*)layerCreateInfo->pNext;
    }

    if (layerCreateInfo == NULL)
    {
        // No loader instance create info
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    PFN_vkGetInstanceProcAddr gpa = layerCreateInfo->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    // move chain on for next layer
    layerCreateInfo->u.pLayerInfo = layerCreateInfo->u.pLayerInfo->pNext;

    PFN_vkCreateInstance createFunc = (PFN_vkCreateInstance)gpa(VK_NULL_HANDLE, "vkCreateInstance");

    VkResult ret = createFunc(pCreateInfo, pAllocator, pInstance);

    // fetch our own dispatch table for the functions we need, into the next layer
    VkuInstanceDispatchTable dispatchTable;
    dispatchTable.GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)gpa(*pInstance, "vkGetInstanceProcAddr");
    dispatchTable.DestroyInstance     = (PFN_vkDestroyInstance)gpa(*pInstance, "vkDestroyInstance");
    dispatchTable.EnumerateDeviceExtensionProperties =
        (PFN_vkEnumerateDeviceExtensionProperties)gpa(*pInstance, "vkEnumerateDeviceExtensionProperties");

    // store the table by key
    {
        scoped_lock l(global_lock);
        sDispatchTableInstance[GetKey(*pInstance)] = dispatchTable;
    }

    return VK_SUCCESS;
}

VK_LAYER_EXPORT void VKAPI_CALL DestroyInstance(VkInstance instance, const VkAllocationCallbacks* pAllocator)
{
    scoped_lock l(global_lock);
    sDispatchTableInstance.erase(GetKey(instance));
}

VK_LAYER_EXPORT VkResult VKAPI_CALL CreateDevice(VkPhysicalDevice             physicalDevice,
                                                 const VkDeviceCreateInfo*    pCreateInfo,
                                                 const VkAllocationCallbacks* pAllocator,
                                                 VkDevice*                    pDevice)
{
    VkLayerDeviceCreateInfo* layerCreateInfo = (VkLayerDeviceCreateInfo*)pCreateInfo->pNext;

    // step through the chain of pNext until we get to the link info
    while (layerCreateInfo &&
           (layerCreateInfo->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO || layerCreateInfo->function != VK_LAYER_LINK_INFO))
    {
        layerCreateInfo = (VkLayerDeviceCreateInfo*)layerCreateInfo->pNext;
    }

    if (layerCreateInfo == NULL)
    {
        // No loader instance create info
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    PFN_vkGetInstanceProcAddr gipa = layerCreateInfo->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr   gdpa = layerCreateInfo->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    // move chain on for next layer
    layerCreateInfo->u.pLayerInfo = layerCreateInfo->u.pLayerInfo->pNext;

    PFN_vkCreateDevice createFunc = (PFN_vkCreateDevice)gipa(VK_NULL_HANDLE, "vkCreateDevice");

    VkResult ret = createFunc(physicalDevice, pCreateInfo, pAllocator, pDevice);

    // fetch our own dispatch table for the functions we need, into the next layer
    VkuDeviceDispatchTable dispatchTable;
    dispatchTable.GetDeviceProcAddr          = (PFN_vkGetDeviceProcAddr)gdpa(*pDevice, "vkGetDeviceProcAddr");
    dispatchTable.DestroyDevice              = (PFN_vkDestroyDevice)gdpa(*pDevice, "vkDestroyDevice");
    dispatchTable.CreateBuffer               = (PFN_vkCreateBuffer)gdpa(*pDevice, "vkCreateBuffer");
    dispatchTable.CreateImage                = (PFN_vkCreateImage)gdpa(*pDevice, "vkCreateImage");
    dispatchTable.SetDebugUtilsObjectNameEXT = (PFN_vkSetDebugUtilsObjectNameEXT)gdpa(*pDevice, "vkSetDebugUtilsObjectNameEXT");

    // store the table by key
    {
        scoped_lock l(global_lock);
        sDispatchTableDevice[GetKey(*pDevice)] = dispatchTable;
    }

    return VK_SUCCESS;
}

VK_LAYER_EXPORT void VKAPI_CALL DestroyDevice(VkDevice device, const VkAllocationCallbacks* pAllocator)
{
    sDispatchTableDevice[GetKey(device)].DestroyDevice(device, pAllocator);

    scoped_lock l(global_lock);
    sDispatchTableDevice.erase(GetKey(device));
}

// --------------------------------

#include <deque>

static void InsertBacktrace(VkDevice device, VkObjectType objectType, uint64_t objectHandle)
{
    scoped_lock l(global_lock);

    std::stringstream ss;

    StackTrace st;
    st.load_here(16);

    ss << std::endl;

#if 0
        Printer p;
        p.print(st, ss);
#else
    TraceResolver tr;
    tr.load_stacktrace(st);
    for (size_t i = 0; i < st.size(); ++i)
    {
        ResolvedTrace trace = tr.resolve(st[i]);
        ss << "#" << i << " " << trace.object_filename << " " << trace.object_function << " [" << trace.addr << "]" << std::endl;
    }
#endif

    static std::deque<std::string> debugLabels;
    debugLabels.push_back(ss.str());

    VkDebugUtilsObjectNameInfoEXT nameInfo {};
    nameInfo.sType        = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    nameInfo.objectType   = objectType;
    nameInfo.objectHandle = objectHandle;
    nameInfo.pObjectName  = debugLabels.back().c_str(); // <- pick your name here

    sDispatchTableDevice[GetKey(device)].SetDebugUtilsObjectNameEXT(device, &nameInfo);
}

VK_LAYER_EXPORT VkResult CreateBuffer(VkDevice                     device,
                                      const VkBufferCreateInfo*    pCreateInfo,
                                      const VkAllocationCallbacks* pAllocator,
                                      VkBuffer*                    pBuffer)
{
    VkResult res = sDispatchTableDevice[GetKey(device)].CreateBuffer(device, pCreateInfo, pAllocator, pBuffer);

    if (res == VK_SUCCESS)
        InsertBacktrace(device, VK_OBJECT_TYPE_BUFFER, reinterpret_cast<uint64_t>(*pBuffer));

    return res;
}

VK_LAYER_EXPORT VkResult CreateImage(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage)
{
    VkResult res = sDispatchTableDevice[GetKey(device)].CreateImage(device, pCreateInfo, pAllocator, pImage);

    if (res == VK_SUCCESS)
        InsertBacktrace(device, VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(*pImage));

    return res;
}

///////////////////////////////////////////////////////////////////////////////////////////
// GetProcAddr functions, entry points of the layer

#define GETPROCADDR(func)           \
    if (!strcmp(pName, "vk" #func)) \
        return (PFN_vkVoidFunction) & func;

VK_LAYER_EXPORT PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr(VkDevice device, const char* pName)
{
    // device chain functions we intercept
    GETPROCADDR(GetDeviceProcAddr);
    GETPROCADDR(CreateDevice);
    GETPROCADDR(DestroyDevice);
    GETPROCADDR(CreateBuffer);
    GETPROCADDR(CreateImage);

    {
        scoped_lock l(global_lock);
        return sDispatchTableDevice[GetKey(device)].GetDeviceProcAddr(device, pName);
    }
}

VK_LAYER_EXPORT PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr(VkInstance instance, const char* pName)
{
    // instance chain functions we intercept
    GETPROCADDR(GetInstanceProcAddr);
    GETPROCADDR(CreateInstance);
    GETPROCADDR(DestroyInstance);

    // device chain functions we intercept
    GETPROCADDR(GetDeviceProcAddr);
    GETPROCADDR(CreateDevice);
    GETPROCADDR(DestroyDevice);
    GETPROCADDR(CreateBuffer);
    GETPROCADDR(CreateImage);

    {
        scoped_lock l(global_lock);
        return sDispatchTableInstance[GetKey(instance)].GetInstanceProcAddr(instance, pName);
    }
}
