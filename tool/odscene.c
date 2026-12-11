#include <math.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLAG_IMPLEMENTATION
#include "flag.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../lib/onedraw.h"
#include "json_scene.h"
#include "scene_table.h"
#include "vmem.h"

struct odscene_options
{
    char* output;
    char* header;
    char* name;
    char* compare;
    float fail_below;
    bool schema;
    bool validate;
};

// ---------------------------------------------------------------------------------------------------------------------------
static void odscene_log(const char* string)
{
    fprintf(stdout, "%s\n", string);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void swap_bgra(uint8_t* pixels, size_t pixel_count)
{
    for (size_t i = 0; i < pixel_count; i++)
    {
        uint8_t* p = pixels + i * 4;
        uint8_t t = p[0];
        p[0] = p[2];
        p[2] = t;
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
static char* default_output_path(struct linear_allocator* arena, const char* scene_path)
{
    const char* dot = strrchr(scene_path, '.');
    const char* slash = strrchr(scene_path, '/');
    if (dot != NULL && slash != NULL && dot < slash)
        dot = NULL;
    int base_len = dot != NULL ? (int)(dot - scene_path) : (int)strlen(scene_path);
    char* path = (char*)linear_alloc(arena, (size_t)base_len + 5);
    if (path != NULL)
        snprintf(path, (size_t)base_len + 5, "%.*s.png", base_len, scene_path);
    return path;
}

// ---------------------------------------------------------------------------------------------------------------------------
static char* stem_of(struct linear_allocator* arena, const char* path)
{
    const char* base = strrchr(path, '/');
    base = base != NULL ? base + 1 : path;
    const char* dot = strrchr(base, '.');
    size_t len = dot != NULL ? (size_t)(dot - base) : strlen(base);
    if (len == 0)
        len = strlen(base);
    char* stem = (char*)linear_alloc(arena, len + 1);
    if (stem != NULL)
    {
        memcpy(stem, base, len);
        stem[len] = '\0';
    }
    return stem;
}

// ---------------------------------------------------------------------------------------------------------------------------
static char* sanitize_identifier(struct linear_allocator* arena, const char* s, bool upper)
{
    size_t len = strlen(s);
    char* out = (char*)linear_alloc(arena, len + 2);
    if (out == NULL)
        return NULL;
    size_t j = 0;
    if (len > 0 && s[0] >= '0' && s[0] <= '9')
        out[j++] = '_';
    for (size_t i = 0; i < len; i++)
    {
        char c = s[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok)
            c = '_';
        out[j++] = upper ? (char)toupper((unsigned char)c) : c;
    }
    out[j] = '\0';
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool valid_identifier(const char* s)
{
    if (s == NULL || s[0] == '\0')
        return false;
    char c0 = s[0];
    if (!((c0 >= 'a' && c0 <= 'z') || (c0 >= 'A' && c0 <= 'Z') || c0 == '_'))
        return false;
    for (const char* p = s + 1; *p != '\0'; p++)
    {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// a pixel is ink when any channel differs from the clear color by at least 2 (the threshold
// absorbs the anti-aliased fringe that is visually indistinguishable from the clear color) ;
// the screenshot is BGRA, the clear color is the draw_color 0xAABBGGRR and survives the
// srgb_backbuffer=false pipeline byte-exact, so no background frame is needed
static bool scan_bbox(const uint8_t* pixels, uint32_t clear_color, uint32_t w, uint32_t h,
                      float canvas_scale, odscene_bbox* min_out, float* max_x_out, float* max_y_out)
{
    const uint8_t bg[4] = { (uint8_t)(clear_color >> 16), (uint8_t)(clear_color >> 8), (uint8_t)clear_color,
                            (uint8_t)(clear_color >> 24) };
    uint32_t min_x = w, min_y = h, max_x = 0, max_y = 0;
    bool found = false;
    for (uint32_t y = 0; y < h; y++)
    {
        for (uint32_t x = 0; x < w; x++)
        {
            size_t i = ((size_t)y * w + x) * 4;
            bool ink = false;
            for (int c = 0; c < 4; c++)
            {
                int diff = (int)pixels[i + c] - (int)bg[c];
                if (diff < 0)
                    diff = -diff;
                if (diff >= 2)
                {
                    ink = true;
                    break;
                }
            }
            if (!ink)
                continue;
            found = true;
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    }
    if (!found)
        return false;
    min_out->min_x = (float)min_x / canvas_scale;
    min_out->min_y = (float)min_y / canvas_scale;
    *max_x_out = ((float)max_x + 1.f) / canvas_scale;
    *max_y_out = ((float)max_y + 1.f) / canvas_scale;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool write_header(struct linear_allocator* arena, const char* path, const odscene_scene* scene,
                         const odscene_bbox* bbox, float max_x, float max_y, const char* func_name,
                         const char* scene_path)
{
    char* stem = stem_of(arena, path);
    char* guard_raw = stem != NULL ? sanitize_identifier(arena, stem, true) : NULL;
    if (stem == NULL || guard_raw == NULL)
        return false;
    char guard[256];
    snprintf(guard, sizeof(guard), "%s_H", guard_raw);

    FILE* f = fopen(path, "w");
    if (f == NULL)
        return false;
    fprintf(f, "// generated by odscene from %s - do not edit\n", scene_path);
    fprintf(f, "// ink bbox (canvas units) : %.9g,%.9g -> %.9g,%.9g\n", bbox->min_x, bbox->min_y, max_x, max_y);
    fprintf(f, "#ifndef %s\n#define %s\n\n#include \"onedraw.h\"\n\n", guard, guard);
    fprintf(f, "void %s(struct onedraw* r, float x, float y, float scale)\n{\n", func_name);
    for (uint32_t i = 0; i < scene->num_commands; i++)
        scene->commands[i].def->emit(f, &scene->commands[i].args, bbox);
    fprintf(f, "}\n\n#endif\n");
    fclose(f);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static double compute_psnr(const uint8_t* a, const uint8_t* b, size_t count)
{
    double mse = 0;
    for (size_t i = 0; i < count; i++)
    {
        double d = (double)a[i] - (double)b[i];
        mse += d * d;
    }
    mse /= (double)count;
    if (mse <= 0)
        return INFINITY;
    return 10.0 * log10(255.0 * 255.0 / mse);
}

// ---------------------------------------------------------------------------------------------------------------------------
int main(int argc, char* argv[])
{
    // flag.h matches single-dash names; normalize "--foo" to "-foo" so both forms work
    for (int i = 1; i < argc; ++i)
    {
        if (argv[i][0] == '-' && argv[i][1] == '-' && argv[i][2] != '\0')
            memmove(argv[i] + 1, argv[i] + 2, strlen(argv[i]) - 1);
    }

    // flag.h stops at the first positional argument, so move the scene path after the flags to
    // let it appear anywhere on the command line
    char* positional = NULL;
    int positional_index = -1;
    for (int i = 1; i < argc; i++)
    {
        char* arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0')
        {
            const char* name = arg + 1;
            if (name[0] == '/')
                name++;
            const char* eq = strchr(name, '=');
            bool takes_value = eq == NULL && (!strcmp(name, "o") || !strcmp(name, "header") ||
                                              !strcmp(name, "name") || !strcmp(name, "compare") ||
                                              !strcmp(name, "fail-below"));
            if (takes_value)
                i++;
            continue;
        }
        if (positional == NULL)
        {
            positional = arg;
            positional_index = i;
        }
    }
    if (positional != NULL && positional_index != argc - 1)
    {
        for (int i = positional_index; i < argc - 1; i++)
            argv[i] = argv[i + 1];
        argv[argc - 1] = positional;
    }

    struct odscene_options options = {
        .output = NULL,
        .header = NULL,
        .name = NULL,
        .compare = NULL,
        .fail_below = 0.f,
        .schema = false,
        .validate = false
    };
    flag_str_var(&options.output, "o", NULL, "output png (default : the scene path with a .png extension)");
    flag_str_var(&options.header, "header", NULL, "emit a reusable header, drawing rewritten against its ink bounding box");
    flag_str_var(&options.name, "name", NULL, "generated function name (default : draw_ + the header file stem)");
    flag_str_var(&options.compare, "compare", NULL, "print the psnr against a reference png (a low score is not an error)");
    flag_float_var(&options.fail_below, "fail-below", 0.f, "exit non-zero below this psnr in db (0 = off, regression gate)");
    flag_bool_var(&options.schema, "schema", false, "print the scene json reference and exit");
    flag_bool_var(&options.validate, "validate", false, "enable the metal api validation layer");

    if (!flag_parse(argc, argv))
    {
        flag_print_error(stderr);
        flag_print_options(stderr);
        return 1;
    }

    if (options.schema)
    {
        odscene_print_schema(stdout);
        return 0;
    }

    int rest_argc = flag_rest_argc();
    char** rest_argv = flag_rest_argv();
    if (rest_argc != 1)
    {
        fprintf(stderr, "usage : odscene [flags] scene.json\n\n");
        flag_print_options(stderr);
        return 1;
    }
    const char* scene_path = rest_argv[0];

    if (options.fail_below > 0.f && options.compare == NULL)
        fprintf(stderr, "warning : -fail-below has no effect without -compare\n");

    // must be set before the metal device is created
    if (options.validate)
        setenv("MTL_DEBUG_LAYER", "1", 1);

    // one linear arena for the whole run : nothing is freed individually and the tool exits right
    // after, so every object lives until the end. Sized for the worst case : scene data (provable
    // from the file length) + renderer struct + the screenshot buffer (the parser caps the
    // dimensions at ODSCENE_MAX_DIM) + string slack
    int exit_code = 0;
    struct linear_allocator mem = { 0 };
    size_t scene_bound = json_scene_bound(scene_path);
    if (scene_bound == 0)
    {
        fprintf(stderr, "error : cannot read '%s'\n", scene_path);
        return 1;
    }
    if (!linear_init(&mem, scene_bound + od_min_memory_size()
                         + (size_t)ODSCENE_MAX_DIM * ODSCENE_MAX_DIM * 4 + 65536))
    {
        fprintf(stderr, "error : out of memory\n");
        return 1;
    }

    odscene_scene scene;
    char err[512];
    if (!json_scene_load(scene_path, &mem, &scene, err, sizeof(err)))
    {
        fprintf(stderr, "error : %s\n", err);
        exit_code = 1;
        goto cleanup;
    }

    if (!od_is_supported())
    {
        fprintf(stderr, "error : no supported metal gpu (m1/a14 or later)\n");
        exit_code = 1;
        goto cleanup;
    }

    // the renderer struct is placement-new'ed inside the arena : never free the renderer pointer,
    // the memory goes with the arena after od_terminate
    void* prealloc = linear_alloc(&mem, od_min_memory_size());
    if (prealloc == NULL)
    {
        fprintf(stderr, "error : out of memory\n");
        exit_code = 1;
        goto cleanup;
    }

    struct onedraw* renderer = od_init(&(onedraw_def)
    {
        .preallocated_buffer = prealloc,
        .metal_device = NULL,
        .viewport_width = scene.out_width,
        .viewport_height = scene.out_height,
        .log_func = odscene_log,
        .allow_screenshot = true,
        .srgb_backbuffer = false,
        .cache = false,
        .atlas = { .width = 0, .height = 0, .num_slices = 0 },
        .allow_offscreen = true,
    });
    if (renderer == NULL)
    {
        fprintf(stderr, "error : od_init failed\n");
        exit_code = 1;
        goto cleanup;
    }

    od_set_canvas(renderer, 0.f, 0.f, scene.canvas_width, scene.canvas_height);
    od_set_clear_color(renderer, scene.clear_color);

    bool want_header = options.header != NULL;
    size_t pixel_count = (size_t)scene.out_width * scene.out_height;
    uint8_t* pixels = (uint8_t*)linear_alloc(&mem, pixel_count * 4);
    if (pixels == NULL)
    {
        fprintf(stderr, "error : out of memory\n");
        od_terminate(renderer);
        exit_code = 1;
        goto cleanup;
    }

    od_begin_frame(renderer);
    for (uint32_t i = 0; i < scene.num_commands; i++)
        scene.commands[i].def->dispatch(renderer, &scene.commands[i].args);
    od_take_screenshot(renderer, pixels);
    od_end_frame(renderer, NULL);

    od_terminate(renderer);

    const char* output_path = options.output;
    if (output_path == NULL)
    {
        output_path = default_output_path(&mem, scene_path);
        if (output_path == NULL)
        {
            fprintf(stderr, "error : out of memory\n");
            exit_code = 1;
            goto cleanup;
        }
    }

    odscene_bbox bbox = { 0.f, 0.f };
    float bbox_max_x = 0.f, bbox_max_y = 0.f;
    if (want_header)
    {
        float canvas_scale = (float)scene.out_width / scene.canvas_width;
        if (!scan_bbox(pixels, scene.clear_color, scene.out_width, scene.out_height, canvas_scale, &bbox, &bbox_max_x, &bbox_max_y))
        {
            fprintf(stderr, "error : the scene produced no ink, the header bounding box is undefined\n");
            exit_code = 1;
            want_header = false;
        }
    }

    swap_bgra(pixels, pixel_count);

    if (!stbi_write_png(output_path, scene.out_width, scene.out_height, 4, pixels, (int)(scene.out_width * 4)))
    {
        fprintf(stderr, "error : cannot write '%s'\n", output_path);
        exit_code = 1;
    }
    else
        printf("wrote %s (%ux%u)\n", output_path, scene.out_width, scene.out_height);

    if (want_header)
    {
        const char* func_name = options.name;
        if (func_name == NULL)
        {
            char* stem = stem_of(&mem, options.header);
            char* ident = stem != NULL ? sanitize_identifier(&mem, stem, false) : NULL;
            if (stem == NULL || ident == NULL)
            {
                fprintf(stderr, "error : out of memory\n");
                exit_code = 1;
                goto cleanup;
            }
            size_t len = strlen(ident) + 6;
            char* derived = (char*)linear_alloc(&mem, len);
            if (derived == NULL)
            {
                fprintf(stderr, "error : out of memory\n");
                exit_code = 1;
                goto cleanup;
            }
            snprintf(derived, len, "draw_%s", ident);
            func_name = derived;
        }
        else if (!valid_identifier(func_name))
        {
            fprintf(stderr, "error : -name '%s' is not a valid C identifier\n", func_name);
            exit_code = 1;
            goto cleanup;
        }
        if (write_header(&mem, options.header, &scene, &bbox, bbox_max_x, bbox_max_y, func_name, scene_path))
            printf("wrote %s (%s)\n", options.header, func_name);
        else
        {
            fprintf(stderr, "error : cannot write '%s'\n", options.header);
            exit_code = 1;
        }
    }

    if (options.compare != NULL)
    {
        int ref_w = 0, ref_h = 0, ref_comp = 0;
        unsigned char* reference = stbi_load(options.compare, &ref_w, &ref_h, &ref_comp, 4);
        if (reference == NULL)
        {
            fprintf(stderr, "error : cannot read '%s' (%s)\n", options.compare, stbi_failure_reason());
            exit_code = 1;
        }
        else if ((uint32_t)ref_w != scene.out_width || (uint32_t)ref_h != scene.out_height)
        {
            fprintf(stderr, "error : '%s' is %dx%d, the scene renders %ux%u\n", options.compare, ref_w, ref_h,
                    scene.out_width, scene.out_height);
            exit_code = 1;
        }
        else
        {
            double psnr = compute_psnr(pixels, reference, pixel_count * 4);
            if (isinf(psnr))
                printf("psnr : identical\n");
            else
                printf("psnr : %.2f db\n", psnr);
            if (options.fail_below > 0.f && !isinf(psnr) && psnr < (double)options.fail_below)
            {
                fprintf(stderr, "error : psnr %.2f db is below the %.2f db threshold\n", psnr, (double)options.fail_below);
                exit_code = 1;
            }
        }
        stbi_image_free(reference);
    }

cleanup:
    linear_free(&mem);
    return exit_code;
}
