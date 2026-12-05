/*
 * Prueba de concepto (lado Ubuntu, Vulkan/Turnip): recibe de ahb_srv el dma-buf de un AHardwareBuffer, lo importa
 * como VkImage lineal (VK_EXT_external_memory_dma_buf + VK_EXT_image_drm_format_modifier) y la GPU dibuja en él:
 * borra a azul y copia un degradado en x 50..305, y 100..199. Luego avisa a ahb_srv, que lo comprueba con la CPU.
 *
 * Compilar en Ubuntu: gcc -O2 -o vk_cliente vk_cliente.c -lvulkan
 * Ejecutar con la GPU: gpu ./vk_cliente   (con ahb_srv ya esperando)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define OK(x) do { VkResult r_ = (x); if (r_) { printf("ERROR %d en %s\n", r_, #x); return falla(s); } } while (0)

struct info { uint32_t w, h, stride_bytes, fds; };
static int falla(int s) { if (s >= 0) write(s, "0", 1); return 1; }

static int recibe(int s, struct info *inf, int *fd) {
    char ctl[CMSG_SPACE(sizeof(int))];
    struct iovec io = { inf, sizeof *inf };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
    if (recvmsg(s, &m, 0) != sizeof *inf) return -1;
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    if (!c || c->cmsg_type != SCM_RIGHTS) return -1;
    memcpy(fd, CMSG_DATA(c), sizeof *fd);
    return 0;
}

int main(void) {
    int s = socket(AF_UNIX, SOCK_STREAM, 0), fd;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char nombre[] = "\0ahb-poc";
    memcpy(a.sun_path, nombre, sizeof nombre - 1);
    if (connect(s, (struct sockaddr *)&a, sizeof(sa_family_t) + sizeof nombre - 1)) { puts("ERROR: connect"); return 1; }
    struct info inf;
    if (recibe(s, &inf, &fd)) { puts("ERROR: no llegó el dma-buf"); return falla(s); }
    off_t tam = lseek(fd, 0, SEEK_END);
    printf("recibido dma-buf %ux%u, stride %u bytes, %lld bytes\n", inf.w, inf.h, inf.stride_bytes, (long long)tam);

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst; OK(vkCreateInstance(&ici, NULL, &inst));
    uint32_t n = 1; VkPhysicalDevice pd; vkEnumeratePhysicalDevices(inst, &n, &pd);
    if (!n) { puts("ERROR: sin GPU Vulkan"); return falla(s); }
    VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp);
    printf("GPU: %s\n", pp.deviceName);

    const char *ext[] = { "VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf", "VK_EXT_image_drm_format_modifier" };
    float prio = 1;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                               .enabledExtensionCount = 3, .ppEnabledExtensionNames = ext };
    VkDevice dev; OK(vkCreateDevice(pd, &dci, NULL, &dev));
    VkQueue q; vkGetDeviceQueue(dev, 0, 0, &q);

    /* Imagen lineal sobre la memoria del AHardwareBuffer */
    VkSubresourceLayout plano = { .offset = 0, .rowPitch = inf.stride_bytes };
    VkImageDrmFormatModifierExplicitCreateInfoEXT mod = { VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT,
        .drmFormatModifier = 0 /* DRM_FORMAT_MOD_LINEAR */, .drmFormatModifierPlaneCount = 1, .pPlaneLayouts = &plano };
    VkExternalMemoryImageCreateInfo ext_img = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .pNext = &mod,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT };
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &ext_img, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { inf.w, inf.h, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
    VkImage img; OK(vkCreateImage(dev, &ii, NULL, &img));
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, img, &mr);
    PFN_vkGetMemoryFdPropertiesKHR fdprop = (void *)vkGetDeviceProcAddr(dev, "vkGetMemoryFdPropertiesKHR");
    VkMemoryFdPropertiesKHR mfp = { VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR };
    OK(fdprop(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, fd, &mfp));
    uint32_t bits = mr.memoryTypeBits & mfp.memoryTypeBits, tipo = 0;
    while (tipo < 32 && !(bits & (1u << tipo))) tipo++;
    printf("imagen necesita %llu bytes; tipos de memoria imagen 0x%x, dma-buf 0x%x\n",
           (unsigned long long)mr.size, mr.memoryTypeBits, mfp.memoryTypeBits);
    if (tipo == 32) { puts("ERROR: ningún tipo de memoria compatible"); return falla(s); }
    VkMemoryDedicatedAllocateInfo ded = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = img };
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, .pNext = &ded,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, .fd = fd };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = mr.size, .memoryTypeIndex = tipo };
    VkDeviceMemory mem; OK(vkAllocateMemory(dev, &mai, NULL, &mem));
    OK(vkBindImageMemory(dev, img, mem, 0));

    /* Degradado en un búfer de origen visible para la CPU */
    const uint32_t gw = 256, gh = 100;
    VkBufferCreateInfo bci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = gw * gh * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    VkBuffer buf; OK(vkCreateBuffer(dev, &bci, NULL, &buf));
    VkMemoryRequirements br; vkGetBufferMemoryRequirements(dev, buf, &br);
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t bt = 0;
    while (bt < mp.memoryTypeCount && !((br.memoryTypeBits & (1u << bt)) &&
           (mp.memoryTypes[bt].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
           (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) bt++;
    VkMemoryAllocateInfo bai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = br.size, .memoryTypeIndex = bt };
    VkDeviceMemory bmem; OK(vkAllocateMemory(dev, &bai, NULL, &bmem));
    OK(vkBindBufferMemory(dev, buf, bmem, 0));
    uint8_t *p; OK(vkMapMemory(dev, bmem, 0, VK_WHOLE_SIZE, 0, (void **)&p));
    for (uint32_t y = 0; y < gh; y++)
        for (uint32_t x = 0; x < gw; x++) {
            uint8_t *o = p + (y * gw + x) * 4;
            o[0] = (50 + x) & 255; o[1] = (100 + y) & 255; o[2] = 128; o[3] = 255;
        }

    VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool pool; OK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb; OK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    vkBeginCommandBuffer(cb, &cbi);
    VkImageSubresourceRange rango = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageMemoryBarrier b1 = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img, .subresourceRange = rango };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
    VkClearColorValue azul = { .float32 = { 0, 0, 1, 1 } };
    vkCmdClearColorImage(cb, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &azul, 1, &rango);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkBufferImageCopy reg = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageOffset = { 50, 100, 0 },
                              .imageExtent = { gw, gh, 1 } };
    vkCmdCopyBufferToImage(cb, buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    VkImageMemoryBarrier b2 = b1;
    b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
    b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    vkEndCommandBuffer(cb);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; OK(vkCreateFence(dev, &fci, NULL, &f));
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    OK(vkQueueSubmit(q, 1, &si, f));
    OK(vkWaitForFences(dev, 1, &f, VK_TRUE, UINT64_MAX));
    puts("la GPU terminó de dibujar en el búfer de Android");
    write(s, "1", 1);
    return 0;
}
