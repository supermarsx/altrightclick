/**
 * @file icon_gen.cpp
 * @brief Programmatic pixel-art mouse icon generator.
 *
 * This small standalone tool generates an ICO file containing two sizes
 * (32x32 and 16x16). The generated icon depicts a simple pixel-art mouse
 * silhouette. The generator includes a "falling" effect: the mouse is
 * drawn slightly lower in the image with a soft shadow below, and a small
 * motion blur trail to convey downward movement. The output is suitable
 * for embedding as the application's resource icon.
 *
 * Usage:
 *   icon_gen [output.ico]
 * If `output.ico` is omitted, the default path `res/altrightclick.ico` is used.
 *
 * The implementation writes ICO structures directly (ICONDIR + ICONDIRENTRY)
 * and embeds BITMAPINFOHEADER + BGRA pixel data with an AND mask as required
 * by the Windows ICO format. No external libraries are needed.
 */

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>
#include <fstream>
#include <array>
#include <cmath>
#include <string>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
using Gdiplus::Bitmap;
using Gdiplus::Color;
using Gdiplus::GdiplusShutdown;
using Gdiplus::GdiplusStartup;
using Gdiplus::GdiplusStartupInput;
using Gdiplus::GetImageEncoders;
using Gdiplus::GetImageEncodersSize;
using Gdiplus::ImageCodecInfo;
using Gdiplus::Ok;
#endif

/// Small helper structure describing an ICO directory entry (not used directly)
struct IconDirEntry {
    uint8_t width;
    uint8_t height;
    uint8_t colorCount;
    uint8_t reserved;
    uint16_t planes;
    uint16_t bitCount;
    uint32_t bytesInRes;
    uint32_t imageOffset;
};

/**
 * @brief Write a 32-bit little-endian value into a binary stream.
 *
 * @param f Output stream receiving the encoded bytes.
 * @param v Unsigned integer to serialize.
 */
static void write_le(std::ofstream &f, uint32_t v) {
    f.put(v & 0xFF);
    f.put((v >> 8) & 0xFF);
    f.put((v >> 16) & 0xFF);
    f.put((v >> 24) & 0xFF);
}

/**
 * @brief Write a 16-bit little-endian value into a binary stream.
 *
 * @param f Output stream receiving the encoded bytes.
 * @param v Unsigned integer to serialize.
 */
static void write_le16(std::ofstream &f, uint16_t v) {
    f.put(v & 0xFF);
    f.put((v >> 8) & 0xFF);
}

/**
 * Generate a pixel-art mouse silhouette with a falling effect.
 *
 * The returned buffer is RGBA (4 bytes per pixel), row-major, top-to-bottom.
 * The falling effect is produced by shifting the mouse downward by a small
 * offset and drawing a shadow and a faint vertical blur trail behind the mouse.
 *
 * @param w Width of the image in pixels.
 * @param h Height of the image in pixels.
 * @return RGBA byte buffer of size w*h*4.
 */
static std::vector<uint8_t> generate_mouse(int w, int h) {
    // Parameters controlling the falling appearance
    const int fall_offset = std::max(1, h / 10);  // vertical shift downwards
    const int trail_length = std::max(2, h / 8);

    // Base center (before fall)
    int cx = w / 2;
    int cy = h / 2 - fall_offset / 2;
    int rx = w / 2 - 2;
    int ry = h / 2 - 1;

    // Supersample scale (3x)
    const int SS = 3;
    int sw = w * SS;
    int sh = h * SS;
    std::vector<uint8_t> sbuf(sw * sh * 4, 0);
    auto sset = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < 0 || x >= sw || y < 0 || y >= sh)
            return;
        int i = (y * sw + x) * 4;
        sbuf[i + 0] = b;
        sbuf[i + 1] = g;
        sbuf[i + 2] = r;
        sbuf[i + 3] = a;
    };
    // adjust parameters for supersampled canvas
    int scx = cx * SS;
    int scy = cy * SS;
    int srx = rx * SS;
    int sry = ry * SS;
    // The squared supersampled radii already exceed 32-bit arithmetic
    // when multiplied at icon sizes 256 and 512.
    const std::int64_t rx2 = static_cast<std::int64_t>(srx) * srx;
    const std::int64_t ry2 = static_cast<std::int64_t>(sry) * sry;
    const auto in_ellipse = [=](std::int64_t dx, std::int64_t dy) {
        return dx * dx * ry2 + dy * dy * rx2 <= rx2 * ry2;
    };
    int sfall_offset = fall_offset * SS;
    int strail_length = trail_length;  // keep same steps

    // Draw trail on supersampled buffer
    for (int t = 0; t < strail_length; t++) {
        float a = 0.10f * (1.0f - static_cast<float>(t) / strail_length);  // slightly stronger trail
        int yshift = t * SS;
        for (int y = 0; y < sh; y++) {
            for (int x = 0; x < sw; x++) {
                int dx = x - scx;
                int dy = y - (scy - yshift) + SS;
                if (in_ellipse(dx, dy)) {
                    int i = (y * sw + x) * 4;
                    uint8_t trail_a = uint8_t(255 * a);
                    if (trail_a) {
                        // blend towards pale green trail (200,238,200)
                        sbuf[i + 0] = uint8_t((sbuf[i + 0] * (255 - trail_a) + (uint8_t)200 * trail_a) / 255);
                        sbuf[i + 1] = uint8_t((sbuf[i + 1] * (255 - trail_a) + (uint8_t)238 * trail_a) / 255);
                        sbuf[i + 2] = uint8_t((sbuf[i + 2] * (255 - trail_a) + (uint8_t)200 * trail_a) / 255);
                        sbuf[i + 3] = uint8_t(std::min(255, sbuf[i + 3] + trail_a));
                    }
                }
            }
        }
    }
    // Draw main silhouette on supersampled buffer
    scy += sfall_offset;
    std::vector<uint8_t> smask(sw * sh, 0);
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int dx = x - scx;
            int dy = y - scy + SS;
            if (in_ellipse(dx, dy)) {
                smask[y * sw + x] = 1;
                sset(x, y, 200, 238, 200, 255);
            }
        }
    }
    // White outline in supersampled buffer
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            if (!smask[y * sw + x])
                continue;
            bool edge = false;
            // Use 8-neighborhood to make a thicker outline at supersampled scale
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++) {
                    if (ox == 0 && oy == 0)
                        continue;
                    int xx = x + ox;
                    int yy = y + oy;
                    if (xx < 0 || xx >= sw || yy < 0 || yy >= sh || !smask[yy * sw + xx]) {
                        edge = true;
                        break;
                    }
                }
            if (edge)
                sset(x, y, 255, 255, 255, 255);
        }
    }
    // details on supersampled
    sset(scx + 4 * SS, scy - 3 * SS, 10, 20, 10, 255);
    sset(scx + 5 * SS, scy - 3 * SS, 10, 20, 10, 255);
    for (int i = 0; i < 8 * SS; i++)
        sset(scx + srx - 2 * SS + i, scy + 3 * SS + (i / 2) + (i / 6), 170, 210, 170, 255);
    // shadow
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int dx = x - scx;
            int dy = y - (scy + sry + 2 * SS);
            float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            float spread = sry * 1.2f;
            if (dist < spread) {
                float alpha = (1.0f - dist / spread) * 0.45f;
                int i = (y * sw + x) * 4;
                uint8_t shadow_a = uint8_t(255 * alpha);
                sbuf[i + 0] = uint8_t((sbuf[i + 0] * (255 - shadow_a) + 0 * shadow_a) / 255);
                sbuf[i + 1] = uint8_t((sbuf[i + 1] * (255 - shadow_a) + 0 * shadow_a) / 255);
                sbuf[i + 2] = uint8_t((sbuf[i + 2] * (255 - shadow_a) + 0 * shadow_a) / 255);
                sbuf[i + 3] = uint8_t(std::min(255, sbuf[i + 3] + shadow_a));
            }
        }
    }
    // Downsample by averaging 2x2 blocks into final buffer
    std::vector<uint8_t> buf(w * h * 4, 0);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int r = 0, g = 0, b = 0, a = 0;
            int cnt = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    int sxp = x * SS + sx;
                    int syp = y * SS + sy;
                    int i = (syp * sw + sxp) * 4;
                    b += sbuf[i + 0];
                    g += sbuf[i + 1];
                    r += sbuf[i + 2];
                    a += sbuf[i + 3];
                    cnt++;
                }
            int i = (y * w + x) * 4;
            buf[i + 0] = uint8_t(b / cnt);
            buf[i + 1] = uint8_t(g / cnt);
            buf[i + 2] = uint8_t(r / cnt);
            buf[i + 3] = uint8_t(a / cnt);
        }
    }

    return buf;
}

/**
 * Create BMP-like image data expected inside an ICO entry. The function writes
 * a BITMAPINFOHEADER followed by bottom-up BGRA pixel rows and an AND mask.
 *
 * @param w Width in pixels.
 * @param h Height in pixels.
 * @param rgba RGBA buffer, top-to-bottom row-major.
 * @return Byte buffer containing the BMP+mask image as used in ICO resources.
 */
static std::vector<uint8_t> make_bmp_masked(int w, int h, const std::vector<uint8_t> &rgba) {
    // We'll write BITMAPINFOHEADER + raw BGRA pixels (BI_RGB) and PNG-like alpha mask appended as AND mask
    int rowBytes = ((w * 32 + 31) / 32) * 4;  // for AND mask rows (1bpp) align to 32 bits
    (void)rowBytes;                           // rowBytes variable retained for clarity; some compilers warn if unused
    std::vector<uint8_t> out;
    auto push_u32 = [&](uint32_t v) {
        out.push_back(v & 0xFF);
        out.push_back((v >> 8) & 0xFF);
        out.push_back((v >> 16) & 0xFF);
        out.push_back((v >> 24) & 0xFF);
    };
    auto push_u16 = [&](uint16_t v) {
        out.push_back(v & 0xFF);
        out.push_back((v >> 8) & 0xFF);
    };
    // BITMAPINFOHEADER
    push_u32(40);  // header size
    push_u32(w);
    push_u32(h * 2);      // height = color height + mask height (we supply mask after color)
    push_u16(1);          // planes
    push_u16(32);         // bitcount
    push_u32(0);          // compression BI_RGB
    push_u32(w * h * 4);  // image size
    push_u32(0);
    push_u32(0);  // xpels, ypels
    push_u32(0);  // colors used
    push_u32(0);  // important colors
    // pixel data (bottom-up)
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            int i = (y * w + x) * 4;
            out.push_back(rgba[i + 0]);  // B
            out.push_back(rgba[i + 1]);  // G
            out.push_back(rgba[i + 2]);  // R
            out.push_back(rgba[i + 3]);  // A
        }
    }
    // AND mask 1bpp (0 = draw, 1 = transparent) - rows bottom-up, each row padded to 32 bits
    for (int y = h - 1; y >= 0; y--) {
        uint8_t cur = 0;
        int bit = 7;
        for (int x = 0; x < w; x++) {
            int i = (y * w + x) * 4;
            uint8_t alpha = rgba[i + 3];
            uint8_t bitv = (alpha < 128) ? 1 : 0;
            cur |= (bitv << bit);
            bit--;
            if (bit < 0) {
                out.push_back(cur);
                cur = 0;
                bit = 7;
            }
        }
        if (bit != 7)
            out.push_back(cur);
        // pad to 4-byte boundary
        while ((out.size() % 4) != 0)
            out.push_back(0);
    }
    return out;
}

/**
 * Program entrypoint. Writes an ICO file with 32x32 and 16x16 images.
 *
 * The first CLI argument can be an output path for the ICO.
 */
#ifdef _WIN32
/**
 * @brief Look up the CLSID for a GDI+ encoder by MIME type.
 *
 * @param format Requested MIME type (e.g., L"image/png").
 * @param pClsid Receives the encoder CLSID on success.
 * @return Index of the encoder on success, -1 on failure.
 */
static int GetEncoderClsid(const WCHAR *format, CLSID *pClsid) {
    UINT num = 0;   // number of image encoders
    UINT size = 0;  // size of the image encoder array in bytes

    GetImageEncodersSize(&num, &size);
    if (size == 0)
        return -1;  // Failure

    ImageCodecInfo *pImageCodecInfo = static_cast<ImageCodecInfo *>(malloc(size));
    if (pImageCodecInfo == NULL)
        return -1;

    GetImageEncoders(num, size, pImageCodecInfo);

    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            free(pImageCodecInfo);
            return j;  // Success
        }
    }
    free(pImageCodecInfo);
    return -1;  // Failure
}

/**
 * @brief Convert an RGBA buffer to PNG bytes using GDI+.
 *
 * @param w Width in pixels.
 * @param h Height in pixels.
 * @param rgba RGBA buffer, row-major, top-to-bottom.
 * @return Encoded PNG byte vector or empty vector on failure.
 */
static std::vector<uint8_t> png_from_rgba(int w, int h, const std::vector<uint8_t> &rgba) {
    std::vector<uint8_t> out;
    IStream *istream = NULL;
    if (CreateStreamOnHGlobal(NULL, TRUE, &istream) != S_OK)
        return out;
    {
        Bitmap bmp(w, h, PixelFormat32bppARGB);
        // set pixels
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int i = (y * w + x) * 4;
                Color c(rgba[i + 3], rgba[i + 2], rgba[i + 1], rgba[i + 0]);  // A,R,G,B
                bmp.SetPixel(x, y, c);
            }
        }
        CLSID pngClsid;
        if (GetEncoderClsid(L"image/png", &pngClsid) < 0) {
            istream->Release();
            return out;
        }
        if (bmp.Save(istream, &pngClsid, NULL) != Ok) {
            istream->Release();
            return out;
        }

        // Stream length can be smaller than allocated HGLOBAL capacity.
        STATSTG stat{};
        LARGE_INTEGER start{};
        if (istream->Stat(&stat, STATFLAG_NONAME) == S_OK && stat.cbSize.QuadPart > 0 &&
            stat.cbSize.QuadPart <= std::numeric_limits<ULONG>::max() &&
            istream->Seek(start, STREAM_SEEK_SET, nullptr) == S_OK) {
            const auto length = static_cast<ULONG>(stat.cbSize.QuadPart);
            ULONG read = 0;
            out.resize(length);
            if (istream->Read(out.data(), length, &read) != S_OK || read != length)
                out.clear();
        }
    }
    istream->Release();
    return out;
}
#endif

/**
 * @brief Write a multi-size ICO file generated from the procedural art.
 *
 * @param outpath Output path for the ICO file.
 * @param sizes List of sizes to embed (the generator renders each size).
 * @return true on success, false on IO/encoding failure.
 */
static bool write_ico_file(const char *outpath, const std::vector<int> &sizes) {
    if (sizes.empty() || sizes.size() > 256)
        return false;

    // Pre-encode and validate before touching the destination. An ICO
    // directory stores one byte per dimension; 0 encodes exactly 256.
    std::array<bool, 257> seen{};
    struct Image {
        uint8_t dimension;
        std::vector<uint8_t> bytes;
    };
    std::vector<Image> images;
    for (const int size : sizes) {
        if (size < 1 || size > 256 || seen[size])
            return false;
        seen[size] = true;
        const auto pixels = generate_mouse(size, size);
        std::vector<uint8_t> bytes;
#ifdef _WIN32
        if (size == 256)
            bytes = png_from_rgba(size, size, pixels);
        else
#endif
            bytes = make_bmp_masked(size, size, pixels);
        if (bytes.empty())
            return false;
        images.push_back({static_cast<uint8_t>(size == 256 ? 0 : size), std::move(bytes)});
    }

    std::ofstream file(outpath, std::ios::binary);
    if (!file)
        return false;
    write_le16(file, 0);  // reserved
    write_le16(file, 1);  // icon
    write_le16(file, static_cast<uint16_t>(images.size()));
    auto offset = static_cast<uint32_t>(6 + 16 * images.size());
    for (const auto &image : images) {
        file.put(static_cast<char>(image.dimension));
        file.put(static_cast<char>(image.dimension));
        file.put(0);           // color count
        file.put(0);           // reserved
        write_le16(file, 1);   // planes
        write_le16(file, 32);  // bit depth
        const auto length = static_cast<uint32_t>(image.bytes.size());
        write_le(file, length);
        write_le(file, offset);
        offset += length;
    }
    for (const auto &image : images) {
        file.write(reinterpret_cast<const char *>(image.bytes.data()),
                   static_cast<std::streamsize>(image.bytes.size()));
    }
    file.close();
    return !file.fail();
}

/**
 * @brief Write a simple 32-bit BMP file for inspection/debugging.
 *
 * @param path Destination file path.
 * @param w Width in pixels.
 * @param h Height in pixels.
 * @param rgba RGBA buffer to export (top-to-bottom row-major).
 * @return true on success.
 */
static bool write_bmp_file(const std::string &path, int w, int h, const std::vector<uint8_t> &rgba) {
    std::ofstream of(path, std::ios::binary);
    if (!of)
        return false;
    // BITMAPFILEHEADER (14 bytes)
    uint32_t bfSize = 14 + 40 + w * h * 4;  // file header + info header + pixel data
    of.put('B');
    of.put('M');
    of.put(static_cast<char>(bfSize & 0xFF));
    of.put(static_cast<char>((bfSize >> 8) & 0xFF));
    of.put(static_cast<char>((bfSize >> 16) & 0xFF));
    of.put(static_cast<char>((bfSize >> 24) & 0xFF));
    // bfReserved1/2
    of.put(0);
    of.put(0);
    of.put(0);
    of.put(0);
    // bfOffBits (14 + 40)
    uint32_t offBits = 14 + 40;
    of.put(static_cast<char>(offBits & 0xFF));
    of.put(static_cast<char>((offBits >> 8) & 0xFF));
    of.put(static_cast<char>((offBits >> 16) & 0xFF));
    of.put(static_cast<char>((offBits >> 24) & 0xFF));
    // BITMAPINFOHEADER (40 bytes)
    auto push_u32 = [&](uint32_t v) {
        of.put(static_cast<char>(v & 0xFF));
        of.put(static_cast<char>((v >> 8) & 0xFF));
        of.put(static_cast<char>((v >> 16) & 0xFF));
        of.put(static_cast<char>((v >> 24) & 0xFF));
    };
    auto push_u16 = [&](uint16_t v) {
        of.put(static_cast<char>(v & 0xFF));
        of.put(static_cast<char>((v >> 8) & 0xFF));
    };
    push_u32(40);  // biSize
    push_u32(w);
    push_u32(h);          // height for BMP (color only)
    push_u16(1);          // planes
    push_u16(32);         // bitcount
    push_u32(0);          // compression BI_RGB
    push_u32(w * h * 4);  // biSizeImage
    push_u32(0);
    push_u32(0);  // biXPelsPerMeter biYPelsPerMeter
    push_u32(0);  // biClrUsed
    push_u32(0);  // biClrImportant
    // Pixel data (bottom-up)
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            int i = (y * w + x) * 4;
            of.put(static_cast<char>(rgba[i + 0]));  // B
            of.put(static_cast<char>(rgba[i + 1]));  // G
            of.put(static_cast<char>(rgba[i + 2]));  // R
            of.put(static_cast<char>(rgba[i + 3]));  // A
        }
    }
    return true;
}

/**
 * @brief Program entry point: generates ICO/BMP assets.
 */
int main(int argc, char **argv) {
    const char *outpath = "res/altrightclick.ico";
    if (argc > 1)
        outpath = argv[1];
#ifdef _WIN32
    // Initialize GDI+ for PNG encoding
    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken{};
    if (GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr) != Ok) {
        std::cerr << "Could not initialize the icon PNG encoder\n";
        return 1;
    }
#endif
    // Also write a multi-size ICO for richer assets and testing (include 256 for HD)
    std::string outstr = outpath;
    size_t pos = outstr.find_last_of("/\\");
    std::string dir = (pos == std::string::npos) ? std::string() : outstr.substr(0, pos + 1);
    std::string multi = dir + "altrightclick_multi.ico";
    const std::vector<int> multi_sizes{256, 64, 48, 32, 16};
    const bool success =
        (outstr == multi || write_ico_file(outpath, {32, 16})) && write_ico_file(multi.c_str(), multi_sizes);

    if (success) {
        // Keep 512 as a standalone preview, not as an ICO entry.
        for (int size : {512, 256, 64, 48, 32, 16}) {
            const auto pixels = generate_mouse(size, size);
            const auto bmp_path = dir + "altrightclick_" + std::to_string(size) + ".bmp";
            write_bmp_file(bmp_path, size, size, pixels);
        }
    }
#ifdef _WIN32
    GdiplusShutdown(gdiplusToken);
#endif
    if (!success) {
        std::cerr << "Failed to write a valid icon: " << multi << '\n';
        return 1;
    }
    return 0;
}
