#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "stream.hpp"
#include <cstdio>

namespace alpine::metal {
namespace {
bool failed(const char *stage,NSError *error=nil) {
    std::fprintf(stderr,"Metal stream %s failed%s%s\n",stage,error ? ": " : "",
                 error ? error.localizedDescription.UTF8String : "");
    return false;
}

struct Slot {
    id<MTLCommandBuffer> command=nil;
    id<MTLBuffer> palette=nil,camera=nil,controls=nil,points=nil,colors=nil,depths=nil;
    id<MTLTexture> color=nil,depth=nil;
};

class MetalStream final : public Stream {
    id<MTLDevice> device=nil;
    id<MTLCommandQueue> queue=nil;
    id<MTLRenderPipelineState> render=nil;
    id<MTLComputePipelineState> inspect=nil;
    id<MTLDepthStencilState> depthState=nil;
    id<MTLBuffer> shapes=nil,vertices=nil,indices=nil;
    Slot frames[slots];
    const size_t count,width,height,pitch;

    id<MTLBuffer> shared(size_t bytes) {
        return [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    }
    id<MTLTexture> target(MTLPixelFormat format) {
        MTLTextureDescriptor *desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                       width:width height:height mipmapped:NO];
        desc.storageMode=MTLStorageModePrivate;
        desc.usage=MTLTextureUsageRenderTarget;
        return [device newTextureWithDescriptor:desc];
    }
    bool upload(const PackedMesh& m) {
        id<MTLCommandBuffer> cmd=[queue commandBuffer];
        id<MTLBlitCommandEncoder> blit=[cmd blitCommandEncoder];
        if (!blit) return failed("static upload");
        auto stage=[&](const void *data,size_t bytes) -> id<MTLBuffer> {
            auto tmp=[device newBufferWithBytes:data length:bytes options:MTLResourceStorageModeShared];
            auto gpu=[device newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
            if (!tmp || !gpu) return nil;
            [blit copyFromBuffer:tmp sourceOffset:0 toBuffer:gpu destinationOffset:0 size:bytes];
            return gpu;
        };
        vertices=stage(m.vertices,count*64);
        indices=stage(m.triangles,m.elements*4);
        shapes=stage(m.shapes,m.shapeCount*16);
        [blit endEncoding];
        if (!vertices || !indices || !shapes) return failed("mesh buffers");
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status!=MTLCommandBufferStatusCompleted) return failed("mesh transfer",cmd.error);
        return true;
    }
public:
    MetalStream(const PackedMesh& m,unsigned w,unsigned h)
        : Stream(m,w,h),count(m.count),width(w),height(h),pitch((size_t(w)*4+255)&~size_t(255)) {}

    ~MetalStream() override {
        for (auto& f:frames) if (f.command) [f.command waitUntilCompleted];
    }

    bool prepare(const char *shader,const PackedMesh& m) {
        device=MTLCreateSystemDefaultDevice();
        queue=[device newCommandQueue];
        if (!queue) return failed("device or command queue");
        std::printf("Metal stream device %s\n",device.name.UTF8String);
        NSError *error=nil;
        NSString *src=[NSString stringWithContentsOfFile:[NSString stringWithUTF8String:shader]
                                        encoding:NSUTF8StringEncoding error:&error];
        if (!src) return failed("shader input",error);
        MTLCompileOptions *options=[MTLCompileOptions new];
        options.languageVersion=MTLLanguageVersion3_1;
        options.mathMode=MTLMathModeSafe;
        id<MTLLibrary> lib=[device newLibraryWithSource:src options:options error:&error];
        if (!lib) return failed("shader compiler",error);
        MTLRenderPipelineDescriptor *p=[MTLRenderPipelineDescriptor new];
        p.vertexFunction=[lib newFunctionWithName:@"packed_skin"];
        p.fragmentFunction=[lib newFunctionWithName:@"packed_shade"];
        p.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
        p.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
        id<MTLFunction> kernel=[lib newFunctionWithName:@"packed_inspect"];
        if (!p.vertexFunction || !p.fragmentFunction || !kernel) return failed("entry points");
        render=[device newRenderPipelineStateWithDescriptor:p error:&error];
        if (!render) return failed("render pipeline",error);
        inspect=[device newComputePipelineStateWithFunction:kernel error:&error];
        if (!inspect) return failed("compute pipeline",error);
        MTLDepthStencilDescriptor *ds=[MTLDepthStencilDescriptor new];
        ds.depthCompareFunction=MTLCompareFunctionLessEqual;
        ds.depthWriteEnabled=YES;
        depthState=[device newDepthStencilStateWithDescriptor:ds];
        if (!depthState) return failed("depth state");
        if (!upload(m)) return false;
        for (auto& f:frames) {
            f.palette=shared(m.bones*64);
            f.camera=shared(64);
            f.controls=shared(m.controlCount*4);
            f.points=shared(count*48);
            f.colors=shared(pitch*height);
            f.depths=shared(pitch*height);
            f.color=target(MTLPixelFormatRGBA8Unorm);
            f.depth=target(MTLPixelFormatDepth32Float);
            if (!f.palette || !f.camera || !f.controls || !f.points || !f.colors ||
                !f.depths || !f.color || !f.depth) return failed("slot allocation");
        }
        return true;
    }

private:
    bool encode(unsigned slot,const Submission& in) override {
        @autoreleasepool {
            Slot& f=frames[slot];
            std::memcpy(f.palette.contents,in.palette,in.paletteFloats*4);
            std::memcpy(f.camera.contents,in.camera,64);
            std::memcpy(f.controls.contents,in.controls,in.controlFloats*4);
            std::memset(f.points.contents,0xff,count*48);
            id<MTLCommandBuffer> cmd=[queue commandBuffer];
            id<MTLComputeCommandEncoder> check=[cmd computeCommandEncoder];
            if (!check) return failed("inspection encoder");
            [check setComputePipelineState:inspect];
            id<MTLBuffer> inputs[]={shapes,vertices,f.palette,f.camera,f.controls};
            for (unsigned i=0;i<5;++i) [check setBuffer:inputs[i] offset:0 atIndex:i];
            [check setBuffer:f.points offset:0 atIndex:5];
            [check dispatchThreadgroups:MTLSizeMake(count,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];
            [check endEncoding];

            MTLRenderPassDescriptor *pass=[MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture=f.color;
            pass.colorAttachments[0].loadAction=MTLLoadActionClear;
            pass.colorAttachments[0].storeAction=MTLStoreActionStore;
            pass.colorAttachments[0].clearColor=MTLClearColorMake(0.035,0.075,0.14,0.0);
            pass.depthAttachment.texture=f.depth;
            pass.depthAttachment.loadAction=MTLLoadActionClear;
            pass.depthAttachment.storeAction=MTLStoreActionStore;
            pass.depthAttachment.clearDepth=1.0;
            id<MTLRenderCommandEncoder> draw=[cmd renderCommandEncoderWithDescriptor:pass];
            if (!draw) return failed("draw encoder");
            [draw setRenderPipelineState:render];
            [draw setDepthStencilState:depthState];
            for (unsigned i=0;i<5;++i) [draw setVertexBuffer:inputs[i] offset:0 atIndex:i];
            for (size_t i=0;i<in.words;i+=2) {
                [draw drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:in.pairs[i+1]
                    indexType:MTLIndexTypeUInt32 indexBuffer:indices
                    indexBufferOffset:size_t(in.pairs[i])*sizeof(uint32_t)];
            }
            [draw endEncoding];

            id<MTLBlitCommandEncoder> blit=[cmd blitCommandEncoder];
            if (!blit) return failed("readback encoder");
            auto copy=[&](id<MTLTexture> src,id<MTLBuffer> dst) {
                [blit copyFromTexture:src sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                      sourceSize:MTLSizeMake(width,height,1) toBuffer:dst destinationOffset:0
                      destinationBytesPerRow:pitch destinationBytesPerImage:pitch*height];
            };
            copy(f.color,f.colors);
            copy(f.depth,f.depths);
            [blit endEncoding];
            f.command=cmd;
            [cmd commit];
            return true;
        }
    }

    bool collect(unsigned slot,const Readback& out) override {
        @autoreleasepool {
            Slot& f=frames[slot];
            id<MTLCommandBuffer> cmd=f.command;
            [cmd waitUntilCompleted];
            f.command=nil;
            if (cmd.status!=MTLCommandBufferStatusCompleted) return failed("execution",cmd.error);
            std::memcpy(out.samples,f.points.contents,count*48);
            for (size_t y=0;y<height;++y) {
                std::memcpy(out.rgba+4*y*width,static_cast<const uint8_t*>(f.colors.contents)+y*pitch,width*4);
                std::memcpy(out.depth+y*width,static_cast<const uint8_t*>(f.depths.contents)+y*pitch,width*4);
            }
            return true;
        }
    }
};
}

std::unique_ptr<Stream> open_stream(const char *shader,const PackedMesh& mesh,
                                   unsigned width,unsigned height) {
    @autoreleasepool {
        if (!shader || !mesh.valid() || !width || !height || width>16384 || height>16384)
            return nullptr;
        auto stream=std::make_unique<MetalStream>(mesh,width,height);
        if (!stream->prepare(shader,mesh)) return nullptr;
        return stream;
    }
}
}
