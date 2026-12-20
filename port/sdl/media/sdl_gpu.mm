// SPDX-License-Identifier: MIT
// Presents the RGB565 primary on the GPU: the pixels go to Metal as they are, and a shader does
// the colour conversion and the scaling inside SDL's own render pass.

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "sdl_gpu.h"

namespace {

// The layer keeps up to three drawables in flight, so a frame's upload never reuses a buffer the
// GPU may still be reading.
enum { FRAMES = 3 };

id<MTLDevice> Device = nil;
id<MTLRenderPipelineState> Pipeline = nil;
id<MTLSamplerState> Nearest = nil;
id<MTLSamplerState> Linear = nil;
id<MTLBuffer> Buffers[FRAMES];
id<MTLTexture> Textures[FRAMES];
int Width = 0, Height = 0, Pitch = 0, Next = 0;
bool Failed = false;

// The primary's own memory as a buffer, and a texture over its visible part.
void const * SharedPixels = NULL;
id<MTLBuffer> SharedBuffer = nil;
id<MTLTexture> SharedTexture = nil;
int SharedWidth = 0, SharedHeight = 0;

char const Shader[] =
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"struct V { float4 pos [[position]]; float2 uv; };\n"
	"vertex V cover(uint id [[vertex_id]]) {\n"
	"  float2 p = float2((id & 1) ? 1.0 : 0.0, (id & 2) ? 1.0 : 0.0);\n"
	"  V v; v.pos = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0); v.uv = p; return v;\n"
	"}\n"
	"fragment float4 shade(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
	"  return float4(t.sample(s, in.uv).rgb, 1.0);\n"
	"}\n";

bool Setup(SDL_Renderer * renderer)
{
	CAMetalLayer * layer = (__bridge CAMetalLayer *)SDL_RenderGetMetalLayer(renderer);
	if (layer == nil) {
		fprintf(stderr, "[gpu] the renderer is not Metal; colour conversion stays on the CPU\n");
		return false;
	}
	Device = layer.device;
	if (Device == nil || ![Device supportsFamily:MTLGPUFamilyApple1]) {
		fprintf(stderr, "[gpu] this GPU has no 16-bit RGB565 textures; colour conversion stays on the CPU\n");
		return false;
	}
	NSError * error = nil;
	id<MTLLibrary> library = [Device newLibraryWithSource:[NSString stringWithUTF8String:Shader] options:nil error:&error];
	if (library == nil) {
		fprintf(stderr, "[gpu] shader: %s\n", error.localizedDescription.UTF8String);
		return false;
	}
	MTLRenderPipelineDescriptor * pipe = [MTLRenderPipelineDescriptor new];
	pipe.vertexFunction = [library newFunctionWithName:@"cover"];
	pipe.fragmentFunction = [library newFunctionWithName:@"shade"];
	pipe.colorAttachments[0].pixelFormat = layer.pixelFormat;
	Pipeline = [Device newRenderPipelineStateWithDescriptor:pipe error:&error];
	if (Pipeline == nil) {
		fprintf(stderr, "[gpu] pipeline: %s\n", error.localizedDescription.UTF8String);
		return false;
	}
	MTLSamplerDescriptor * sampler = [MTLSamplerDescriptor new];
	sampler.sAddressMode = MTLSamplerAddressModeClampToEdge;
	sampler.tAddressMode = MTLSamplerAddressModeClampToEdge;
	sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterNearest;
	Nearest = [Device newSamplerStateWithDescriptor:sampler];
	sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterLinear;
	Linear = [Device newSamplerStateWithDescriptor:sampler];
	fprintf(stderr, "[gpu] colour conversion and scaling run on %s\n", Device.name.UTF8String);
	return true;
}

// Linear textures over shared buffers, so an upload is a plain row copy with no tiling.
bool Resize(int width, int height)
{
	if (width == Width && height == Height && Textures[0] != nil) return true;
	NSUInteger align = [Device minimumLinearTextureAlignmentForPixelFormat:MTLPixelFormatB5G6R5Unorm];
	NSUInteger pitch = ((NSUInteger)width * 2 + align - 1) / align * align;
	MTLTextureDescriptor * desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatB5G6R5Unorm width:width height:height mipmapped:NO];
	desc.storageMode = MTLStorageModeShared;
	desc.usage = MTLTextureUsageShaderRead;
	for (int i = 0; i < FRAMES; i++) {
		Buffers[i] = [Device newBufferWithLength:pitch * height options:MTLResourceStorageModeShared];
		Textures[i] = [Buffers[i] newTextureWithDescriptor:desc offset:0 bytesPerRow:pitch];
		if (Textures[i] == nil) return false;
	}
	Width = width;
	Height = height;
	Pitch = (int)pitch;
	return true;
}

// A texture that reads the primary where it is, or nil when its memory or pitch does not allow it.
id<MTLTexture> Shared_Texture(void const * pixels, int pitch, int rows, int width, int height)
{
	if (pixels != SharedPixels) {
		SharedPixels = pixels;
		SharedBuffer = nil;
		SharedTexture = nil;
		size_t page = (size_t)getpagesize();
		NSUInteger align = [Device minimumLinearTextureAlignmentForPixelFormat:MTLPixelFormatB5G6R5Unorm];
		if ((uintptr_t)pixels % page != 0 || pitch % align != 0) {
			fprintf(stderr, "[gpu] the primary's rows are not %u-byte aligned; it is copied each frame\n", (unsigned)align);
			return(nil);
		}
		size_t length = ((size_t)pitch * rows + page - 1) / page * page;
		SharedBuffer = [Device newBufferWithBytesNoCopy:(void *)pixels length:length options:MTLResourceStorageModeShared deallocator:nil];
		if (SharedBuffer == nil) {
			fprintf(stderr, "[gpu] the primary cannot be read in place; it is copied each frame\n");
			return(nil);
		}
		SharedWidth = SharedHeight = 0;
		fprintf(stderr, "[gpu] the GPU reads the primary in place\n");
	}
	if (SharedBuffer == nil) return(nil);
	if (SharedTexture == nil || SharedWidth != width || SharedHeight != height) {
		MTLTextureDescriptor * desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatB5G6R5Unorm width:width height:height mipmapped:NO];
		desc.storageMode = MTLStorageModeShared;
		desc.usage = MTLTextureUsageShaderRead;
		SharedTexture = [SharedBuffer newTextureWithDescriptor:desc offset:0 bytesPerRow:pitch];
		SharedWidth = width;
		SharedHeight = height;
	}
	return(SharedTexture);
}

struct Copy_Job {
	unsigned char const * Source;
	int SourcePitch;
	unsigned char * Dest;
	int DestPitch;
	int RowBytes;
	int Height;
	int Bands;
};

void Copy_Band(void * context, size_t band)
{
	Copy_Job const * job = (Copy_Job const *)context;
	int first = (int)(job->Height * band / job->Bands);
	int last = (int)(job->Height * (band + 1) / job->Bands);
	for (int y = first; y < last; y++) {
		memcpy(job->Dest + (size_t)y * job->DestPitch, job->Source + (size_t)y * job->SourcePitch, job->RowBytes);
	}
}

}

void RA2_Gpu_Forget_Primary(void)
{
	SharedPixels = NULL;
	SharedBuffer = nil;
	SharedTexture = nil;
}

bool RA2_Gpu_Draw(SDL_Renderer * renderer, void const * pixels, int pitch, int rows, int width, int height, bool nearest)
{
	if (Failed || renderer == NULL || pixels == NULL || width <= 0 || height <= 0) return false;
	@autoreleasepool {
		if (Pipeline == nil && !Setup(renderer)) { Failed = true; return false; }
		id<MTLTexture> texture = Shared_Texture(pixels, pitch, rows, width, height);
		if (texture == nil && !Resize(width, height)) {
			fprintf(stderr, "[gpu] no %dx%d texture; colour conversion stays on the CPU\n", width, height);
			Failed = true;
			return false;
		}

		// Where SDL would draw a texture copied to the whole viewport, in output pixels.
		SDL_Rect view;
		float sx = 1.0f, sy = 1.0f;
		int output_w = 0, output_h = 0;
		SDL_RenderGetViewport(renderer, &view);
		SDL_RenderGetScale(renderer, &sx, &sy);
		SDL_GetRendererOutputSize(renderer, &output_w, &output_h);

		id<MTLRenderCommandEncoder> encoder = (__bridge id<MTLRenderCommandEncoder>)SDL_RenderGetMetalCommandEncoder(renderer);
		if (encoder == nil) return true;

		if (texture == nil) {
			int index = Next;
			Next = (Next + 1) % FRAMES;
			Copy_Job job = { (unsigned char const *)pixels, pitch, (unsigned char *)Buffers[index].contents, Pitch, width * 2, height, 8 };
			dispatch_apply_f(job.Bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &job, Copy_Band);
			texture = Textures[index];
		}

		MTLViewport viewport = { view.x * sx, view.y * sy, view.w * sx, view.h * sy, 0.0, 1.0 };
		MTLScissorRect scissor = { 0, 0, (NSUInteger)output_w, (NSUInteger)output_h };
		[encoder setRenderPipelineState:Pipeline];
		[encoder setViewport:viewport];
		[encoder setScissorRect:scissor];
		[encoder setFragmentTexture:texture atIndex:0];
		[encoder setFragmentSamplerState:(nearest ? Nearest : Linear) atIndex:0];
		[encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
	}
	return true;
}
