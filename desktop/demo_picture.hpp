// R29 monitor companion PNGs. No names, path resolution, rendering or launch.
// C++20, -lole32 -lwindowscodecs. See README.md for the verified handle contract.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cstring>
#include <future>
#include <memory>
#include <optional>
#include <vector>
#include "png_stream.hpp"

namespace demo {

enum class PictureStatus { Ready, Older, Missing, Unreadable };
enum class PictureError { None, Read, InvalidPng, SizeLimit, TimeLimit, Decode };

struct DecodedPicture {
    PictureStatus state = PictureStatus::Unreadable;
    PictureError error = PictureError::None;
    FILETIME written{};
    UINT width = 0, height = 0;
    std::vector<BYTE> pixels; // owned, top down, premultiplied BGRA
    UINT stride() const { return 4 * width; }
};

namespace png {

inline constexpr DWORD maxBytes = 10u << 20;
inline constexpr UINT maxSide = 8192, maxPixels = 16u << 20;

inline DWORD crc(Bytes bytes) {
    static constexpr auto table = [] {
        std::array<DWORD, 256> entries{};
        for (DWORD i = 0; i < entries.size(); ++i) {
            DWORD v = i;
            for (int j = 0; j < 8; ++j) v = (v >> 1) ^ (v & 1 ? 0xedb88320u : 0);
            entries[i] = v;
        }
        return entries;
    }();
    DWORD sum = ~0u;
    for (BYTE b : bytes) sum = (sum >> 8) ^ table[(sum ^ b) & 255];
    return ~sum;
}

struct Size { UINT w, h; };

// Verify every chunk. Compact in place so WIC cannot expand compressed text,
// color profiles or other metadata. Only pixel data and transparency survive.
inline Size checkPng(std::vector<BYTE>& bytes, Clock::time_point end) {
    constexpr BYTE signature[] = {137,80,78,71,13,10,26,10};
    if (bytes.size() < 33 || std::memcmp(bytes.data(), signature, 8)) throw Invalid{};
    Size size{};
    unsigned bpp = 0, palette = 0, chunks = 0;
    bool transparency = false, afterData = false, started = false;
    std::vector<BYTE> packed;
    const BYTE depth = bytes[24], color = bytes[25], interlace = bytes[28];
    size_t keep = 8;
    for (size_t at = 8; at + 12 <= bytes.size();) {
        checkTime(end);
        if (++chunks > 8192) throw TooLarge{};
        const auto p = bytes.data() + at;
        const size_t len = bigEndian(p);
        if (len > bytes.size() - at - 12 || crc({p + 4, len + 4}) != bigEndian(p + 8 + len)) throw Invalid{};
        auto is = [&](const char* tag) { return !std::memcmp(p + 4, tag, 4); };
        for (int i = 4; i < 8; ++i)
            if ((p[i] | 32) < 'a' || (p[i] | 32) > 'z') throw Invalid{};
        if ((p[6] & 32) || (at == 8 && !is("IHDR"))) throw Invalid{};
        bool retain = true;
        const bool last = is("IEND");
        if (started && !is("IDAT")) afterData = true;
        if (is("IHDR")) {
            if (at != 8 || len != 13 || p[18] || p[19] || interlace > 1) throw Invalid{};
            size = {bigEndian(p + 8), bigEndian(p + 12)};
            if (!size.w || !size.h) throw Invalid{};
            if (size.w > maxSide || size.h > maxSide || size.w * size.h > maxPixels) throw TooLarge{};
            constexpr unsigned channels[] = {1,0,3,1,2,0,4};
            if (color > 6 || !channels[color] || (depth != 8 && depth != 16 &&
                !((color == 0 || color == 3) && (depth == 1 || depth == 2 || depth == 4))) ||
                (color == 3 && depth == 16)) throw Invalid{};
            bpp = channels[color] * depth;
        } else if (is("PLTE")) {
            if (started || palette || transparency || color == 0 || color == 4 || !len ||
                len % 3 || len > 768 || (color == 3 && len / 3 > (1u << depth))) throw Invalid{};
            palette = unsigned(len / 3);
        } else if (is("tRNS")) {
            if (started || transparency || !len || !((color == 0 && len == 2) ||
                (color == 2 && len == 6) || (color == 3 && len <= palette))) throw Invalid{};
            transparency = true;
        } else if (is("IDAT")) {
            if (afterData || (color == 3 && !palette)) throw Invalid{};
            if (!started) packed.reserve(bytes.size());
            started = true;
            packed.insert(packed.end(), p + 8, p + 8 + len);
        } else if (last) {
            if (len || !started || at + 12 != bytes.size()) throw Invalid{};
            checkStream(packed, Rows(size.w, size.h, bpp, interlace != 0), end);
        } else {
            if (!(p[4] & 32) || is("acTL") || is("fcTL") || is("fdAT")) throw Invalid{};
            retain = false;
        }
        if (retain) {
            if (keep != at) std::memmove(bytes.data() + keep, p, len + 12);
            keep += len + 12;
        }
        if (last) { bytes.resize(keep); return size; }
        at += len + 12;
    }
    throw Invalid{};
}

template<class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
};
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct Close { void operator()(HANDLE file) const { CloseHandle(file); } };
using File = std::unique_ptr<void, Close>;

inline DecodedPicture failure(PictureError error) {
    DecodedPicture result;
    result.error = error;
    return result;
}

inline DecodedPicture decode(File file, FILETIME pageWritten, Size bounds, Clock::time_point end) {
    checkTime(end);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || GetFileType(file.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(file.get(), &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)))
        return failure(PictureError::Read);
    if (info.nFileSizeHigh || info.nFileSizeLow > maxBytes) throw TooLarge{};
    if (!info.nFileSizeLow) throw Invalid{};
    if (!SetFilePointerEx(file.get(), {}, nullptr, FILE_BEGIN)) return failure(PictureError::Read);
    std::vector<BYTE> bytes(info.nFileSizeLow);
    for (DWORD at = 0; at < bytes.size();) {
        checkTime(end);
        const DWORD n = (std::min)(info.nFileSizeLow - at, DWORD(65536));
        DWORD got = 0;
        if (!ReadFile(file.get(), bytes.data() + at, n, &got, nullptr) || got != n)
            return failure(PictureError::Read);
        at += got;
    }
    BY_HANDLE_FILE_INFORMATION after{};
    if (!GetFileInformationByHandle(file.get(), &after) || after.nFileSizeHigh ||
        after.nFileSizeLow != info.nFileSizeLow || CompareFileTime(&info.ftLastWriteTime, &after.ftLastWriteTime))
        return failure(PictureError::Read);
    file.reset();

    const Size image = checkPng(bytes, end);
    checkTime(end);
    Apartment com;
    Com<IWICImagingFactory> wic;
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICFormatConverter> colors;
    Com<IWICBitmapScaler> scaler;
    UINT w = 0, h = 0;
    if (FAILED(com.result) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic.p))) ||
        FAILED(wic->CreateStream(&stream.p)) ||
        FAILED(stream->InitializeFromMemory(bytes.data(), DWORD(bytes.size()))) ||
        FAILED(CoCreateInstance(CLSID_WICPngDecoder, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&decoder.p))) ||
        FAILED(decoder->Initialize(stream.p, WICDecodeMetadataCacheOnDemand)) ||
        FAILED(decoder->GetFrame(0, &frame.p)) || FAILED(frame->GetSize(&w, &h)) || w != image.w || h != image.h ||
        FAILED(wic->CreateFormatConverter(&colors.p)) ||
        FAILED(colors->Initialize(frame.p, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                  nullptr, 0, WICBitmapPaletteTypeCustom))) return failure(PictureError::Decode);

    const double fit = (std::min)({1.0, double(bounds.w) / w, double(bounds.h) / h});
    DecodedPicture result;
    result.width = (std::max)(1u, UINT(w * fit + .5));
    result.height = (std::max)(1u, UINT(h * fit + .5));
    IWICBitmapSource* source = colors.p;
    if (result.width != w || result.height != h) {
        if (FAILED(wic->CreateBitmapScaler(&scaler.p)) ||
            FAILED(scaler->Initialize(colors.p, result.width, result.height, WICBitmapInterpolationModeFant)))
            return failure(PictureError::Decode);
        source = scaler.p;
    }
    checkTime(end);
    result.pixels.resize(size_t(result.stride()) * result.height);
    if (FAILED(source->CopyPixels(nullptr, result.stride(), UINT(result.pixels.size()), result.pixels.data())))
        return failure(PictureError::Decode);
    result.written = info.ftLastWriteTime;
    result.state = CompareFileTime(&result.written, &pageWritten) < 0 ? PictureStatus::Older : PictureStatus::Ready;
    return result;
}

} // namespace png

// Keep one reader for the Viewer lifetime. start() supersedes any earlier result.
// The caller can close the verified synchronous handle immediately after start().
// The duplicate shares the file position. Do not use the original for further I/O.
class PictureReader {
    std::future<DecodedPicture> job;
    std::optional<DecodedPicture> immediate;
    png::Clock::time_point deadline{};
    bool wanted = false;
public:
    // Keep polling while true, even if clear() discarded a pending request.
    bool pending() const { return job.valid() || immediate.has_value(); }

    void clear() {
        wanted = false;
        immediate.reset();
        if (job.valid() && job.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
            job.get();
    }

    // false = previous worker still draining. Re-verify and retry on a later tick.
    bool start(HANDLE verified, FILETIME pageWritten, UINT maxWidth, UINT maxHeight,
               std::chrono::milliseconds budget = std::chrono::milliseconds(750)) {
        clear();
        if (!verified || verified == INVALID_HANDLE_VALUE) {
            immediate.emplace().state = PictureStatus::Missing;
            return true;
        }
        if (!maxWidth || !maxHeight) { immediate = png::failure(PictureError::SizeLimit); return true; }
        if (job.valid()) return false;
        const auto maxWait = std::chrono::milliseconds(750);
        if (budget.count() <= 0) { immediate = png::failure(PictureError::TimeLimit); return true; }
        deadline = png::Clock::now() + (std::min)(budget, maxWait);
        HANDLE copy = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), verified, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            immediate = png::failure(PictureError::Read);
            return true;
        }
        try {
            job = std::async(std::launch::async, [f = png::File(copy), pageWritten, maxWidth, maxHeight, end = deadline]() mutable {
                try {
                    auto pic = png::decode(std::move(f), pageWritten, {maxWidth, maxHeight}, end);
                    png::checkTime(end);
                    return pic;
                } catch (png::TooLarge&) { return png::failure(PictureError::SizeLimit); }
                  catch (png::Expired&) { return png::failure(PictureError::TimeLimit); }
                  catch (png::Invalid&) { return png::failure(PictureError::InvalidPng); }
                  catch (...) { return png::failure(PictureError::Decode); }
            });
            wanted = true;
        } catch (...) { immediate = png::failure(PictureError::Decode); }
        return true;
    }

    // Called from a UI tick. Never waits for a read or a WIC operation.
    // One result per start, even when Windows finishes after the deadline.
    std::optional<DecodedPicture> poll() {
        if (immediate) {
            auto result = std::move(immediate);
            immediate.reset();
            return result;
        }
        if (!job.valid()) return {};
        if (job.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            auto result = job.get();
            if (!wanted) return {};
            wanted = false;
            return result;
        }
        if (!wanted || png::Clock::now() < deadline) return {};
        wanted = false;
        return png::failure(PictureError::TimeLimit);
    }
};

} // namespace demo
