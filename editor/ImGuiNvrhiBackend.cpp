#include "ImGuiNvrhiBackend.h"
#include <verya/core/Log.h>
#include <verya/rhi/ShaderCompiler.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <unordered_map>

namespace verya {

namespace {

struct ImGuiUniformData
{
	float scale[2];
	float translate[2];
};

struct ImGuiVertexGpu
{
	float pos[2];
	float uv[2];
	float col[4];
};

}

struct ImGuiNvrhiBackend::Impl
{
	nvrhi::IDevice *device = nullptr;
	nvrhi::ShaderHandle vertShader;
	nvrhi::ShaderHandle fragShader;
	nvrhi::InputLayoutHandle inputLayout;
	nvrhi::BindingLayoutHandle bindingLayout;
	nvrhi::BufferHandle ubo;
	nvrhi::SamplerHandle sampler;
	nvrhi::BufferHandle vertexBuffer;
	nvrhi::BufferHandle indexBuffer;
	uint32 vertCap = 0;
	uint32 idxCap = 0;
	nvrhi::IFramebuffer *cachedFb = nullptr;
	nvrhi::GraphicsPipelineHandle pipeline;
	std::unordered_map<int, std::unique_ptr<Texture2D>> managedTextures;
	std::unordered_map<nvrhi::ITexture *, nvrhi::BindingSetHandle> bindingSets;
	nvrhi::CommandListHandle uploadCmd;
	std::vector<ImGuiVertexGpu> scratchVerts;
	std::vector<uint32> scratchIndices;

	void updateImGuiTexture(ImTextureData *tex)
	{
		if (!tex || !device)
			return;
		if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
		{
			if (!uploadCmd)
				uploadCmd = device->createCommandList();
			if (!uploadCmd)
				return;
			auto t = std::make_unique<Texture2D>();
			if (t->createFromRGBA8(device, uploadCmd, static_cast<uint32>(tex->Width), static_cast<uint32>(tex->Height), static_cast<const uint8 *>(tex->GetPixels()), TextureFilter::LINEAR, "ImGuiManagedTex"))
			{
				nvrhi::ITexture *raw = t->handle();
				auto oldIt = managedTextures.find(tex->UniqueID);
				if (oldIt != managedTextures.end() && oldIt->second)
					bindingSets.erase(oldIt->second->handle());
				managedTextures[tex->UniqueID] = std::move(t);
				tex->SetTexID(reinterpret_cast<ImTextureID>(raw));
				tex->SetStatus(ImTextureStatus_OK);
			}
		}
		else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
		{
			auto oldIt = managedTextures.find(tex->UniqueID);
			if (oldIt != managedTextures.end())
			{
				if (oldIt->second)
					bindingSets.erase(oldIt->second->handle());
				managedTextures.erase(oldIt);
			}
			tex->SetTexID(ImTextureID_Invalid);
			tex->SetStatus(ImTextureStatus_Destroyed);
		}
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

ImGuiNvrhiBackend::ImGuiNvrhiBackend()
    : impl_(std::make_unique<Impl>())
{
}

ImGuiNvrhiBackend::~ImGuiNvrhiBackend()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool ImGuiNvrhiBackend::initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir)
{
	if (!device || !cmdList)
		return false;

	shutdown();
	impl_->device = device;

	std::string resolvedDir = shaderDir;
	if (resolvedDir.empty())
		resolvedDir = std::filesystem::exists("shaders/imgui_nvrhi.vert") ? "shaders" : (std::string(VERYA_SOURCE_DIR) + "/shaders");

	const std::string cacheDir = resolvedDir + "/.cache";
	impl_->vertShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::VERTEX, resolvedDir + "/imgui_nvrhi.vert", cacheDir);
	impl_->fragShader = ShaderCompiler::loadShaderFromFile(device, ShaderStage::FRAGMENT, resolvedDir + "/imgui_nvrhi.frag", cacheDir);
	if (!impl_->vertShader || !impl_->fragShader)
		return false;

	nvrhi::VertexAttributeDesc attrs[] = {
		nvrhi::VertexAttributeDesc().setName("aPos").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(ImGuiVertexGpu, pos)).setElementStride(sizeof(ImGuiVertexGpu)),
		nvrhi::VertexAttributeDesc().setName("aUV").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(ImGuiVertexGpu, uv)).setElementStride(sizeof(ImGuiVertexGpu)),
		nvrhi::VertexAttributeDesc().setName("aColor").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(ImGuiVertexGpu, col)).setElementStride(sizeof(ImGuiVertexGpu))
	};
	impl_->inputLayout = device->createInputLayout(attrs, 3);

	nvrhi::BindingLayoutDesc layoutDesc;
	layoutDesc.setVisibility(nvrhi::ShaderType::AllGraphics)
	    .setRegisterSpaceAndDescriptorSet(0)
	    .setBindingOffsets(nvrhi::VulkanBindingOffsets{ 0, 0, 0, 0 })
	    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
	    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
	    .addItem(nvrhi::BindingLayoutItem::Sampler(2));
	impl_->bindingLayout = device->createBindingLayout(layoutDesc);

	impl_->ubo = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(ImGuiUniformData), "ImGui_UBO", 64));

	nvrhi::SamplerDesc sDesc;
	sDesc.setAllFilters(true);
	sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
	impl_->sampler = device->createSampler(sDesc);

	ImGuiIO &io = ImGui::GetIO();
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

	return impl_->inputLayout != nullptr && impl_->bindingLayout != nullptr && impl_->ubo != nullptr;
}

void ImGuiNvrhiBackend::shutdown()
{
	if (!impl_)
		return;
	impl_->bindingSets.clear();
	impl_->managedTextures.clear();
	impl_->uploadCmd = nullptr;
	impl_->scratchVerts.clear();
	impl_->scratchIndices.clear();
	impl_->pipeline = nullptr;
	impl_->cachedFb = nullptr;
	impl_->vertexBuffer = nullptr;
	impl_->indexBuffer = nullptr;
	impl_->vertCap = 0;
	impl_->idxCap = 0;
	impl_->sampler = nullptr;
	impl_->ubo = nullptr;
	impl_->bindingLayout = nullptr;
	impl_->inputLayout = nullptr;
	impl_->vertShader = nullptr;
	impl_->fragShader = nullptr;
	impl_->device = nullptr;
	fontTexture_ = Texture2D();
}

bool ImGuiNvrhiBackend::rebuildFontAtlas(nvrhi::IDevice * /*device*/, nvrhi::ICommandList * /*cmdList*/)
{
	// Handled dynamically via ImGui 1.92 ImTextureData requests during renderDrawData
	return true;
}

void ImGuiNvrhiBackend::renderDrawData(ImDrawData *drawData, nvrhi::ICommandList *cmdList, nvrhi::IFramebuffer *targetFramebuffer)
{
	if (!impl_->device || !drawData || !cmdList || !targetFramebuffer)
		return;

	if (drawData->Textures != nullptr)
	{
		for (ImTextureData *tex : *drawData->Textures)
		{
			if (tex->Status != ImTextureStatus_OK)
				impl_->updateImGuiTexture(tex);
		}
	}

	if (drawData->TotalVtxCount <= 0)
		return;

	const int fbW = static_cast<int>(drawData->DisplaySize.x * drawData->FramebufferScale.x);
	const int fbH = static_cast<int>(drawData->DisplaySize.y * drawData->FramebufferScale.y);
	if (fbW <= 0 || fbH <= 0)
		return;

	const uint32 totalVerts = static_cast<uint32>(drawData->TotalVtxCount);
	const uint32 totalIndices = static_cast<uint32>(drawData->TotalIdxCount);

	if (totalVerts > impl_->vertCap)
	{
		impl_->vertCap = std::max(totalVerts, 4096u);
		nvrhi::BufferDesc d;
		d.byteSize = static_cast<uint64>(impl_->vertCap) * sizeof(ImGuiVertexGpu);
		d.isVertexBuffer = true;
		d.debugName = "ImGui_VB";
		d.initialState = nvrhi::ResourceStates::VertexBuffer;
		d.keepInitialState = true;
		impl_->vertexBuffer = impl_->device->createBuffer(d);
	}
	if (totalIndices > impl_->idxCap)
	{
		impl_->idxCap = std::max(totalIndices, 8192u);
		nvrhi::BufferDesc d;
		d.byteSize = static_cast<uint64>(impl_->idxCap) * sizeof(uint32);
		d.isIndexBuffer = true;
		d.debugName = "ImGui_IB";
		d.initialState = nvrhi::ResourceStates::IndexBuffer;
		d.keepInitialState = true;
		impl_->indexBuffer = impl_->device->createBuffer(d);
	}

	impl_->scratchVerts.clear();
	impl_->scratchIndices.clear();
	impl_->scratchVerts.reserve(totalVerts);
	impl_->scratchIndices.reserve(totalIndices);

	for (int n = 0; n < drawData->CmdLists.Size; ++n)
	{
		const ImDrawList *dl = drawData->CmdLists[n];
		for (int i = 0; i < dl->VtxBuffer.Size; ++i)
		{
			const ImDrawVert &v = dl->VtxBuffer[i];
			ImGuiVertexGpu gv;
			gv.pos[0] = v.pos.x;
			gv.pos[1] = v.pos.y;
			gv.uv[0] = v.uv.x;
			gv.uv[1] = v.uv.y;
			gv.col[0] = static_cast<float>((v.col >> 0) & 0xFF) / 255.0f;
			gv.col[1] = static_cast<float>((v.col >> 8) & 0xFF) / 255.0f;
			gv.col[2] = static_cast<float>((v.col >> 16) & 0xFF) / 255.0f;
			gv.col[3] = static_cast<float>((v.col >> 24) & 0xFF) / 255.0f;
			impl_->scratchVerts.push_back(gv);
		}
		for (int i = 0; i < dl->IdxBuffer.Size; ++i)
			impl_->scratchIndices.push_back(static_cast<uint32>(dl->IdxBuffer[i]));
	}

	cmdList->writeBuffer(impl_->vertexBuffer, impl_->scratchVerts.data(), impl_->scratchVerts.size() * sizeof(ImGuiVertexGpu));
	cmdList->writeBuffer(impl_->indexBuffer, impl_->scratchIndices.data(), impl_->scratchIndices.size() * sizeof(uint32));

	ImGuiUniformData ubo{};
	ubo.scale[0] = 2.0f / drawData->DisplaySize.x;
	ubo.scale[1] = 2.0f / drawData->DisplaySize.y;
	ubo.translate[0] = -1.0f - drawData->DisplayPos.x * ubo.scale[0];
	ubo.translate[1] = -1.0f - drawData->DisplayPos.y * ubo.scale[1];
	// Note: NVRHI flips Vulkan viewport Y, so NDC -1 is bottom and +1 is top. Flip scale[1]/translate[1] for top-down ImGui coords:
	ubo.scale[1] = -2.0f / drawData->DisplaySize.y;
	ubo.translate[1] = 1.0f - drawData->DisplayPos.y * ubo.scale[1];
	cmdList->writeBuffer(impl_->ubo, &ubo, sizeof(ubo));

	if (!impl_->pipeline || impl_->cachedFb != targetFramebuffer)
	{
		nvrhi::GraphicsPipelineDesc psoDesc;
		psoDesc.primType = nvrhi::PrimitiveType::TriangleList;
		psoDesc.inputLayout = impl_->inputLayout;
		psoDesc.VS = impl_->vertShader;
		psoDesc.PS = impl_->fragShader;
		psoDesc.bindingLayouts = { impl_->bindingLayout };
		psoDesc.renderState.depthStencilState.depthTestEnable = false;
		psoDesc.renderState.depthStencilState.depthWriteEnable = false;
		psoDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;

		auto &rt0 = psoDesc.renderState.blendState.targets[0];
		rt0.blendEnable = true;
		rt0.srcBlend = nvrhi::BlendFactor::SrcAlpha;
		rt0.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOp = nvrhi::BlendOp::Add;
		rt0.srcBlendAlpha = nvrhi::BlendFactor::One;
		rt0.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
		rt0.blendOpAlpha = nvrhi::BlendOp::Add;

		impl_->pipeline = impl_->device->createGraphicsPipeline(psoDesc, targetFramebuffer->getFramebufferInfo());
		impl_->cachedFb = targetFramebuffer;
	}

	const ImVec2 clipOff = drawData->DisplayPos;
	const ImVec2 clipScale = drawData->FramebufferScale;

	uint32 globalVtxOffset = 0;
	uint32 globalIdxOffset = 0;

	for (int n = 0; n < drawData->CmdLists.Size; ++n)
	{
		const ImDrawList *dl = drawData->CmdLists[n];
		for (int cmdI = 0; cmdI < dl->CmdBuffer.Size; ++cmdI)
		{
			const ImDrawCmd &pcmd = dl->CmdBuffer[cmdI];
			if (pcmd.UserCallback)
				continue;

			const float cMinX = std::max(0.0f, (pcmd.ClipRect.x - clipOff.x) * clipScale.x);
			const float cMinY = std::max(0.0f, (pcmd.ClipRect.y - clipOff.y) * clipScale.y);
			const float cMaxX = std::min(static_cast<float>(fbW), (pcmd.ClipRect.z - clipOff.x) * clipScale.x);
			const float cMaxY = std::min(static_cast<float>(fbH), (pcmd.ClipRect.w - clipOff.y) * clipScale.y);
			if (cMaxX <= cMinX || cMaxY <= cMinY)
				continue;

			nvrhi::ITexture *tex = reinterpret_cast<nvrhi::ITexture *>(pcmd.GetTexID());
			if (!tex)
				tex = fontTexture_.handle();

			nvrhi::IBindingSet *bs = nullptr;
			auto bsIt = impl_->bindingSets.find(tex);
			if (bsIt != impl_->bindingSets.end())
			{
				bs = bsIt->second.Get();
			}
			else
			{
				nvrhi::BindingSetDesc bsDesc;
				bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, impl_->ubo));
				bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tex));
				bsDesc.addItem(nvrhi::BindingSetItem::Sampler(2, impl_->sampler));
				nvrhi::BindingSetHandle handle = impl_->device->createBindingSet(bsDesc, impl_->bindingLayout);
				impl_->bindingSets[tex] = handle;
				bs = handle.Get();
			}

			nvrhi::GraphicsState state;
			state.pipeline = impl_->pipeline;
			state.framebuffer = targetFramebuffer;
			state.viewport.addViewport(nvrhi::Viewport(static_cast<float>(fbW), static_cast<float>(fbH)));
			state.viewport.addScissorRect(nvrhi::Rect(static_cast<int>(cMinX), static_cast<int>(cMaxX), static_cast<int>(cMinY), static_cast<int>(cMaxY)));
			state.bindings = { bs };
			state.vertexBuffers = {
				{ impl_->vertexBuffer, 0, 0 }
			};
			state.indexBuffer = { impl_->indexBuffer, nvrhi::Format::R32_UINT, 0 };
			cmdList->setGraphicsState(state);

			nvrhi::DrawArguments args;
			args.vertexCount = pcmd.ElemCount;
			args.startIndexLocation = globalIdxOffset + pcmd.IdxOffset;
			args.startVertexLocation = globalVtxOffset + pcmd.VtxOffset;
			cmdList->drawIndexed(args);
		}
		globalVtxOffset += static_cast<uint32>(dl->VtxBuffer.Size);
		globalIdxOffset += static_cast<uint32>(dl->IdxBuffer.Size);
	}
}

}
