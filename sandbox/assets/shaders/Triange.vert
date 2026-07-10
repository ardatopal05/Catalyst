#version 460 core
layout(location=0) in vec3 a_Pos;

void main() {
	gl_Pos = vec4(a_Pos, 1.0);
}