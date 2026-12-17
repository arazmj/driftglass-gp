shader_type sky;

uniform vec4 horizon : source_color;
uniform vec4 zenith : source_color;
uniform vec4 haze : source_color;
uniform vec4 sun : source_color;
uniform vec3 direction;
uniform bool night;

float hash(vec2 p) {
	return fract(sin(dot(p, vec2(137.6, 12.3))) * 43458.5453);
}

float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = smoothstep(vec2(0.), vec2(1.), fract(p));
	return mix(mix(hash(i), hash(i + vec2(1., 0.)), f.x),
		mix(hash(i + vec2(0., 1.)), hash(i + vec2(1.)), f.x), f.y);
}

void sky() {
	float y = max(0.0, EYEDIR.y);
	float r = distance(EYEDIR, normalize(direction));
	vec3 col = mix(horizon.rgb, haze.rgb, smoothstep(0.0, 0.23, y));
	col = mix(col, zenith.rgb, smoothstep(0.06, 0.69, y));
	col = mix(col, sun.rgb, 0.44 * exp(-3.9 * r));
	if (night) {
		vec2 p = SKY_COORDS * vec2(890., 450.);
		float star = step(0.992, hash(floor(p))) * (1.0 - smoothstep(0.025, 0.37, length(fract(p) - 0.5)));
		col += vec3(star * 0.85 * smoothstep(0.04, 0.48, y));
	} else {
		vec2 p = EYEDIR.xz * vec2(1.6, 3.1) / max(y, 0.025);
		float n = noise(p * 0.42) * 0.74 + noise(p * 1.45) * 0.26;
		float clouds = smoothstep(0.60, 0.67, n) * smoothstep(0.045, 0.29, y);
		col = mix(col, vec3(1., 0.94, 0.91), clouds * 0.62);
	}
	float stripe = 1.0 - step(0.72, fract(y * 73.0)) * (1.0 - smoothstep(0.05, 0.145, y));
	float disc = 1.0 - smoothstep(0.118, 0.121, r);
	COLOR = mix(col, sun.rgb, disc * (night ? 1.0 : stripe));
}
