// The GPU half of the drawing code. Compile with tools/build_shaders.py after every change.
//
// mask_*   adds up, for every pixel, how much of it lies to the right of each edge of a path. For a closed
//          path the sum is the covered part of the pixel, as in Blend2D, so edges are exactly as smooth.
// paint_*  colours a rectangle of pixels, through a mask and from an image if there is one.
//
// Resource spaces are those SDL_GPU asks for.

cbuffer Target : register(b0, space1) {
    float2 target_size;
};

float4 to_clip(float2 pixel) {
    return float4(pixel.x / target_size.x * 2.0 - 1.0, 1.0 - pixel.y / target_size.y * 2.0, 0.0, 1.0);
}

float2 corner(float4 rect, uint id) {
    return float2((id & 1) != 0 ? rect.z : rect.x, (id & 2) != 0 ? rect.w : rect.y);
}

struct MaskVertex {
    float4 position : SV_Position;
    nointerpolation float4 edge : TEXCOORD0;
};

MaskVertex mask_vertex(uint id : SV_VertexID, float4 edge : TEXCOORD0, float4 rect : TEXCOORD1) {
    MaskVertex output;
    output.position = to_clip(corner(rect, id));
    output.edge = edge;
    return output;
}

// The integral of clamp(u, 0, 1).
float ramp(float u) {
    return u <= 0.0 ? 0.0 : u >= 1.0 ? u - 0.5 : 0.5 * u * u;
}

float mask_fragment(MaskVertex input) : SV_Target0 {
    const float2 pixel = floor(input.position.xy);
    const float2 a = input.edge.xy;
    const float2 b = input.edge.zw;
    const float y0 = clamp(a.y, pixel.y, pixel.y + 1.0);
    const float y1 = clamp(b.y, pixel.y, pixel.y + 1.0);
    if (y0 == y1) return 0.0;
    const float slope = (b.x - a.x) / (b.y - a.y);
    // How far the edge is from the pixel's right side, where it enters and leaves this row.
    const float u0 = pixel.x + 1.0 - (a.x + (y0 - a.y) * slope);
    const float u1 = pixel.x + 1.0 - (a.x + (y1 - a.y) * slope);
    float right;
    if (min(u0, u1) >= 1.0) right = 1.0;
    else if (max(u0, u1) <= 0.0) right = 0.0;
    else if (abs(u1 - u0) < 0.001) right = saturate((u0 + u1) * 0.5);
    else right = (ramp(u1) - ramp(u0)) / (u1 - u0);
    return (y1 - y0) * right;
}

struct PaintVertex {
    float4 position : SV_Position;
    nointerpolation float4 box : TEXCOORD0;      // Nothing is painted outside it. Its sides may cross pixels.
    nointerpolation float4 mask : TEXCOORD1;     // From canvas to mask pixels: x, y. Has a mask: z. Has an image: w.
    nointerpolation float4 color : TEXCOORD2;    // Premultiplied.
    nointerpolation float4 inverse : TEXCOORD3;  // From canvas to image pixels, a 2 x 2 matrix ...
    nointerpolation float4 offset : TEXCOORD4;   // ... then this: x, y. Where the canvas starts in the target: z, w.
    nointerpolation float4 area : TEXCOORD5;     // First and last image pixel to use.
};

PaintVertex paint_vertex(uint id : SV_VertexID, float4 rect : TEXCOORD0, float4 box : TEXCOORD1, float4 mask : TEXCOORD2, float4 color : TEXCOORD3,
                         float4 inverse : TEXCOORD4, float4 offset : TEXCOORD5, float4 area : TEXCOORD6) {
    PaintVertex output;
    output.position = to_clip(corner(rect, id) + offset.zw);
    output.box = box;
    output.mask = mask;
    output.color = color;
    output.inverse = inverse;
    output.offset = offset;
    output.area = area;
    return output;
}

[[vk::combinedImageSampler]] Texture2D<float> masks : register(t0, space2);
[[vk::combinedImageSampler]] SamplerState masks_sampler : register(s0, space2);
[[vk::combinedImageSampler]] Texture2D<float4> image : register(t1, space2);
[[vk::combinedImageSampler]] SamplerState image_sampler : register(s1, space2);

float4 texel(float2 at, float4 area) {
    return image.Load(int3(int2(clamp(at, area.xy, area.zw)), 0));
}

float4 paint_fragment(PaintVertex input) : SV_Target0 {
    const float2 pixel = floor(input.position.xy) - input.offset.zw;
    const float2 inside = saturate(min(input.box.zw, pixel + 1.0) - max(input.box.xy, pixel));
    float covered = inside.x * inside.y;
    if (input.mask.z != 0.0) covered *= min(abs(masks.Load(int3(int2(pixel + input.mask.xy), 0))), 1.0);
    float4 color = input.color;
    if (input.mask.w != 0.0) {
        // Bilinear by hand: graphics cards round the weights of their own filter to a few bits.
        const float2 center = pixel + 0.5;
        const float2 at = float2(dot(center, input.inverse.xy), dot(center, input.inverse.zw)) + input.offset.xy - 0.5;
        const float2 first = floor(at);
        const float2 part = at - first;
        const float4 upper = lerp(texel(first, input.area), texel(first + float2(1.0, 0.0), input.area), part.x);
        const float4 lower = lerp(texel(first + float2(0.0, 1.0), input.area), texel(first + 1.0, input.area), part.x);
        color *= lerp(upper, lower, part.y);
    }
    return color * covered;
}
