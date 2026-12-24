// rmlui_render_gpu.h — RmlUi's render interface on the RenderDevice: indexed textured draws recorded
// into the sink pass the present hands BeginFrame. No depth, premultiplied-alpha blend.
// RmlUi compiles geometry while it renders, inside the open pass, so a frame's new geometry is staged and
// uploaded by one copy submit at EndFrame, ahead of the frame's own submit that draws it.
#pragma once
#include <RmlUi/Core/RenderInterface.h>
#include <SDL3/SDL.h>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace psx::render {
class RenderDevice;
} // namespace psx::render

class RmlRenderInterfaceGpu final : public Rml::RenderInterface {
public:
  explicit RmlRenderInterfaceGpu(psx::render::RenderDevice &device);
  ~RmlRenderInterfaceGpu() override;
  RmlRenderInterfaceGpu(const RmlRenderInterfaceGpu &) = delete;
  RmlRenderInterfaceGpu &operator=(const RmlRenderInterfaceGpu &) = delete;

  // This frame's command buffer, open pass and full target size; RenderGeometry records into the pass.
  void BeginFrame(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *rp, int win_w, int win_h);
  void EndFrame();

  Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                              Rml::Span<const int> indices) override;
  void
  RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
  void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
  Rml::TextureHandle LoadTexture(Rml::Vector2i &texture_dimensions, const Rml::String &source) override;
  Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i source_dimensions) override;
  void ReleaseTexture(Rml::TextureHandle texture) override;
  void EnableScissorRegion(bool enable) override;
  void SetScissorRegion(Rml::Rectanglei region) override;

private:
  // Vertices, then indices from `indexOffset`, in one buffer.
  struct Geometry {
    SDL_GPUBuffer *buffer = nullptr;
    uint32_t indexOffset = 0;
    uint32_t indexCount = 0;
  };
  // A compiled buffer's bytes at `offset` in mStaged, not yet uploaded.
  struct PendingUpload {
    SDL_GPUBuffer *buffer = nullptr;
    uint32_t offset = 0;
    uint32_t size = 0;
  };

  void Stage(SDL_GPUBuffer *buffer, std::span<const std::byte> vertices, std::span<const std::byte> indices);
  void FlushUploads();

  psx::render::RenderDevice &mDevice;
  SDL_GPUGraphicsPipeline *mPipe = nullptr;

  SDL_GPUCommandBuffer *mCmd = nullptr;
  SDL_GPURenderPass *mRp = nullptr;
  int mWinW = 0;
  int mWinH = 0;
  bool mActive = false;
  bool mScissorEnabled = false;
  SDL_Rect mScissor = {};

  std::unordered_map<Rml::CompiledGeometryHandle, Geometry> mGeometries;
  std::unordered_map<Rml::TextureHandle, SDL_GPUTexture *> mTextures;
  std::vector<std::byte> mStaged;
  std::vector<PendingUpload> mPending;
  std::vector<SDL_GPUBuffer *> mRetired; // released inside a frame, freed at its end
  SDL_GPUTransferBuffer *mUpload = nullptr;
  uint32_t mUploadSize = 0;
  Rml::CompiledGeometryHandle mNextGeometry = 1;
  Rml::TextureHandle mNextTexture = 1;
  SDL_GPUTexture *mWhiteTex = nullptr;
};
