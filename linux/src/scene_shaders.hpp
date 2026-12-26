#pragma once
#include <set>
#include <string>

namespace iw3xo::render {
inline bool hidden(const std::string &s) {
    static const std::set<std::string> tools = {
        "caulk",      "hint",   "portal",     "portal_nodraw", "lightgrid_volume",
        "shadow",     "origin", "trigger",    "collision",     "ladder",
        "structural", "skip",   "areaportal", "occluder",      "volume",
        "sky",        "skybox", "playerclip", "weapclip"};
    return tools.contains(s) || s.starts_with("clip") || s.starts_with("mantle") ||
           s.starts_with("nodraw") || s.starts_with("sky_") || s.starts_with("trigger_");
}
inline constexpr const char *vertex = R"(#version 330 core
layout(location=0) in vec3 p;
layout(location=1) in vec2 uv;
uniform mat4 vp, model;
layout(location=2) in vec2 texels;
uniform vec2 dimensions;
out vec3 pos;
out vec2 tex;
void main(){pos=(model*vec4(p,1)).xyz;tex=uv+texels/max(dimensions,vec2(1.));gl_Position=vp*vec4(pos,1);}
)";
inline constexpr const char *fragment = R"(#version 330 core
in vec3 pos;
in vec2 tex;
uniform sampler2D diffuse;
uniform int textured,selected,id;
out vec4 color;
void main(){
 vec4 albedo=textured==1?texture(diffuse,tex):vec4(.67,.7,.73,1);
 if(albedo.a<.35)discard;
 if(id>0){color=vec4(id&255,(id>>8)&255,(id>>16)&255,255)/255.;return;}
 vec3 n=normalize(cross(dFdx(pos),dFdy(pos)));
 float light=.55+.55*max(dot(n,normalize(vec3(.35,-.6,.75))),0.);
 color=vec4(mix(albedo.rgb*light,vec3(1,.58,.12),selected==1?.42:0.),1);
}
)";
} // namespace iw3xo::render
