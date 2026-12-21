#include <metal_stdlib>
#include "common.h"

// ---------------------------------------------------------------------------------------------------------------------------
// Collisions functions
// ---------------------------------------------------------------------------------------------------------------------------

struct aabb
{
    float2 min;
    float2 max;
};

static inline aabb aabb_grow(aabb box, float2 amount)
{
    return (aabb) {.min = box.min - amount, .max = box.max + amount};
}

static inline float2 aabb_get_extents(aabb box) {return box.max - box.min;}

template <class T> T square(T value) {return value*value;}

// ---------------------------------------------------------------------------------------------------------------------------
static inline float edge_distance(float2 p, float2 e0, float2 e1)
{
    return (p.x - e1.x) * (e0.y - e1.y) - (e0.x - e1.x) * (p.y - e1.y);
}

struct obb
{
    float2 axis_i;
    float2 axis_j;
    float2 center;
    float2 extents;
};

// ---------------------------------------------------------------------------------------------------------------------------
obb compute_obb(float2 p0, float2 p1, float width)
{
    obb result;
    result.center = (p0 + p1) * .5f;
    result.axis_j = (p1 - result.center);
    result.extents.y = length(result.axis_j);
    result.axis_j /= result.extents.y;
    result.axis_i = skew(result.axis_j);
    result.extents.x = width * .5f;
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline float2 obb_transform(obb obox, float2 point)
{
    point = point - obox.center;
    return float2(abs(dot(obox.axis_i, point)), abs(dot(obox.axis_j, point)));
}

// ---------------------------------------------------------------------------------------------------------------------------
// slab test : does the ray origin + t * direction, for t in [0, t_limit], reach the box
static inline bool intersection_aabb_slab(aabb box, float2 origin, float2 direction, float t_limit)
{
    float tmin = 0.f;
    float tmax = t_limit;
    for (int i = 0; i < 2; i++)
    {
        if (direction[i] == 0.f)
        {
            if (origin[i] < box.min[i] || origin[i] > box.max[i])
                return false;
            continue;
        }

        float inv_dir = 1.f / direction[i];
        float t1 = (box.min[i] - origin[i]) * inv_dir;
        float t2 = (box.max[i] - origin[i]) * inv_dir;

        if (t1 > t2)
        {
            float temp = t1;
            t1 = t2;
            t2 = temp;
        }

        tmin = max(tmin, t1);
        tmax = min(tmax, t2);

        if (tmin > tmax)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_aabb_ray(aabb box, float2 origin, float2 direction)
{
    return intersection_aabb_slab(box, origin, direction, 1e10f);
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_aabb_segment(aabb box, float2 p0, float2 p1)
{
    return intersection_aabb_slab(box, p0, p1 - p0, 1.f);
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_aabb_disc(aabb box, float2 center, float radius)
{
    float2 nearest_point = clamp(center.xy, box.min, box.max);
    return distance_squared(nearest_point, center) < square(radius);
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_aabb_circle(aabb box, float2 center, float radius, float half_width)
{
    if (!intersection_aabb_disc(box, center, radius + half_width))
        return false;

    float2 candidate0 = abs(center.xy - box.min);
    float2 candidate1 = abs(center.xy - box.max);
    float2 furthest_point = max(candidate0, candidate1);

    return length_squared(furthest_point) > square(radius - half_width);
}

// ---------------------------------------------------------------------------------------------------------------------------
bool intersection_aabb_obb(aabb box, float2 p0, float2 p1, float width)
{
    float2 dir = p1 - p0;
    float2 center = (p0 + p1) * 0.5f;
    float height = length(dir);

    float2 axis_j = dir / height;
    float2 axis_i = float2(-axis_j.y, axis_j.x);

    float half_i = width * 0.5f;
    float half_j = height * 0.5f;

    float2 aabb_extent = abs(axis_i * half_i) + abs(axis_j * half_j);
    float2 obb_min = center - aabb_extent;
    float2 obb_max = center + aabb_extent;
    if (any(obb_max < box.min) || any(box.max < obb_min))
        return false;

    float2 aabb_center = (box.min + box.max) * 0.5f;
    float2 aabb_half = (box.max - box.min) * 0.5f;

    float d = abs(dot(axis_i, center - aabb_center));
    float r = aabb_half.x * abs(axis_i.x) + aabb_half.y * abs(axis_i.y);
    if (d > (half_i + r))
        return false;

    d = abs(dot(axis_j, center - aabb_center));
    r = aabb_half.x * abs(axis_j.x) + aabb_half.y * abs(axis_j.y);
    if (d > (half_j + r))
        return false;

    return true;
}


// ---------------------------------------------------------------------------------------------------------------------------
inline bool intersection_aabb_triangle(aabb box, float2 p0, float2 p1, float2 p2)
{
    float2 pmin = min(min(p0, p1), p2);
    float2 pmax = max(max(p0, p1), p2);
    if (any(pmax < box.min) || any(box.max < pmin))
        return false;

    const float2 v0 = box.min;
    const float2 v1 = box.max;
    const float2 v2 = float2(box.min.x, box.max.y);
    const float2 v3 = float2(box.max.x, box.min.y);

    #define EDGE_SEPARATION(e0, e1, refp) do {                         \
        float ref = edge_distance(refp, e0, e1);                       \
        float d0 = edge_distance(v0, e0, e1);                          \
        float d1 = edge_distance(v1, e0, e1);                          \
        float d2 = edge_distance(v2, e0, e1);                          \
        float d3 = edge_distance(v3, e0, e1);                          \
        if (ref > 0.0f) {                                              \
            if (d0 < 0.0f && d1 < 0.0f && d2 < 0.0f && d3 < 0.0f)      \
                return false;                                          \
        } else if (ref < 0.0f) {                                       \
            if (d0 > 0.0f && d1 > 0.0f && d2 > 0.0f && d3 > 0.0f)      \
                return false;                                          \
        }                                                              \
    } while (0)

    EDGE_SEPARATION(p0, p1, p2);
    EDGE_SEPARATION(p1, p2, p0);
    EDGE_SEPARATION(p2, p0, p1);

    #undef EDGE_SEPARATION

    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool intersection_aabb_pie(aabb box, float2 center, float2 direction, float2 aperture, float radius)
{
    if (!intersection_aabb_disc(box, center, radius))
        return false;

    float2 aabb_vertices[4]; 
    aabb_vertices[0] = box.min;
    aabb_vertices[1] = box.max;
    aabb_vertices[2] = float2(box.min.x, box.max.y);
    aabb_vertices[3] = float2(box.max.x, box.min.y);

    for(int i=0; i<4; ++i)
    {
        float2 center_vertex = normalize(aabb_vertices[i] - center);
        if (dot(center_vertex, direction) > aperture.y)
            return true;
    }
    return intersection_aabb_ray(box, center, direction);
}

// ---------------------------------------------------------------------------------------------------------------------------
bool intersection_aabb_arc(aabb box, float2 center, float2 direction, float2 aperture, float radius, float thickness)
{
    float half_thickness = thickness * .5f;

    if (!intersection_aabb_circle(box, center, radius, half_thickness))
        return false;

    return intersection_aabb_pie(box, center, direction, aperture, radius + half_thickness);
}

// ---------------------------------------------------------------------------------------------------------------------------
bool point_in_triangle(float2 p0, float2 p1, float2 p2, float2 point)
{
    float d1, d2, d3;
    bool has_neg, has_pos;

    d1 = edge_distance(point, p0, p1);
    d2 = edge_distance(point, p1, p2);
    d3 = edge_distance(point, p2, p0);

    has_neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
    has_pos = (d1 > 0) || (d2 > 0) || (d3 > 0);

    return !(has_neg && has_pos);
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool point_in_pie(float2 center, float2 direction, float radius, float cos_aperture, float2 point)
{
    if (distance_squared(center, point) > square(radius))
        return false;

    float2 to_point = normalize(point - center);
    return dot(to_point, direction) > cos_aperture;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_ellipse_circle(float2 p0, float2 p1, float width, float2 center, float radius)
{
    obb obox = compute_obb(p0, p1, width);
    center = obb_transform(obox, center);
    
    float2 transformed_center = center / obox.extents;
    float scaled_radius = radius / min(obox.extents.x, obox.extents.y);
    float squared_distance = dot(transformed_center, transformed_center);

    return (squared_distance <= square(1.f + scaled_radius));
}

// ---------------------------------------------------------------------------------------------------------------------------
bool is_aabb_inside_ellipse(float2 p0, float2 p1, float width, aabb box)
{
    float2 aabb_vertices[4]; 
    aabb_vertices[0] = box.min;
    aabb_vertices[1] = box.max;
    aabb_vertices[2] = float2(box.min.x, box.max.y);
    aabb_vertices[3] = float2(box.max.x, box.min.y);

    obb obox = compute_obb(p0, p1, width);

    // transform each vertex in ellipse space and test all are in the ellipse
    for(int i=0; i<4; ++i)
    {
        float2 vertex_ellipse_space = obb_transform(obox, aabb_vertices[i]);
        float distance =  square(vertex_ellipse_space.x) / square(obox.extents.x) + square(vertex_ellipse_space.y) / square(obox.extents.y);
        if (distance>1.f)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool is_aabb_inside_triangle(float2 p0, float2 p1, float2 p2, aabb box)
{
    float2 aabb_vertices[4]; 
    aabb_vertices[0] = box.min;
    aabb_vertices[1] = box.max;
    aabb_vertices[2] = float2(box.min.x, box.max.y);
    aabb_vertices[3] = float2(box.max.x, box.min.y);

    for(int i=0; i<4; ++i)
    {
        float d0 = edge_distance(p0, p1, aabb_vertices[i]);
        float d1 = edge_distance(p1, p2, aabb_vertices[i]);
        float d2 = edge_distance(p2, p0, aabb_vertices[i]);

        bool has_neg = (d1 < 0) || (d2 < 0) || (d0 < 0);
        bool has_pos = (d1 > 0) || (d2 > 0) || (d0 > 0);

        if (has_neg&&has_pos)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool is_aabb_inside_obb(float2 p0, float2 p1, float width, aabb box)
{
    float2 aabb_vertices[4]; 
    aabb_vertices[0] = box.min;
    aabb_vertices[1] = box.max;
    aabb_vertices[2] = float2(box.min.x, box.max.y);
    aabb_vertices[3] = float2(box.max.x, box.min.y);

    obb obox = compute_obb(p0, p1, width);

    for(int i=0; i<4; ++i)
    {
        float2 point = obb_transform(obox, aabb_vertices[i]);
        if (any(abs(point) > obox.extents))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool is_aabb_inside_pie(float2 center, float2 direction, float2 aperture, float radius, aabb box)
{
    float2 aabb_vertices[4]; 
    aabb_vertices[0] = box.min;
    aabb_vertices[1] = box.max;
    aabb_vertices[2] = float2(box.min.x, box.max.y);
    aabb_vertices[3] = float2(box.max.x, box.min.y);

    for(int i=0; i<4; ++i)
    {
        if (!point_in_pie(center, direction, radius, aperture.y, aabb_vertices[i]))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool point_in_polygon(constant float* data, uint32_t num, float2 point)
{
    bool inside = false;

    for (uint32_t i = 0, j = num - 1; i < num; j = i, ++i)
    {
        float2 vi = float2(data[2 * i], data[2 * i + 1]);
        float2 vj = float2(data[2 * j], data[2 * j + 1]);

        if ((vi.y > point.y) != (vj.y > point.y) &&
            point.x < (vj.x - vi.x) * (point.y - vi.y) / (vj.y - vi.y) + vi.x)
            inside = !inside;
    }

    return inside;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool intersection_aabb_polygon(aabb box, constant float* data, uint32_t num)
{
    float2 prev = float2(data[2 * (num - 1)], data[2 * (num - 1) + 1]);

    for (uint32_t i = 0; i < num; ++i)
    {
        float2 v = float2(data[2 * i], data[2 * i + 1]);

        if (all(v >= box.min) && all(v <= box.max))
            return true;

        if (intersection_aabb_segment(box, prev, v))
            return true;

        prev = v;
    }

    // no vertex in the box and no edge crosses it : the box is either fully inside or fully outside
    return point_in_polygon(data, num, box.min);
}

// ---------------------------------------------------------------------------------------------------------------------------
// returns true if the command intersects with the tile
// ---------------------------------------------------------------------------------------------------------------------------
bool intersection_tile_command(aabb tile_aabb, draw_command cmd, sdf_operator op, constant float* data, float aabb_margin)
{
    // grow the bounding box for anti-aliasing, smooth blend and outline
    aabb tile_enlarge_aabb = aabb_grow(tile_aabb, aabb_margin);

    const bool is_hollow = (cmd.fillmode == fill_hollow);
    bool intersection = false;

    switch(cmd.type)
    {
        case primitive_oriented_box :
        {
            float2 p0 = float2(data[0], data[1]);
            float2 p1 = float2(data[2], data[3]);
            float width = data[4];
            aabb tile_rounded = aabb_grow(tile_enlarge_aabb, data[5]);
            intersection = intersection_aabb_obb(tile_rounded, p0, p1, width);

            if (intersection && is_hollow && is_aabb_inside_obb(p0, p1, width, tile_rounded))
                intersection = false;
            break;
        }
        case primitive_ellipse :
        {
            float2 p0 = float2(data[0], data[1]);
            float2 p1 = float2(data[2], data[3]);
            float width = data[4];
            float2 tile_center = (tile_aabb.min + tile_aabb.max) * .5f;

            aabb tile_smooth = aabb_grow(tile_enlarge_aabb, (is_hollow ? data[5] : 0.f));
            intersection = intersection_ellipse_circle(p0, p1, width, tile_center, length(aabb_get_extents(tile_smooth) * .5f));

            if (intersection && is_hollow && is_aabb_inside_ellipse(p0, p1, width, tile_smooth))
                intersection = false;
            break;
        }
        case primitive_arc :
        {
            float2 center = float2(data[0], data[1]);
            float radius = data[2];
            float2 direction = float2(data[3], data[4]);
            float2 aperture = float2(data[5], data[6]);
            float thickness = data[7];
            intersection = intersection_aabb_arc(tile_enlarge_aabb, center, direction, aperture, radius, thickness);
            break;
        }
        case primitive_pie :
        {
            float2 center = float2(data[0], data[1]);
            float radius = data[2];
            float2 direction = float2(data[3], data[4]);
            float2 aperture = float2(data[5], data[6]);

            aabb tile_smooth = aabb_grow(tile_enlarge_aabb, (is_hollow ? data[7] : 0.f));
            intersection = intersection_aabb_pie(tile_smooth, center, direction, aperture, radius);

            if (intersection && is_hollow && is_aabb_inside_pie(center, direction, aperture, radius, tile_smooth))
                intersection = false;

            break;
        }

        case primitive_disc :
        {
            float2 center = float2(data[0], data[1]);
            float radius = data[2];

            if (is_hollow)
            {
                float half_width = data[3] + aabb_margin;
                intersection = intersection_aabb_circle(tile_aabb, center, radius, half_width);
            }
            else
            {
                radius += aabb_margin;
                intersection = intersection_aabb_disc(tile_aabb, center, radius);
            }
            break;
        }
        case primitive_triangle :
        {
            float2 p0 = float2(data[0], data[1]);
            float2 p1 = float2(data[2], data[3]);
            float2 p2 = float2(data[4], data[5]);
            aabb tile_rounded = aabb_grow(tile_enlarge_aabb, data[6]);
            intersection = intersection_aabb_triangle(tile_rounded, p0, p1, p2);

            if (intersection && is_hollow && is_aabb_inside_triangle(p0, p1, p2, tile_rounded))
                intersection = false;

            break;
        }
        case primitive_oriented_quad:
        {
            float2 center = float2(data[0], data[1]);
            float2 dimensions = float2(data[2], data[3]);
            float2 axis = float2(data[4], data[5]);
            float2 dir = axis * .5f/dimensions.x;
            float2 p0 = center + dir;
            float2 p1 = center - dir;
            intersection = intersection_aabb_obb(tile_aabb, p0, p1, 1.f/dimensions.y);
            break;
        }

        case primitive_polygon :
        {
            uint32_t num = cmd.extra;

            if (num < 3)
                intersection = true;
            else
            {
                aabb tile_polygon = aabb_grow(tile_enlarge_aabb, float2(max(data[2 * num], 0.f)));
                intersection = intersection_aabb_polygon(tile_polygon, data, num);
            }
            break;
        }

        case begin_group:
        case end_group:
        case primitive_aabox :
        case primitive_blurred_box :
        case primitive_quad:
        case primitive_char : intersection = true; break;
        default : intersection = false; break;
    }

    return intersection;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline uint pcg_hash(uint input)
{
    uint state = input * 747796405u + 2891336453u;
    uint word  = ((state >> ((state >> 28u) + 4u)) ^ state)
                 * 277803737u;
    return (word >> 22u) ^ word;
}

// ---------------------------------------------------------------------------------------------------------------------------
// the command index is not part of the hash : inserting a command elsewhere must not change the other hashes
// ---------------------------------------------------------------------------------------------------------------------------
kernel void hash_commands(constant draw_cmd_arguments& input [[buffer(0)]],
                          device uint32_t* command_hashes [[buffer(1)]],
                          uint index [[thread_position_in_grid]])
{
    if (index >= input.num_commands)
        return;

    draw_command cmd = input.commands[index];

    // the identity bytes, packed the same way as the rasterizer's draw_command
    uint hash = pcg_hash(cmd.extra | ((uint) cmd.clip_index << 8) | ((uint) cmd.fillmode << 16) | ((uint) cmd.type << 24));
    hash = pcg_hash(hash ^ input.colors[index]);

    uint32_t data_end = (index + 1 < input.num_commands) ? input.commands[index + 1].data_index : input.num_draw_data;
    constant float* data = &input.draw_data[cmd.data_index];

    for (uint32_t i = 0; i < data_end - cmd.data_index; ++i)
        hash = pcg_hash(hash ^ as_type<uint>(data[i]));

    if (cmd.clip_index != 0)
    {
        clip_shape clip = input.clips[cmd.clip_index];
        hash = pcg_hash(hash ^ as_type<uint>(clip.center_x));
        hash = pcg_hash(hash ^ as_type<uint>(clip.center_y));
        hash = pcg_hash(hash ^ as_type<uint>(clip.half_x));
        hash = pcg_hash(hash ^ as_type<uint>(clip.half_y));
        hash = pcg_hash(hash ^ as_type<uint>(clip.radius));
    }

    quantized_aabb aabb = input.commands_aabb[index];
    hash = pcg_hash(hash ^ aabb.min_x ^ ((uint) aabb.min_y << 8) ^ ((uint) aabb.max_x << 16) ^ ((uint) aabb.max_y << 24));

    command_hashes[index] = hash;
}

// ---------------------------------------------------------------------------------------------------------------------------
// bin commands for region : fused predicate / exclusive scan / bin, one threadgroup per region
// the threadgroup walks the command list in steps of its size, each thread tests one command per step,
// neighbour threads read neighbour aabbs (coalesced), every region threadgroup streams the same aabb
// buffer which stays in cache. the lists are identical to the 3-kernel chain : reverse order
// (top-most first) and a LAST_COMMAND terminator, tile_bin stops there
// ---------------------------------------------------------------------------------------------------------------------------
kernel void region_bin(constant draw_cmd_arguments& input [[buffer(0)]],
                       device uint16_t* regions_indices [[buffer(1)]],
                       device uint32_t* regions_hashes [[buffer(2)]],
                       device uint8_t* regions_dirty [[buffer(3)]],
                       threadgroup uint32_t* simd_offsets [[threadgroup(0)]],          // SIMD_GROUP_SIZE + 1 entries
                       uint thread_index [[thread_index_in_threadgroup]],
                       uint2 tg_size [[threads_per_threadgroup]],
                       uint simd_group_id [[simdgroup_index_in_threadgroup]],
                       uint simd_lane [[thread_index_in_simdgroup]],
                       uint num_simd_groups [[simdgroups_per_threadgroup]],
                       uint2 group_position [[threadgroup_position_in_grid]])
{
    uint region_index = group_position.y;
    uint2 region_xy = uint2(region_index % input.num_region_width, region_index / input.num_region_width);
    uint region_offset = region_index * input.num_commands;
    uint running_total = 0;
    uint region_hash = 0;

    for (uint base = 0; base < input.num_commands; base += tg_size.x)
    {
        uint index = base + thread_index;
        uint cmd_index = input.num_commands - index - 1;    // reverse order for the tile linked list
        bool visible = false;
        if (index < input.num_commands)
        {
            quantized_aabb aabb = input.commands_aabb[cmd_index];
            visible = all(region_xy >= uint2(aabb.min_x, aabb.min_y) / REGION_SIZE) &&
                      all(region_xy <= uint2(aabb.max_x, aabb.max_y) / REGION_SIZE);
        }

        uint lane_offset = simd_prefix_exclusive_sum((uint) visible);
        uint simd_count = simd_sum((uint) visible);
        if (simd_is_first())
            simd_offsets[simd_group_id] = simd_count;
        threadgroup_barrier(mem_flags::mem_threadgroup);

        if (simd_group_id == 0)
        {
            uint count = (simd_lane < num_simd_groups) ? simd_offsets[simd_lane] : 0;
            uint total = simd_sum(count);
            simd_offsets[simd_lane] = simd_prefix_exclusive_sum(count);
            if (simd_lane == 0)
                simd_offsets[SIMD_GROUP_SIZE] = total;
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);

        if (visible)
        {
            uint pos = running_total + simd_offsets[simd_group_id] + lane_offset;
            regions_indices[region_offset + pos] = (uint16_t) cmd_index;

            if (input.cache)
                region_hash += pcg_hash(input.command_hashes[cmd_index] + pos);
        }

        running_total += simd_offsets[SIMD_GROUP_SIZE];
        threadgroup_barrier(mem_flags::mem_threadgroup);   // simd_offsets is rewritten by the next step
    }

    // the terminator of the region list, tile_bin stops at LAST_COMMAND, so the positions
    // past the last visible command keep their previous content
    if (thread_index == 0 && running_total < input.num_commands)
        regions_indices[region_offset + running_total] = LAST_COMMAND;

    // the region list is the set of commands that can touch the region's tiles, so a stable hash means
    // every tile list is unchanged and tile_bin can skip the walk. each visible command folds its
    // content hash with its list position, the threadgroup sums the per-thread partials, then the seed and count
    if (input.cache)
    {
        region_hash = simd_sum(region_hash);

        if (simd_is_first())
            simd_offsets[simd_group_id] = region_hash;

        threadgroup_barrier(mem_flags::mem_threadgroup);

        if (simd_group_id == 0)
        {
            uint total = simd_sum((simd_lane < num_simd_groups) ? simd_offsets[simd_lane] : 0);
            uint new_hash = pcg_hash(total ^ input.frame_seed ^ (running_total * 747796405u));
            if (simd_lane == 0)
            {
                uint stored = regions_hashes[region_index];
                regions_dirty[region_index] = ((stored == INVALID_INDEX) || (new_hash != stored)) ? 1u : 0u;
                regions_hashes[region_index] = new_hash;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// conservative cull : drops tiles that are entirely outside the clip.
// the clip rect culling uses the bounding rect (not shrunk by the corner radius) and the
// 1px anti-aliased fringe only makes the rejection looser, so the same bounds are correct
static inline bool clip_tile(aabb tile, clip_shape clip)
{
    float2 rect_min = float2(clip.center_x, clip.center_y) - float2(clip.half_x, clip.half_y);
    float2 rect_max = float2(clip.center_x, clip.center_y) + float2(clip.half_x, clip.half_y);
    return (tile.max.x < rect_min.x || tile.max.y < rect_min.y ||
            tile.min.x > rect_max.x || tile.min.y > rect_max.y);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The final partial chunk keeps the LAST_COMMAND sentinel in its unused slots, skipped by the fragment shader, so the
// pool is reused in place every frame without a clear. The head is kept in a register by the
// caller and written to the device memory once at the end of the tile
// ---------------------------------------------------------------------------------------------------------------------------
static inline void flush_node_chunk(device tiles_data& output, device counters& counter, uint32_t max_chunks,
                                    thread uint32_t& head, thread node_chunk& chunk, thread uint32_t& slot)
{
    uint32_t chunk_index = atomic_fetch_add_explicit(&counter.num_chunks, 1, memory_order_relaxed);

    // pool exhaustion drops the whole chunk (up to 6 commands), the coarsest drop of the pool
    if (chunk_index < max_chunks)
    {
        chunk.next = head;
        output.chunks[chunk_index] = chunk;
        head = chunk_index;
    }

    for (uint32_t i = 0; i < NODES_PER_CHUNK; ++i)
        chunk.command_index[i] = (uint16_t) LAST_COMMAND;

    slot = NODES_PER_CHUNK - 1;
}

static inline void add_command(device tiles_data& output, device counters& counter, uint32_t max_chunks,
                               uint32_t command_index, thread uint32_t& head, thread node_chunk& chunk, thread uint32_t& slot)
{
    chunk.command_index[slot] = (uint16_t) command_index;

    if (slot == 0)
        flush_node_chunk(output, counter, max_chunks, head, chunk, slot);
    else
        --slot;
}

// ---------------------------------------------------------------------------------------------------------------------------
static inline bool covers_tile(ushort2 tile_xy, quantized_aabb cmd_aabb, aabb tile, draw_command cmd,
                               uint32_t color, bool in_group, constant float* data)
{
    if (cmd.type != primitive_aabox)
        return false;

    // box size 1 cannot occluder anything
    if ((cmd_aabb.max_x <= tile_xy.x) || (cmd_aabb.max_y <= tile_xy.y))
        return false;

    if ((cmd.fillmode != fill_solid) || (cmd.clip_index != 0) || ((color & 0xff000000u) != 0xff000000u) || in_group)
        return false;

    float2 center = float2(data[0], data[1]);
    float2 shrunk = float2(data[2], data[3]) - float2(data[4], data[4]) - float2(0.01f, 0.01f);

    return all(center - shrunk < tile.min) && all(tile.max < center + shrunk);
}

// ---------------------------------------------------------------------------------------------------------------------------
// for each tile of the screen, we traverse the list of commands of the region and if the command has an impact on the tile
// we add the command to the linked list of the tile
// ---------------------------------------------------------------------------------------------------------------------------
kernel void tile_bin(constant draw_cmd_arguments& input [[buffer(0)]],
                     device tiles_data& output [[buffer(1)]],
                     device counters& counter [[buffer(2)]],
                     constant const uint16_t* regions_indices [[buffer(3)]],
                     constant const uint8_t* regions_dirty [[buffer(4)]],
                     ushort3 thread_pos [[thread_position_in_grid]])
{
    // index.xy = tile index relative to the region
    // index.z = region index
    ushort region_index = thread_pos.z;
    ushort2 region_xy = ushort2(region_index % input.num_region_width,
                                region_index / input.num_region_width);
    ushort2 tile_xy = region_xy * REGION_SIZE + thread_pos.xy;

    if (tile_xy.x >= input.num_tile_width || tile_xy.y >= input.num_tile_height)
        return;

    ushort tile_index = tile_xy.y * input.num_tile_width + tile_xy.x;

    // a clean region kept every tile list from last frame, so each tile is a cache hit and only the
    // blit list matters : skip the walk, the nodes and the intersection tests. the branch is uniform
    // per threadgroup (thread_pos.z is the region)
    if (input.cache && regions_dirty[region_index] == 0)
    {
        // an empty tile stores tile_hash = frame_seed, it shows the background and is not a cache hit
        if (output.tile_hashes[tile_index] != input.frame_seed)
        {
            uint pos = atomic_fetch_add_explicit(&counter.num_clean_tiles, 1, memory_order_relaxed);
            output.clean_indices[pos] = (uint16_t) tile_index;
        }
        return;
    }

    // compute tile bounding box
    aabb tile_aabb = {.min = float2(tile_xy), .max = float2(tile_xy.x + 1, tile_xy.y + 1)};
    tile_aabb.min *= TILE_SIZE; tile_aabb.max *= TILE_SIZE;

    float aabb_margin = 0.f;
    sdf_operator group_op = op_overwrite;
    bool in_group = false;
    constant const uint16_t* indices = &regions_indices[region_index * input.num_commands];

    uint tile_hash = input.frame_seed;

    // the node pool is reused in place every frame and the tile list is rebuilt from scratch : the head
    // must start at the sentinel (reading the buffer would dangle the new chain on the previous frame's
    // nodes), it is kept in a register and written to the device memory once at the end of the tile
    uint32_t head = INVALID_INDEX;
    uint32_t pending_end = INVALID_INDEX;
    bool end_added = false;

    // the pending chunk, filled from the last slot down : the unused slots must hold the sentinel,
    // a partially flushed chunk is written as-is and the fragment shader skips the sentinels
    node_chunk chunk;
    for (uint32_t i = 0; i < NODES_PER_CHUNK; ++i)
        chunk.command_index[i] = (uint16_t) LAST_COMMAND;

    uint32_t slot = NODES_PER_CHUNK - 1;

    for(uint32_t i=0; i<input.num_commands; ++i)
    {
        uint32_t cmd_index = simd_broadcast_first(indices[i]);
        if (cmd_index == LAST_COMMAND)
            break;

        quantized_aabb cmd_aabb = input.commands_aabb[cmd_index];
        if (any(ushort4(tile_xy, cmd_aabb.max_x, cmd_aabb.max_y) < ushort4(cmd_aabb.min_x, cmd_aabb.min_y, tile_xy)))
            continue;

        draw_command cmd = input.commands[cmd_index];
        constant float* data = &input.draw_data[cmd.data_index];

        bool to_be_added;
        if ((cmd_aabb.min_x == cmd_aabb.max_x) && (cmd_aabb.min_y == cmd_aabb.max_y) &&
            (cmd.type != begin_group) && (cmd.type != end_group))
        {
            to_be_added = true;
        }
        else
        {
            if (cmd.clip_index != 0)
            {
                clip_shape clip = input.clips[cmd.clip_index];
                if (clip_tile(tile_aabb, clip))
                    continue;
            }

            to_be_added = intersection_tile_command(tile_aabb, cmd, group_op, data, input.aa_width + aabb_margin);
        }

        // we traverse in reverse order, so the end comes first
        if (cmd.type == begin_group)
        {
            aabb_margin = 0.f;
            group_op = op_overwrite;
            in_group = false;
        }
        else if (cmd.type == end_group)
        {
            aabb_margin = data[0];
            group_op = (sdf_operator) cmd.extra;
            in_group = true;
        }

        // a group only counts when one of its primitives counts : the end node is deferred until the
        // first primitive of the group, the begin node is added only if the end was, groups don't
        // nest so a single pending index is enough
        if (cmd.type == end_group)
        {
            pending_end = to_be_added ? cmd_index : INVALID_INDEX;
            end_added = false;
        }
        else if (cmd.type == begin_group)
        {
            if (end_added)
            {
                if (input.cache)
                    tile_hash = pcg_hash(tile_hash ^ input.command_hashes[cmd_index]);
                add_command(output, counter, input.max_chunks, cmd_index, head, chunk, slot);
            }
            pending_end = INVALID_INDEX;
            end_added = false;
        }
        else if (to_be_added)
        {
            if (input.cache)
                tile_hash = pcg_hash(tile_hash ^ input.command_hashes[cmd_index]);

            // the deferred end node is prepended first : the walk is top-most first, it must stay above the primitive
            if (pending_end != INVALID_INDEX)
            {
                if (input.cache)
                    tile_hash = pcg_hash(tile_hash ^ input.command_hashes[pending_end]);
                add_command(output, counter, input.max_chunks, pending_end, head, chunk, slot);
                pending_end = INVALID_INDEX;
                end_added = true;
            }

            add_command(output, counter, input.max_chunks, cmd_index, head, chunk, slot);

            if (covers_tile(tile_xy, cmd_aabb, tile_aabb, cmd, input.colors[cmd_index], in_group, data))
                break;
        }
    }

    // flush the pending chunk, even partial : its unused slots hold the sentinel the fragment skips
    if (slot < NODES_PER_CHUNK - 1)
        flush_node_chunk(output, counter, input.max_chunks, head, chunk, slot);

    output.head[tile_index] = head;

    // a tile is dirty when its hash changed since it was last drawn ; with the cache off, every tile is dirty
    bool dirty = true;
    if (input.cache)
    {
        uint32_t stored_hash = output.tile_hashes[tile_index];

        // a sentinel stored value (fresh buffer) can never match a real hash, so it always counts as dirty
        dirty = (stored_hash == INVALID_INDEX) || (tile_hash != stored_hash);

        output.tile_hashes[tile_index] = tile_hash;
    }

    // if the tile has some draw command to proceed
    if (head != INVALID_INDEX)
    {
        if (dirty)
        {
            uint pos = atomic_fetch_add_explicit(&counter.num_tiles, 1, memory_order_relaxed);
            output.tile_indices[pos] = tile_index;
        }
        else
        {
            uint pos = atomic_fetch_add_explicit(&counter.num_clean_tiles, 1, memory_order_relaxed);
            output.clean_indices[pos] = tile_index;
        }
    }
}


// ---------------------------------------------------------------------------------------------------------------------------
kernel void write_icb(device counters& counter [[buffer(0)]],
                      device output_command_buffer& indirect_draw [[buffer(1)]])
{
    // both draws are indirect : a 4-vertex triangle strip, one instance per tile, in the
    // MTLDrawPrimitivesIndirectArguments { vertexCount, instanceCount, vertexStart, baseInstance } layout
    indirect_draw.dirty_indirect_args[0] = 4;
    indirect_draw.dirty_indirect_args[1] = atomic_load_explicit(&counter.num_tiles, memory_order_relaxed);
    indirect_draw.dirty_indirect_args[2] = 0;
    indirect_draw.dirty_indirect_args[3] = 0;

    indirect_draw.clean_indirect_args[0] = 4;
    indirect_draw.clean_indirect_args[1] = atomic_load_explicit(&counter.num_clean_tiles, memory_order_relaxed);
    indirect_draw.clean_indirect_args[2] = 0;
    indirect_draw.clean_indirect_args[3] = 0;
}

