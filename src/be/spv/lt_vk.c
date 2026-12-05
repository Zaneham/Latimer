/*
 * lt_vk.c — running an emitted SPIR-V module on whatever Vulkan is here.
 *
 * The loader is opened by name and every entry point comes from
 * vkGetInstanceProcAddr, so nothing links against a driver. One buffer is
 * mapped at init and guest allocations are bump-allocated inside it.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_vk.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#ifdef _WIN32
#include <windows.h>
#elif !defined(__wasm__)
#include <dlfcn.h>
#endif

#define ARGBYTES (LT_MAX_KARG * 8u)

/* ---- The loader ---- */

static void *opendl(void)
{
#ifdef _WIN32
    return (void *)LoadLibraryA("vulkan-1.dll");
#elif defined(__wasm__)
    return NULL;
#else
    return dlopen("libvulkan.so.1", RTLD_NOW);
#endif
}

static lt_vkvoid_t sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; lt_vkvoid_t f; } u;
#else
    union { void *p; lt_vkvoid_t f; } u;
#endif

    assert(lib != NULL);
    assert(n != NULL);
#ifdef _WIN32
    u.p = GetProcAddress((HMODULE)lib, n);
#elif defined(__wasm__)
    (void)lib;
    (void)n;
    u.p = NULL;
#else
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static lt_vkvoid_t ip(lt_vk_t *v, const char *n)
{
    assert(v != NULL && v->gipa != NULL);
    assert(n != NULL);
    return v->gipa(v->inst, n);
}

static lt_vkvoid_t dp(lt_vk_t *v, const char *n)
{
    assert(v != NULL && v->gdpa != NULL);
    assert(n != NULL);
    return v->gdpa(v->dev, n);
}

static int gload(lt_vk_t *v)
{
    assert(v != NULL);
    assert(v->lib != NULL);

    v->gipa = (lt_vkgipa_t)sym(v->lib, "vkGetInstanceProcAddr");
    if (v->gipa == NULL) return 0;
    v->eniv  = (lt_vkeniv_t)v->gipa(NULL, "vkEnumerateInstanceVersion");
    v->crins = (lt_vkcrins_t)ip(v, "vkCreateInstance");
    return v->crins != NULL;
}

static int iload(lt_vk_t *v)
{
    assert(v != NULL);
    assert(v->inst != NULL);

    v->gdpa   = (lt_vkgdpa_t)ip(v, "vkGetDeviceProcAddr");
    v->enumpd = (lt_vkenumpd_t)ip(v, "vkEnumeratePhysicalDevices");
    v->pdprop = (lt_vkpdprop_t)ip(v, "vkGetPhysicalDeviceProperties");
    v->pdprp2 = (lt_vkpdprp2_t)ip(v, "vkGetPhysicalDeviceProperties2");
    v->pdqfp  = (lt_vkpdqfp_t)ip(v, "vkGetPhysicalDeviceQueueFamilyProperties");
    v->pdfeat = (lt_vkpdfeat_t)ip(v, "vkGetPhysicalDeviceFeatures2");
    v->pdmem  = (lt_vkpdmem_t)ip(v, "vkGetPhysicalDeviceMemoryProperties");
    v->crdev  = (lt_vkcrdev_t)ip(v, "vkCreateDevice");

    return v->gdpa != NULL && v->enumpd != NULL && v->pdprop != NULL
        && v->pdqfp != NULL && v->pdfeat != NULL && v->pdmem != NULL
        && v->crdev != NULL;
}

static int dload1(lt_vk_t *v)
{
    assert(v != NULL);
    assert(v->dev != NULL);

    v->getq   = (lt_vkgetq_t)dp(v, "vkGetDeviceQueue");
    v->crbuf  = (lt_vkcrbuf_t)dp(v, "vkCreateBuffer");
    v->bufreq = (lt_vkbufreq_t)dp(v, "vkGetBufferMemoryRequirements");
    v->alloc  = (lt_vkalloc_t)dp(v, "vkAllocateMemory");
    v->bindbm = (lt_vkbindbm_t)dp(v, "vkBindBufferMemory");
    v->map1   = (lt_vkmap_t)dp(v, "vkMapMemory");
    v->bufadr = (lt_vkbufadr_t)dp(v, "vkGetBufferDeviceAddress");
    v->crdsl  = (lt_vkcrdsl_t)dp(v, "vkCreateDescriptorSetLayout");
    v->crdp   = (lt_vkcrdp_t)dp(v, "vkCreateDescriptorPool");
    v->alocds = (lt_vkalocds_t)dp(v, "vkAllocateDescriptorSets");
    v->updds  = (lt_vkupdds_t)dp(v, "vkUpdateDescriptorSets");
    v->crshad = (lt_vkcrshad_t)dp(v, "vkCreateShaderModule");
    v->deshad = (lt_vkdeshad_t)dp(v, "vkDestroyShaderModule");
    v->crpl   = (lt_vkcrpl_t)dp(v, "vkCreatePipelineLayout");
    v->crcp   = (lt_vkcrcp_t)dp(v, "vkCreateComputePipelines");
    v->depipe = (lt_vkdepipe_t)dp(v, "vkDestroyPipeline");

    return v->getq != NULL && v->crbuf != NULL && v->bufreq != NULL
        && v->alloc != NULL && v->bindbm != NULL && v->map1 != NULL
        && v->bufadr != NULL && v->crdsl != NULL && v->crdp != NULL
        && v->alocds != NULL && v->updds != NULL && v->crshad != NULL
        && v->deshad != NULL && v->crpl != NULL && v->crcp != NULL
        && v->depipe != NULL;
}

static int dload2(lt_vk_t *v)
{
    assert(v != NULL);
    assert(v->dev != NULL);

    v->crcmdp = (lt_vkcrcmdp_t)dp(v, "vkCreateCommandPool");
    v->aloccb = (lt_vkaloccb_t)dp(v, "vkAllocateCommandBuffers");
    v->begcb  = (lt_vkbegcb_t)dp(v, "vkBeginCommandBuffer");
    v->endcb  = (lt_vkendcb_t)dp(v, "vkEndCommandBuffer");
    v->cbindp = (lt_vkcbindp_t)dp(v, "vkCmdBindPipeline");
    v->cbindd = (lt_vkcbindd_t)dp(v, "vkCmdBindDescriptorSets");
    v->cdisp  = (lt_vkcdisp_t)dp(v, "vkCmdDispatch");
    v->crfen  = (lt_vkcrfen_t)dp(v, "vkCreateFence");
    v->rstfen = (lt_vkrstfen_t)dp(v, "vkResetFences");
    v->waitf  = (lt_vkwaitf_t)dp(v, "vkWaitForFences");
    v->submit = (lt_vksubmit_t)dp(v, "vkQueueSubmit");

    return v->crcmdp != NULL && v->aloccb != NULL && v->begcb != NULL
        && v->endcb != NULL && v->cbindp != NULL && v->cbindd != NULL
        && v->cdisp != NULL && v->crfen != NULL && v->rstfen != NULL
        && v->waitf != NULL && v->submit != NULL;
}

/* ---- Instance and device ---- */

static uint32_t apiver(lt_vk_t *v)
{
    uint32_t n = 0u;

    assert(v != NULL);
    assert(v->gipa != NULL);

    if (v->eniv == NULL || v->eniv(&n) != VK_SUCCESS)
        return VK_API_VERSION_1_2;
    return (n >= VK_API_VERSION_1_3) ? VK_API_VERSION_1_3 : VK_API_VERSION_1_2;
}

static lt_res_t mkinst(lt_vk_t *v)
{
    VkApplicationInfo    ai;
    VkInstanceCreateInfo ci;

    assert(v != NULL);
    assert(v->crins != NULL);

    memset(&ai, 0, sizeof ai);
    ai.sType      = VK_ST_APPLICATION_INFO;
    ai.pEngineName = "latimer";
    ai.apiVersion = apiver(v);

    memset(&ci, 0, sizeof ci);
    ci.sType            = VK_ST_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &ai;

    v->last = v->crins(&ci, NULL, &v->inst);
    if (v->last != VK_SUCCESS || v->inst == NULL) return LT_EISA;
    return iload(v) ? LT_OK : LT_EISA;
}

static uint32_t qfind(lt_vk_t *v, VkPhysicalDevice p)
{
    VkQueueFamilyProperties qf[LT_MAX_VQF];
    uint32_t                n = LT_MAX_VQF;

    assert(v != NULL);
    assert(p != NULL);

    memset(qf, 0, sizeof qf);
    v->pdqfp(p, &n, qf);
    if (n > LT_MAX_VQF) n = LT_MAX_VQF;
    for (uint32_t i = 0; i < n; i++)
        if ((qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0u
            && qf[i].queueCount != 0u) return i;
    return ~0u;
}

static int hasbda(lt_vk_t *v, VkPhysicalDevice p)
{
    VkPhysicalDeviceFeatures2        f2;
    VkPhysicalDeviceVulkan12Features f12;

    assert(v != NULL);
    assert(p != NULL);

    memset(&f2, 0, sizeof f2);
    memset(&f12, 0, sizeof f12);
    f12.sType = VK_ST_PD_VULKAN_1_2_FEATURES;
    f2.sType  = VK_ST_PD_FEATURES_2;
    f2.pNext  = &f12;
    v->pdfeat(p, &f2);
    return f12.feat[LT_V12_BDA] != 0u;
}

static uint32_t eligq(lt_vk_t *v, VkPhysicalDevice p,
                      VkPhysicalDeviceProperties *pr)
{
    uint32_t q;

    assert(v != NULL && p != NULL);
    assert(pr != NULL);

    memset(pr, 0, sizeof *pr);
    v->pdprop(p, pr);
    if (pr->apiVersion < VK_API_VERSION_1_2) return ~0u;
    q = qfind(v, p);
    if (q == ~0u || !hasbda(v, p)) return ~0u;
    return q;
}

static void sgof(lt_vk_t *v, VkPhysicalDevice p)
{
    VkPhysicalDeviceProperties2                   p2;
    VkPhysicalDeviceSubgroupProperties            sp;
    VkPhysicalDeviceSubgroupSizeControlProperties sc;

    assert(v != NULL && p != NULL);
    assert(v->inst != NULL);

    v->sgsz = 0u;
    v->sgop = 0u;
    v->sgmn = 0u;
    v->sgmx = 0u;
    v->sgstg = 0u;
    if (v->pdprp2 == NULL) return;
    memset(&sc, 0, sizeof sc);
    memset(&sp, 0, sizeof sp);
    memset(&p2, 0, sizeof p2);
    sc.sType = VK_ST_PD_SGSZ_PROPS;
    sp.sType = VK_ST_PD_SUBGROUP_PROPS;
    sp.pNext = &sc;
    p2.sType = VK_ST_PD_PROPERTIES_2;
    p2.pNext = &sp;
    v->pdprp2(p, &p2);
    v->sgsz  = sp.subgroupSize;
    v->sgop  = sp.supportedOperations;
    v->sgmn  = sc.minSubgroupSize;
    v->sgmx  = sc.maxSubgroupSize;
    v->sgstg = sc.requiredSubgroupSizeStages;
}

static int sgcf(lt_vk_t *v, VkPhysicalDevice p)
{
    VkPhysicalDeviceFeatures2                   f2;
    VkPhysicalDeviceSubgroupSizeControlFeatures sf;

    assert(v != NULL && p != NULL);
    assert(v->pdfeat != NULL);

    memset(&f2, 0, sizeof f2);
    memset(&sf, 0, sizeof sf);
    sf.sType = VK_ST_PD_SGSZ_FEATURES;
    f2.sType = VK_ST_PD_FEATURES_2;
    f2.pNext = &sf;
    v->pdfeat(p, &f2);
    return sf.subgroupSizeControl != 0u;
}

static void take(lt_vk_t *v, VkPhysicalDevice p,
                 const VkPhysicalDeviceProperties *pr, uint32_t q)
{
    assert(v != NULL && p != NULL);
    assert(pr != NULL);

    sgof(v, p);
    v->sgctl = (uint32_t)sgcf(v, p);
    v->phys = p;
    v->qfam = q;
    v->api  = pr->apiVersion;
    v->kind = pr->deviceType;
    (void)snprintf(v->name, sizeof v->name, "%s", pr->deviceName);
}

/* Case-folded substring, so LT_VKDEV=radeon reaches a device whose
   marketing name nobody wants to type out. */
static int named(const char *hay, const char *ndl)
{
    uint32_t i, j;

    assert(hay != NULL);
    assert(ndl != NULL);

    for (i = 0u; i < VK_MAX_PDNAME && hay[i] != '\0'; i++) {
        for (j = 0u; i + j < VK_MAX_PDNAME && ndl[j] != '\0'; j++) {
            char a = hay[i + j], b = ndl[j];

            if (a == '\0') return 0;
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
        }
        if (j > 0u && ndl[j] == '\0') return 1;
    }
    return 0;
}

static lt_res_t pick(lt_vk_t *v)
{
    VkPhysicalDevice           pd[LT_MAX_VPHYS];
    VkPhysicalDeviceProperties pr;
    const char                *want = lt_cval(LT_CV_VKDEV);
    uint32_t                   n = LT_MAX_VPHYS;

    assert(v != NULL);
    assert(v->enumpd != NULL);

    memset(pd, 0, sizeof pd);
    v->last = v->enumpd(v->inst, &n, pd);
    if (n == 0u) return LT_EISA;
    if (n > LT_MAX_VPHYS) n = LT_MAX_VPHYS;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t q = eligq(v, pd[i], &pr);

        if (q == ~0u) continue;
        if (want != NULL) {
            if (!named(pr.deviceName, want)) continue;
            take(v, pd[i], &pr, q);
            break;
        }
        if (v->phys == NULL || pr.deviceType == VK_PD_TYPE_DISCRETE)
            take(v, pd[i], &pr, q);
        if (v->kind == VK_PD_TYPE_DISCRETE) break;
    }
    /* A name that reached nothing is a wrong answer wearing a right one,
       since the discrete card would have run it and said so. */
    if (v->phys == NULL && want != NULL)
        return LT_W1(LT_W_NOVKDEV, LT_EISA, want);
    return v->phys != NULL ? LT_OK : LT_EISA;
}

static lt_res_t mkdev(lt_vk_t *v)
{
    VkDeviceQueueCreateInfo                     qi;
    VkDeviceCreateInfo                          di;
    VkPhysicalDeviceVulkan12Features            f12;
    VkPhysicalDeviceSubgroupSizeControlFeatures sf;
    float                                       pri = 1.0f;

    assert(v != NULL);
    assert(v->phys != NULL);

    memset(&f12, 0, sizeof f12);
    memset(&sf, 0, sizeof sf);
    f12.sType = VK_ST_PD_VULKAN_1_2_FEATURES;
    f12.feat[LT_V12_BDA] = 1u;
    if (v->sgctl != 0u) {
        sf.sType = VK_ST_PD_SGSZ_FEATURES;
        sf.subgroupSizeControl = 1u;
        f12.pNext = &sf;
    }

    memset(&qi, 0, sizeof qi);
    qi.sType            = VK_ST_DEVICE_QUEUE_CREATE_INFO;
    qi.queueFamilyIndex = v->qfam;
    qi.queueCount       = 1u;
    qi.pQueuePriorities = &pri;

    memset(&di, 0, sizeof di);
    di.sType                = VK_ST_DEVICE_CREATE_INFO;
    di.pNext                = &f12;
    di.queueCreateInfoCount = 1u;
    di.pQueueCreateInfos    = &qi;

    v->last = v->crdev(v->phys, &di, NULL, &v->dev);
    if (v->last != VK_SUCCESS || v->dev == NULL) return LT_EISA;
    if (!dload1(v) || !dload2(v)) return LT_EISA;
    v->getq(v->dev, v->qfam, 0u, &v->queue);
    return v->queue != NULL ? LT_OK : LT_EISA;
}

/* ---- The arena ---- */

static uint32_t mtype(lt_vk_t *v, uint32_t bits)
{
    VkPhysicalDeviceMemoryProperties mp;
    uint32_t                         want, best = ~0u;

    assert(v != NULL);
    assert(v->pdmem != NULL);

    want = VK_MEMORY_PROPERTY_HOST_VISIBLE | VK_MEMORY_PROPERTY_HOST_COHERENT;
    memset(&mp, 0, sizeof mp);
    v->pdmem(v->phys, &mp);
    if (mp.memoryTypeCount > VK_MAX_MEMORY_TYPES)
        mp.memoryTypeCount = VK_MAX_MEMORY_TYPES;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        uint32_t f = mp.memoryTypes[i].propertyFlags;

        if ((bits & (1u << i)) == 0u || (f & want) != want) continue;
        if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL) != 0u) return i;
        if (best == ~0u) best = i;
    }
    return best;
}

static lt_res_t mkmem(lt_vk_t *v)
{
    VkBufferCreateInfo        bi;
    VkMemoryRequirements      rq;
    VkMemoryAllocateInfo      mi;
    VkMemoryAllocateFlagsInfo fi;
    VkBufferDeviceAddressInfo ad;
    void                     *p = NULL;

    assert(v != NULL);
    assert(v->dev != NULL);

    memset(&bi, 0, sizeof bi);
    bi.sType       = VK_ST_BUFFER_CREATE_INFO;
    bi.size        = LT_MAX_VMEM;
    bi.usage       = VK_BUFFER_USAGE_STORAGE_BUFFER | VK_BUFFER_USAGE_DEVICE_ADDRESS;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    v->last = v->crbuf(v->dev, &bi, NULL, &v->buf);
    if (v->last != VK_SUCCESS) return LT_EISA;

    memset(&rq, 0, sizeof rq);
    v->bufreq(v->dev, v->buf, &rq);
    memset(&fi, 0, sizeof fi);
    fi.sType = VK_ST_MEMORY_ALLOCATE_FLAGS;
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDR;
    memset(&mi, 0, sizeof mi);
    mi.sType           = VK_ST_MEMORY_ALLOCATE_INFO;
    mi.pNext           = &fi;
    mi.allocationSize  = rq.size;
    mi.memoryTypeIndex = mtype(v, rq.memoryTypeBits);
    if (mi.memoryTypeIndex == ~0u) return LT_EISA;

    v->last = v->alloc(v->dev, &mi, NULL, &v->dmem);
    if (v->last != VK_SUCCESS) return LT_EFULL;
    v->last = v->bindbm(v->dev, v->buf, v->dmem, 0u);
    if (v->last != VK_SUCCESS) return LT_EISA;
    v->last = v->map1(v->dev, v->dmem, 0u, VK_WHOLE_SIZE, 0u, &p);
    if (v->last != VK_SUCCESS || p == NULL) return LT_EISA;
    v->map = (uint8_t *)p;

    memset(&ad, 0, sizeof ad);
    ad.sType  = VK_ST_BUFFER_DEVICE_ADDRESS;
    ad.buffer = v->buf;
    v->base   = v->bufadr(v->dev, &ad);
    return v->base != 0u ? LT_OK : LT_EISA;
}

/* ---- Bindings ---- */

static lt_res_t mkdesc(lt_vk_t *v)
{
    VkDescriptorSetLayoutBinding    bd;
    VkDescriptorSetLayoutCreateInfo li;
    VkDescriptorPoolSize            ps;
    VkDescriptorPoolCreateInfo      pi;
    VkDescriptorSetAllocateInfo     si;
    VkPipelineLayoutCreateInfo      pl;

    assert(v != NULL);
    assert(v->dev != NULL);

    memset(&bd, 0, sizeof bd);
    bd.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUF;
    bd.descriptorCount = 1u;
    bd.stageFlags      = VK_SHADER_STAGE_COMPUTE_BIT;
    memset(&li, 0, sizeof li);
    li.sType        = VK_ST_DESCRIPTOR_SET_LAYOUT;
    li.bindingCount = 1u;
    li.pBindings    = &bd;
    v->last = v->crdsl(v->dev, &li, NULL, &v->dsl);
    if (v->last != VK_SUCCESS) return LT_EISA;

    ps.type            = VK_DESCRIPTOR_TYPE_STORAGE_BUF;
    ps.descriptorCount = 1u;
    memset(&pi, 0, sizeof pi);
    pi.sType         = VK_ST_DESCRIPTOR_POOL;
    pi.maxSets       = 1u;
    pi.poolSizeCount = 1u;
    pi.pPoolSizes    = &ps;
    v->last = v->crdp(v->dev, &pi, NULL, &v->dpool);
    if (v->last != VK_SUCCESS) return LT_EISA;

    memset(&si, 0, sizeof si);
    si.sType              = VK_ST_DESCRIPTOR_SET_ALLOCATE;
    si.descriptorPool     = v->dpool;
    si.descriptorSetCount = 1u;
    si.pSetLayouts        = &v->dsl;
    v->last = v->alocds(v->dev, &si, &v->dset);
    if (v->last != VK_SUCCESS) return LT_EISA;

    memset(&pl, 0, sizeof pl);
    pl.sType          = VK_ST_PIPELINE_LAYOUT;
    pl.setLayoutCount = 1u;
    pl.pSetLayouts    = &v->dsl;
    v->last = v->crpl(v->dev, &pl, NULL, &v->play);
    return v->last == VK_SUCCESS ? LT_OK : LT_EISA;
}

static void bindarg(lt_vk_t *v)
{
    VkDescriptorBufferInfo bf;
    VkWriteDescriptorSet   wr;

    assert(v != NULL);
    assert(v->dset != 0u);

    bf.buffer = v->buf;
    bf.offset = 0u;
    bf.range  = ARGBYTES;
    memset(&wr, 0, sizeof wr);
    wr.sType           = VK_ST_WRITE_DESCRIPTOR_SET;
    wr.dstSet          = v->dset;
    wr.descriptorCount = 1u;
    wr.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUF;
    wr.pBufferInfo     = &bf;
    v->updds(v->dev, 1u, &wr, 0u, NULL);
}

static lt_res_t mkcmd(lt_vk_t *v)
{
    VkCommandPoolCreateInfo     ci;
    VkCommandBufferAllocateInfo ai;
    VkFenceCreateInfo           fi;

    assert(v != NULL);
    assert(v->dev != NULL);

    memset(&ci, 0, sizeof ci);
    ci.sType            = VK_ST_COMMAND_POOL_CREATE_INFO;
    ci.flags            = VK_CMD_POOL_RESET_BUFFER_BIT;
    ci.queueFamilyIndex = v->qfam;
    v->last = v->crcmdp(v->dev, &ci, NULL, &v->cpool);
    if (v->last != VK_SUCCESS) return LT_EISA;

    memset(&ai, 0, sizeof ai);
    ai.sType              = VK_ST_COMMAND_BUFFER_ALLOCATE;
    ai.commandPool        = v->cpool;
    ai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1u;
    v->last = v->aloccb(v->dev, &ai, &v->cmd);
    if (v->last != VK_SUCCESS) return LT_EISA;

    memset(&fi, 0, sizeof fi);
    fi.sType = VK_ST_FENCE_CREATE_INFO;
    v->last = v->crfen(v->dev, &fi, NULL, &v->fence);
    return v->last == VK_SUCCESS ? LT_OK : LT_EISA;
}

/* ---- Subgroups ---- */

static uint32_t sgwant(const lt_kmod_t *m)
{
    uint32_t w = 0u;

    assert(m != NULL);
    assert(m->nword > 5u);

    if (m->cap & LT_SC_SUBGRP) w |= VK_SUBGROUP_FEATURE_BASIC;
    if (m->cap & LT_SC_VOTE)   w |= VK_SUBGROUP_FEATURE_VOTE;
    if (m->cap & LT_SC_ARITH)  w |= VK_SUBGROUP_FEATURE_ARITH;
    if (m->cap & LT_SC_BALLOT) w |= VK_SUBGROUP_FEATURE_BALLOT;
    if (m->cap & LT_SC_SHUF)   w |= VK_SUBGROUP_FEATURE_SHUFFLE;
    return w;
}

static uint32_t sgfit(const lt_vk_t *v, uint32_t w)
{
    assert(v != NULL);
    assert(w != 0u);

    if (v->sgctl == 0u || v->sgmn == 0u || v->sgmx == 0u) return 0u;
    if ((v->sgstg & VK_SHADER_STAGE_COMPUTE_BIT) == 0u) return 0u;
    return (w >= v->sgmn && w <= v->sgmx) ? w : 0u;
}

static lt_res_t sgask(lt_vk_t *v, const lt_kmod_t *m, uint32_t *req)
{
    uint32_t w = sgwant(m);

    assert(v != NULL && m != NULL);
    assert(req != NULL);

    *req = 0u;
    if ((w & ~v->sgop) != 0u)
        return LT_WHY(LT_W_NOLANEOP, LT_EISA, v->name, 0u, w, w & ~v->sgop);
    if (m->wave == 0u) return LT_OK;
    *req = sgfit(v, m->wave);
    if (*req != 0u || m->wave == v->sgsz) return LT_OK;
    return LT_WHY((v->sgsz == 0u) ? LT_W_NOWIDTH : LT_W_BADWIDTH,
                  LT_EISA, v->name, 0u, m->wave, v->sgsz);
}

/* ---- The pipeline ---- */

static lt_res_t mkpipe(lt_vk_t *v, const lt_kmod_t *m)
{
    VkShaderModuleCreateInfo                           si;
    VkComputePipelineCreateInfo                        ci;
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo rq;
    uint32_t                                           req;
    lt_res_t                                           r;

    assert(v != NULL);
    assert(m != NULL);

    r = sgask(v, m, &req);
    if (r != LT_OK) return r;
    if (v->pipe != 0u && v->warm == m && v->gen == m->gen) return LT_OK;
    if (v->pipe != 0u) v->depipe(v->dev, v->pipe, NULL);
    if (v->shad != 0u) v->deshad(v->dev, v->shad, NULL);
    v->pipe = 0u;
    v->shad = 0u;
    v->warm = NULL;

    memset(&si, 0, sizeof si);
    si.sType    = VK_ST_SHADER_MODULE_CREATE_INFO;
    si.codeSize = (size_t)m->nword * 4u;
    si.pCode    = m->word;
    v->last = v->crshad(v->dev, &si, NULL, &v->shad);
    if (v->last != VK_SUCCESS) return LT_EBAD;

    memset(&rq, 0, sizeof rq);
    rq.sType                = VK_ST_PIPE_SGSZ_REQ;
    rq.requiredSubgroupSize = req;
    memset(&ci, 0, sizeof ci);
    ci.sType        = VK_ST_COMPUTE_PIPELINE;
    ci.stage.sType  = VK_ST_PIPELINE_SHADER_STAGE;
    ci.stage.pNext  = (req != 0u) ? (const void *)&rq : NULL;
    ci.stage.stage  = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = v->shad;
    ci.stage.pName  = "main";
    ci.layout       = v->play;
    v->last = v->crcp(v->dev, 0u, 1u, &ci, NULL, &v->pipe);
    if (v->last != VK_SUCCESS) return LT_EBAD;

    v->warm = m;
    v->gen  = m->gen;
    return LT_OK;
}

/* ---- Guest memory ---- */

static uint32_t alup(uint32_t n)
{
    return (n + LT_VALIGN - 1u) & ~(LT_VALIGN - 1u);
}

static lt_res_t place(lt_vk_t *v, const lt_vbuf_t *b, uint32_t nb)
{
    assert(v != NULL);
    assert(b != NULL || nb == 0u);

    v->used = ARGBYTES;
    for (uint32_t i = 0; i < nb; i++) {
        if (b[i].host == NULL || b[i].size == 0u) return LT_EBAD;
        if (alup(b[i].size) > LT_MAX_VMEM - v->used) return LT_EFULL;
        v->boff[i] = v->used;
        memcpy(v->map + v->used, b[i].host, b[i].size);
        v->used += alup(b[i].size);
    }
    return LT_OK;
}

static lt_res_t patch(lt_vk_t *v, lt_lnch_t *l, const lt_vbuf_t *b,
                      uint32_t nb)
{
    assert(v != NULL && l != NULL);
    assert(b != NULL || nb == 0u);

    for (uint32_t i = 0; i < nb; i++) {
        uint64_t ad = v->base + v->boff[i];
        int32_t  to = b[i].into;

        if (b[i].arg >= 0) {
            if ((uint32_t)b[i].arg >= LT_MAX_KARG) return LT_EBAD;
            l->arg[b[i].arg] = ad;
        }
        if (to < 0) continue;
        if ((uint32_t)to >= nb || b[to].size < 8u) return LT_EBAD;
        if (b[i].off > b[to].size - 8u) return LT_EBAD;
        memcpy(v->map + v->boff[to] + b[i].off, &ad, sizeof ad);
    }
    memcpy(v->map, l->arg, ARGBYTES);
    return LT_OK;
}

static void readbk(lt_vk_t *v, const lt_vbuf_t *b, uint32_t nb)
{
    assert(v != NULL);
    assert(b != NULL || nb == 0u);

    for (uint32_t i = 0; i < nb; i++)
        memcpy(b[i].host, v->map + v->boff[i], b[i].size);
}

/* ---- The dispatch ---- */

static lt_res_t record(lt_vk_t *v, const lt_lnch_t *l)
{
    VkCommandBufferBeginInfo bi;
    uint32_t                 g[3];

    assert(v != NULL && l != NULL);
    assert(v->cmd != NULL);

    for (uint32_t i = 0; i < 3u; i++) g[i] = (l->gsz[i] == 0u) ? 1u : l->gsz[i];

    memset(&bi, 0, sizeof bi);
    bi.sType = VK_ST_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_CMD_BUFFER_ONE_TIME_SUBMIT;
    v->last = v->begcb(v->cmd, &bi);
    if (v->last != VK_SUCCESS) return LT_EBAD;

    v->cbindp(v->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->pipe);
    v->cbindd(v->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->play, 0u, 1u,
              &v->dset, 0u, NULL);
    v->cdisp(v->cmd, g[0], g[1], g[2]);

    v->last = v->endcb(v->cmd);
    return v->last == VK_SUCCESS ? LT_OK : LT_EBAD;
}

static lt_res_t go(lt_vk_t *v)
{
    VkSubmitInfo su;

    assert(v != NULL);
    assert(v->queue != NULL);

    memset(&su, 0, sizeof su);
    su.sType              = VK_ST_SUBMIT_INFO;
    su.commandBufferCount = 1u;
    su.pCommandBuffers    = &v->cmd;

    v->last = v->rstfen(v->dev, 1u, &v->fence);
    if (v->last != VK_SUCCESS) return LT_EBAD;
    v->last = v->submit(v->queue, 1u, &su, v->fence);
    if (v->last != VK_SUCCESS) return LT_EBAD;
    v->last = v->waitf(v->dev, 1u, &v->fence, 1u, LT_VWAIT);
    return v->last == VK_SUCCESS ? LT_OK : LT_EBAD;
}

/* ---- Entry ---- */

lt_res_t
lt_vkini(lt_vk_t *v)
{
    lt_res_t r;

    assert(v != NULL);
    assert(LT_MAX_VMEM > ARGBYTES);

    memset(v, 0, sizeof *v);
    v->lib = opendl();
    if (v->lib == NULL) return LT_EISA;
    if (!gload(v)) return LT_EISA;

    r = mkinst(v);
    if (r != LT_OK) return r;
    r = pick(v);
    if (r != LT_OK) return r;
    r = mkdev(v);
    if (r != LT_OK) return r;
    r = mkmem(v);
    if (r != LT_OK) return r;
    r = mkdesc(v);
    if (r != LT_OK) return r;
    bindarg(v);
    r = mkcmd(v);
    if (r != LT_OK) return r;

    v->ready = 1u;
    return LT_OK;
}

lt_res_t
lt_vkrun(lt_vk_t *v, const lt_kmod_t *m, lt_lnch_t *l, lt_vbuf_t *b,
         uint32_t nb)
{
    lt_res_t r;

    assert(v != NULL && m != NULL && l != NULL);
    assert(nb <= LT_MAX_VBUF);

    if (v->ready == 0u)                      return LT_EISA;
    if (nb > LT_MAX_VBUF)                    return LT_EFULL;
    if (m->nword <= 5u || m->nerr != 0u)     return LT_EBAD;
    if (m->nword > LT_MAX_SWORD)             return LT_EFULL;

    r = place(v, b, nb);
    if (r != LT_OK) return r;
    r = patch(v, l, b, nb);
    if (r != LT_OK) return r;
    r = mkpipe(v, m);
    if (r != LT_OK) return r;
    r = record(v, l);
    if (r != LT_OK) return r;
    r = go(v);
    if (r != LT_OK) return r;

    readbk(v, b, nb);
    return LT_OK;
}
