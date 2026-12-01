#version 140

uniform vec2 worldScreenMin;
uniform vec2 worldScreenSize;

in vec2 vertexPosition;

out vec2 fragmentUv;
out vec2 fragmentWorldPosition;

void main() {
  fragmentUv = vertexPosition * 0.5 + 0.5;
  fragmentWorldPosition = worldScreenMin + fragmentUv * worldScreenSize;
  gl_Position = vec4(vertexPosition, 0.0, 1.0);
}
