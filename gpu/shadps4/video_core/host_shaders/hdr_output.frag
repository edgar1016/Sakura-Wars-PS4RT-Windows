// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: the finished picture (SDR, as sent to an SDR display) for an HDR10 swapchain.
//
// Windows shows SDR windows on an HDR desktop with the piecewise sRGB curve. Displays show SDR
// with a 2.2 power curve, which is far darker near black: 1/255 comes out 60 times brighter on the
// HDR desktop. Decoding with 2.2 here gives the picture the same dark end as in SDR.

#version 450

layout (binding = 0) uniform sampler2D picture;
layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 color;

layout (push_constant) uniform Settings {
    float white;      // nits of SDR white
    float peak;       // nits highlights may reach; at most white: none are raised
} hdr;

// Rec.709 to Rec.2020 primaries (columns).
const mat3 to_2020 = mat3(0.627404, 0.069097, 0.016391,
                          0.329283, 0.919540, 0.088013,
                          0.043313, 0.011362, 0.895595);

vec3 pq(vec3 nits) {
    const vec3 y = pow(clamp(nits / 10000.0, 0.0, 1.0), vec3(0.1593017578125));
    return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375));
}

void main() {
    const vec3 encoded = texelFetch(picture, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 light = pow(encoded, vec3(2.2));
    if (hdr.peak > hdr.white) {
        // Only the top of the range is raised, all channels alike, so colours keep their hue.
        const float top = max(encoded.r, max(encoded.g, encoded.b));
        light *= mix(1.0, hdr.peak / hdr.white, pow(smoothstep(0.7, 1.0, top), 2.0));
    }
    // Black stays exactly black: PQ of 0 is a hair above 0 but rounds to code 0 in 10 bits.
    color = vec4(pq(to_2020 * light * hdr.white), 1.0);
}
