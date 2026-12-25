#include "export/ImageWriter.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "core/FileIO.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

// Uses stb's compressor instead of miniz.
#define TINYEXR_USE_MINIZ 0
#define TINYEXR_USE_STB_ZLIB 1
#define TINYEXR_IMPLEMENTATION
#include <tinyexr.h>

namespace gravity {
namespace {

void append(void* out, void* data, int size) { static_cast<std::string*>(out)->append(static_cast<const char*>(data), static_cast<std::size_t>(size)); }

// Uncompressed, which every program reads. stb has no TIFF.
std::string tiff(const Picture& p) {
    std::string out = "II*";
    out.push_back('\0');
    const auto u16 = [&](uint32_t v) { out.push_back(static_cast<char>(v & 255)); out.push_back(static_cast<char>((v >> 8) & 255)); };
    const auto u32 = [&](uint32_t v) { u16(v & 0xFFFF); u16(v >> 16); };
    const auto entry = [&](uint32_t tag, uint32_t type, uint32_t count, uint32_t value) { u16(tag); u16(type); u32(count); u32(value); };
    static constexpr uint32_t kEntries = 11, kAfter = 8 + 2 + kEntries * 12 + 4, kPixels = kAfter + 6 + 8;
    u32(8);
    u16(kEntries);
    entry(256, 4, 1, static_cast<uint32_t>(p.width));
    entry(257, 4, 1, static_cast<uint32_t>(p.height));
    entry(258, 3, 3, kAfter);      // bits of each channel
    entry(259, 3, 1, 1);           // no compression
    entry(262, 3, 1, 2);           // RGB
    entry(273, 4, 1, kPixels);
    entry(277, 3, 1, 3);
    entry(278, 4, 1, static_cast<uint32_t>(p.height));
    entry(279, 4, 1, static_cast<uint32_t>(p.bytes.size()));
    entry(282, 5, 1, kAfter + 6);  // both resolutions are 72 per inch
    entry(283, 5, 1, kAfter + 6);
    u32(0);
    u16(8), u16(8), u16(8);
    u32(72), u32(1);
    out.append(reinterpret_cast<const char*>(p.bytes.data()), p.bytes.size());
    return out;
}

bool exr(const Picture& p, std::string& out, std::string& error) {
    const std::size_t count = static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height);
    std::vector<float> planes(3 * count);
    for (std::size_t i = 0; i < count; ++i) for (std::size_t c = 0; c < 3; ++c) planes[c * count + i] = p.light[3 * i + c];
    float* order[] = {&planes[2 * count], &planes[count], &planes[0]};  // EXR sorts channels by name: B, G, R
    EXRChannelInfo channels[3]{};
    int from[] = {TINYEXR_PIXELTYPE_FLOAT, TINYEXR_PIXELTYPE_FLOAT, TINYEXR_PIXELTYPE_FLOAT};
    int to[] = {TINYEXR_PIXELTYPE_HALF, TINYEXR_PIXELTYPE_HALF, TINYEXR_PIXELTYPE_HALF};
    for (int i = 0; i < 3; ++i) channels[i].name[0] = "BGR"[i];
    EXRHeader header;
    InitEXRHeader(&header);
    header.num_channels = 3;
    header.channels = channels;
    header.pixel_types = from;
    header.requested_pixel_types = to;
    header.compression_type = TINYEXR_COMPRESSIONTYPE_ZIP;
    EXRImage image;
    InitEXRImage(&image);
    image.num_channels = 3;
    image.width = p.width;
    image.height = p.height;
    image.images = reinterpret_cast<unsigned char**>(order);
    unsigned char* memory = nullptr;
    const char* why = nullptr;
    const std::size_t size = SaveEXRImageToMemory(&image, &header, &memory, &why);
    if (size > 0) out.assign(reinterpret_cast<const char*>(memory), size);
    else error = std::string("The EXR picture could not be made: ") + (why ? why : "unknown reason");
    std::free(memory);
    if (why) FreeEXRErrorMessage(why);
    return size > 0;
}

}

bool WritePicture(const std::filesystem::path& file, const Picture& p, FrameFormat format, int jpegQuality, std::string& outError) {
    const std::size_t values = 3 * static_cast<std::size_t>(std::max(p.width, 0)) * static_cast<std::size_t>(std::max(p.height, 0));
    if (values == 0 || (IsHdr(format) ? p.light.size() : p.bytes.size()) != values) {
        outError = "The picture is empty.";
        return false;
    }
    std::string out;
    bool made = true;
    switch (format) {
        case FrameFormat::Png: made = stbi_write_png_to_func(append, &out, p.width, p.height, 3, p.bytes.data(), 3 * p.width) != 0; break;
        case FrameFormat::Jpeg: made = stbi_write_jpg_to_func(append, &out, p.width, p.height, 3, p.bytes.data(), jpegQuality) != 0; break;
        case FrameFormat::Tga: made = stbi_write_tga_to_func(append, &out, p.width, p.height, 3, p.bytes.data()) != 0; break;
        case FrameFormat::Tiff: out = tiff(p); break;
        case FrameFormat::Hdr: made = stbi_write_hdr_to_func(append, &out, p.width, p.height, 3, p.light.data()) != 0; break;
        case FrameFormat::Exr:
            if (!exr(p, out, outError)) return false;
            break;
    }
    if (!made) {
        outError = "The picture could not be compressed.";
        return false;
    }
    return WriteFileSafely(file, out, outError);
}

}
