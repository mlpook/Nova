// Renders one calendar theme at several window sizes onto a wallpaper-like gradient
// and writes one PNG. A developer aid for checking proportions by eye; not a test.
// Usage: lume-calendar-render-demo <out.png> <theme 0-3> <dpi> <sheet width> <WxH>...
#include "platform/windows/calendar/calendar_renderer.h"
#include "core/calendar/calendar_model.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace lume;
using namespace lume::platform::windows;
using Microsoft::WRL::ComPtr;

int wmain(int argc, wchar_t** argv) {
    if (argc < 6) return 2;
    const auto theme = static_cast<calendar::Theme>(_wtoi(argv[2]));
    const unsigned dpi = static_cast<unsigned>(_wtoi(argv[3])), sheetWidth = static_cast<unsigned>(_wtoi(argv[4]));
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 3;
    CalendarRenderer renderer;
    if (!renderer.Initialize()) return 4;
    struct Cell { CalendarBitmap bitmap; float radius = 0; };
    std::vector<Cell> cells;
    for (int index = 5; index < argc; ++index) {
        int width = 0, height = 0;
        if (swscanf_s(argv[index], L"%dx%d", &width, &height) != 2) return 2;
        calendar::Preferences prefs;
        prefs.theme = theme;
        prefs.Active()->width = width;
        prefs.Active()->height = height;
        const calendar::CalendarModel model({2026, 10, 8}, theme);
        Cell cell;
        CalendarLayout layout;
        if (!renderer.Render(prefs, model, dpi, cell.bitmap, {}, &layout)) return 5;
        cell.radius = layout.cornerRadius * dpi / 96;
        cells.push_back(std::move(cell));
    }
    const unsigned gap = 36;
    unsigned x = gap, y = gap, rowHeight = 0;
    std::vector<POINT> places;
    for (const auto& cell : cells) {
        if (x + cell.bitmap.width + gap > sheetWidth && x > gap) { x = gap; y += rowHeight + gap; rowHeight = 0; }
        places.push_back({static_cast<LONG>(x), static_cast<LONG>(y)});
        x += cell.bitmap.width + gap;
        rowHeight = std::max(rowHeight, cell.bitmap.height);
    }
    const unsigned sheetHeight = y + rowHeight + gap;
    std::vector<std::uint32_t> sheet(static_cast<std::size_t>(sheetWidth) * sheetHeight);
    for (unsigned row = 0; row < sheetHeight; ++row) for (unsigned column = 0; column < sheetWidth; ++column) {
        const float u = static_cast<float>(column) / sheetWidth, v = static_cast<float>(row) / sheetHeight;
        const auto r = static_cast<std::uint32_t>(40 + 150 * u), g = static_cast<std::uint32_t>(96 + 60 * v),
            b = static_cast<std::uint32_t>(190 - 90 * u * v);
        sheet[static_cast<std::size_t>(row) * sheetWidth + column] = 0xff000000u | (r << 16) | (g << 8) | b;
    }
    for (std::size_t index = 0; index < cells.size(); ++index) {
        const auto& bitmap = cells[index].bitmap;
        const float radius = cells[index].radius, w = static_cast<float>(bitmap.width), h = static_cast<float>(bitmap.height);
        for (unsigned row = 0; row < bitmap.height; ++row) for (unsigned column = 0; column < bitmap.width; ++column) {
            if (places[index].x + column >= sheetWidth) continue;
            auto& target = sheet[static_cast<std::size_t>(places[index].y + row) * sheetWidth + places[index].x + column];
            // A stand-in for the glass material: a darker rounded panel.
            const float dx = std::max({radius - (column + .5f), (column + .5f) - (w - radius), 0.f}),
                dy = std::max({radius - (row + .5f), (row + .5f) - (h - radius), 0.f});
            const float cover = std::clamp(radius - std::sqrt(dx * dx + dy * dy) + .5f, 0.f, 1.f) * .34f;
            const std::uint32_t source = bitmap.pixels[static_cast<std::size_t>(row) * bitmap.width + column];
            const std::uint32_t inverse = 255 - (source >> 24);
            std::uint32_t result = 0xff000000u;
            for (int shift = 0; shift < 24; shift += 8) {
                const auto under = static_cast<std::uint32_t>(((target >> shift) & 255) * (1 - cover) + 24 * cover);
                result |= std::min(255u, ((source >> shift) & 255) + under * inverse / 255) << shift;
            }
            target = result;
        }
    }
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(argv[1], GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(sheetWidth, sheetHeight)) || FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WritePixels(sheetHeight, sheetWidth * 4, static_cast<UINT>(sheet.size() * 4),
            reinterpret_cast<BYTE*>(sheet.data()))) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) return 6;
    std::printf("%ux%u cells=%zu\n", sheetWidth, sheetHeight, cells.size());
    return 0;
}
