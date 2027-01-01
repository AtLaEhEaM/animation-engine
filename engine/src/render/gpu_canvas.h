#pragma once

#include <array>
#include <vector>

#include "render/canvas.h"

namespace ae {

// The largest frame, and the size of the pages that masks and layers are packed on.
inline constexpr int kGpuPageSize = 4096;

// These two are read by gpu_shaders.hlsl, which explains the fields.
struct GpuEdge {
    float edge[4];
    float rect[4];
};
struct GpuQuad {
    float rect[4];
    float box[4];
    float mask[4];
    float color[4];
    float inverse[4];
    float offset[4];
    float area[4];
};

struct GpuDraw {
    enum class Source : std::uint8_t { color, library, soft, layer };
    GpuQuad quad{};
    int mask_page = -1;
    Source source = Source::color;
    std::size_t index = 0;           // Into soft or layers.
    const BLImage* image = nullptr;  // For library.
};

struct PagePlace {
    int page = 0;
    int x = 0;
    int y = 0;
};

// Packs rectangles on pages, in rows.
class PagePacker {
public:
    PagePlace place(int width, int height);
    // How much of each page is used, from the top.
    std::vector<int> heights() const;

private:
    struct Row {
        int y;
        int height;
        int used;
    };
    std::vector<std::vector<Row>> rows_;
};

struct GpuLayer {
    std::vector<GpuDraw> draws;
    int depth = 0;
    BLBoxI bounds{kGpuPageSize, kGpuPageSize, 0, 0};  // Of what is drawn, in canvas pixels.
    PagePlace place;
};

// A whole frame as data. Making it needs no GPU, so any number of threads can do it at the same time.
struct GpuFrame {
    int width = 0;
    int height = 0;
    BLRgba32 background;
    std::vector<Filter> filters;
    std::optional<GpuDraw> subjects;  // A layer that SubjectsCanvas made, for filters.
    float scale = 1.0f;  // Pixels for one unit of the canvas ...
    float beat = 0.0f;   // ... and how often the hand has drawn anew. Only filters need these.
    std::vector<std::vector<GpuEdge>> mask_pages;
    std::vector<int> mask_heights;  // How much of each page is used.
    std::vector<BLImage> soft;
    std::vector<GpuLayer> layers;  // The first is the frame itself. Layers used by a layer are deeper than it.
    std::vector<std::vector<int>> layer_heights;  // The same for the pages of each depth, from 1.
};

// Turns drawing calls into a GpuFrame. Blend2D still works out strokes and letter shapes, on the CPU, so
// both backends draw the same outlines.
class GpuCanvas : public Canvas {
public:
    GpuCanvas(int width, int height, BLRgba32 background);
    GpuFrame finish();

    std::size_t draws() const { return frame_.layers[0].draws.size(); }  // On the picture itself so far.

    void fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) override;
    void fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) override;
    void fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) override;
    void stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) override;
    void text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) override;
    void image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) override;
    void soft_image(const BLRect& target, const BLImage& image) override;
    void push_clip(const BLMatrix2D& at, const BLRect& rect) override;
    void pop_clip() override;
    void begin_layer() override;
    void end_layer(double opacity) override;
    void end_layer(const BLPoint (&corners)[4]) override;
    void end_layer(const BLPath& outline) override;

private:
    struct Open {
        std::size_t layer;
        std::vector<BLBox> clips;
    };
    const BLBox& clip() const { return open_.back().clips.back(); }
    void add_rect(const BLMatrix2D& at, const BLRect& rect, GpuDraw draw);
    void add_path(const BLMatrix2D& at, const BLPath& path, GpuDraw draw);
    void add_draw(const BLBox& box, GpuDraw draw);
    void add_image(const BLMatrix2D& at, const BLRect& target, const BLRectI& area, GpuDraw draw);
    std::optional<GpuDraw> close_layer(double opacity);
    void flatten(const BLMatrix2D& at, const BLPath& path);
    void add_edge(std::vector<GpuEdge>& edges, BLPoint a, BLPoint b, const BLBoxI& region, const BLPointI& to_page, double right);

    GpuFrame frame_;
    PagePacker masks_;
    std::vector<Open> open_;
    std::vector<BLPoint> points_;       // Of the path being added, as straight lines in pixels ...
    std::vector<std::size_t> figures_;  // ... and where each closed figure starts.
};

}  // namespace ae
