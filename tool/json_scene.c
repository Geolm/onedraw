#include "json_scene.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SJ_IMPL
#include "sj.h"

// a command holds at most ODSCENE_MAX_NUMS numbers, 2 colors, 2 strings and 1 bool, plus its
// name; anything past this is an argument-count error anyway
#define ODSCENE_MAX_CMD_ITEMS (520)

// the scene data allocations are bounded from the file length : every command takes at least
// 13 json bytes (["clip_pop"] plus a separator), every number is stored in 4 bytes and takes at
// least 2 json bytes (comma + token), a command holds at most 2 string copies of at most their
// json span plus one NUL each, and every linear allocation wastes at most 15 bytes of rounding
#define ODSCENE_MEMORY_SLACK (65536)

// the library clip stack is 16 deep and od_begin_frame already pushes the base clip, so a scene
// can nest at most 15 clips : deeper scenes abort the library, the parser rejects them instead
#define ODSCENE_MAX_CLIP_DEPTH (15)

// ---------------------------------------------------------------------------------------------------------------------------
static void location_of(const char* data, const char* pos, int* line, int* col)
{
    *line = 1;
    *col = 1;
    for (const char* p = data; p < pos; p++)
    {
        if (*p == '\n')
        {
            (*line)++;
            *col = 1;
        }
        else
            (*col)++;
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
static void err_v(int line, int col, char* err, size_t err_size, const char* fmt, va_list args)
{
    int n = snprintf(err, err_size, "line %d:%d: ", line, col);
    if (n > 0 && (size_t)n < err_size)
        vsnprintf(err + n, err_size - (size_t)n, fmt, args);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void err_at(odscene_scene* scene, const char* pos, char* err, size_t err_size, const char* fmt, ...)
{
    int line, col;
    location_of(scene->json, pos, &line, &col);
    va_list args;
    va_start(args, fmt);
    err_v(line, col, err, err_size, fmt, args);
    va_end(args);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void err_at_cmd(const odscene_cmd* cmd, char* err, size_t err_size, const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    err_v(cmd->line, cmd->col, err, err_size, fmt, args);
    va_end(args);
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool check_reader(odscene_scene* scene, sj_Reader* r, char* err, size_t err_size)
{
    if (r->error == NULL)
        return true;
    err_at(scene, r->cur, err, err_size, "%s", r->error);
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool val_eq(sj_Value v, const char* s)
{
    size_t len = strlen(s);
    return (size_t)(v.end - v.start) == len && !memcmp(v.start, s, len);
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool parse_number(char* data, sj_Value v, float* out)
{
    char save = data[v.end - data];
    data[v.end - data] = '\0';
    char* endptr = NULL;
    double d = strtod(v.start, &endptr);
    data[v.end - data] = save;
    if (endptr != v.end || !isfinite(d))
        return false;
    *out = (float)d;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// "#rrggbb" / "#rrggbbaa" -> draw_color 0xAABBGGRR, the layout od_set_clear_color reads
static bool parse_color(const char* s, uint32_t len, uint32_t* out)
{
    if (len != 7 && len != 9)
        return false;
    if (s[0] != '#')
        return false;
    uint32_t hex = 0;
    for (uint32_t i = 1; i < len; i++)
    {
        uint32_t d;
        char c = s[i];
        if (c >= '0' && c <= '9')
            d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (uint32_t)(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F')
            d = (uint32_t)(c - 'A') + 10;
        else
            return false;
        hex = (hex << 4) | d;
    }
    uint32_t aa = 0xffu;
    if (len == 9)
    {
        aa = hex & 0xffu;
        hex >>= 8;
    }
    uint32_t rr = (hex >> 16) & 0xffu;
    uint32_t gg = (hex >> 8) & 0xffu;
    uint32_t bb = hex & 0xffu;
    *out = (aa << 24) | (bb << 16) | (gg << 8) | rr;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// sj.h hands back raw views : copy, unescape the basic JSON escapes and NUL-terminate
static char* copy_string(odscene_scene* scene, sj_Value v, uint32_t* out_len, char* err, size_t err_size)
{
    uint32_t len = (uint32_t)(v.end - v.start);
    char* copy = (char*)linear_alloc(scene->memory, (size_t)len + 1);
    if (copy == NULL)
    {
        err_at(scene, v.start, err, err_size, "out of memory");
        return NULL;
    }
    uint32_t w = 0;
    for (uint32_t i = 0; i < len; i++)
    {
        char c = v.start[i];
        if (c != '\\')
        {
            copy[w++] = c;
            continue;
        }
        i++;
        if (i >= len)
        {
            err_at(scene, v.start, err, err_size, "trailing backslash in string");
            return NULL;
        }
        char e = v.start[i];
        char out;
        switch (e)
        {
        case '"':  out = '"';  break;
        case '\\': out = '\\'; break;
        case '/':  out = '/';  break;
        case 'b':  out = '\b'; break;
        case 'f':  out = '\f'; break;
        case 'n':  out = '\n'; break;
        case 'r':  out = '\r'; break;
        case 't':  out = '\t'; break;
        case 'u':
            err_at(scene, v.start, err, err_size, "\\u escapes are not supported");
            return NULL;
        default:
            err_at(scene, v.start, err, err_size, "unsupported escape sequence '\\%c'", e);
            return NULL;
        }
        copy[w++] = out;
    }
    copy[w] = '\0';
    *out_len = w;
    return copy;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool parse_command(odscene_scene* scene, sj_Reader* r, sj_Value arr, char* err, size_t err_size)
{
    sj_Value items[ODSCENE_MAX_CMD_ITEMS];
    float staging[ODSCENE_MAX_NUMS];
    odscene_args args;
    memset(&args, 0, sizeof(args));
    uint32_t num_count = 0;

    sj_Value v;
    uint32_t count = 0;
    while (sj_iter_array(r, arr, &v))
    {
        if (count == ODSCENE_MAX_CMD_ITEMS)
        {
            err_at(scene, v.start, err, err_size, "command takes too many arguments");
            return false;
        }
        items[count++] = v;
    }
    if (!check_reader(scene, r, err, err_size))
        return false;

    if (count == 0)
    {
        err_at(scene, arr.start, err, err_size, "empty command");
        return false;
    }
    if (items[0].type != SJ_STRING)
    {
        err_at(scene, items[0].start, err, err_size, "the first element of a command must be its name");
        return false;
    }

    sj_Value name = items[0];
    const odscene_cmddef* def = odscene_find_cmd(name.start, (uint32_t)(name.end - name.start));
    if (def == NULL)
    {
        err_at(scene, name.start, err, err_size, "unknown command '%.*s' (run odscene -schema for the list)",
               (int)(name.end - name.start), name.start);
        return false;
    }

    if (scene->num_commands >= scene->command_cap)
    {
        err_at(scene, arr.start, err, err_size, "too many commands");
        return false;
    }

    uint32_t pattern_len = (uint32_t)strlen(def->pattern);
    uint32_t idx = 1;
    for (uint32_t p = 0; p < pattern_len; p++)
    {
        char kind = def->pattern[p];
        if (kind == 'V')
        {
            uint32_t run = idx;
            while (idx < count && items[idx].type == SJ_NUMBER)
            {
                sj_Value a = items[idx++];
                if (num_count >= ODSCENE_MAX_NUMS)
                {
                    err_at(scene, a.start, err, err_size, "'%s' vertex list is too long (at most 255 vertices)", def->name);
                    return false;
                }
                if (!parse_number(scene->json, a, &staging[num_count]))
                {
                    err_at(scene, a.start, err, err_size, "invalid number '%.*s'", (int)(a.end - a.start), a.start);
                    return false;
                }
                num_count++;
            }
            if (idx == run)
            {
                err_at(scene, arr.start, err, err_size, "'%s' expects a vertex list of numbers", def->name);
                return false;
            }
            // the number following the run belongs to the 'n' of the pattern (polygon roundness)
            if (p + 1 < pattern_len && def->pattern[p + 1] == 'n' && idx > run + 1)
            {
                idx--;
                num_count--;
            }
            continue;
        }
        if (idx >= count)
        {
            err_at(scene, arr.start, err, err_size, "'%s' is missing an argument (it takes : %s)", def->name, def->pattern);
            return false;
        }
        sj_Value a = items[idx++];
        switch (kind)
        {
        case 'n':
            if (a.type != SJ_NUMBER)
            {
                err_at(scene, a.start, err, err_size, "argument of '%s' must be a number", def->name);
                return false;
            }
            if (num_count >= ODSCENE_MAX_NUMS)
            {
                err_at(scene, a.start, err, err_size, "'%s' takes too many numbers", def->name);
                return false;
            }
            if (!parse_number(scene->json, a, &staging[num_count]))
            {
                err_at(scene, a.start, err, err_size, "invalid number '%.*s'", (int)(a.end - a.start), a.start);
                return false;
            }
            num_count++;
            break;
        case 'c':
            if (a.type != SJ_STRING)
            {
                err_at(scene, a.start, err, err_size, "argument of '%s' must be a color string", def->name);
                return false;
            }
            if (args.color_count >= ODSCENE_MAX_COLORS)
            {
                err_at(scene, a.start, err, err_size, "'%s' takes too many colors", def->name);
                return false;
            }
            if (!parse_color(a.start, (uint32_t)(a.end - a.start), &args.colors[args.color_count]))
            {
                err_at(scene, a.start, err, err_size, "invalid color '%.*s' (expected #rrggbb or #rrggbbaa)",
                       (int)(a.end - a.start), a.start);
                return false;
            }
            args.color_count++;
            break;
        case 's':
        case 'f':
        {
            if (a.type != SJ_STRING)
            {
                err_at(scene, a.start, err, err_size, "argument of '%s' must be a string", def->name);
                return false;
            }
            if (args.string_count >= ODSCENE_MAX_STRINGS)
            {
                err_at(scene, a.start, err, err_size, "'%s' takes too many strings", def->name);
                return false;
            }
            uint32_t len;
            char* copy = copy_string(scene, a, &len, err, err_size);
            if (copy == NULL)
                return false;
            args.strings[args.string_count] = copy;
            args.string_lens[args.string_count] = len;
            args.string_count++;
            if (kind == 'f')
            {
                od_font font;
                if (!odscene_font_from_name(copy, len, &font))
                {
                    err_at(scene, a.start, err, err_size, "unknown font '%s' (regular, bold, italic, mono)", copy);
                    return false;
                }
            }
            break;
        }
        case 'b':
            if (a.type != SJ_BOOL)
            {
                err_at(scene, a.start, err, err_size, "argument of '%s' must be true or false", def->name);
                return false;
            }
            args.bools[args.bool_count++] = (uint32_t)(a.end - a.start) == 4 && !memcmp(a.start, "true", 4);
            break;
        }
    }

    if (idx != count)
    {
        err_at(scene, items[idx].start, err, err_size, "unexpected argument after '%s' (it takes : %s)",
               def->name, def->pattern);
        return false;
    }

    if (strchr(def->pattern, 'V') != NULL)
    {
        uint32_t vertex_nums = num_count - 1;
        if (vertex_nums < 6 || vertex_nums > 510 || (vertex_nums & 1u) != 0)
        {
            err_at(scene, items[0].start, err, err_size,
                   "'%s' needs an even vertex count in 3..255 before the roundness", def->name);
            return false;
        }
    }

    if (num_count > 0)
    {
        float* nums = (float*)linear_alloc(scene->memory, (size_t)num_count * sizeof(float));
        if (nums == NULL)
        {
            err_at(scene, arr.start, err, err_size, "out of memory");
            return false;
        }
        memcpy(nums, staging, (size_t)num_count * sizeof(float));
        args.nums = nums;
    }
    args.num_count = num_count;

    odscene_cmd* cmd = &scene->commands[scene->num_commands];
    cmd->def = def;
    cmd->args = args;
    location_of(scene->json, items[0].start, &cmd->line, &cmd->col);
    scene->num_commands++;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool parse_size_object(odscene_scene* scene, sj_Reader* r, sj_Value obj, bool output, char* err, size_t err_size)
{
    const char* what = output ? "output" : "canvas";
    if (obj.type != SJ_OBJECT)
    {
        err_at(scene, obj.start, err, err_size, "'%s' must be an object with width and height", what);
        return false;
    }
    float w = 0, h = 0;
    bool seen_w = false, seen_h = false;
    sj_Value key, val;
    while (sj_iter_object(r, obj, &key, &val))
    {
        if (!check_reader(scene, r, err, err_size))
            return false;
        if (key.type != SJ_STRING)
        {
            err_at(scene, key.start, err, err_size, "'%s' keys must be strings", what);
            return false;
        }
        if (val_eq(key, "width") || val_eq(key, "height"))
        {
            const char* key_name = val_eq(key, "width") ? "width" : "height";
            bool* seen = val_eq(key, "width") ? &seen_w : &seen_h;
            if (*seen)
            {
                err_at(scene, key.start, err, err_size, "duplicate '%s' in '%s'", key_name, what);
                return false;
            }
            if (val.type != SJ_NUMBER)
            {
                err_at(scene, val.start, err, err_size, "'%s' %s must be a number", what, key_name);
                return false;
            }
            float parsed;
            if (!parse_number(scene->json, val, &parsed))
            {
                err_at(scene, val.start, err, err_size, "invalid number in '%s' %s", what, key_name);
                return false;
            }
            if (val_eq(key, "width"))
            {
                w = parsed;
                seen_w = true;
            }
            else
            {
                h = parsed;
                seen_h = true;
            }
        }
        else
        {
            err_at(scene, key.start, err, err_size, "unknown key in '%s' (expected width or height)", what);
            return false;
        }
    }
    if (!check_reader(scene, r, err, err_size))
        return false;
    if (!seen_w || !seen_h)
    {
        err_at(scene, obj.start, err, err_size, "'%s' is missing width or height", what);
        return false;
    }
    if (!isfinite(w) || w <= 0.f || w > (float)ODSCENE_MAX_DIM || !isfinite(h) || h <= 0.f || h > (float)ODSCENE_MAX_DIM)
    {
        err_at(scene, obj.start, err, err_size, "'%s' width/height must be numbers in (0, %d]", what, ODSCENE_MAX_DIM);
        return false;
    }
    if (output)
    {
        if (w != floorf(w) || h != floorf(h))
        {
            err_at(scene, obj.start, err, err_size, "'output' width/height must be integers");
            return false;
        }
        scene->out_width = (uint32_t)w;
        scene->out_height = (uint32_t)h;
    }
    else
    {
        scene->canvas_width = w;
        scene->canvas_height = h;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool check_balance(odscene_scene* scene, char* err, size_t err_size)
{
    int group_depth = 0, clip_depth = 0;
    for (uint32_t i = 0; i < scene->num_commands; i++)
    {
        const odscene_cmd* cmd = &scene->commands[i];
        const char* name = cmd->def->name;
        if (!strcmp(name, "group_begin"))
        {
            // the library has a single group slot and rejects a negative smoothness with an
            // assert, so both are parse errors here
            group_depth++;
            if (group_depth > 1)
            {
                err_at_cmd(cmd, err, err_size, "'group_begin' cannot be nested inside another group");
                return false;
            }
            if (cmd->args.nums[0] < 0.f)
            {
                err_at_cmd(cmd, err, err_size, "'group_begin' smooth_value must be >= 0");
                return false;
            }
        }
        else if (!strcmp(name, "group_end"))
        {
            if (--group_depth < 0)
            {
                err_at_cmd(cmd, err, err_size, "'group_end' without 'group_begin'");
                return false;
            }
        }
        else if (!strcmp(name, "clip_rect") || !strcmp(name, "clip_rect_rounded") || !strcmp(name, "clip_disc"))
        {
            clip_depth++;
            if (clip_depth > ODSCENE_MAX_CLIP_DEPTH)
            {
                err_at_cmd(cmd, err, err_size, "clip nesting is limited to %d", ODSCENE_MAX_CLIP_DEPTH);
                return false;
            }
        }
        else if (!strcmp(name, "clip_pop"))
        {
            if (--clip_depth < 0)
            {
                err_at_cmd(cmd, err, err_size, "'clip_pop' without a clip");
                return false;
            }
        }
    }
    if (group_depth != 0 || clip_depth != 0)
    {
        const odscene_cmd* last = &scene->commands[scene->num_commands - 1];
        err_at_cmd(last, err, err_size, "unclosed %s at the end of the scene", group_depth != 0 ? "group" : "clip");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
static bool parse_root(odscene_scene* scene, char* err, size_t err_size)
{
    sj_Reader r = sj_reader(scene->json, scene->json_size - 1);
    sj_Value root = sj_read(&r);
    if (!check_reader(scene, &r, err, err_size))
        return false;
    if (root.type != SJ_OBJECT)
    {
        err_at(scene, root.start, err, err_size, "the scene root must be a JSON object");
        return false;
    }

    bool seen_canvas = false, seen_output = false, seen_clear = false, seen_commands = false;
    sj_Value key, val;
    while (sj_iter_object(&r, root, &key, &val))
    {
        if (!check_reader(scene, &r, err, err_size))
            return false;
        if (key.type != SJ_STRING)
        {
            err_at(scene, key.start, err, err_size, "scene keys must be strings");
            return false;
        }
        if (val_eq(key, "canvas") || val_eq(key, "output"))
        {
            bool output = val_eq(key, "output");
            bool* seen = output ? &seen_output : &seen_canvas;
            if (*seen)
            {
                err_at(scene, key.start, err, err_size, "duplicate '%s' key", output ? "output" : "canvas");
                return false;
            }
            if (!parse_size_object(scene, &r, val, output, err, err_size))
                return false;
            *seen = true;
        }
        else if (val_eq(key, "clear"))
        {
            if (seen_clear)
            {
                err_at(scene, key.start, err, err_size, "duplicate 'clear' key");
                return false;
            }
            if (val.type != SJ_STRING)
            {
                err_at(scene, val.start, err, err_size, "'clear' must be a color string");
                return false;
            }
            if (!parse_color(val.start, (uint32_t)(val.end - val.start), &scene->clear_color))
            {
                err_at(scene, val.start, err, err_size, "invalid 'clear' color '%.*s' (expected #rrggbb or #rrggbbaa)",
                       (int)(val.end - val.start), val.start);
                return false;
            }
            seen_clear = true;
        }
        else if (val_eq(key, "commands"))
        {
            if (seen_commands)
            {
                err_at(scene, key.start, err, err_size, "duplicate 'commands' key");
                return false;
            }
            if (val.type != SJ_ARRAY)
            {
                err_at(scene, val.start, err, err_size, "'commands' must be an array");
                return false;
            }
            sj_Value cmd_val;
            while (sj_iter_array(&r, val, &cmd_val))
            {
                if (!check_reader(scene, &r, err, err_size))
                    return false;
                if (cmd_val.type != SJ_ARRAY)
                {
                    err_at(scene, cmd_val.start, err, err_size, "each command must be an array, like [\"disc\", 10, 20, 30, \"#ffffff\"]");
                    return false;
                }
                if (!parse_command(scene, &r, cmd_val, err, err_size))
                    return false;
            }
            if (!check_reader(scene, &r, err, err_size))
                return false;
            seen_commands = true;
        }
        else
        {
            err_at(scene, key.start, err, err_size, "unknown key '%.*s' (expected canvas, output, clear or commands)",
                   (int)(key.end - key.start), key.start);
            return false;
        }
    }
    if (!check_reader(scene, &r, err, err_size))
        return false;

    for (char* p = r.cur; p < scene->json + scene->json_size - 1; p++)
    {
        if (*p != ' ' && *p != '\n' && *p != '\r' && *p != '\t')
        {
            err_at(scene, p, err, err_size, "trailing data after the scene object");
            return false;
        }
    }

    if (!seen_canvas)
    {
        snprintf(err, err_size, "missing 'canvas'");
        return false;
    }
    if (!seen_output)
    {
        snprintf(err, err_size, "missing 'output'");
        return false;
    }
    if (!seen_clear)
    {
        snprintf(err, err_size, "missing 'clear'");
        return false;
    }
    if (!seen_commands)
    {
        snprintf(err, err_size, "missing 'commands'");
        return false;
    }

    float ratio_canvas = scene->canvas_width / scene->canvas_height;
    float ratio_output = (float)scene->out_width / (float)scene->out_height;
    if (fabsf(ratio_canvas - ratio_output) > 1e-4f * fmaxf(ratio_canvas, ratio_output))
    {
        snprintf(err, err_size, "canvas aspect ratio %.4f does not match output aspect ratio %.4f", ratio_canvas, ratio_output);
        return false;
    }

    if (!check_balance(scene, err, err_size))
        return false;

    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
size_t json_scene_bound(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL)
        return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (size < 0)
        return 0;

    size_t file_len = (size_t)size;
    return file_len * 4 + (file_len / 13 + 1) * (sizeof(odscene_cmd) + 48) + ODSCENE_MEMORY_SLACK;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool json_scene_load(const char* path, struct linear_allocator* arena, odscene_scene* scene,
                     char* err, size_t err_size)
{
    memset(scene, 0, sizeof(*scene));
    scene->memory = arena;

    FILE* f = fopen(path, "rb");
    if (f == NULL)
    {
        snprintf(err, err_size, "cannot read '%s'", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size < 0)
    {
        fclose(f);
        snprintf(err, err_size, "cannot read '%s'", path);
        return false;
    }

    size_t file_len = (size_t)size;
    scene->command_cap = (uint32_t)(file_len / 13 + 1);
    scene->json = (char*)linear_alloc(arena, file_len + 1);
    scene->commands = (odscene_cmd*)linear_alloc(arena, (size_t)scene->command_cap * sizeof(odscene_cmd));
    if (scene->json == NULL || scene->commands == NULL)
    {
        fclose(f);
        snprintf(err, err_size, "out of memory");
        return false;
    }

    rewind(f);
    size_t read = fread(scene->json, 1, file_len, f);
    fclose(f);
    scene->json[read] = '\0';
    scene->json_size = read + 1;

    if (!parse_root(scene, err, err_size))
        return false;
    return true;
}
