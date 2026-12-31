#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "probe.hpp"
#include <cstdio>
#include <cstring>

namespace alpine::metal {
static bool fail(const char *stage, NSError *error = nil) {
    std::fprintf(stderr, "Metal %s failed%s%s\n", stage, error ? ": " : "",
                 error ? error.localizedDescription.UTF8String : "");
    return false;
}

bool probe(const char *shader, Mesh m, unsigned width, unsigned height,
           float *samples, uint8_t *rgba, float *depth) {
    @autoreleasepool {
        if (!shader || !samples || !depth || !rgba || !m.vertices || !m.joints || !m.triangles ||
            !m.palette || !m.camera || !m.count || !m.bones || !m.elements || m.elements % 3 ||
            m.count > 65536 || m.bones > 65536 || m.elements > 16777216 ||
            !width || !height || width > 16384 || height > 16384) return fail("packet");
        for (size_t i=0; i<m.elements; ++i)
            if (m.triangles[i] >= m.count) return fail("vertex index");
        for (size_t i=0; i<m.count*4; ++i)
            if (m.joints[i] >= m.bones) return fail("joint index");

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return fail("device");
        std::printf("Metal device %s\n", device.name.UTF8String);
        NSError *error = nil;
        NSString *source = [NSString stringWithContentsOfFile:[NSString stringWithUTF8String:shader]
                                                    encoding:NSUTF8StringEncoding error:&error];
        if (!source) return fail("read shader", error);
        MTLCompileOptions *options = [MTLCompileOptions new];
        options.languageVersion = MTLLanguageVersion3_1;
        options.mathMode = MTLMathModeSafe;
        id<MTLLibrary> lib = [device newLibraryWithSource:source options:options error:&error];
        if (!lib) return fail("compile shader", error);
        MTLRenderPipelineDescriptor *desc = [MTLRenderPipelineDescriptor new];
        desc.vertexFunction = [lib newFunctionWithName:@"skin"];
        desc.fragmentFunction = [lib newFunctionWithName:@"shade"];
        desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        MTLDepthStencilDescriptor *ds = [MTLDepthStencilDescriptor new];
        ds.depthCompareFunction = MTLCompareFunctionLessEqual;
        ds.depthWriteEnabled = YES;
        id<MTLDepthStencilState> depthState = [device newDepthStencilStateWithDescriptor:ds];
        id<MTLFunction> inspect = [lib newFunctionWithName:@"inspect"];
        if (!desc.vertexFunction || !desc.fragmentFunction || !inspect) return fail("entry points");
        id<MTLRenderPipelineState> render = [device newRenderPipelineStateWithDescriptor:desc error:&error];
        if (!render) return fail("render pipeline", error);
        id<MTLComputePipelineState> read = [device newComputePipelineStateWithFunction:inspect error:&error];
        if (!read) return fail("inspection pipeline", error);

        auto upload = [&](const void *p, size_t n) {
            return [device newBufferWithBytes:p length:n options:MTLResourceStorageModeShared];
        };
        id<MTLBuffer> inputs[] = {upload(m.vertices, m.count*48), upload(m.joints, m.count*8),
                                  upload(m.palette, m.bones*64), upload(m.camera, 64)};
        for (auto buffer : inputs) if (!buffer) return fail("vertex buffers");
        id<MTLBuffer> indices = upload(m.triangles, m.elements*2);
        const size_t pitch = (size_t(width)*4+255) & ~size_t(255);
        id<MTLBuffer> points = [device newBufferWithLength:m.count*32 options:MTLResourceStorageModeShared];
        id<MTLBuffer> pixels = [device newBufferWithLength:pitch*height options:MTLResourceStorageModeShared];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                      width:width height:height mipmapped:NO];
        td.storageMode = MTLStorageModePrivate;
        td.usage = MTLTextureUsageRenderTarget;
        id<MTLTexture> target = [device newTextureWithDescriptor:td];
        td.pixelFormat = MTLPixelFormatDepth32Float;
        id<MTLTexture> z = [device newTextureWithDescriptor:td];
        id<MTLBuffer> depths = [device newBufferWithLength:pitch*height options:MTLResourceStorageModeShared];
        if (!depthState || !z || !depths) return fail("depth resources");
        if (!indices || !points || !pixels || !target) return fail("offscreen resources");
        id<MTLCommandQueue> queue = [device newCommandQueue];
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> compute = [cmd computeCommandEncoder];
        if (!compute) return fail("compute encoder");
        [compute setComputePipelineState:read];
        for (unsigned i=0; i<4; ++i) [compute setBuffer:inputs[i] offset:0 atIndex:i];
        [compute setBuffer:points offset:0 atIndex:4];
        [compute dispatchThreadgroups:MTLSizeMake(m.count,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];
        [compute endEncoding];

        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.035,0.075,0.14,0.0);
        pass.depthAttachment.texture = z;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        id<MTLRenderCommandEncoder> draw = [cmd renderCommandEncoderWithDescriptor:pass];
        if (!draw) return fail("render encoder");
        [draw setRenderPipelineState:render];
        [draw setDepthStencilState:depthState];
        for (unsigned i=0; i<4; ++i) [draw setVertexBuffer:inputs[i] offset:0 atIndex:i];
        [draw drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:m.elements
                          indexType:MTLIndexTypeUInt16 indexBuffer:indices indexBufferOffset:0];
        [draw endEncoding];
        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        if (!blit) return fail("blit encoder");
        [blit copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
             sourceSize:MTLSizeMake(width,height,1) toBuffer:pixels destinationOffset:0
             destinationBytesPerRow:pitch destinationBytesPerImage:pitch*height];
        [blit copyFromTexture:z sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
             sourceSize:MTLSizeMake(width,height,1) toBuffer:depths destinationOffset:0
             destinationBytesPerRow:pitch destinationBytesPerImage:pitch*height];
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status != MTLCommandBufferStatusCompleted) return fail("execution", cmd.error);
        std::memcpy(samples, points.contents, m.count*32);
        for (size_t y=0; y<height; ++y)
            std::memcpy(rgba+y*width*4, static_cast<const uint8_t *>(pixels.contents)+y*pitch, width*4);
        for (size_t y=0; y<height; ++y)
            std::memcpy(depth+y*width, static_cast<const uint8_t *>(depths.contents)+y*pitch, width*4);
        return true;
    }
}
}
