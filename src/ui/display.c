/* One pinned game-presentation entry. The panel uses the existing DIRECT
   queue; no desktop window, swap-chain replacement, shader compiler, extra
   device, display mode change or system-wide hook. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <dxgi1_4.h>
#include <d3d12.h>
#include <math.h>
#include "runtime/dispatch.h"
#include "ui/paint.h"
#include "ui/placement.h"

enum { SHOW_SLOT = 0x3e3b498, PRESENT_FRAME = 0x22dbb60, DIRECT_QUEUE = 0x4f829e8, BUFFERS = 4 };

typedef void (*EnginePresent)(uintptr_t, uint32_t, uint32_t, uint8_t, uintptr_t);

typedef struct {
    ID3D12Resource *upload;
    ID3D12CommandAllocator *alloc;
    ID3D12GraphicsCommandList *work;
    uint8_t *bits;
    uint64_t until;
    unsigned revision, width, height, format;
} OverlayFrame;

static struct {
    TandemRead read;
    EnginePresent original;
    uintptr_t image;
    ID3D12Device *device;
    ID3D12Fence *fence;
    uint64_t submitted;
    OverlayFrame buffer[BUFFERS];
    volatile LONG entered, bad, painted, installed;
    uint32_t try_after;
    uint64_t last, frequency;
    _Alignas(8) volatile LONG64 totals;
} draw;

enum {
    U_NONE,
    U_SCREEN,
    U_SWAP,
    U_QUEUE,
    U_FORMAT,
    U_SNAPSHOT,
    U_DEVICE,
    U_RESOURCE,
    U_BARRIER,
    U_UPLOAD,
    U_EXECUTE,
    U_SIZE,
    U_THREAD,
    U_SIGNATURE
};

static uint32_t raster_stride(unsigned w, unsigned pixel) {
    return (w * pixel + 255u) & ~255u;
}

static uint16_t half(float positive) {
    if (positive <= 0)
        return 0;
    if (positive >= 12.f)
        positive = 12.f;
    if (positive < .00006103515625f)
        return (uint16_t)lroundf(positive * 16777216.f);
    uint32_t word;
    memcpy(&word, &positive, sizeof(word));
    return (uint16_t)(((word + 4096u) >> 13) - 0x1c000u);
}

static unsigned pixel_width(unsigned fmt) {
    switch (fmt) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
            return 8;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            return 4;
        default:
            return 0;
    }
}

static void upload(OverlayFrame *f, const UiRaster *v, DXGI_FORMAT fmt, unsigned stride) {
    if (v->revision == f->revision && f->width == v->width && f->height == v->height
        && f->format == (unsigned)fmt)
        return;
    static uint16_t wide[256], pq[256];
    if (!wide[255]) {
        for (int i = 0; i <= 255; i++) {
            double a = i / 255., l = a < .04045 ? a / 12.92 : pow((a + .055) / 1.055, 2.4);
            wide[i] = half((float)(2. * l));
            double m = pow(l * .016, 2610. / 16384.);
            pq[i] = (uint16_t)lround(
                1023
                * pow((3424. / 4096. + 2413. * m / 128.) / (1 + 2392. * m / 128.), 2523. / 32.));
        }
    }
    for (unsigned y = 0; y < v->height; y++) {
        uint32_t *dest = (uint32_t *)(f->bits + y * stride);
        const uint32_t *src = v->bgra + y * v->width;
        for (unsigned x = 0; x < v->width; x++) {
            unsigned rgb = src[x], r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
            if (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT) {
                dest[2 * x] = (uint32_t)wide[r] | ((uint32_t)wide[g] << 16);
                dest[2 * x + 1] = (uint32_t)wide[b] | 0x3c000000u;
            } else if (fmt == DXGI_FORMAT_R10G10B10A2_UNORM) {
                dest[x] = 0xc0000000u | pq[r] | ((uint32_t)pq[g] << 10) | ((uint32_t)pq[b] << 20);
            } else if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM
                       || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
                dest[x] = rgb | 0xff000000u;
            } else
                dest[x] = 0xff000000u | r | (g << 8) | (b << 16);
        }
    }
    f->revision = v->revision;
    f->width = v->width;
    f->height = v->height;
    f->format = (unsigned)fmt;
}

static bool prepare(OverlayFrame *f) {
    ID3D12Device *dev = draw.device;
    if (!f->alloc
        && FAILED(ID3D12Device_CreateCommandAllocator(
            dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&f->alloc)))
        return false;
    if (!f->upload) {
        D3D12_HEAP_PROPERTIES heap = {
            .Type = D3D12_HEAP_TYPE_UPLOAD, .CreationNodeMask = 1, .VisibleNodeMask = 1};
        D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                    .Width = (uint64_t)raster_stride(UI_LIMIT_X, 8) * UI_LIMIT_Y,
                                    .Height = 1,
                                    .DepthOrArraySize = 1,
                                    .MipLevels = 1,
                                    .SampleDesc = {1, 0},
                                    .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
        if (FAILED(ID3D12Device_CreateCommittedResource(dev, &heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                        D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
                                                        &IID_ID3D12Resource, (void **)&f->upload)))
            return false;
    }
    D3D12_RANGE empty = {0, 0};
    if (!f->bits && FAILED(ID3D12Resource_Map(f->upload, 0, &empty, (void **)&f->bits)))
        return false;
    if (!f->work)
        return SUCCEEDED(
            ID3D12Device_CreateCommandList(dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, f->alloc, NULL,
                                           &IID_ID3D12GraphicsCommandList, (void **)&f->work));
    return SUCCEEDED(ID3D12CommandAllocator_Reset(f->alloc))
           && SUCCEEDED(ID3D12GraphicsCommandList_Reset(f->work, f->alloc, NULL));
}

static unsigned copy_panel(IDXGISwapChain3 *swap, ID3D12CommandQueue *queue,
                           const WingPanel *panel) {
    DXGI_SWAP_CHAIN_DESC1 desc;
    if (FAILED(IDXGISwapChain3_GetDesc1(swap, &desc)) || desc.SampleDesc.Count != 1
        || desc.BufferCount < 2 || desc.BufferCount > 16 || !desc.Width || !desc.Height)
        return U_SWAP;
    unsigned pixel = pixel_width(desc.Format);
    if (!pixel)
        return U_FORMAT;
    if (!draw.device) {
        ID3D12Device *dst = NULL, *src = NULL;
        if (FAILED(ID3D12CommandQueue_GetDevice(queue, &IID_ID3D12Device, (void **)&src)))
            return U_DEVICE;
        if (FAILED(IDXGISwapChain3_GetDevice(swap, &IID_ID3D12Device, (void **)&dst))
            || src != dst) {
            ID3D12Device_Release(src);
            if (dst)
                ID3D12Device_Release(dst);
            return U_DEVICE;
        }
        ID3D12Device_Release(dst);
        draw.device = src;
    }
    if (!draw.fence
        && FAILED(ID3D12Device_CreateFence(draw.device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence,
                                           (void **)&draw.fence)))
        return U_DEVICE;
    OverlayFrame *f = &draw.buffer[draw.submitted % BUFFERS];
    uint64_t completed = ID3D12Fence_GetCompletedValue(draw.fence);
    if (completed == UINT64_MAX)
        return U_DEVICE;
    if (completed < f->until)
        return U_NONE; /* No waiting on a video frame. */
    UiRaster v;
    if (!paint_panel(panel, desc.Width, desc.Height, &v))
        return U_SNAPSHOT;
    UINT index = IDXGISwapChain3_GetCurrentBackBufferIndex(swap);
    ID3D12Resource *back = NULL;
    if (index >= desc.BufferCount
        || FAILED(IDXGISwapChain3_GetBuffer(swap, index, &IID_ID3D12Resource, (void **)&back)))
        return U_RESOURCE;
    if (!prepare(f)) {
        ID3D12Resource_Release(back);
        return U_UPLOAD;
    }
    unsigned stride = raster_stride(v.width, pixel);
    upload(f, &v, desc.Format, stride);
    D3D12_RESOURCE_BARRIER br = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION};
    br.Transition =
        (D3D12_RESOURCE_TRANSITION_BARRIER){.pResource = back,
                                            .Subresource = 0,
                                            .StateBefore = D3D12_RESOURCE_STATE_PRESENT,
                                            .StateAfter = D3D12_RESOURCE_STATE_COPY_DEST};
    D3D12_TEXTURE_COPY_LOCATION to = {.pResource = back,
                                      .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION from = {.pResource = f->upload,
                                        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint.Footprint =
        (D3D12_SUBRESOURCE_FOOTPRINT){desc.Format, v.width, v.height, 1, stride};
    unsigned x, y;
    panel_anchor(panel, desc.Width, desc.Height, v.width, v.height, &x, &y);
    ID3D12GraphicsCommandList_ResourceBarrier(f->work, 1, &br);
    ID3D12GraphicsCommandList_CopyTextureRegion(f->work, &to, x, y, 0, &from, NULL);
    br.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    br.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    ID3D12GraphicsCommandList_ResourceBarrier(f->work, 1, &br);
    if (FAILED(ID3D12GraphicsCommandList_Close(f->work))) {
        ID3D12Resource_Release(back);
        return U_BARRIER;
    }
    ID3D12CommandList *list = (ID3D12CommandList *)f->work;
    ID3D12CommandQueue_ExecuteCommandLists(queue, 1, &list);
    f->until = ++draw.submitted;
    HRESULT hr = ID3D12CommandQueue_Signal(queue, draw.fence, draw.submitted);
    ID3D12Resource_Release(back); /* never retain a swap buffer across resize */
    if (FAILED(hr)) {
        f->until = UINT64_MAX;
        return U_EXECUTE;
    }
    InterlockedIncrement(&draw.painted);
    cockpit_presented(panel, desc.Width, desc.Height, x, y, v.width, v.height);
    return U_NONE;
}

static unsigned compose(uintptr_t display) {
    WingPanel snapshot;
    if (!cockpit_copy(&snapshot))
        return U_NONE;
    TandemRead read = draw.read;
    uintptr_t set, lo, hi, ctrl, owner, present, raw, queue, table;
    if (!GET(display, 8, set) || !GET(set, 8, lo) || !GET(set, 16, hi) || hi <= lo
        || hi - lo > 0x170 * 8 || (hi - lo) % 0x170 || !GET(lo, 8, ctrl) || !GET(ctrl, 0, owner)
        || !GET(owner, 0, raw) || !GET(raw, 0, table) || !GET(table, 0x40, present)
        || !valid(present))
        return U_SCREEN;
    if (!GET(draw.image, DIRECT_QUEUE, queue) || !GET(queue, 0, table) || !GET(table, 0x70, present)
        || !valid(present))
        return U_QUEUE;
    IDXGISwapChain3 *swap = NULL;
    ID3D12CommandQueue *q = NULL;
    if (FAILED(IUnknown_QueryInterface((IUnknown *)raw, &IID_IDXGISwapChain3, (void **)&swap)))
        return U_SWAP;
    unsigned error = U_QUEUE;
    if (SUCCEEDED(
            IUnknown_QueryInterface((IUnknown *)queue, &IID_ID3D12CommandQueue, (void **)&q))) {
        error = copy_panel(swap, q, &snapshot);
        ID3D12CommandQueue_Release(q);
    }
    IDXGISwapChain3_Release(swap);
    return error;
}

/* Intervals between entries to the existing presentation callback,
   not GPU execution times. Accumulate a whole window atomically. No
   rendering lock, text output or image readback on this path. */
static void pace_present(uint64_t now) {
    uint64_t previous = draw.last;
    draw.last = now;
    if (!previous || now <= previous || !draw.frequency || now - previous > 60 * draw.frequency)
        return;
    uint64_t us = (now - previous) * 1000000 / draw.frequency;
    LONG64 before, after;
    do {
        before = InterlockedCompareExchange64(&draw.totals, 0, 0);
        uint64_t n = before & 0xffffu, slow = ((uint64_t)before >> 16) & 0xffffu,
                 peak = (uint64_t)before >> 32;
        if (n >= 65535)
            return;
        if (us > peak)
            peak = us;
        if (us > 25000)
            ++slow;
        after = (LONG64)((peak << 32) | (slow << 16) | (n + 1));
    } while (InterlockedCompareExchange64(&draw.totals, after, before) != before);
}

DisplayPace display_pace(void) {
    uint64_t v = (uint64_t)InterlockedExchange64(&draw.totals, 0);
    return (DisplayPace){(unsigned)(v & 0xffffu), (unsigned)(v >> 32),
                         (unsigned)((v >> 16) & 0xffffu)};
}

static void present(uintptr_t self, uint32_t wait, uint32_t flags, uint8_t v, uintptr_t token) {
    if (!InterlockedCompareExchange(&draw.entered, 1, 0)) {
        LARGE_INTEGER stamp;
        if (draw.frequency && QueryPerformanceCounter(&stamp))
            pace_present((uint64_t)stamp.QuadPart);
        uint32_t now = GetTickCount();
        if (!draw.try_after || (int32_t)(now - draw.try_after) >= 0) {
            unsigned error = compose(self);
            InterlockedExchange(&draw.bad, (LONG)error);
            draw.try_after = error ? now + 700 : 0;
        }
        InterlockedExchange(&draw.entered, 0);
    }
    draw.original(self, wait, flags, v, token);
}

bool display_install(uintptr_t image, TandemRead read) {
    static const struct {
        uint32_t rva;
        uint64_t check;
    } anchors[] = {{0x22dbb60, 0x6c894810245c8948ULL}, {0x22dbba0, 0xcdb60f44084b8b48ULL},
                   {0x24aabdf, 0x4c8d4c00107b8348ULL}, {0x28ff6ff, 0x009f48e838518b48ULL},
                   {0x29096ee, 0x8b41c033450f8b48ULL}, {0x28f1300, 0xc3026916d9058d48ULL},
                   {0x2909ddb, 0x4e8d4c018b480f8bULL}};

    if (draw.installed)
        return true;
    for (unsigned j = 0; j < sizeof(anchors) / sizeof(*anchors); j++) {
        uint64_t x;
        if (!GET(image, anchors[j].rva, x) || x != anchors[j].check) {
            InterlockedExchange(&draw.bad, U_SIGNATURE);
            return false;
        }
    }
    LARGE_INTEGER hz;
    if (QueryPerformanceFrequency(&hz) && hz.QuadPart > 0)
        draw.frequency = (uint64_t)hz.QuadPart;
    draw.image = image;
    draw.read = read;
    draw.original = (EnginePresent)(image + PRESENT_FRAME);
    if (!campaign_slot(image, SHOW_SLOT, PRESENT_FRAME, (void *)present, true))
        return false;
    InterlockedExchange(&draw.installed, 1);
    return true;
}

void display_detach(void) {
    if (InterlockedExchange(&draw.installed, 0))
        campaign_slot(draw.image, SHOW_SLOT, PRESENT_FRAME, (void *)present, false);
}

unsigned display_error(void) {
    return (unsigned)InterlockedCompareExchange(&draw.bad, 0, 0);
}

unsigned display_count(void) {
    return (unsigned)InterlockedCompareExchange(&draw.painted, 0, 0);
}
