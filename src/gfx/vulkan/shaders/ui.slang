
static const float kind_glyph = 1;
static const float kind_segment = 2;
static const float kind_image = 3;
static const float kind_arc = 4;
static const float kind_gradient = 5;
static const float kind_hue = 6;
static const float kind_saturation_value = 7;
static const float kind_checker = 8;
static const float kind_path = 9;

static const uint image_colorize = 1;
static const uint image_nearest = 2;

static const uint path_even_odd = 1;
static const uint path_gradient = 2;

struct Push {
    float2 viewport;
    float2 atlas_size;
};

[[vk::push_constant]] ConstantBuffer<Push> push;
[[vk::binding(0, 0)]] Sampler2D atlas;
[[vk::binding(1, 0)]] Texture2D images[];
[[vk::binding(2, 0)]] SamplerState image_samplers[2];
[[vk::binding(3, 0)]] StructuredBuffer<float4> path_data;

struct Layer {
    float4 axes;
    float4 offset;
};

[[vk::binding(4, 0)]] StructuredBuffer<Layer> layers;

struct RoundedClip {
    float4 rect;
    float4 axes;
    float4 offset;
};

[[vk::binding(5, 0)]] StructuredBuffer<RoundedClip> rounded_clips;

struct Instance {
    [[vk::location(0)]] float4 rect : RECT;
    [[vk::location(1)]] float4 data : DATA;
    [[vk::location(2)]] float4 color : COLOR;
    [[vk::location(3)]] float4 shape : SHAPE;
    [[vk::location(4)]] float4 axes : AXES;
    [[vk::location(5)]] float4 offset : OFFSET;
};

struct Varyings {
    float4 position : SV_Position;
    float2 pixel : PIXEL;
    float2 uv : UV;
    nointerpolation float4 rect : RECT;
    nointerpolation float4 data : DATA;
    nointerpolation float4 color : COLOR;
    nointerpolation float4 shape : SHAPE;
    nointerpolation float scale : SCALE;
    nointerpolation float opacity : OPACITY;
    nointerpolation float4 inverse_axes : INVERSE_AXES;
    nointerpolation uint clip : CLIP;
};

[shader("vertex")]
Varyings vs_main(Instance instance, uint vertex : SV_VertexID) {
    const float2 corner = float2(vertex & 1, (vertex >> 1) & 1);
    const bool exact = instance.shape.z == kind_glyph || instance.shape.z == kind_path;
    const Layer layer = layers[uint(instance.offset.z)];
    const float4 axes = float4(layer.axes.xy * instance.axes.x + layer.axes.zw * instance.axes.y,
                               layer.axes.xy * instance.axes.z + layer.axes.zw * instance.axes.w);
    const float2 offset = layer.axes.xy * instance.offset.x + layer.axes.zw * instance.offset.y + layer.offset.xy;
    const float scale = sqrt(abs(axes.x * axes.w - axes.y * axes.z));

    const float determinant = axes.x * axes.w - axes.y * axes.z;
    const float4 inverse = abs(determinant) > 1e-12 ? float4(axes.w, -axes.y, -axes.z, axes.x) / determinant : float4(0);
    const bool hairline = instance.shape.z == 0 && instance.shape.y < 0;
    const float margin = exact ? 0 : hairline ? max(1, max(length(inverse.xz), length(inverse.yw))) : max(1, 1 / max(scale, 1e-6));
    const float2 pixel = instance.rect.xy - margin + corner * (instance.rect.zw + 2 * margin);
    const float2 placed = axes.xy * pixel.x + axes.zw * pixel.y + offset;

    Varyings output;
    output.position = float4(placed / push.viewport * 2 - 1, 0, 1);
    output.pixel = pixel;
    output.scale = scale;
    output.opacity = layer.offset.z;
    output.inverse_axes = inverse;
    output.clip = uint(instance.offset.w);
    output.uv = (instance.data.xy + corner * instance.data.zw) / push.atlas_size;
    output.rect = instance.rect;
    output.data = instance.data;
    output.color = instance.color;
    output.shape = instance.shape;
    return output;
}

float rounded_rect_distance(float2 pixel, float4 rect, float radius) {
    const float2 half_size = rect.zw / 2;
    const float2 q = abs(pixel - rect.xy - half_size) - half_size + radius;
    return length(max(q, 0)) + min(max(q.x, q.y), 0) - radius;
}

float rounded_device_distance(float2 pixel, float4 rect, float radius, float4 inverse) {
    const float2 offset = pixel - rect.xy - rect.zw / 2;
    const float2 q = abs(offset) - rect.zw / 2 + radius;
    const float outside = length(max(q, 0));
    const float2 direction = float2(offset.x < 0 ? -1 : 1, offset.y < 0 ? -1 : 1);
    const float2 gradient = direction * (outside > 0 ? max(q, 0) / outside : (q.x >= q.y ? float2(1, 0) : float2(0, 1)));
    const float normal = length(float2(dot(inverse.xy, gradient), dot(inverse.zw, gradient)));
    return (outside + min(max(q.x, q.y), 0) - radius) / max(normal, 1e-12);
}

float clip_coverage(uint index, float2 position) {
    float coverage = 1;

    while (index != 0) {
        const RoundedClip clip = rounded_clips[index];

        if (clip.rect.z <= 0 || clip.rect.w <= 0) {
            return 0;
        }

        const float2 local = clip.axes.xy * position.x + clip.axes.zw * position.y + clip.offset.xy;
        const float distance = rounded_device_distance(local, clip.rect, clip.offset.z, clip.axes);
        coverage = min(coverage, saturate(0.5 - distance));
        index = uint(clip.offset.w);
    }

    return coverage;
}

float segment_distance(float2 pixel, float2 a, float2 b, float radius) {
    const float2 along = b - a;
    const float length_squared = dot(along, along);
    const float t = length_squared > 0 ? saturate(dot(pixel - a, along) / length_squared) : 0;
    return length(pixel - a - along * t) - radius;
}

float arc_distance(float2 pixel, float2 center, float radius, float middle, float half_sweep) {
    const float2 along = float2(sin(middle), -cos(middle));
    const float2 offset = pixel - center;
    const float2 folded = float2(abs(dot(offset, float2(-along.y, along.x))), dot(offset, along));
    const float2 end = float2(sin(half_sweep), cos(half_sweep));
    return end.y * folded.x > end.x * folded.y ? length(folded - end * radius) : abs(length(folded) - radius);
}

float clamped_integral(float u) {
    return u <= 0 ? 0 : u < 1 ? u * u / 2 : u - 0.5;
}

float path_coverage(float2 pixel, uint first, uint count, bool even_odd) {
    const float2 corner = floor(pixel);
    float area = 0;

    for (uint index = first; index < first + count; ++index) {
        const float4 edge = path_data[index];
        const float2 from = edge.xy - corner;
        const float2 to = edge.zw - corner;
        const float top = max(min(from.y, to.y), 0);
        const float bottom = min(max(from.y, to.y), 1);

        if (bottom <= top) {
            continue;
        }

        const float slope = (to.x - from.x) / (to.y - from.y);
        const float x_top = from.x + (top - from.y) * slope;
        const float x_bottom = from.x + (bottom - from.y) * slope;
        const float run = x_bottom - x_top;
        const float left = abs(run) > 1e-4 ? (clamped_integral(x_bottom) - clamped_integral(x_top)) / run : saturate((x_top + x_bottom) / 2);
        area += sign(to.y - from.y) * (bottom - top) * (1 - left);
    }

    return even_odd ? abs(area - 2 * round(area / 2)) : min(abs(area), 1);
}

float stop_offset(uint offsets, uint index) {
    return path_data[offsets + index / 4][index % 4];
}

float4 gradient_paint(float2 pixel, uint record, uint count) {
    const float4 to_x = path_data[record];
    const float4 to_y = path_data[record + 1];
    const float2 unit = float2(dot(to_x.xy, pixel) + to_x.z, dot(to_y.xy, pixel) + to_y.z);
    float t = to_x.w == 1 ? length(unit) : unit.x;

    if (to_y.w == 2) {
        t = frac(t);
    } else if (to_y.w == 1) {
        t = 1 - abs(frac(t / 2) * 2 - 1);
    } else {
        t = saturate(t);
    }

    const uint offsets = record + 2;
    const uint colors = offsets + (count + 3) / 4;

    if (t <= stop_offset(offsets, 0)) {
        return path_data[colors];
    }

    for (uint index = 1; index < count; ++index) {
        const float end = stop_offset(offsets, index);

        if (t <= end) {
            const float start = stop_offset(offsets, index - 1);
            const float along = end > start ? (t - start) / (end - start) : 1;
            return lerp(path_data[colors + index - 1], path_data[colors + index], along);
        }
    }

    return path_data[colors + count - 1];
}

float3 hue_color(float hue) {
    return saturate(abs(frac(hue + float3(1, 2.0 / 3, 1.0 / 3)) * 6 - 3) - 1);
}

float4 fill_color(Varyings input, float kind) {
    const float2 along = saturate((input.pixel - input.rect.xy) / input.rect.zw);
    const float t = input.shape.w == 1 ? along.y : along.x;
    const float alpha = input.color.a;

    if (kind == kind_gradient) {
        const float4 start = float4(input.color.rgb * alpha, alpha);
        const float4 end = float4(input.data.rgb * input.data.a, input.data.a);
        return lerp(start, end, t);
    }

    if (kind == kind_hue) {
        return float4(hue_color(t) * alpha, alpha);
    }

    if (kind == kind_saturation_value) {
        const float3 shown = (1 - along.y) * lerp(float3(1, 1, 1), hue_color(input.data.x), along.x);
        return float4(shown * alpha, alpha);
    }

    const float2 cell = floor((input.pixel - input.rect.xy) / input.shape.w);
    const float4 chosen = fmod(cell.x + cell.y, 2) == 0 ? input.color : input.data;
    return float4(chosen.rgb * chosen.a, chosen.a);
}

float4 shape_color(Varyings input) {
    const float radius = input.shape.x;
    const float stroke = input.shape.y;
    const float kind = input.shape.z;

    const float2 image_uv = input.data.xy + saturate((input.pixel - input.rect.xy) / input.rect.zw) * input.data.zw;
    const float2 uv_dx = ddx(image_uv);
    const float2 uv_dy = ddy(image_uv);

    if (kind == kind_path) {
        const uint flags = uint(input.shape.w);
        const float coverage = path_coverage(input.pixel, uint(input.shape.x), uint(input.shape.y), (flags & path_even_odd) != 0);

        if ((flags & path_gradient) != 0) {
            return gradient_paint(input.pixel, uint(input.data.x), uint(input.data.y)) * input.color.a * coverage;
        }

        const float alpha = input.color.a * coverage;
        return float4(input.color.rgb * alpha, alpha);
    }

    if (kind == kind_image) {
        const uint flags = uint(input.shape.y);
        const uint index = uint(input.shape.w);
        const uint sampler_index = (flags & image_nearest) != 0 ? 1 : 0;
        const float4 texel = images[NonUniformResourceIndex(index)].SampleGrad(image_samplers[NonUniformResourceIndex(sampler_index)], image_uv, uv_dx, uv_dy);
        const float edge = saturate(0.5 - rounded_rect_distance(input.pixel, input.rect, radius) * input.scale);
        const float alpha = input.color.a * edge;

        if ((flags & image_colorize) != 0) {
            return float4(input.color.rgb, 1) * texel.a * alpha;
        }

        return texel * alpha;
    }

    float coverage;

    if (kind == kind_glyph) {
        coverage = atlas.Sample(input.uv).r;
    } else {
        float distance;

        if (kind == kind_segment) {
            distance = segment_distance(input.pixel, input.data.xy, input.data.zw, radius);
        } else if (kind == kind_arc) {
            distance = arc_distance(input.pixel, input.data.xy, input.shape.w, input.data.z, input.data.w) - radius;
        } else {
            distance = rounded_rect_distance(input.pixel, input.rect, radius);
        }

        if (kind == 0 && stroke < 0) {
            distance = rounded_device_distance(input.pixel, input.rect, radius, input.inverse_axes);
            coverage = saturate(0.5 - (abs(distance + 0.5) - 0.5));
        } else {
            if (stroke > 0) {
                distance = abs(distance + stroke / 2) - stroke / 2;
            }

            coverage = saturate(0.5 - distance * input.scale);
        }
    }

    if (kind >= kind_gradient) {
        return fill_color(input, kind) * coverage;
    }

    const float alpha = input.color.a * coverage;
    return float4(input.color.rgb * alpha, alpha);
}

[shader("fragment")]
float4 fs_main(Varyings input) : SV_Target {
    return shape_color(input) * input.opacity * clip_coverage(input.clip, input.position.xy);
}
