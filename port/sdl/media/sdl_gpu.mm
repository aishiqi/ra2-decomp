// SPDX-License-Identifier: MIT
// Presents the RGB565 primary on the GPU: the pixels go to Metal as they are, and a shader does
// the colour conversion and the scaling inside SDL's own render pass.

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL.h>
#include <objc/runtime.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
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

// A quad's corners in clip space and texture coordinates; how its texels are filtered.
struct Quad_Corners { float Dst[4]; float Src[4]; };
struct Quad_Filter { float Size[2]; float Footprint[2]; int Average; int Pad[3]; };

// Shrinking averages every texel under an output pixel, so whole fractions such as 1/2 and 1/3
// are exact box filters; otherwise the sampler filters.
char const Shader[] =
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"struct V { float4 pos [[position]]; float2 uv; };\n"
	"struct Q { float4 dst; float4 src; };\n"
	"struct F { float2 size; float2 foot; int average; int pad[3]; };\n"
	"vertex V cover(uint id [[vertex_id]], constant Q & q [[buffer(0)]]) {\n"
	"  float2 p = float2((id & 1) ? 1.0 : 0.0, (id & 2) ? 1.0 : 0.0);\n"
	"  V v; v.pos = float4(mix(q.dst.x, q.dst.z, p.x), mix(q.dst.y, q.dst.w, p.y), 0.0, 1.0);\n"
	"  v.uv = mix(q.src.xy, q.src.zw, p); return v;\n"
	"}\n"
	"fragment float4 shade(V in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant F & f [[buffer(0)]]) {\n"
	"  if (f.average != 0) {\n"
	"    int nx = clamp(int(ceil(f.foot.x - 0.01)), 1, 8), ny = clamp(int(ceil(f.foot.y - 0.01)), 1, 8);\n"
	"    float2 step = f.foot / float2(nx, ny);\n"
	"    float2 start = in.uv * f.size - f.foot * 0.5 + step * 0.5;\n"
	"    float3 sum = float3(0.0);\n"
	"    for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) sum += t.sample(s, (start + float2(i, j) * step) / f.size).rgb;\n"
	"    return float4(sum / float(nx * ny), 1.0);\n"
	"  }\n"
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
#if TARGET_OS_SIMULATOR
	// The simulator's GPU claims the family but has no RGB565 textures.
	Device = nil;
#endif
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

// Fetches the layer's next drawable on its own thread, since the layer makes its caller wait
// until the display has freed one. One is kept ready, and the game takes it without waiting.
static dispatch_queue_t FetchQueue = nil;
static NSCondition * FetchLock = nil;
static id<CAMetalDrawable> Fetched = nil;
static bool Fetching = false;

@interface RA2FetchedLayer : CAMetalLayer
@end

@implementation RA2FetchedLayer
- (void)fetchAhead
{
	Fetching = true;
	dispatch_async(FetchQueue, ^{
		@autoreleasepool {
			id<CAMetalDrawable> drawable = [super nextDrawable];
			[FetchLock lock];
			Fetched = drawable;
			Fetching = false;
			[FetchLock broadcast];
			[FetchLock unlock];
		}
	});
}

- (id<CAMetalDrawable>)nextDrawable
{
	[FetchLock lock];
	while (Fetching) [FetchLock wait];
	id<CAMetalDrawable> drawable = Fetched;
	Fetched = nil;
	CGSize size = self.drawableSize;
	// One fetched before the window changed size no longer fits it.
	if (drawable != nil && (drawable.texture.width != (NSUInteger)size.width || drawable.texture.height != (NSUInteger)size.height)) drawable = nil;
	if (drawable == nil) drawable = [super nextDrawable];
	[self fetchAhead];
	[FetchLock unlock];
	return drawable;
}
@end

void RA2_Gpu_Fetch_Ahead(SDL_Renderer * renderer)
{
	CAMetalLayer * layer = (__bridge CAMetalLayer *)SDL_RenderGetMetalLayer(renderer);
	if (layer == nil || object_getClass(layer) != [CAMetalLayer class]) return;
	FetchQueue = dispatch_queue_create("ra2.drawables", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
	FetchLock = [NSCondition new];
	Fetched = nil;
	object_setClass(layer, [RA2FetchedLayer class]);
}

bool RA2_Gpu_Present_Ready(void)
{
	if (FetchLock == nil) return true;
	[FetchLock lock];
	bool ready = !Fetching;
	[FetchLock unlock];
	return ready;
}

void RA2_Gpu_Forget_Primary(void)
{
	SharedPixels = NULL;
	SharedBuffer = nil;
	SharedTexture = nil;
}

bool RA2_Gpu_Draw(SDL_Renderer * renderer, void const * pixels, int pitch, int rows, int width, int height, RA2_Gpu_Quad const * quads, int count, bool nearest)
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

		if (output_w <= 0 || output_h <= 0) return true;
		MTLViewport viewport = { 0.0, 0.0, (double)output_w, (double)output_h, 0.0, 1.0 };
		MTLScissorRect scissor = { 0, 0, (NSUInteger)output_w, (NSUInteger)output_h };
		[encoder setRenderPipelineState:Pipeline];
		[encoder setViewport:viewport];
		[encoder setScissorRect:scissor];
		[encoder setFragmentTexture:texture atIndex:0];
		for (int i = 0; i < count; i++) {
			RA2_Gpu_Quad const & q = quads[i];
			if (q.SrcW <= 0 || q.SrcH <= 0 || q.DstW <= 0 || q.DstH <= 0) continue;
			float x0 = (view.x + q.DstX) * sx, y0 = (view.y + q.DstY) * sy;
			float x1 = (view.x + q.DstX + q.DstW) * sx, y1 = (view.y + q.DstY + q.DstH) * sy;
			Quad_Corners corners = {
				{ x0 / output_w * 2.0f - 1.0f, 1.0f - y0 / output_h * 2.0f, x1 / output_w * 2.0f - 1.0f, 1.0f - y1 / output_h * 2.0f },
				{ q.SrcX / width, q.SrcY / height, (q.SrcX + q.SrcW) / width, (q.SrcY + q.SrcH) / height },
			};
			// Output pixels per texel decide the filter: the battlefield at a whole ratio stays sharp.
			float ratio = fminf((x1 - x0) / q.SrcW, (y1 - y0) / q.SrcH);
			bool whole = fabsf(ratio - roundf(ratio)) < 0.01f;
			Quad_Filter filter = { { (float)width, (float)height }, { q.SrcW / (x1 - x0), q.SrcH / (y1 - y0) }, ratio < 0.995f ? 1 : 0, { 0, 0, 0 } };
			bool sharp = filter.Average != 0 || (q.Scaled ? whole : nearest);
			[encoder setVertexBytes:&corners length:sizeof(corners) atIndex:0];
			[encoder setFragmentBytes:&filter length:sizeof(filter) atIndex:0];
			[encoder setFragmentSamplerState:(sharp ? Nearest : Linear) atIndex:0];
			[encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
		}
	}
	return true;
}
