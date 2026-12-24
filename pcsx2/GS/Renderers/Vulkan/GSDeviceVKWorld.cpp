// AVP:E's passes over the 3D world, in Vulkan. Fork-local.

#include "GS/Renderers/Vulkan/GSDeviceVK.h"

#include "GS/GSPerfMon.h"
#include "GS/Renderers/Vulkan/VKBuilders.h"
#include "GS/Renderers/Vulkan/VKShaderCache.h"

#include "common/Console.h"
#include "common/ScopedGuard.h"

namespace
{
	constexpr std::array<const char*, static_cast<size_t>(AVPE::WorldPass::Count)> PassNames = {
		"DISTANCE", "SHADE", "SOFTEN", "PUT_SHADE", "BRIGHT", "BLUR", "PUT_GLOW"};

	GSTexture::Format TargetOf(const AVPE::WorldPass pass)
	{
		switch (pass)
		{
			case AVPE::WorldPass::Distance:
				return GSTexture::Format::DepthColor;
			case AVPE::WorldPass::Shade:
			case AVPE::WorldPass::Soften:
				return GSTexture::Format::UNorm8;
			default:
				return GSTexture::Format::Color;
		}
	}
} // namespace

bool GSDeviceVK::CompileWorldPass(const AVPE::WorldPass pass)
{
	const std::optional<std::string> source = ReadShaderSource("shaders/vulkan/world.glsl");
	if (!source)
		return false;
	if (m_world_pipeline_layout == VK_NULL_HANDLE)
	{
		Vulkan::DescriptorSetLayoutBuilder dslb;
		dslb.SetPushFlag();
		dslb.AddBinding(0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
		dslb.AddBinding(1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
		if ((m_world_ds_layout = dslb.Create(m_device)) == VK_NULL_HANDLE)
			return false;
		Vulkan::PipelineLayoutBuilder plb;
		plb.AddPushConstants(VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(AVPE::WorldConstants));
		plb.AddDescriptorSet(m_world_ds_layout);
		if ((m_world_pipeline_layout = plb.Create(m_device)) == VK_NULL_HANDLE)
			return false;
	}
	const VkShaderModule vs = GetUtilityVertexShader(*source, "vs_main");
	if (vs == VK_NULL_HANDLE)
		return false;
	const ScopedGuard vs_guard([this, vs]() { vkDestroyShaderModule(m_device, vs, nullptr); });
	const std::string text = std::string("#define ") + PassNames[static_cast<size_t>(pass)] + " 1\n" + *source;
	const VkShaderModule fs = GetUtilityFragmentShader(text, "ps_main");
	if (fs == VK_NULL_HANDLE)
		return false;
	const ScopedGuard fs_guard([this, fs]() { vkDestroyShaderModule(m_device, fs, nullptr); });

	Vulkan::GraphicsPipelineBuilder gpb;
	gpb.SetPipelineLayout(m_world_pipeline_layout);
	gpb.SetDynamicViewportAndScissorState();
	gpb.SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	gpb.SetNoCullRasterizationState();
	gpb.SetNoDepthTestState();
	// The picture's alpha is the game's.
	constexpr VkColorComponentFlags Colours = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
	if (pass == AVPE::WorldPass::PutShade)
		gpb.SetBlendAttachment(0, true, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, Colours);
	else if (pass == AVPE::WorldPass::PutGlow)
		gpb.SetBlendAttachment(0, false, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, Colours);
	else
		gpb.SetNoBlendingState();
	gpb.SetRenderPass(GetRenderPass(LookupNativeFormat(TargetOf(pass)), VK_FORMAT_UNDEFINED, VK_ATTACHMENT_LOAD_OP_LOAD), 0);
	gpb.SetVertexShader(vs);
	gpb.SetFragmentShader(fs);
	m_world_pipelines[static_cast<size_t>(pass)] = gpb.Create(m_device, g_vulkan_shader_cache->GetPipelineCache(true), false);
	return m_world_pipelines[static_cast<size_t>(pass)] != VK_NULL_HANDLE;
}

bool GSDeviceVK::PrepareWorldPasses()
{
	if (m_world_state == WorldState::Unknown)
	{
		m_world_state = WorldState::Ready;
		for (u32 pass = 0; pass < static_cast<u32>(AVPE::WorldPass::Count); pass++)
		{
			if (CompileWorldPass(static_cast<AVPE::WorldPass>(pass)))
				continue;
			Console.Error("VK: the passes over the world do not compile, they stay off");
			m_world_state = WorldState::Broken;
			break;
		}
	}
	return m_world_state == WorldState::Ready;
}

void GSDeviceVK::RunWorldPass(const AVPE::WorldPass pass, GSTexture* const first, GSTexture* const second, GSTexture* const target, const AVPE::WorldConstants& constants)
{
	EndRenderPass();
	GSTextureVK* const first_vk = static_cast<GSTextureVK*>(first);
	GSTextureVK* const second_vk = static_cast<GSTextureVK*>(second ? second : first);
	first_vk->CommitClear();
	first_vk->TransitionToLayout(GSTextureVK::Layout::ShaderReadOnly);
	second_vk->TransitionToLayout(GSTextureVK::Layout::ShaderReadOnly);

	const GSVector4i area = target->GetRect();
	OMSetRenderTargets(target, nullptr, area);
	const bool all_new = pass != AVPE::WorldPass::PutShade && pass != AVPE::WorldPass::PutGlow;
	BeginRenderPass(GetRenderPass(LookupNativeFormat(target->GetFormat()), VK_FORMAT_UNDEFINED, all_new ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD), area);
	target->SetState(GSTexture::State::Dirty);

	const VkCommandBuffer commands = GetCurrentCommandBuffer();
	Vulkan::DescriptorSetUpdateBuilder dsub;
	dsub.AddCombinedImageSamplerDescriptorWrite(VK_NULL_HANDLE, 0, first_vk->GetView(), m_linear_sampler, first_vk->GetVkLayout());
	dsub.AddCombinedImageSamplerDescriptorWrite(VK_NULL_HANDLE, 1, second_vk->GetView(), m_linear_sampler, second_vk->GetVkLayout());
	dsub.PushUpdate(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_world_pipeline_layout, 0, false);
	vkCmdPushConstants(commands, m_world_pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(constants), &constants);
	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_world_pipelines[static_cast<size_t>(pass)]);
	const VkViewport viewport = {0.0f, 0.0f, static_cast<float>(area.z), static_cast<float>(area.w), 0.0f, 1.0f};
	const VkRect2D scissor = {{0, 0}, {static_cast<u32>(area.z), static_cast<u32>(area.w)}};
	vkCmdSetViewport(commands, 0, 1, &viewport);
	vkCmdSetScissor(commands, 0, 1, &scissor);
	g_perfmon.Put(GSPerfMon::DrawCalls, 1);
	vkCmdDraw(commands, 3, 1, 0, 0);
	EndRenderPass();

	target->SetState(GSTexture::State::Dirty);
	// The core sets everything anew before its next draw.
	m_dirty_flags = ALL_DIRTY_STATE;
	m_current_pipeline_layout = PipelineLayout::Undefined;
	// The distance may go now, and mist is drawn with it anew.
	m_tfx_textures[TFX_TEXTURE_PRIMID] = m_null_texture.get();
}

void GSDeviceVK::DestroyWorldPasses()
{
	for (VkPipeline& pipeline : m_world_pipelines)
	{
		if (pipeline != VK_NULL_HANDLE)
			vkDestroyPipeline(m_device, pipeline, nullptr);
		pipeline = VK_NULL_HANDLE;
	}
	if (m_world_pipeline_layout != VK_NULL_HANDLE)
		vkDestroyPipelineLayout(m_device, m_world_pipeline_layout, nullptr);
	if (m_world_ds_layout != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(m_device, m_world_ds_layout, nullptr);
	m_world_pipeline_layout = VK_NULL_HANDLE;
	m_world_ds_layout = VK_NULL_HANDLE;
	m_world_state = WorldState::Unknown;
}
