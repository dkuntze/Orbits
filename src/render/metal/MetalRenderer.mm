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
#include <cstring>
#include <simd/simd.h>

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
    // render pipeline
    id<MTLRenderPipelineState> renderPSO = nil;
    id<MTLDepthStencilState>   depthState = nil;
    // one instanced mesh (this app uses a single sphere mesh)
    id<MTLBuffer> vbuf = nil;      // Vertex[]
    id<MTLBuffer> ibuf = nil;      // uint32 indices
    id<MTLBuffer> instbuf = nil;   // PositionScaled[]
    NSUInteger    indexCount = 0;
    simd_float4x4 mvp;             // set by setMatrices
    MTLTriangleFillMode fillMode = MTLTriangleFillModeFill;
    NSString*     shaderDir = @"src/render/metal/shaders"; // runtime load
    // compute pipeline
    id<MTLComputePipelineState> integratePSO = nil;
    id<MTLBuffer> bodyA = nil;     // ping
    id<MTLBuffer> bodyB = nil;     // pong
    NSUInteger    bodyCount = 0;
};

static id<MTLLibrary> loadLibrary(id<MTLDevice> dev, NSString* path) {
    NSError* err = nil;
    NSString* src = [NSString stringWithContentsOfFile:path
                                              encoding:NSUTF8StringEncoding error:&err];
    if (!src) { NSLog(@"read %@ failed: %@", path, err); return nil; }
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&err];
    if (!lib) { NSLog(@"compile %@ failed: %@", path, err); }
    return lib;
}

static id<MTLRenderPipelineState> buildRenderPSO(id<MTLDevice> dev, id<MTLLibrary> lib) {
    MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction   = [lib newFunctionWithName:@"vs_main"];
    d.fragmentFunction = [lib newFunctionWithName:@"fs_main"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!pso) { NSLog(@"render PSO error: %@", err); }
    return pso;
}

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

MeshHandle MetalRenderer::createInstancedMesh(const std::vector<Vertex>& verts,
                                              const std::vector<uint32_t>& indices,
                                              size_t maxInstances) {
    id<MTLLibrary> lib = loadLibrary(impl_->device,
        [impl_->shaderDir stringByAppendingPathComponent:@"bodies.metal"]);
    impl_->renderPSO = buildRenderPSO(impl_->device, lib);

    MTLDepthStencilDescriptor* ds = [[MTLDepthStencilDescriptor alloc] init];
    ds.depthCompareFunction = MTLCompareFunctionLess;
    ds.depthWriteEnabled = YES;
    impl_->depthState = [impl_->device newDepthStencilStateWithDescriptor:ds];

    impl_->vbuf = [impl_->device newBufferWithBytes:verts.data()
        length:verts.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
    impl_->ibuf = [impl_->device newBufferWithBytes:indices.data()
        length:indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    impl_->instbuf = [impl_->device newBufferWithLength:maxInstances*sizeof(PositionScaled)
        options:MTLResourceStorageModeShared];
    impl_->indexCount = indices.size();
    return 1; // single mesh handle
}

void MetalRenderer::updateInstances(MeshHandle, const std::vector<PositionScaled>& inst) {
    memcpy(impl_->instbuf.contents, inst.data(), inst.size()*sizeof(PositionScaled));
}

void MetalRenderer::setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) {
    glm::mat4 m = proj * view * model;
    memcpy(&impl_->mvp, &m[0][0], sizeof(float)*16); // glm & simd are both column-major
}

void MetalRenderer::setWireframe(bool on) {
    impl_->fillMode = on ? MTLTriangleFillModeLines : MTLTriangleFillModeFill;
}

void MetalRenderer::drawInstanced(MeshHandle, uint32_t instanceCount) {
    [impl_->encoder setRenderPipelineState:impl_->renderPSO];
    [impl_->encoder setDepthStencilState:impl_->depthState];
    [impl_->encoder setTriangleFillMode:impl_->fillMode];
    [impl_->encoder setVertexBuffer:impl_->vbuf offset:0 atIndex:0];
    [impl_->encoder setVertexBuffer:impl_->instbuf offset:0 atIndex:1];
    [impl_->encoder setVertexBytes:&impl_->mvp length:sizeof(impl_->mvp) atIndex:2];
    [impl_->encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                               indexCount:impl_->indexCount
                                indexType:MTLIndexTypeUInt32
                              indexBuffer:impl_->ibuf
                        indexBufferOffset:0
                            instanceCount:instanceCount];
}

ComputeHandle MetalRenderer::createComputePipeline(size_t bodyCount) {
    id<MTLLibrary> lib = loadLibrary(impl_->device,
        [impl_->shaderDir stringByAppendingPathComponent:@"integrate.metal"]);
    NSError* err = nil;
    id<MTLFunction> fn = [lib newFunctionWithName:@"integrate"];
    impl_->integratePSO = [impl_->device newComputePipelineStateWithFunction:fn error:&err];
    if (!impl_->integratePSO) { NSLog(@"compute PSO error: %@", err); }
    impl_->bodyCount = bodyCount;
    NSUInteger bytes = bodyCount * sizeof(Body4);
    impl_->bodyA = [impl_->device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    impl_->bodyB = [impl_->device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    return 1;
}

void MetalRenderer::uploadBodies(ComputeHandle, const std::vector<Body4>& bodies) {
    NSUInteger bytes = bodies.size() * sizeof(Body4);
    memcpy(impl_->bodyA.contents, bodies.data(), bytes); // seed both buffers
    memcpy(impl_->bodyB.contents, bodies.data(), bytes);
}

const Body4* MetalRenderer::stepSimulation(ComputeHandle, float dt, uint32_t count) {
    struct { float dt; uint32_t count; } params = { dt, count };
    id<MTLCommandBuffer> cb = [impl_->queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
    [enc setComputePipelineState:impl_->integratePSO];
    [enc setBuffer:impl_->bodyA offset:0 atIndex:0]; // current
    [enc setBuffer:impl_->bodyB offset:0 atIndex:1]; // next
    [enc setBytes:&params length:sizeof(params) atIndex:2];
    MTLSize grid = MTLSizeMake(count, 1, 1);
    MTLSize tg   = MTLSizeMake(32, 1, 1);
    [enc dispatchThreads:grid threadsPerThreadgroup:tg];
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];              // synchronous — parity with GL readback
    std::swap(impl_->bodyA, impl_->bodyB); // ping-pong
    return static_cast<const Body4*>(impl_->bodyA.contents); // now holds newest
}

Renderer* makeRenderer() { return new MetalRenderer(); }
