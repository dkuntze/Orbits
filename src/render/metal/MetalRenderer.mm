#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Cocoa/Cocoa.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3native.h>

#include "MetalRenderer.h"
#include "../Backend.h"
#include <iostream>

struct MetalRenderer::Impl {
    GLFWwindow*            window        = nullptr;
    id<MTLDevice>          device        = nil;
    id<MTLCommandQueue>    queue         = nil;
    CAMetalLayer*          layer         = nil;
    id<MTLTexture>         depthTex      = nil;
    // frame-scoped:
    id<CAMetalDrawable>         drawable = nil;
    id<MTLCommandBuffer>        cmd      = nil;
    id<MTLRenderCommandEncoder> encoder  = nil;
};

MetalRenderer::MetalRenderer() : impl_(new Impl()) {}
MetalRenderer::~MetalRenderer() { delete impl_; }

void* MetalRenderer::createWindow(int w, int h, const char* title) {
    if (!glfwInit()) { std::cerr << "glfwInit failed\n"; return nullptr; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // Metal, not GL
    impl_->window = glfwCreateWindow(w, h, title, nullptr, nullptr);
    if (!impl_->window) { std::cerr << "glfwCreateWindow failed\n"; return nullptr; }

    impl_->device = MTLCreateSystemDefaultDevice();
    impl_->queue  = [impl_->device newCommandQueue];

    impl_->layer = [CAMetalLayer layer];
    impl_->layer.device = impl_->device;
    impl_->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    impl_->layer.framebufferOnly = YES;

    int fbw, fbh; glfwGetFramebufferSize(impl_->window, &fbw, &fbh);
    impl_->layer.drawableSize = CGSizeMake(fbw, fbh);

    NSWindow* nswin = glfwGetCocoaWindow(impl_->window);
    nswin.contentView.layer = impl_->layer;
    nswin.contentView.wantsLayer = YES;

    // Depth texture sized to the drawable.
    MTLTextureDescriptor* dd =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                           width:fbw height:fbh mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget;
    dd.storageMode = MTLStorageModePrivate;
    impl_->depthTex = [impl_->device newTextureWithDescriptor:dd];

    return impl_->window;
}

void MetalRenderer::beginFrame(glm::vec3 clearColor) {
    impl_->drawable = [impl_->layer nextDrawable];
    impl_->cmd = [impl_->queue commandBuffer];

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = impl_->drawable.texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor =
        MTLClearColorMake(clearColor.r, clearColor.g, clearColor.b, 1.0);
    rp.depthAttachment.texture = impl_->depthTex;
    rp.depthAttachment.loadAction = MTLLoadActionClear;
    rp.depthAttachment.clearDepth = 1.0;

    impl_->encoder = [impl_->cmd renderCommandEncoderWithDescriptor:rp];
}

void MetalRenderer::endFrame() {
    [impl_->encoder endEncoding];
    [impl_->cmd presentDrawable:impl_->drawable];
    [impl_->cmd commit];
    impl_->encoder = nil; impl_->cmd = nil; impl_->drawable = nil;
}

// --- stubs, filled in later tasks ---
MeshHandle MetalRenderer::createInstancedMesh(const std::vector<Vertex>&, const std::vector<uint32_t>&, size_t) { return 0; }
ComputeHandle MetalRenderer::createComputePipeline(const char*, size_t) { return 0; }
void MetalRenderer::uploadBodies(ComputeHandle, const std::vector<Body4>&) {}
const Body4* MetalRenderer::stepSimulation(ComputeHandle, float, uint32_t) { return nullptr; }
void MetalRenderer::updateInstances(MeshHandle, const std::vector<PositionScaled>&) {}
void MetalRenderer::setMatrices(const glm::mat4&, const glm::mat4&, const glm::mat4&) {}
void MetalRenderer::drawInstanced(MeshHandle, uint32_t) {}

Renderer* makeRenderer() { return new MetalRenderer(); }
