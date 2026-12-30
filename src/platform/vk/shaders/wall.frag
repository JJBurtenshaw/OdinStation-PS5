// NaomiStation - a cabinet's three screens (F355 Challenge Deluxe) in one picture, each turned as it stands in the
// cabinet (src/platform/vk/vk_wall.c works out where).
// SPDX-License-Identifier: GPL-3.0-or-later
// Compiled into shaders_wall_spv.h by tools/make-wall-shaders.sh.
#version 450

layout(set = 0, binding = 0) uniform sampler2D screens[3];

layout(push_constant) uniform Wall
{
    float to_screen[27]; // three 3x3 matrices by rows: a point of the picture (in pixels) to a screen's own place
    float samples;       // for each pixel, this many across and down
    float frame_x;       // the screens' dark frame, as a share of a screen's width and height
    float frame_y;
} wall;

layout(location = 0) out vec4 out_colour;

vec3 at(vec2 p)
{
    for (int i = 0; i < 3; ++i)
    {
        const int m = i * 9;
        const vec3 q = vec3(wall.to_screen[m] * p.x + wall.to_screen[m + 1] * p.y + wall.to_screen[m + 2],
                            wall.to_screen[m + 3] * p.x + wall.to_screen[m + 4] * p.y + wall.to_screen[m + 5],
                            wall.to_screen[m + 6] * p.x + wall.to_screen[m + 7] * p.y + wall.to_screen[m + 8]);
        if (q.z <= 0.0)
            continue;
        const vec2 uv = q.xy / q.z;
        const vec2 out_by = max(-uv, uv - 1.0);
        if (out_by.x <= 0.0 && out_by.y <= 0.0)
            return i == 0 ? textureLod(screens[0], uv, 0.0).rgb
                 : i == 1 ? textureLod(screens[1], uv, 0.0).rgb
                          : textureLod(screens[2], uv, 0.0).rgb;
        if (out_by.x <= wall.frame_x && out_by.y <= wall.frame_y)
            return vec3(0.035);
    }
    return vec3(0.0);
}

void main()
{
    const int n = int(wall.samples);
    const vec2 corner = floor(gl_FragCoord.xy);
    vec3 sum = vec3(0.0);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            sum += at(corner + (vec2(x, y) + 0.5) / wall.samples);
    out_colour = vec4(sum / (wall.samples * wall.samples), 1.0);
}
