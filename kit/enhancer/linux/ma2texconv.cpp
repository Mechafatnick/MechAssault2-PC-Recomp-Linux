// texconv / texassemble for Linux, for the Enhancer's texture packs (pack_textures.py).
//
// Microsoft's texconv.exe and texassemble.exe are Windows programs (WIC, DirectCompute). The DirectXTex
// library under them builds on Linux, so this program makes the same DirectXTex calls, in the same order,
// for the options pack_textures.py passes:
//
//   texconv     -nologo -y -f <BC7_UNORM|B8G8R8A8_UNORM> -m 0 -sepalpha -o <folder> [-nogpu] <file.png|file.dds>
//   texassemble <cube|volume|array> -nologo -y -f B8G8R8A8_UNORM -o <file.dds> <file.png>...
//
// It is one program; the name it is started under picks the tool. Anything else is refused with a
// message, so a new option upstream shows up as an error rather than as a quietly different pack.
//
// The one difference from Windows: there is no WIC here, so mipmaps are made by DirectXTex's own filters
// (box for power-of-two sizes, linear otherwise) instead of WIC's Fant scaler, and BC7 always uses the
// CPU codec (what texconv -nogpu does). Neither changes the DDS format, size or mip count.
//
// SPDX-License-Identifier: MIT

// The standard headers first: DirectXMath brings in sal.h, whose macros clash with them otherwise.
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <png.h>

#include <DirectXTex.h>

#ifdef MA2_HAVE_BC7ENC
#include "bc7enc.h"
#include "bc7decomp.h"
#endif

using namespace DirectX;
namespace fs = std::filesystem;

namespace {

int fail(const char* what, HRESULT hr = S_OK)
{
    if (hr != S_OK)
        std::fprintf(stderr, "ERROR: %s (HRESULT %08X)\n", what, static_cast<unsigned>(hr));
    else
        std::fprintf(stderr, "ERROR: %s\n", what);
    return 1;
}

DXGI_FORMAT format_named(const std::string& name)
{
    if (name == "BC7_UNORM") return DXGI_FORMAT_BC7_UNORM;
    if (name == "B8G8R8A8_UNORM") return DXGI_FORMAT_B8G8R8A8_UNORM;
    if (name == "R8G8B8A8_UNORM") return DXGI_FORMAT_R8G8B8A8_UNORM;
    return DXGI_FORMAT_UNKNOWN;
}

bool has_ext(const fs::path& path, const char* ext)
{
    std::string e = path.extension().string();
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ext;
}

// A PNG as Windows texconv gets it from WIC: the stored 8-bit values untouched (no gamma conversion, alpha
// straight, not premultiplied), RGB / grey / palette expanded to four channels with opaque alpha, 16-bit
// reduced to 8, and *_SRGB when the file says sRGB (an sRGB chunk, or gAMA 1/2.2), as WIC does.
// (DirectXTex's own Linux PNG loader asks libpng for linear, premultiplied colour, which WIC never gives.)
HRESULT load_png(const fs::path& path, bool bgr, TexMetadata& info, ScratchImage& image)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return E_FAIL;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop pi = png ? png_create_info_struct(png) : nullptr;
    if (!pi) { if (png) png_destroy_read_struct(&png, nullptr, nullptr); std::fclose(f); return E_OUTOFMEMORY; }
    std::vector<png_bytep> rows;
    if (setjmp(png_jmpbuf(png))) { png_destroy_read_struct(&png, &pi, nullptr); std::fclose(f); return E_FAIL; }
    png_init_io(png, f);
    png_read_info(png, pi);
    const png_uint_32 w = png_get_image_width(png, pi), h = png_get_image_height(png, pi);
    const int type = png_get_color_type(png, pi);
    bool srgb = false;
    int intent = 0;
    double gamma = 0;
    if (png_get_sRGB(png, pi, &intent)) srgb = true;
    else if (png_get_gAMA(png, pi, &gamma) && static_cast<int>(gamma * 100000 + 0.5) == 45455) srgb = true;
    png_set_expand(png);                                    // palette, low-bit grey and tRNS -> 8-bit with alpha
    png_set_strip_16(png);
    if (type == PNG_COLOR_TYPE_GRAY || type == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    png_set_filler(png, 0xFF, PNG_FILLER_AFTER);            // no-op when the file already has alpha
    if (bgr) png_set_bgr(png);
    png_set_interlace_handling(png);
    png_read_update_info(png, pi);
    if (png_get_rowbytes(png, pi) != static_cast<size_t>(w) * 4) longjmp(png_jmpbuf(png), 1);
    const DXGI_FORMAT fmt = bgr ? (srgb ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM)
                                : (srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM);
    HRESULT hr = image.Initialize2D(fmt, w, h, 1, 1);
    if (FAILED(hr)) { png_destroy_read_struct(&png, &pi, nullptr); std::fclose(f); return hr; }
    const Image* img = image.GetImage(0, 0, 0);
    rows.resize(h);
    for (png_uint_32 y = 0; y < h; ++y) rows[y] = img->pixels + y * img->rowPitch;
    png_read_image(png, rows.data());
    png_read_end(png, nullptr);
    png_destroy_read_struct(&png, &pi, nullptr);
    std::fclose(f);
    info = image.GetMetadata();
    return S_OK;
}

// As texconv / texassemble: DDS through the DDS loader, PNG as WIC reads it (BGR order when the target
// format is BGR, the order they ask for then).
HRESULT load(const fs::path& path, DXGI_FORMAT target, TexMetadata& info, ScratchImage& image)
{
    if (has_ext(path, ".dds"))
        return LoadFromDDSFile(path.wstring().c_str(), DDS_FLAGS_ALLOW_LARGE_FILES, &info, image);
    if (has_ext(path, ".png"))
        return load_png(path, IsBGR(target), info, image);
    return E_INVALIDARG;
}

bool ispow2(size_t x) { return x && !(x & (x - 1)); }

#ifdef MA2_HAVE_BC7ENC
// BC7 through bc7enc (Richard Geldreich, MIT): the same BC7_UNORM blocks DirectXTex makes, about two orders of
// magnitude faster on a CPU than DirectXTex's own BC7 codec (Windows texconv uses the graphics card instead).
// Every image (mip, face, slice, frame) is encoded block by block; edge blocks of sizes that are not a
// multiple of 4 repeat their last row / column, as DirectXTex does. A block that is opaque in the source stays
// exactly opaque: mode 6 shares one p-bit between colour and alpha and can give 254, so such a block is made
// again in mode 1 (no alpha: always 255). MA2_BC7_ENCODER=directxtex picks DirectXTex's codec instead.
HRESULT compress_bc7enc(ScratchImage& image, TexMetadata& info, DXGI_FORMAT tformat, ScratchImage& out)
{
    const bool srgb = IsSRGB(info.format);
    const DXGI_FORMAT rgba = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    ScratchImage converted;
    const ScratchImage* src = &image;
    if (info.format != rgba) {
        HRESULT hr = Convert(image.GetImages(), image.GetImageCount(), info, rgba, TEX_FILTER_DEFAULT,
                             TEX_THRESHOLD_DEFAULT, converted);
        if (FAILED(hr)) return hr;
        src = &converted;
    }
    TexMetadata mdata = src->GetMetadata();
    mdata.format = (srgb && tformat == DXGI_FORMAT_BC7_UNORM) ? DXGI_FORMAT_BC7_UNORM_SRGB : tformat;
    HRESULT hr = out.Initialize(mdata);
    if (FAILED(hr)) return hr;

    static bool ready = false;
    if (!ready) { bc7enc_compress_block_init(); ready = true; }
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    bc7enc_compress_block_params_init_linear_weights(&params);    // RGB(A) error, as DirectXTex measures it
    params.m_uber_level = 4;
    params.m_max_partitions = BC7ENC_MAX_PARTITIONS;
    bc7enc_compress_block_params opaque = params;
    opaque.m_mode_mask = 1u << 1;

    for (size_t n = 0; n < src->GetImageCount(); ++n) {
        const Image& in = src->GetImages()[n];
        const Image& dst = out.GetImages()[n];
        const size_t bw = (in.width + 3) / 4, bh = (in.height + 3) / 4;
        const long blocks = static_cast<long>(bw * bh);
        #pragma omp parallel for schedule(dynamic, 64)
        for (long b = 0; b < blocks; ++b) {
            const size_t bx = static_cast<size_t>(b) % bw, by = static_cast<size_t>(b) / bw;
            uint8_t pixels[16 * 4];
            for (size_t y = 0; y < 4; ++y) {
                const size_t sy = std::min(by * 4 + y, in.height - 1);
                for (size_t x = 0; x < 4; ++x) {
                    const size_t sx = std::min(bx * 4 + x, in.width - 1);
                    std::memcpy(pixels + (y * 4 + x) * 4, in.pixels + sy * in.rowPitch + sx * 4, 4);
                }
            }
            uint8_t* block = dst.pixels + by * dst.rowPitch + bx * 16;
            if (!bc7enc_compress_block(block, pixels, &params)) {          // false: every source alpha is 255
                bc7decomp::color_rgba check[16];
                bc7decomp::unpack_bc7(block, check);
                bool exact = true;
                for (const auto& c : check) exact = exact && c.m_comps[3] == 255;
                if (!exact) bc7enc_compress_block(block, pixels, &opaque);
            }
        }
    }
    return S_OK;
}
#endif

// The steps texconv.cpp takes, for the options above, in its order (Decompress, Convert, Generate mips,
// Compress, Set alpha mode, Save result).
int texconv(int argc, char** argv)
{
    std::string fmt, out;
    long mips = -1;
    bool overwrite = false, sepalpha = false;
    std::vector<fs::path> inputs;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-nologo" || a == "-nogpu") continue;
        else if (a == "-y") overwrite = true;
        else if (a == "-sepalpha") sepalpha = true;
        else if (a == "-f" && i + 1 < argc) fmt = argv[++i];
        else if (a == "-m" && i + 1 < argc) mips = std::strtol(argv[++i], nullptr, 10);
        else if (a == "-o" && i + 1 < argc) out = argv[++i];
        else if (!a.empty() && a[0] == '-') return fail(("option not supported by this texconv: " + a).c_str());
        else inputs.emplace_back(a);
    }
    const DXGI_FORMAT tformat = format_named(fmt);
    if (tformat == DXGI_FORMAT_UNKNOWN) return fail(("format not supported by this texconv: " + fmt).c_str());
    if (mips < 0) mips = 0;
    if (inputs.empty()) return fail("no input file");
    const TEX_FILTER_FLAGS filter = TEX_FILTER_DEFAULT;
    const TEX_FILTER_FLAGS filterOpts = sepalpha ? TEX_FILTER_SEPARATE_ALPHA : TEX_FILTER_DEFAULT;
    int status = 0;

    for (const auto& input : inputs) {
        std::printf("reading %s", input.string().c_str());
        std::fflush(stdout);
        TexMetadata info{};
        auto image = std::make_unique<ScratchImage>();
        HRESULT hr = load(input, tformat, info, *image);
        if (FAILED(hr)) { fail("could not read the input", hr); status = 1; continue; }
        if (IsTypeless(info.format)) { fail("typeless input format"); status = 1; continue; }
        std::printf(" (%zux%zu,%zu mips)\n", info.width, info.height, info.mipLevels);

        size_t tMips = (!mips && info.mipLevels > 1) ? info.mipLevels : static_cast<size_t>(mips);

        // --- Decompress
        if (IsCompressed(info.format)) {
            auto t = std::make_unique<ScratchImage>();
            hr = Decompress(image->GetImages(), image->GetImageCount(), info, DXGI_FORMAT_UNKNOWN, *t);
            if (FAILED(hr)) return fail("decompress", hr);
            info.format = t->GetMetadata().format;
            image.swap(t);
        }

        // --- Convert (to an uncompressed target; a compressed one is reached in Compress)
        if (info.format != tformat && !IsCompressed(tformat)) {
            auto t = std::make_unique<ScratchImage>();
            hr = Convert(image->GetImages(), image->GetImageCount(), info, tformat, filter | filterOpts,
                         TEX_THRESHOLD_DEFAULT, *t);
            if (FAILED(hr)) return fail("convert", hr);
            info.format = t->GetMetadata().format;
            image.swap(t);
        }

        // --- Generate mips
        TEX_FILTER_FLAGS filter3D = filter;
        if ((!ispow2(info.width) || !ispow2(info.height) || !ispow2(info.depth)) &&
            info.dimension == TEX_DIMENSION_TEXTURE3D)
            filter3D = TEX_FILTER_TRIANGLE;      // as texconv: non-power-of-2 volumes need the triangle filter

        if ((!tMips || info.mipLevels != tMips) && info.mipLevels != 1) {
            // Mip generation works from a single base image: keep only the top level.
            auto t = std::make_unique<ScratchImage>();
            TexMetadata mdata = info;
            mdata.mipLevels = 1;
            hr = t->Initialize(mdata);
            if (FAILED(hr)) return fail("copy to single level", hr);
            if (info.dimension == TEX_DIMENSION_TEXTURE3D) {
                for (size_t d = 0; d < info.depth; ++d) {
                    hr = CopyRectangle(*image->GetImage(0, 0, d), Rect(0, 0, info.width, info.height),
                                       *t->GetImage(0, 0, d), TEX_FILTER_DEFAULT, 0, 0);
                    if (FAILED(hr)) return fail("copy to single level", hr);
                }
            } else {
                for (size_t i = 0; i < info.arraySize; ++i) {
                    hr = CopyRectangle(*image->GetImage(0, i, 0), Rect(0, 0, info.width, info.height),
                                       *t->GetImage(0, i, 0), TEX_FILTER_DEFAULT, 0, 0);
                    if (FAILED(hr)) return fail("copy to single level", hr);
                }
            }
            image.swap(t);
            info.mipLevels = 1;
        }

        if ((!tMips || info.mipLevels != tMips) && (info.width > 1 || info.height > 1 || info.depth > 1)) {
            auto t = std::make_unique<ScratchImage>();
            if (info.dimension == TEX_DIMENSION_TEXTURE3D)
                hr = GenerateMipMaps3D(image->GetImages(), image->GetImageCount(), image->GetMetadata(),
                                       filter3D | filterOpts, tMips, *t);
            else
                hr = GenerateMipMaps(image->GetImages(), image->GetImageCount(), image->GetMetadata(),
                                     filter | filterOpts, tMips, *t);
            if (FAILED(hr)) return fail("mipmaps", hr);
            info.mipLevels = t->GetMetadata().mipLevels;
            image.swap(t);
        }

        // --- Compress (the CPU codec, as texconv -nogpu; in parallel, as texconv with OpenMP)
        if (IsCompressed(tformat)) {
            auto t = std::make_unique<ScratchImage>();
#ifdef MA2_HAVE_BC7ENC
            const char* pick = std::getenv("MA2_BC7_ENCODER");
            if ((tformat == DXGI_FORMAT_BC7_UNORM) && !(pick && std::strcmp(pick, "directxtex") == 0))
                hr = compress_bc7enc(*image, info, tformat, *t);
            else
#endif
            hr = Compress(image->GetImages(), image->GetImageCount(), info, tformat,
                          TEX_COMPRESS_DEFAULT | TEX_COMPRESS_PARALLEL, TEX_THRESHOLD_DEFAULT, *t);
            if (FAILED(hr)) { fail("compress", hr); status = 1; continue; }
            info.format = t->GetMetadata().format;
            image.swap(t);
        }

        // --- Set alpha mode
        if (HasAlpha(info.format) && info.format != DXGI_FORMAT_A8_UNORM) {
            if (image->IsAlphaAllOpaque()) info.SetAlphaMode(TEX_ALPHA_MODE_OPAQUE);
            else if (info.IsPMAlpha()) {}
            else if (sepalpha) info.SetAlphaMode(TEX_ALPHA_MODE_CUSTOM);
            else if (info.GetAlphaMode() == TEX_ALPHA_MODE_UNKNOWN) info.SetAlphaMode(TEX_ALPHA_MODE_STRAIGHT);
        } else {
            info.SetAlphaMode(TEX_ALPHA_MODE_UNKNOWN);
        }

        // --- Save result: <folder>/<stem>.dds
        fs::path dest = out.empty() ? input.parent_path() : fs::path(out);
        if (!dest.empty()) { std::error_code ec; fs::create_directories(dest, ec); }
        dest /= input.stem();
        dest += ".dds";
        if (!overwrite && fs::exists(dest)) { fail("output file already exists, use -y to overwrite"); status = 1; continue; }
        std::printf("writing %s (%zux%zu,%zu mips)\n", dest.string().c_str(), info.width, info.height, info.mipLevels);
        hr = SaveToDDSFile(image->GetImages(), image->GetImageCount(), info, DDS_FLAGS_NONE, dest.wstring().c_str());
        if (FAILED(hr)) { fail("could not write the DDS file", hr); status = 1; continue; }
    }
    return status;
}

// The steps texassemble.cpp takes for cube / volume / array from same-sized single images.
int texassemble(int argc, char** argv)
{
    if (argc < 2) return fail("usage: texassemble <cube|volume|array> -f <format> -o <file.dds> <images>");
    const std::string command = argv[1];
    if (command != "cube" && command != "volume" && command != "array")
        return fail(("command not supported by this texassemble: " + command).c_str());
    std::string fmt, out;
    bool overwrite = false;
    std::vector<fs::path> inputs;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-nologo") continue;
        else if (a == "-y") overwrite = true;
        else if (a == "-f" && i + 1 < argc) fmt = argv[++i];
        else if (a == "-o" && i + 1 < argc) out = argv[++i];
        else if (!a.empty() && a[0] == '-') return fail(("option not supported by this texassemble: " + a).c_str());
        else inputs.emplace_back(a);
    }
    const DXGI_FORMAT format = fmt.empty() ? DXGI_FORMAT_B8G8R8A8_UNORM : format_named(fmt);
    if (format == DXGI_FORMAT_UNKNOWN || IsCompressed(format)) return fail(("format not supported by this texassemble: " + fmt).c_str());
    if (out.empty() || !has_ext(out, ".dds")) return fail("assembled output file must be a dds");
    if (inputs.empty()) return fail("no input files");
    if (command == "cube" && inputs.size() != 6) return fail("a cube map needs 6 images");

    std::vector<std::unique_ptr<ScratchImage>> loaded;
    size_t width = 0, height = 0;
    for (const auto& input : inputs) {
        TexMetadata info{};
        auto image = std::make_unique<ScratchImage>();
        HRESULT hr = load(input, format, info, *image);
        if (FAILED(hr)) return fail(("could not read " + input.string()).c_str(), hr);
        if (info.IsVolumemap() || info.IsCubemap()) return fail("can't assemble complex surfaces");
        if (info.mipLevels > 1) return fail("can't assemble using input mips");
        if (IsCompressed(info.format)) {
            auto t = std::make_unique<ScratchImage>();
            hr = Decompress(image->GetImages(), image->GetImageCount(), info, DXGI_FORMAT_UNKNOWN, *t);
            if (FAILED(hr)) return fail("decompress", hr);
            info = t->GetMetadata();
            image.swap(t);
        }
        if (!width) { width = info.width; height = info.height; }
        if (info.width != width || info.height != height) {
            auto t = std::make_unique<ScratchImage>();
            hr = Resize(image->GetImages(), image->GetImageCount(), info, width, height, TEX_FILTER_DEFAULT, *t);
            if (FAILED(hr)) return fail("resize", hr);
            info = t->GetMetadata();
            image.swap(t);
        }
        if (info.format != format) {
            auto t = std::make_unique<ScratchImage>();
            hr = Convert(image->GetImages(), image->GetImageCount(), info, format, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, *t);
            if (FAILED(hr)) return fail("convert", hr);
            image.swap(t);
        }
        loaded.push_back(std::move(image));
    }

    std::vector<Image> images;
    for (const auto& s : loaded)
        for (size_t j = 0; j < s->GetMetadata().arraySize; ++j) images.push_back(*s->GetImage(0, j, 0));

    ScratchImage result;
    HRESULT hr = command == "volume" ? result.Initialize3DFromImages(images.data(), images.size())
               : command == "cube"   ? result.InitializeCubeFromImages(images.data(), images.size())
                                     : result.InitializeArrayFromImages(images.data(), images.size(), false);
    if (FAILED(hr)) return fail("building the result image", hr);
    if (!overwrite && fs::exists(out)) return fail("output file already exists, use -y to overwrite");
    std::printf("writing %s (%zux%zu, %zu images)\n", out.c_str(), width, height, images.size());
    hr = SaveToDDSFile(result.GetImages(), result.GetImageCount(), result.GetMetadata(), DDS_FLAGS_NONE,
                       fs::path(out).wstring().c_str());
    if (FAILED(hr)) return fail("could not write the DDS file", hr);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const std::string self = fs::path(argv[0]).filename().string();
    if (self.rfind("texassemble", 0) == 0) return texassemble(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--texassemble") == 0) return texassemble(argc - 1, argv + 1);
    return texconv(argc, argv);
}
