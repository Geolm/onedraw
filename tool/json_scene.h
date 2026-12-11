#ifndef __JSON_SCENE_H__
#define __JSON_SCENE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "scene_table.h"
#include "vmem.h"

// canvas and output dimensions are capped by the parser ; the app arena reserves its screenshot
// buffers for the worst case
#define ODSCENE_MAX_DIM (4096)

typedef struct odscene_cmd
{
    const odscene_cmddef* def;
    odscene_args args;
    int line, col;
} odscene_cmd;

typedef struct odscene_scene
{
    char* json;                       // file buffer in the app arena, NUL-terminated
    size_t json_size;                 // buffer size, NUL included
    struct linear_allocator* memory;  // the caller's app arena, not owned
    float canvas_width, canvas_height;
    uint32_t out_width, out_height;
    uint32_t clear_color;             // draw_color : 0xAABBGGRR
    odscene_cmd* commands;            // command_cap slots, in the app arena
    uint32_t num_commands;
    uint32_t command_cap;
} odscene_scene;

// The args strings are NUL-terminated owned copies, released with the arena

// Provable arena bound for the scene data of a file (json buffer, command array, packed nums,
// string copies) ; returns 0 when the file cannot be stat'd
size_t json_scene_bound(const char* path);

// Loads and validates a scene file into the arena ; on failure returns false and fills err (with
// line:col when the problem is inside the JSON). All scene data lives in the arena and is
// released when it is, nothing is freed individually.
bool json_scene_load(const char* path, struct linear_allocator* arena, odscene_scene* scene,
                     char* err, size_t err_size);

#endif
