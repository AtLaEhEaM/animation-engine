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

// ---- Filters ----
//
// A filter redraws the finished picture, in two steps. The first keeps the colours and writes what the second has to
// know about the surroundings of every pixel into alpha. Lengths are in units of the canvas, so that a small preview
// shows the same strokes and dots as the final video. All chance comes from whole numbers.

cbuffer Filter : register(b0, space3) {
    float2 picture_size;
    float scale;  // Pixels for one unit of the canvas.
    float beat;   // Counts up a few times a second. What is drawn by hand is drawn anew on every beat.
    float4 subjects_offset;  // From the picture to the layer of its things: x, y ...
    float4 subjects_area;    // ... and the first and last pixel of that layer. All 0 without one.
};

[[vk::combinedImageSampler]] Texture2D<float4> picture : register(t0, space2);
[[vk::combinedImageSampler]] SamplerState picture_sampler : register(s0, space2);
[[vk::combinedImageSampler]] Texture2D<float4> subjects : register(t1, space2);
[[vk::combinedImageSampler]] SamplerState subjects_sampler : register(s1, space2);

float4 filter_vertex(uint id : SV_VertexID) : SV_Position {
    return float4((id & 1) != 0 ? 1.0 : -1.0, (id & 2) != 0 ? -1.0 : 1.0, 0.0, 1.0);
}

static const float2 kAround[8] = {float2(1.0, 0.0), float2(0.707, 0.707), float2(0.0, 1.0), float2(-0.707, 0.707), float2(-1.0, 0.0), float2(-0.707, -0.707), float2(0.0, -1.0), float2(0.707, -0.707)};

float4 seen(float2 at) {
    return picture.Load(int3(int2(clamp(floor(at * scale), 0.0, picture_size - 1.0)), 0));
}

// 1 where things are: x. 1 where letters are: y.
float2 thing(float2 at) {
    const float2 place = floor(at * scale) + subjects_offset.xy;
    const bool inside = subjects_area.z > 0.0 && all(place >= subjects_area.xy) && all(place <= subjects_area.zw);
    return inside ? subjects.Load(int3(int2(place), 0)).rg : float2(0.0, 0.0);
}

// How many letters are close by, from 0 to 1, with those right here.
float letters(float2 at) {
    float found = thing(at).y;
    for (int i = 0; i < 8; ++i) found = max(found, max(thing(at + kAround[i] * 4.0).y, thing(at + kAround[i].yx * 11.0).y * 0.9));
    return found;
}

float3 smoothly(float2 at) {
    const float2 pixel = at * scale - 0.5;
    const float2 first = floor(pixel);
    const float2 part = pixel - first;
    const float2 last = picture_size - 1.0;
    const float3 a = picture.Load(int3(int2(clamp(first, 0.0, last)), 0)).rgb;
    const float3 b = picture.Load(int3(int2(clamp(first + float2(1.0, 0.0), 0.0, last)), 0)).rgb;
    const float3 c = picture.Load(int3(int2(clamp(first + float2(0.0, 1.0), 0.0, last)), 0)).rgb;
    const float3 d = picture.Load(int3(int2(clamp(first + 1.0, 0.0, last)), 0)).rgb;
    return lerp(lerp(a, b, part.x), lerp(c, d, part.x), part.y);
}

float light(float3 color) { return dot(color, float3(0.299, 0.587, 0.114)); }

float largest(float3 value) { return max(value.r, max(value.g, value.b)); }

// Three numbers from 0 to 1 for a place on a grid.
float3 chance(int2 cell, uint kind) {
    uint3 v = uint3(asuint(cell.x), asuint(cell.y), kind) * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return float3(v >> 8) / 16777216.0;
}

// Chance that changes gently from place to place.
float3 drift(float2 at, uint kind) {
    const float2 cell = floor(at);
    const float2 part = at - cell;
    const float2 soft = part * part * (3.0 - 2.0 * part);
    const int2 c = int2(cell);
    return lerp(lerp(chance(c, kind), chance(c + int2(1, 0), kind), soft.x), lerp(chance(c + int2(0, 1), kind), chance(c + int2(1, 1), kind), soft.x), soft.y);
}

// How light the picture becomes to the right and downwards.
float2 slope(float2 at) {
    return float2(light(seen(at + float2(5.0, 0.0)).rgb) - light(seen(at - float2(5.0, 0.0)).rgb), light(seen(at + float2(0.0, 5.0)).rgb) - light(seen(at - float2(0.0, 5.0)).rgb));
}

// Like letters(), but it fades out softly.
float beside_letters(float2 at) {
    float found = 0.0;
    for (int i = 0; i < 8; ++i) found += thing(at + kAround[i] * 5.0).y + thing(at + kAround[i].yx * 10.0).y + thing(at + kAround[i] * 16.0).y;
    return smoothstep(0.0, 0.25, found / 24.0);
}

// The colour around a pixel, and the direction in which the shapes run there: 0 to 1 for half a turn.
float4 dots_first_fragment(float4 position : SV_Position) : SV_Target0 {
    const float2 at = position.xy / scale;
    const float3 here = seen(at).rgb;
    float3 mixed = here;
    float2 flow = float2(0.0, 0.0);
    for (int i = 0; i < 8; ++i) {
        mixed += seen(at + kAround[i] * 7.0).rgb;
        const float2 g = slope(at + kAround[i] * 12.0);
        flow += float2(g.x * g.x - g.y * g.y, 2.0 * g.x * g.y);
    }
    // Where nothing leads the way, the blobs turn slowly from place to place.
    const float any = (drift(at / 90.0, 41u).x * 2.0 - 1.0) * 6.283;
    flow += float2(cos(any), sin(any)) * 0.004;
    const float turn = frac(atan2(flow.y, flow.x) / 6.2832 + 0.5);  // Across the steepest way is along the shape.
    return float4(lerp(mixed / 9.0, here, max(thing(at).y, beside_letters(at))), turn);  // Letters stay sharp.
}

// Blobs of colour that fade outwards, stretched along the shapes, as in a scene made of Gaussian splats.
float4 dots_fragment(float4 position : SV_Position) : SV_Target0 {
    const float2 at = position.xy / scale;
    // Almost white paper with a breath of colour.
    float3 color = float3(0.955, 0.955, 0.965) + (drift(at / 420.0, 11u) - 0.5) * 0.07;
    // Large ones for what is behind, then those of the things, and a few small ones on top.
    static const float kSize[3] = {84.0, 40.0, 24.0};
    for (int layer = 0; layer < 3; ++layer) {
        const float size = kSize[layer];
        const int2 cell = int2(floor(at / size));
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                const int2 each = cell + int2(x, y);
                const float3 luck = chance(each, 21u + uint(layer));
                const float3 more = chance(each, 31u + uint(layer));
                const float2 middle = (float2(each) + 0.1 + 0.8 * luck.xy) * size;
                const float2 away = at - middle;
                const float2 mark = thing(middle);
                const float on = saturate(mark.x - mark.y);  // Letters make no blobs.
                const float strength = layer == 0 ? (1.0 - mark.x) * 0.6 * step(luck.z, 0.85) : layer == 1 ? on * 0.96 : on * 0.85 * step(luck.z, 0.45);
                if (strength <= 0.0) continue;
                const float4 found = seen(middle);
                const float way = (found.a + (more.z - 0.5) * 0.14) * 3.14159;
                const float2 along = float2(cos(way), sin(way));
                const float across = size * (0.32 + 0.16 * more.x);
                const float far = across * (1.25 + 1.3 * more.y);
                const float2 part = float2(dot(away, along) / far, (away.y * along.x - away.x * along.y) / across);
                const float q = dot(part, part);
                if (q > 7.0) continue;
                color = lerp(color, saturate(found.rgb * (0.9 + 0.2 * more.x)), strength * saturate(1.15 * exp(-0.5 * q) - 0.035));
            }
    }
    return float4(lerp(color, seen(at).rgb, max(thing(at).y, 0.9 * beside_letters(at))), 1.0);
}

// How strong an outline runs through a pixel.
float4 drawn_first_fragment(float4 position : SV_Position) : SV_Target0 {
    const float2 at = position.xy / scale;
    float edge = 0.0;
    // Only on the darker side, so that letters and eyes stay open.
    const float3 here = seen(at).rgb;
    for (int i = 0; i < 8; ++i) {
        const float3 there = seen(at + kAround[i] * 2.6).rgb;
        edge = max(edge, largest(abs(there - here)) * smoothstep(-0.01, 0.06, light(there) - light(here)));
    }
    return float4(here, smoothstep(0.1, 0.34, edge));
}

// A line of the pen: the outlines, moved a little as a hand does, and dry in places.
float pen(float2 at, float away, uint kind) {
    const float2 hand = (drift(at / 75.0, kind).xy - 0.5) * 2.0 * away + (drift(at / 17.0, kind + 1u).xy - 0.5) * 1.6;
    float ink = 0.0;
    for (int i = 0; i < 4; ++i) ink = max(ink, seen(at + hand + kAround[i * 2] * 0.7).a);
    return ink;
}

float4 drawn_fragment(float4 position : SV_Position) : SV_Target0 {
    const float2 at = position.xy / scale;
    const uint now = uint(beat) * 8u;
    // The paint does not quite keep to its outlines, and its edge is rough.
    const float text = letters(at);
    const float2 rough = (1.0 - 0.75 * text) * ((drift(at / 60.0, 101u + now).xy - 0.5) * 5.0 + (drift(at / 4.0, 102u).xy - 0.5) * 2.2);
    float3 color = smoothly(at + rough);
    // Warm and a little faded, and nothing is quite black.
    const float grey = light(color);
    color = lerp(float3(grey, grey, grey), color, 0.92);
    color = pow(saturate(color), float3(0.9, 0.97, 1.12)) * float3(1.0, 0.965, 0.87);
    color = color * 0.91 + float3(0.075, 0.04, 0.045);
    // Strokes of a dry brush, all in one direction, and the grain of the paper.
    const float2 along = float2(at.x * 0.82 + at.y * 0.57, at.y * 0.82 - at.x * 0.57);
    const float bristles = drift(float2(along.x / 46.0, along.y / 2.6), 111u).x * 0.6 + drift(float2(along.x / 120.0, along.y / 9.0), 112u).x * 0.4;
    const float grain = drift(at / 1.7, 113u).x;
    color *= 1.0 + (bristles - 0.5) * 0.3 + (grain - 0.5) * 0.13;
    // Hatching in some of the darker and stronger colours.
    const float2 wave = (drift(at / 38.0, 121u).xy - 0.5) * 5.0;
    const float stripes = abs(frac((at.x * 0.52 - at.y * 0.85 + wave.x) / 9.0) - 0.5) * 2.0;
    const float patch = smoothstep(0.55, 0.72, drift(float2(along.x / 210.0, along.y / 90.0), 123u).x * 0.75 + drift(at / 33.0, 124u).x * 0.25) * smoothstep(0.93, 0.6, grey);
    color *= 1.0 - float3(0.2, 0.32, 0.32) * patch * smoothstep(0.58, 0.78, stripes + (grain - 0.5) * 0.5);
    // The pen goes around everything twice.
    const float dry = drift(at / 2.3, 131u).x * 0.6 + drift(at / 30.0, 132u).x * 0.4;
    const float first = pen(at, 2.2, 141u + now) * smoothstep(0.2, 0.36, dry);
    const float second = pen(at + float2(4.2, -3.4), 5.0, 151u + now) * smoothstep(0.38, 0.52, dry) * 0.8 * (1.0 - text);
    color = lerp(color, float3(0.27, 0.085, 0.07), max(first, second) * 0.92 * (1.0 - 0.95 * thing(at + rough).y));
    return float4(saturate(color), 1.0);
}
