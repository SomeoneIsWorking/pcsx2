// Vulkan pipelines built before AVP:E needs them. Fork-local.

#include "GS/Renderers/Vulkan/GSDeviceVK.h"

#include "GS/Renderers/Vulkan/VKShaderCache.h"

#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/ScopedGuard.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <set>

namespace
{
	using AVPE::PreparedPipelines;
	using PipelineSelector = GSDeviceVK::PipelineSelector;

	static_assert(sizeof(PipelineSelector) == PreparedPipelines::KeySize);

	PreparedPipelines::Key KeyOf(const PipelineSelector& p)
	{
		PreparedPipelines::Key key;
		std::memcpy(key.data(), &p, sizeof(p));
		return key;
	}

	PipelineSelector SelectorOf(const PreparedPipelines::Key& key)
	{
		PipelineSelector p;
		std::memcpy(&p, key.data(), sizeof(p));
		return p;
	}

	// The same draw as the core has it, without what the world's looks add.
	PipelineSelector Plain(PipelineSelector p)
	{
		p.ps.world_relief = 0;
		p.ps.world_mist = 0;
		p.ps.leaf_edges = 0;
		return p;
	}
} // namespace

u64 GSDeviceVK::PreparedLayout()
{
	// Fields from the front, the middle and the end of each part: a field put in or taken out moves the ones behind it.
	PipelineSelector p;
	p.ps.fog = 1;
	p.ps.fst = 1;
	p.ps.fbmask = 1;
	p.ps.colclip = 1;
	p.ps.dither_adjust = 1;
	p.ps.region_rect = 1;
	p.ps.leaf_edges = 1;
	p.feedback_loop_flags = FeedbackLoopFlag_ReadAndWriteRT;
	p.bs.dst_factor_alpha = 1;
	p.vs.iip = 1;
	p.dss.date_one = 1;
	p.cms.wrgba = 1;
	constexpr u64 Prime = 0x100000001b3;
	u64 mark = 0xcbf29ce484222325;
	for (const u8 byte : KeyOf(p))
		mark = (mark ^ byte) * Prime;
	return mark;
}

std::vector<PreparedPipelines::Key> GSDeviceVK::KeysToPrepare(const std::vector<PreparedPipelines::Key>& seen, const u32 anisotropy, const bool shader_depth_apart)
{
	std::vector<PreparedPipelines::Key> keys;
	std::set<PreparedPipelines::Key> known;
	const auto add = [&](const PipelineSelector& p) {
		if (known.insert(KeyOf(p)).second)
			keys.push_back(KeyOf(p));
	};
	for (const PreparedPipelines::Key& key : seen)
	{
		PipelineSelector p = SelectorOf(key);
		if (p.ps.sw_aniso != 0)
			p.ps.sw_aniso = anisotropy;
		add(p);
	}
	if (anisotropy == 0)
	{
		// Without the filter only the finer textures have smaller sizes to choose from.
		for (const PreparedPipelines::Key& key : std::vector(keys))
		{
			PipelineSelector p = SelectorOf(key);
			p.ps.automatic_lod = 0;
			add(p);
		}
	}
	if (shader_depth_apart)
	{
		// Draws that only test the depth round theirs here, but for flat ones, which the key does not tell apart. The list was recorded elsewhere.
		for (const PreparedPipelines::Key& key : std::vector(keys))
		{
			PipelineSelector p = SelectorOf(key);
			if (p.dss.ztst == ZTST_GEQUAL && !p.dss.zwe)
				p.ps.zfloor = 1;
			add(p);
		}
	}
	// The core keeps the picture's opacity in one of two scales, by what was drawn before, and one scene can come in both.
	for (const PreparedPipelines::Key& key : std::vector(keys))
	{
		PipelineSelector p = SelectorOf(key);
		p.ps.rta_correction = !p.ps.rta_correction;
		add(p);
	}
	return keys;
}

bool GSDeviceVK::CanPrepare(const PipelineSelector& p) const
{
	if (p.ps.HasColorROV() || p.ps.HasDepthROV())
		return m_features.rov;
	if ((p.IsRTFeedbackLoop() || p.IsDepthFeedbackLoop()) && !m_features.texture_barrier)
		return false;
	return !p.IsTestingAndSamplingDepth() || m_features.test_and_sample_depth;
}

void GSDeviceVK::StartPreparedPipelines()
{
	StopPreparedPipelines();
	const std::optional<std::string> list = FileSystem::ReadFileToString(Path::Combine(EmuFolders::Resources, "avpe/known-pipelines.txt").c_str());
	std::vector<PreparedPipelines::Key> keys = PreparedPipelines::Read(list ? *list : std::string(), PreparedLayout());
	if (keys.empty())
		lucent::warn("avpe-pipelines", "no list of pipelines for layout {:016x}: each is built when it is first drawn", PreparedLayout());
	keys = KeysToPrepare(keys, GSConfig.MaxAnisotropy, m_features.shader_depth_apart);
	std::erase_if(keys, [this](const PreparedPipelines::Key& key) {
		const PipelineSelector p = SelectorOf(key);
		return !CanPrepare(p) || m_tfx_pipelines.contains(p);
	});
	m_prepared_pipelines.Start(std::move(keys), [this](const PreparedPipelines::Key& key) {
		return std::bit_cast<PreparedPipelines::Pipeline>(PreparePipeline(SelectorOf(key)));
	});
}

void GSDeviceVK::StopPreparedPipelines()
{
	for (const PreparedPipelines::Pipeline pipeline : m_prepared_pipelines.Stop())
		vkDestroyPipeline(m_device, std::bit_cast<VkPipeline>(pipeline), nullptr);
}

VkPipeline GSDeviceVK::PreparePipeline(const PipelineSelector& p) const
{
	// Modules of its own: the graphics thread has those it keeps to itself.
	const VkShaderModule vs = g_vulkan_shader_cache->GetVertexShader(TFXVertexSource(p.vs));
	const VkShaderModule fs = g_vulkan_shader_cache->GetFragmentShader(TFXFragmentSource(FragmentSelector(p)));
	const ScopedGuard guard([this, vs, fs]() {
		vkDestroyShaderModule(m_device, vs, nullptr);
		vkDestroyShaderModule(m_device, fs, nullptr);
	});
	return CreateTFXPipeline(p, vs, fs);
}

std::optional<VkPipeline> GSDeviceVK::FindPreparedPipeline(const PipelineSelector& p)
{
	const PreparedPipelines::Key key = KeyOf(p);
	const auto keep = [this, &p](const std::optional<PreparedPipelines::Pipeline> prepared) -> std::optional<VkPipeline> {
		if (!prepared)
			return std::nullopt;
		return m_tfx_pipelines.emplace(p, std::bit_cast<VkPipeline>(*prepared)).first->second;
	};
	const PipelineSelector plain = Plain(p);
	if (plain != p)
	{
		if (const std::optional<VkPipeline> ready = keep(m_prepared_pipelines.TakeReady(key)))
			return ready;
		if (const auto it = m_tfx_pipelines.find(plain); it != m_tfx_pipelines.end() && it->second != VK_NULL_HANDLE)
		{
			if (m_prepared_pipelines.Ask(key))
				lucent::info("avpe-pipelines", "built beside the game: {}", PreparedPipelines::Write(key));
			return it->second;
		}
	}
	const std::optional<VkPipeline> prepared = keep(m_prepared_pipelines.Take(key));
	if (!prepared)
		lucent::info("avpe-pipelines", "not prepared: {}", PreparedPipelines::Write(key));
	return prepared;
}
