shader_type spatial;
render_mode unshaded, cull_disabled;

uniform vec4 shallow : source_color;
uniform vec4 deep : source_color;
uniform vec4 glint : source_color;
uniform vec3 direction;
varying vec3 point;

void vertex() {
	point = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	vec3 view = normalize(point - CAMERA_POSITION_WORLD);
	float wave = sin(point.z * 2.7 + sin(point.x * 0.61 + TIME) + TIME * 1.2);
	wave += 0.55 * sin(dot(point.xz, vec2(0.8, 9.24)) - TIME * 2.4);
	float shimmer = smoothstep(0.95, 1.4, wave) * smoothstep(0.015, 0.19, -view.y);
	float highlight = pow(max(0., dot(normalize(view.xz), normalize(direction.xz))), 36.);
	vec3 water = mix(deep.rgb, shallow.rgb, clamp(-view.y * 2.8 + wave * 0.049, 0., 1.));
	ALBEDO = mix(water, glint.rgb, shimmer * 0.52 + highlight * (0.28 + 0.19 * wave));
}
