// NaomiStation - the whole picture, one triangle (wall.frag draws the screens in it).
// SPDX-License-Identifier: GPL-3.0-or-later
// Compiled into shaders_wall_spv.h by tools/make-wall-shaders.sh.
#version 450

void main()
{
    gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
