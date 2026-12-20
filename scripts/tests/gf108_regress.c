/* gf108_regress.c — persistent GF108 NVK hardware regression suite
 * Build: gcc -O2 -Wall gf108_regress.c -o gf108_regress -lvulkan
 *
 * Covers:
 *   1. M2MF 64 KiB fill edge cases (0030, 0033): 4B..4MiB + guards + wrap
 *   2. M2MF copy edge cases (0029): 1B, unaligned, 64K+13, 1 MiB
 *   3. Compute -> 3D push-constant / CB0 restore (0035) via indirect dispatch
 *   4. Single + 4x4 grid indexed triangle-strip quads (0023 diagonal gaps)
 *
 * Optional: pass --shaders <dir> containing ind.comp.spv, ind.vert.spv,
 * ind.frag.spv, diag.vert.spv, diag.frag.spv (otherwise skips shader tests).
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#define CHECK(x) do { \
   VkResult _r = (x); \
   if (_r != VK_SUCCESS) { \
      fprintf(stderr, "VK err %d at %s:%d\n", _r, __FILE__, __LINE__); \
      return 1; \
   } \
} while (0)

static double now_ms(void) {
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static uint32_t find_mem(VkPhysicalDevice pd, uint32_t bits,
                         VkMemoryPropertyFlags req) {
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
      if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & req) == req)
         return i;
   }
   fprintf(stderr, "No suitable memory type (req=0x%x)\n", req);
   exit(2);
}

static VkShaderModule load_spv(VkDevice dev, const char *dir, const char *name) {
   char path[512];
   snprintf(path, sizeof(path), "%s/%s", dir, name);
   FILE *f = fopen(path, "rb");
   if (!f) {
      fprintf(stderr, "Missing shader: %s\n", path);
      return VK_NULL_HANDLE;
   }
   fseek(f, 0, SEEK_END);
   long sz = ftell(f);
   fseek(f, 0, SEEK_SET);
   if (sz <= 0) {
      fclose(f);
      return VK_NULL_HANDLE;
   }
   uint32_t *buf = malloc((size_t)sz);
   if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
      free(buf);
      fclose(f);
      return VK_NULL_HANDLE;
   }
   fclose(f);
   VkShaderModuleCreateInfo ci = {
      .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
      .codeSize = (size_t)sz,
      .pCode = buf,
   };
   VkShaderModule mod = VK_NULL_HANDLE;
   if (vkCreateShaderModule(dev, &ci, NULL, &mod) != VK_SUCCESS)
      mod = VK_NULL_HANDLE;
   free(buf);
   return mod;
}

static int test_m2mf_fill_copy(VkPhysicalDevice pd, VkDevice dev,
                               VkQueue q, VkCommandBuffer cmd) {
   const VkDeviceSize total = 8u * 1024u * 1024u;
   VkBufferCreateInfo bci = {
      .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
      .size = total,
      .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
   };
   VkBuffer src_buf, dst_buf;
   CHECK(vkCreateBuffer(dev, &bci, NULL, &src_buf));
   CHECK(vkCreateBuffer(dev, &bci, NULL, &dst_buf));

   VkMemoryRequirements mr;
   vkGetBufferMemoryRequirements(dev, src_buf, &mr);
   VkMemoryAllocateInfo mai = {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = mr.size,
      .memoryTypeIndex = find_mem(pd, mr.memoryTypeBits,
         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
   };
   VkDeviceMemory src_mem, dst_mem;
   CHECK(vkAllocateMemory(dev, &mai, NULL, &src_mem));
   CHECK(vkAllocateMemory(dev, &mai, NULL, &dst_mem));
   CHECK(vkBindBufferMemory(dev, src_buf, src_mem, 0));
   CHECK(vkBindBufferMemory(dev, dst_buf, dst_mem, 0));

   uint8_t *sp = NULL, *dp = NULL;
   CHECK(vkMapMemory(dev, src_mem, 0, total, 0, (void **)&sp));
   CHECK(vkMapMemory(dev, dst_mem, 0, total, 0, (void **)&dp));

   VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };

   /* 1. M2MF fill edge cases */
   struct { VkDeviceSize off, sz; uint32_t pat; const char *name; } fill_cases[] = {
      { 0, 4, 0x11223344u, "fill_4B" },
      { 12, 16, 0xaabbccddu, "fill_16B_off12" },
      { 64, 4096, 0xdeadbeefu, "fill_4K" },
      { 64, 4100, 0x55aa33ccu, "fill_4K+4" },
      { 4, 65536, 0x01020304u, "fill_64K_off4" },
      { 68, 65540, 0xcafebabeu, "fill_64K+4_off68" },
      { 256, 2097152, 0x13579bdfu, "fill_2MiB" },
      { 128, 4194304, 0x87654321u, "fill_4MiB" },
   };
   for (size_t c = 0; c < sizeof(fill_cases) / sizeof(fill_cases[0]); c++) {
      VkDeviceSize end = fill_cases[c].off + fill_cases[c].sz;
      VkDeviceSize len = end + 64;
      memset(dp, 0xA5, len);
      CHECK(vkResetCommandBuffer(cmd, 0));
      CHECK(vkBeginCommandBuffer(cmd, &bi));
      vkCmdFillBuffer(cmd, dst_buf, fill_cases[c].off, fill_cases[c].sz, fill_cases[c].pat);
      CHECK(vkEndCommandBuffer(cmd));
      CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      CHECK(vkQueueWaitIdle(q));
      for (VkDeviceSize i = 0; i < fill_cases[c].off; i++) {
         if (dp[i] != 0xA5) { fprintf(stderr, "FAIL %s pre-guard @%llu\n", fill_cases[c].name, (unsigned long long)i); return 1; }
      }
      uint32_t *w = (uint32_t *)(dp + fill_cases[c].off);
      for (VkDeviceSize i = 0; i < fill_cases[c].sz / 4; i++) {
         if (w[i] != fill_cases[c].pat) { fprintf(stderr, "FAIL %s body @%llu got 0x%08x\n", fill_cases[c].name, (unsigned long long)i, w[i]); return 1; }
      }
      for (VkDeviceSize i = end; i < len; i++) {
         if (dp[i] != 0xA5) { fprintf(stderr, "FAIL %s post-guard @%llu\n", fill_cases[c].name, (unsigned long long)i); return 1; }
      }
   }

   /* multi-fill wrap in single cmdbuf */
   memset(dp, 0x5A, 256 * 1024);
   CHECK(vkResetCommandBuffer(cmd, 0));
   CHECK(vkBeginCommandBuffer(cmd, &bi));
   vkCmdFillBuffer(cmd, dst_buf, 0, 65536, 0x11111111u);
   vkCmdFillBuffer(cmd, dst_buf, 65536, 65536, 0x22222222u);
   vkCmdFillBuffer(cmd, dst_buf, 131072, 16, 0x33333333u);
   CHECK(vkEndCommandBuffer(cmd));
   CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
   CHECK(vkQueueWaitIdle(q));
   uint32_t *dw = (uint32_t *)dp;
   for (int i = 0; i < 16384; i++) if (dw[i] != 0x11111111u) { fprintf(stderr, "FAIL multi_fill_1 @%d\n", i); return 1; }
   for (int i = 16384; i < 32768; i++) if (dw[i] != 0x22222222u) { fprintf(stderr, "FAIL multi_fill_2 @%d\n", i); return 1; }
   for (int i = 32768; i < 32772; i++) if (dw[i] != 0x33333333u) { fprintf(stderr, "FAIL multi_fill_3 @%d\n", i); return 1; }
   printf("PASS m2mf_fill (9 cases)\n");

   /* 2. M2MF copy edge cases */
   for (VkDeviceSize i = 0; i < 2u * 1024u * 1024u; i++)
      sp[i] = (uint8_t)((i * 131u + 17u) & 0xffu);
   struct { VkDeviceSize soff, doff, sz; const char *name; } copy_cases[] = {
      { 0, 0, 1, "copy_1B" },
      { 3, 5, 17, "copy_17B_unaligned" },
      { 1, 7, 65549, "copy_64K+13_unaligned" },
      { 0, 256, 1048576, "copy_1MiB" },
   };
   for (size_t c = 0; c < sizeof(copy_cases) / sizeof(copy_cases[0]); c++) {
      VkDeviceSize end = copy_cases[c].doff + copy_cases[c].sz;
      VkDeviceSize len = end + 64;
      memset(dp, 0xC3, len);
      VkBufferCopy reg = { copy_cases[c].soff, copy_cases[c].doff, copy_cases[c].sz };
      CHECK(vkResetCommandBuffer(cmd, 0));
      CHECK(vkBeginCommandBuffer(cmd, &bi));
      vkCmdCopyBuffer(cmd, src_buf, dst_buf, 1, &reg);
      CHECK(vkEndCommandBuffer(cmd));
      CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      CHECK(vkQueueWaitIdle(q));
      for (VkDeviceSize i = 0; i < copy_cases[c].doff; i++) {
         if (dp[i] != 0xC3) { fprintf(stderr, "FAIL %s pre-guard @%llu\n", copy_cases[c].name, (unsigned long long)i); return 1; }
      }
      if (memcmp(dp + copy_cases[c].doff, sp + copy_cases[c].soff, copy_cases[c].sz) != 0) {
         fprintf(stderr, "FAIL %s body mismatch\n", copy_cases[c].name);
         return 1;
      }
      for (VkDeviceSize i = end; i < len; i++) {
         if (dp[i] != 0xC3) { fprintf(stderr, "FAIL %s post-guard @%llu\n", copy_cases[c].name, (unsigned long long)i); return 1; }
      }
   }
   printf("PASS m2mf_copy (4 cases)\n");

   /* quick 8 MiB fill timing */
   CHECK(vkResetCommandBuffer(cmd, 0));
   CHECK(vkBeginCommandBuffer(cmd, &bi));
   for (int i = 0; i < 4; i++)
      vkCmdFillBuffer(cmd, dst_buf, 0, total, 0xabcdef01u + (uint32_t)i);
   CHECK(vkEndCommandBuffer(cmd));
   double t0 = now_ms();
   CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
   CHECK(vkQueueWaitIdle(q));
   double t1 = now_ms();
   printf("INFO m2mf_fill_4x8MiB: %.2f ms (%.2f GB/s)\n",
          t1 - t0, (4.0 * 8.0 / 1024.0) / ((t1 - t0) / 1000.0));

   vkUnmapMemory(dev, src_mem);
   vkUnmapMemory(dev, dst_mem);
   vkDestroyBuffer(dev, src_buf, NULL);
   vkDestroyBuffer(dev, dst_buf, NULL);
   vkFreeMemory(dev, src_mem, NULL);
   vkFreeMemory(dev, dst_mem, NULL);
   return 0;
}

typedef struct { float x, y, r, g, b, a; } Vert;

static int test_indirect_and_quads(VkPhysicalDevice pd, VkDevice dev,
                                   VkQueue q, VkCommandBuffer cmd,
                                   const char *shader_dir) {
   VkShaderModule cs = load_spv(dev, shader_dir, "ind.comp.spv");
   VkShaderModule ivs = load_spv(dev, shader_dir, "ind.vert.spv");
   VkShaderModule ifs = load_spv(dev, shader_dir, "ind.frag.spv");
   VkShaderModule dvs = load_spv(dev, shader_dir, "diag.vert.spv");
   VkShaderModule dfs = load_spv(dev, shader_dir, "diag.frag.spv");
   if (!cs || !ivs || !ifs || !dvs || !dfs) return 1;

   /* Shared 64x64 RGBA8 attachment */
   const uint32_t W = 64, H = 64;
   VkImageCreateInfo imci = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
      .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { W, H, 1 },
      .mipLevels = 1, .arrayLayers = 1, .samples = 1,
      .tiling = VK_IMAGE_TILING_OPTIMAL,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
   };
   VkImage img; CHECK(vkCreateImage(dev, &imci, NULL, &img));
   VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, img, &mr);
   VkMemoryAllocateInfo mai = {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = mr.size,
      .memoryTypeIndex = find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT),
   };
   VkDeviceMemory imem; CHECK(vkAllocateMemory(dev, &mai, NULL, &imem));
   CHECK(vkBindImageMemory(dev, img, imem, 0));
   VkImageViewCreateInfo ivci = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
      .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
   };
   VkImageView iv; CHECK(vkCreateImageView(dev, &ivci, NULL, &iv));
   VkAttachmentDescription att = {
      .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = 1,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
   };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ar };
   VkRenderPassCreateInfo rpci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 1, .pSubpasses = &sd };
   VkRenderPass rp; CHECK(vkCreateRenderPass(dev, &rpci, NULL, &rp));
   VkFramebufferCreateInfo fbci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = 1, .pAttachments = &iv, .width = W, .height = H, .layers = 1 };
   VkFramebuffer fb; CHECK(vkCreateFramebuffer(dev, &fbci, NULL, &fb));

   /* Test 3: indirect dispatch -> push_constant draw (0035) */
   VkDescriptorSetLayoutBinding b0 = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT };
   VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b0 };
   VkDescriptorSetLayout dsl; CHECK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl));
   VkPipelineLayoutCreateInfo cplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
   VkPipelineLayout cpl; CHECK(vkCreatePipelineLayout(dev, &cplci, NULL, &cpl));
   VkComputePipelineCreateInfo cpci = {
      .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = cs, .pName = "main" },
      .layout = cpl,
   };
   VkPipeline cpipe; CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &cpipe));

   VkPushConstantRange pcr = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16 };
   VkPipelineLayoutCreateInfo gplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
   VkPipelineLayout gpl; CHECK(vkCreatePipelineLayout(dev, &gplci, NULL, &gpl));
   VkPipelineShaderStageCreateInfo ist[2] = {
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = ivs, .pName = "main" },
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = ifs, .pName = "main" },
   };
   VkPipelineVertexInputStateCreateInfo empty_vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
   VkPipelineInputAssemblyStateCreateInfo ia_list = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
   VkViewport vp = { 0, 0, W, H, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { W, H } };
   VkPipelineViewportStateCreateInfo vps = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1 };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba };
   VkGraphicsPipelineCreateInfo gpci = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = ist,
      .pVertexInputState = &empty_vi, .pInputAssemblyState = &ia_list, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb,
      .layout = gpl, .renderPass = rp,
   };
   VkPipeline gpipe; CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &gpipe));

   VkBufferCreateInfo bci = {
      .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
      .size = 64 * 64 * 4 + 1024,
      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
   };
   VkBuffer buf; CHECK(vkCreateBuffer(dev, &bci, NULL, &buf));
   vkGetBufferMemoryRequirements(dev, buf, &mr);
   mai.allocationSize = mr.size;
   mai.memoryTypeIndex = find_mem(pd, mr.memoryTypeBits,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   VkDeviceMemory bmem; CHECK(vkAllocateMemory(dev, &mai, NULL, &bmem));
   CHECK(vkBindBufferMemory(dev, buf, bmem, 0));
   uint32_t *bp; CHECK(vkMapMemory(dev, bmem, 0, bci.size, 0, (void **)&bp));

   VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
   VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps };
   VkDescriptorPool dp; CHECK(vkCreateDescriptorPool(dev, &dpci, NULL, &dp));
   VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds; CHECK(vkAllocateDescriptorSets(dev, &dsai, &ds));
   VkDescriptorBufferInfo dbi = { buf, 0, 256 };
   VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi };
   vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);

   VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   VkClearValue cv = { .color = { { 0, 0, 0, 1 } } };
   VkRenderPassBeginInfo rbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb, .renderArea = { {0,0}, {W,H} }, .clearValueCount = 1, .pClearValues = &cv };
   VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };

   for (int it = 0; it < 20; it++) {
      bp[0] = 0;
      bp[64] = 1; bp[65] = 1; bp[66] = 1;
      float col[4] = { (it & 1) ? 0.0f : 1.0f, (it & 2) ? 1.0f : 0.0f, 0.5f, 1.0f };
      uint8_t exp[4] = { (uint8_t)(col[0] * 255), (uint8_t)(col[1] * 255), 128, 255 };
      VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
      VkBufferImageCopy bic = { .bufferOffset = 512, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 1, 1, 1 } };
      CHECK(vkResetCommandBuffer(cmd, 0));
      CHECK(vkBeginCommandBuffer(cmd, &bi));
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &ds, 0, NULL);
      vkCmdDispatchIndirect(cmd, buf, 256);
      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
      vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gpipe);
      vkCmdPushConstants(cmd, gpl, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, col);
      vkCmdDraw(cmd, 3, 1, 0, 0);
      vkCmdEndRenderPass(cmd);
      vkCmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &bic);
      CHECK(vkEndCommandBuffer(cmd));
      CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      CHECK(vkQueueWaitIdle(q));
      uint8_t *px = (uint8_t *)bp + 512;
      if (bp[0] != 0x12345678u || abs((int)px[0] - exp[0]) > 1 || abs((int)px[1] - exp[1]) > 1 || abs((int)px[2] - exp[2]) > 1) {
         fprintf(stderr, "FAIL indirect_dispatch_to_3d iter %d: cs=0x%08x px=%u,%u,%u\n", it, bp[0], px[0], px[1], px[2]);
         return 1;
      }
   }
   printf("PASS indirect_dispatch_to_3d (20/20)\n");

   /* Test 4: 4x4 grid of 16x16 indexed triangle-strip quads (0023) */
   VkPipelineLayoutCreateInfo dplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
   VkPipelineLayout dpl; CHECK(vkCreatePipelineLayout(dev, &dplci, NULL, &dpl));
   VkPipelineShaderStageCreateInfo dst[2] = {
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = dvs, .pName = "main" },
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = dfs, .pName = "main" },
   };
   VkVertexInputBindingDescription vbind = { 0, sizeof(Vert), VK_VERTEX_INPUT_RATE_VERTEX };
   VkVertexInputAttributeDescription vattrs[2] = {
      { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 },
      { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 8 },
   };
   VkPipelineVertexInputStateCreateInfo vi = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
      .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vbind,
      .vertexAttributeDescriptionCount = 2, .pVertexAttributeDescriptions = vattrs,
   };
   VkPipelineInputAssemblyStateCreateInfo ia_strip = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
   VkGraphicsPipelineCreateInfo dgpci = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = dst,
      .pVertexInputState = &vi, .pInputAssemblyState = &ia_strip, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb,
      .layout = dpl, .renderPass = rp,
   };
   VkPipeline dpipe; CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &dgpci, NULL, &dpipe));

   Vert verts[16 * 4];
   for (int qy = 0; qy < 4; qy++) {
      for (int qx = 0; qx < 4; qx++) {
         int qi = qy * 4 + qx;
         float x0 = -1.0f + qx * 0.5f, x1 = x0 + 0.5f;
         float y0 = -1.0f + qy * 0.5f, y1 = y0 + 0.5f;
         verts[qi * 4 + 0] = (Vert){ x0, y0, 1, 1, 1, 1 };
         verts[qi * 4 + 1] = (Vert){ x1, y0, 1, 1, 1, 1 };
         verts[qi * 4 + 2] = (Vert){ x0, y1, 1, 1, 1, 1 };
         verts[qi * 4 + 3] = (Vert){ x1, y1, 1, 1, 1, 1 };
      }
   }
   uint16_t idxs[4] = { 0, 1, 2, 3 };
   VkBufferCreateInfo vbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizeof(verts), .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT };
   VkBuffer vb; CHECK(vkCreateBuffer(dev, &vbci, NULL, &vb));
   vkGetBufferMemoryRequirements(dev, vb, &mr);
   mai.allocationSize = mr.size;
   mai.memoryTypeIndex = find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   VkDeviceMemory vb_mem; CHECK(vkAllocateMemory(dev, &mai, NULL, &vb_mem));
   CHECK(vkBindBufferMemory(dev, vb, vb_mem, 0));
   void *vp_map; CHECK(vkMapMemory(dev, vb_mem, 0, sizeof(verts), 0, &vp_map));
   memcpy(vp_map, verts, sizeof(verts));
   vkUnmapMemory(dev, vb_mem);

   VkBufferCreateInfo ibci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizeof(idxs), .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
   VkBuffer ib; CHECK(vkCreateBuffer(dev, &ibci, NULL, &ib));
   vkGetBufferMemoryRequirements(dev, ib, &mr);
   mai.allocationSize = mr.size;
   mai.memoryTypeIndex = find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   VkDeviceMemory ib_mem; CHECK(vkAllocateMemory(dev, &mai, NULL, &ib_mem));
   CHECK(vkBindBufferMemory(dev, ib, ib_mem, 0));
   CHECK(vkMapMemory(dev, ib_mem, 0, sizeof(idxs), 0, &vp_map));
   memcpy(vp_map, idxs, sizeof(idxs));
   vkUnmapMemory(dev, ib_mem);

   VkDeviceSize zero = 0;
   VkBufferImageCopy qbic = { .bufferOffset = 1024, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { W, H, 1 } };
   for (int it = 0; it < 50; it++) {
      CHECK(vkResetCommandBuffer(cmd, 0));
      CHECK(vkBeginCommandBuffer(cmd, &bi));
      vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, dpipe);
      vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &zero);
      vkCmdBindIndexBuffer(cmd, ib, 0, VK_INDEX_TYPE_UINT16);
      for (int qi = 0; qi < 16; qi++)
         vkCmdDrawIndexed(cmd, 4, 1, 0, qi * 4, 0);
      vkCmdEndRenderPass(cmd);
      vkCmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &qbic);
      CHECK(vkEndCommandBuffer(cmd));
      CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      CHECK(vkQueueWaitIdle(q));
      uint8_t *px = (uint8_t *)bp + 1024;
      for (uint32_t y = 0; y < H; y++) {
         for (uint32_t x = 0; x < W; x++) {
            uint8_t *c = &px[(y * W + x) * 4];
            if (c[0] != 255 || c[1] != 255 || c[2] != 255 || c[3] != 255) {
               fprintf(stderr, "FAIL quad_grid iter %d missing (%u,%u) got %u,%u,%u,%u\n", it, x, y, c[0], c[1], c[2], c[3]);
               return 1;
            }
         }
      }
   }
   printf("PASS quad_grid (50/50)\n");
   return 0;
}

int main(int argc, char **argv) {
   const char *shader_dir = NULL;
   for (int i = 1; i + 1 < argc; i++) {
      if (strcmp(argv[i], "--shaders") == 0)
         shader_dir = argv[++i];
   }

   VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1 };
   VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
   VkInstance inst; CHECK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t cnt = 1; VkPhysicalDevice pd; CHECK(vkEnumeratePhysicalDevices(inst, &cnt, &pd));
   VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(pd, &props);
   printf("Device: %s\n", props.deviceName);

   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
   VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
   VkDevice dev; CHECK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q; vkGetDeviceQueue(dev, 0, 0, &q);

   VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
   VkCommandPool pool; CHECK(vkCreateCommandPool(dev, &cpci, NULL, &pool));
   VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
   VkCommandBuffer cmd; CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd));

   int rc = 0;
   rc |= test_m2mf_fill_copy(pd, dev, q, cmd);
   if (shader_dir)
      rc |= test_indirect_and_quads(pd, dev, q, cmd, shader_dir);
   printf("GF108_REGRESS: %s\n", rc ? "FAIL" : "PASS");
   return rc;
}
