// What AVP:E's world is given on top of the game's own picture: soft shade, shadows and glow. Fork-local.
// Each pass is a full screen triangle; places are in pixels of the pass's target.

#ifdef VERTEX_SHADER
void vs_main()
{
	gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0f - 1.0f, 0.0f, 1.0f);
}
#endif

#ifdef FRAGMENT_SHADER

layout(push_constant) uniform Constants
{
	vec2 depth_to_nearness; // offset, factor
	vec2 centre;            // of the picture, in the full picture's pixels
	vec2 focal;             // in the full picture's pixels
	float smaller;          // the full picture's pixels to one of the shade's, each way
	float shade_strength;
	vec3 light;             // the way to the light: right, down the screen, away; for the lamps the way up in the world
	float shadow_strength;
	vec2 texel;             // one over the size of the target
	vec2 blur;              // the way from one sample to the next; for BRIGHT one over the size of the target
	float glow_strength;
	float range_strength;
	float lamp_strength;
};

layout(set = 0, binding = 0) uniform sampler2D First;
layout(set = 0, binding = 1) uniform sampler2D Second;
layout(set = 0, binding = 2) uniform sampler2D Third;
layout(set = 0, binding = 3) uniform sampler2D Fourth;
layout(location = 0) out vec4 o_color;

const float Nothing = 1000.0f;

#ifdef DISTANCE
void ps_main()
{
	float nearness = (texelFetch(First, ivec2(gl_FragCoord.xy), 0).r - depth_to_nearness.x) * depth_to_nearness.y;
	o_color = vec4(nearness > 1.0f / Nothing ? 1.0f / nearness : Nothing);
}
#endif

#ifdef SHADE
// First is the distance.
const int Samples = 12;
const float Radius = 1.1f;
const float Falloff = Radius * Radius;
const int Steps = 10;
const float Reach = 2.2f;
const float Thickness = 1.6f;

float far_at(ivec2 at) { return texelFetch(First, clamp(at, ivec2(0), textureSize(First, 0) - 1), 0).r; }
vec3 place_at(ivec2 at)
{
	float far = far_at(at);
	return vec3((vec2(at) + 0.5f - centre) / focal * far, far);
}

void ps_main()
{
	ivec2 at = ivec2(gl_FragCoord.xy) * int(smaller) + int(smaller) / 2;
	vec3 place = place_at(at);
	if (place.z >= Nothing)
	{
		o_color = vec4(1.0f);
		return;
	}

	int beside = max(int(smaller), 1);
	vec3 left = place - place_at(at - ivec2(beside, 0));
	vec3 right = place_at(at + ivec2(beside, 0)) - place;
	vec3 above = place - place_at(at - ivec2(0, beside));
	vec3 below = place_at(at + ivec2(0, beside)) - place;
	vec3 across = abs(left.z) < abs(right.z) ? left : right;
	vec3 down = abs(above.z) < abs(below.z) ? above : below;
	vec3 normal = normalize(cross(down, across));
	if (dot(normal, place) > 0.0f)
		normal = -normal;

	// One of sixteen turns; the four by four pixels are averaged afterwards.
	ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
	float turn = float(((cell.x ^ cell.y) & 1) * 8 + (cell.y & 1) * 4 + (((cell.x ^ cell.y) >> 1) & 1) * 2 + ((cell.y >> 1) & 1)) / 16.0f;

	float hidden = 0.0f;
	vec2 wide = focal * Radius / place.z;
	for (int i = 0; i < Samples; i++)
	{
		float share = (float(i) + turn) / float(Samples);
		float angle = (share * 5.0f + turn) * 6.2831853f;
		vec3 to = place_at(at + ivec2(vec2(cos(angle), sin(angle)) * wide * max(share, 0.08f))) - place;
		float square = dot(to, to);
		float near = max(0.0f, 1.0f - square / Falloff);
		hidden += near * near * max(0.0f, dot(to, normal) - 0.02f * sqrt(place.z)) / (square + 0.05f) * sqrt(square + 0.05f);
	}
	float open = clamp(1.0f - shade_strength * hidden * 2.6f / float(Samples), 0.0f, 1.0f);

	float shadow = 0.0f;
	if (shadow_strength > 0.0f && dot(normal, light) > 0.05f)
	{
		vec3 start = place + normal * 0.06f;
		for (int i = 0; i < Steps; i++)
		{
			float gone = (float(i) + 0.3f + turn) / float(Steps);
			vec3 on = start + light * Reach * gone * gone;
			vec2 screen = on.xy / on.z * focal + centre;
			float before = on.z - far_at(ivec2(screen));
			if (before > 0.05f + 0.08f * gone && before < Thickness)
				shadow = max(shadow, 1.0f - gone * gone);
		}
	}
	o_color = vec4(open * (1.0f - shadow_strength * shadow));
}
#endif

#ifdef SOFTEN
// First is the shade, Second the distance.
void ps_main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	ivec2 last = textureSize(First, 0) - 1;
	ivec2 last_far = textureSize(Second, 0) - 1;
	int step = int(smaller);
	float far = texelFetch(Second, min(at * step + step / 2, last_far), 0).r;
	float sum = 0.0f;
	float weights = 0.0f;
	for (int y = -2; y < 2; y++)
	{
		for (int x = -2; x < 2; x++)
		{
			ivec2 there = clamp(at + ivec2(x, y), ivec2(0), last);
			float apart = abs(texelFetch(Second, min(there * step + step / 2, last_far), 0).r - far);
			float weight = max(0.001f, 1.0f - apart * 1.5f);
			sum += weight * texelFetch(First, there, 0).r;
			weights += weight;
		}
	}
	o_color = vec4(sum / weights);
}
#endif

#ifdef PUT_SHADE
// First is the shade, Second the distance; multiplied on the picture.
void ps_main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	ivec2 last = textureSize(First, 0) - 1;
	ivec2 last_far = textureSize(Second, 0) - 1;
	int step = int(smaller);
	float far = texelFetch(Second, at, 0).r;
	vec2 place = gl_FragCoord.xy / smaller - 0.5f;
	ivec2 corner = ivec2(floor(place));
	vec2 part = place - vec2(corner);
	float sum = 0.0f;
	float weights = 0.0f;
	for (int i = 0; i < 4; i++)
	{
		ivec2 beside = ivec2(i & 1, i >> 1);
		ivec2 there = clamp(corner + beside, ivec2(0), last);
		vec2 share = mix(1.0f - part, part, vec2(beside));
		float apart = abs(texelFetch(Second, min(there * step + step / 2, last_far), 0).r - far);
		float weight = (share.x * share.y + 0.001f) * max(0.001f, 1.0f - apart * 1.5f);
		sum += weight * texelFetch(First, there, 0).r;
		weights += weight;
	}
	float shade = far >= Nothing ? 1.0f : sum / weights;
	o_color = vec4(vec3(shade), 1.0f);
}
#endif

// What shines by itself: bright and strong in colour, or nearly white.
vec3 shining(vec3 colour) { return colour * smoothstep(0.62f, 0.95f, max(colour.r, max(colour.g, colour.b))); }

#if defined(BRIGHT) || defined(SHINES_BEFORE)
// First is the picture, Second the distance.
void ps_main()
{
	vec2 at = gl_FragCoord.xy * blur;
	vec3 sum = vec3(0.0f);
	for (int y = 0; y < 4; y++)
	{
		for (int x = 0; x < 4; x++)
		{
			sum += shining(texture(First, at + (vec2(x, y) - 1.5f) * 0.25f * blur).rgb);
		}
	}
#ifdef SHINES_BEFORE
	o_color = vec4(sum / 16.0f, texelFetch(Second, ivec2(at * vec2(textureSize(Second, 0))), 0).r);
#else
	o_color = vec4(sum / 16.0f, 1.0f);
#endif
}
#endif

#ifdef BLUR
void ps_main()
{
	const float weights[7] = float[7](0.1329f, 0.1258f, 0.1067f, 0.0811f, 0.0552f, 0.0337f, 0.0184f);
	vec2 at = gl_FragCoord.xy * texel;
	vec3 sum = texture(First, at).rgb * weights[0];
	for (int i = 1; i < 7; i++)
		sum += (texture(First, at + blur * float(i)).rgb + texture(First, at - blur * float(i)).rgb) * weights[i];
	o_color = vec4(sum, 1.0f);
}
#endif

#ifdef LAMPS
// First is what shines now, Second what did before the flames, the blasts and the lava, with the distance. Each lamp
// reaches into its neighbours, so what moves from one to the next does not jump.
void ps_main()
{
	const int Wide = 16;
	ivec2 middle = ivec2(gl_FragCoord.xy * float(Wide));
	ivec2 last = textureSize(First, 0) - 1;
	vec3 sum = vec3(0.0f);
	float far = 0.0f;
	float weights = 0.0f;
	float seen = 0.0f;
	for (int y = -Wide + 1; y < Wide; y += 2)
	{
		for (int x = -Wide + 1; x < Wide; x += 2)
		{
			ivec2 at = middle + ivec2(x, y);
			float share = (1.0f - abs(float(x)) / float(Wide)) * (1.0f - abs(float(y)) / float(Wide));
			weights += share;
			if (any(lessThan(at, ivec2(0))) || any(greaterThan(at, last)))
				continue;
			vec4 before = texelFetch(Second, at, 0);
			// What leaves the picture fades before it goes.
			vec2 inside = vec2(min(at, last - at)) / vec2(last);
			vec3 shines = max(texelFetch(First, at, 0).rgb - before.rgb - 0.02f, 0.0f) * share * smoothstep(0.0f, 0.08f, min(inside.x, inside.y));
			float much = max(shines.r, max(shines.g, shines.b));
			sum += shines;
			far += much * min(before.a, Nothing);
			seen += much;
		}
	}
	// The picture shows what shines paler than the light it gives.
	vec3 colour = sum / max(max(sum.r, max(sum.g, sum.b)), 1e-6f);
	// White water is bright, but no light.
	float burns = mix(0.15f, 1.0f, smoothstep(0.08f, 0.3f, 1.0f - min(colour.r, min(colour.g, colour.b))));
	o_color = vec4(sum / weights * colour * colour * burns, seen > 0.0f ? far / seen : 0.0f);
}
#endif

#ifdef LAMP_LIGHT
// First is the lamps, Second the distance.
const float Above = 0.7f;
const float Size = 0.6f;
const float LampReach = 8.0f;

vec3 place_at(vec2 pixel, float far) { return vec3((pixel - centre) / focal * far, far); }

void ps_main()
{
	vec2 full = vec2(textureSize(Second, 0));
	vec2 pixel = gl_FragCoord.xy * texel * full;
	float far = texelFetch(Second, ivec2(pixel), 0).r;
	o_color = vec4(0.0f, 0.0f, 0.0f, far);
	if (far >= Nothing)
		return;
	vec3 place = place_at(pixel, far);
	ivec2 count = textureSize(First, 0);
	vec2 wide = full / vec2(count);
	vec3 sum = vec3(0.0f);
	for (int y = 0; y < count.y; y++)
	{
		for (int x = 0; x < count.x; x++)
		{
			vec4 lamp = texelFetch(First, ivec2(x, y), 0);
			if (lamp.a <= 0.0f)
				continue;
			vec3 to = place_at((vec2(x, y) + 0.5f) * wide, lamp.a) + light * Above - place;
			float square = dot(to, to);
			float left = 1.0f - square / (LampReach * LampReach);
			if (left <= 0.0f)
				continue;
			vec2 covers = wide / focal * lamp.a;
			square += Size * Size;
			sum += lamp.rgb * covers.x * covers.y * left * left * inversesqrt(square) / square;
		}
	}
	o_color.rgb = sum;
}
#endif

#ifdef PUT_GLOW
// First is the picture, Second the glow, Third the light of the lamps with its distance, Fourth the distance.
const float MostLamp = 1.6f;

vec3 lamp_light(vec2 at)
{
	float far = texelFetch(Fourth, ivec2(gl_FragCoord.xy), 0).r;
	vec2 place = at * vec2(textureSize(Third, 0)) - 0.5f;
	ivec2 corner = ivec2(floor(place));
	vec2 part = place - vec2(corner);
	vec3 sum = vec3(0.0f);
	float weights = 0.0f;
	for (int i = 0; i < 4; i++)
	{
		ivec2 beside = ivec2(i & 1, i >> 1);
		vec4 there = texelFetch(Third, clamp(corner + beside, ivec2(0), textureSize(Third, 0) - 1), 0);
		vec2 share = mix(1.0f - part, part, vec2(beside));
		float weight = (share.x * share.y + 0.001f) * max(0.01f, 1.0f - abs(there.a - far));
		sum += weight * there.rgb;
		weights += weight;
	}
	vec3 lit = sum / weights * lamp_strength;
	// As much at the most, in its own colour.
	return lit * MostLamp / (MostLamp + max(lit.r, max(lit.g, lit.b)));
}

void ps_main()
{
	vec2 at = gl_FragCoord.xy * texel;
	vec3 colour = texelFetch(First, ivec2(gl_FragCoord.xy), 0).rgb;
	// It multiplies: what the game keeps black stays black, and what is bright needs none.
	float brightest = max(colour.r, max(colour.g, colour.b));
	// In the middle of what shines, as white water, the darker streaks stay as dark as they are.
	vec3 around = texture(Second, at).rgb;
	float outside = 1.0f - smoothstep(0.3f, 0.6f, max(around.r, max(around.g, around.b))) * smoothstep(0.3f, 0.6f, brightest);
	colour *= 1.0f + outside * lamp_light(at) * (1.0f - brightest) * smoothstep(0.01f, 0.08f, brightest);
	// More between dark and bright, and what is black stays so.
	float light_there = dot(colour, vec3(0.3f, 0.59f, 0.11f));
	float range = smoothstep(0.10f, 0.55f, light_there) - 0.30f;
	// It falls on what lies around; what shines is bright enough.
	vec3 glow = max(around - shining(colour), 0.0f) * outside * glow_strength;
	colour *= 1.0f + range_strength * range * (range > 0.0f ? 1.0f - light_there : 1.0f);
	o_color = vec4(1.0f - (1.0f - min(colour, 1.0f)) * (1.0f - min(glow, 1.0f)), 1.0f);
}
#endif

#endif
