// A single 64^3 turbulent density field, packed as 8x8 slices. Bake it once
// at renderer startup. Identical seeds for every camera, no gameplay RNG.
static float SmokeMaterial_Noise(int x, int y, int z, int step)
{
	float a = (float)(x % step) / step, b = (float)(y % step) / step, c = (float)(z % step) / step;
	a *= a * (3 - 2 * a);
	b *= b * (3 - 2 * b);
	c *= c * (3 - 2 * c);
	float value = 0;
	for (int i = 0; i < 8; ++i)
	{
		u32 h = (x / step + (i & 1)) * 0x8da6b343u ^ (y / step + ((i >> 1) & 1)) * 0xd8163841u ^
		        (z / step + (i >> 2)) * 0xcb1ab31fu ^ (step * 0x9e3779b9u);
		h = (h ^ (h >> 16)) * 0x7feb352du;
		value += (i & 1 ? a : 1 - a) * (i & 2 ? b : 1 - b) * (i & 4 ? c : 1 - c) * (h >> 24);
	}
	return value;
}

static void SmokeMaterial_Destroy(void)
{
	NativeRenderer_DestroyTexture(s_smokeTexture);
	s_smokeTexture = 0;
	glDeleteProgram(s_smokeShader.shader);
	s_smokeShader.shader = 0;
}

static TextureID SmokeMaterial_CreateTexture(void)
{
	enum { SIZE = NATIVE_SMOKE_TEXTURE_SIZE, SIDE = SIZE / 8 };
	u8 *pixels = malloc(SIZE * SIZE * 4);
	if (pixels == NULL) { return 0; }
	for (int z = 0; z < SIDE; ++z)
	{
		for (int y = 0; y < SIDE; ++y)
		{
			for (int x = 0; x < SIDE; ++x)
			{
				const float large = SmokeMaterial_Noise(x, y, z, 12);
				const float medium = SmokeMaterial_Noise(x, y, z, 6);
				const float small = SmokeMaterial_Noise(x, y, z, 3);
				const float grain = SmokeMaterial_Noise(x, y, z, 1);
				u8 *texel = pixels + 4 * ((z / 8 * SIDE + y) * SIZE + z % 8 * SIDE + x);
				texel[0] = (u8)(large * 0.50f + medium * 0.30f + small * 0.15f + grain * 0.05f);
				texel[1] = (u8)(medium * 0.55f + small * 0.33f + grain * 0.12f);
				texel[2] = (u8)large;
				texel[3] = 255;
			}
		}
	}
	TextureID texture = NativeRenderer_UploadModelTexture(pixels, SIZE, SIZE);
	free(pixels);
	if (texture)
	{
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	}
	return texture;
}

static const char *s_smokeFragment =
	"uniform sampler2D s_texture;\n"
	"uniform vec2 texelSize;\n"
	"vec2 slice(float z) {\n"
	"    return vec2(mod(z, 8.0), floor(z / 8.0)) * 64.0;\n"
	"}\n"
	"vec3 cloud(vec3 pos) {\n"
	"    vec3 p = clamp(31.5 + pos * 22.0, 0.0, 62.99);\n"
	"    vec2 xy = p.xy + 0.5;\n"
	"    float z = floor(p.z);\n"
	"    return mix(texture2D(s_texture, (xy + slice(z)) * texelSize).rgb,\n"
	"               texture2D(s_texture, (xy + slice(z + 1.0)) * texelSize).rgb, fract(p.z));\n"
	"}\n"
	"mat2 spin(float a) {\n"
	"    float s = sin(a), c = cos(a);\n"
	"    return mat2(c, s, -s, c);\n"
	"}\n"
	"void main() {\n"
	"    // Signed local XYZ travels in the three Gouraud channels. Both sides\n"
	"    // sample the same field, so the pattern follows the surface on turns.\n"
	"    vec3 pos = (v_color.rgb * 127.5 - 128.0) / 80.0;\n"
	"    float t = v_texcoord.x * 0.040; // SMOKE_TICK_MS in seconds\n"
	"    float flags = floor(v_texcoord.y + 0.5);\n"
	"    float opacity = clamp((v_texcoord.y - (flags >= 128.0 ? 128.0 : 0.0)) / 127.0, 0.0, 1.0);\n"
	"    if (flags >= 128.0) {\n"
	"        vec2 ring = spin(t * 0.25) * pos.xz;\n"
	"        float r = length(ring);\n"
	"        vec3 mist = cloud(vec3(ring.x, r, ring.y) * 0.82);\n"
	"        float a = 1.0 - smoothstep(0.91, 1.43, r + 0.16 * (mist.r - 0.5));\n"
	"        fragColor = vec4(vec3(0.61, 0.69, 0.80) + 0.32 * (mist.r - 0.5), a * opacity * 0.82);\n"
	"        return;\n"
	"    }\n"
	"    vec3 p = normalize(pos);\n"
	"    // Broad rotating bands, a counter-current and a finer veil. Vary the\n"
	"    // turn rate with latitude to let the ridges roll over one another.\n"
	"    vec2 a = spin(0.48 * t + 2.35 * p.y) * p.xz;\n"
	"    vec2 b = spin(-0.23 * t - 1.2 * p.y) * p.xz;\n"
	"    vec3 eddy = cloud(vec3(b.x, p.y + 0.12 * sin(t), b.y) * 0.72);\n"
	"    vec3 wisps = cloud(vec3(a.x, p.y * 1.24, a.y) + 0.32 * (eddy.bgr - 0.5));\n"
	"    float h = p.y + 0.55 * (eddy.b - 0.5) + 0.13 * a.x + 0.13 * (wisps.r - 0.5);\n"
	"    vec3 roll = cloud(vec3(a.x * 0.46, h * 1.14, a.y * 0.46));\n"
	"    float wave = h * 15.0 + 4.5 * (roll.b - 0.5) + 1.1 * a.y - 0.65 * t;\n"
	"    float streak = sin(wave * 1.9 + 5.0 * a.x + 3.0 * roll.g);\n"
	"    float curl = sin(wave) + 0.48 * sin(2.0 * wave + 0.7 + 3.0 * eddy.r) + 0.28 * streak;\n"
	"    float band = smoothstep(-0.52, 0.54, curl + 2.6 * (roll.r - 0.5) + 0.65 * (wisps.g - 0.5));\n"
	"    float light = 0.23 + 0.52 * p.y + 0.07 * p.x + 0.32 * band + 0.28 * (eddy.r - 0.5);\n"
	"    light += 0.22 * (roll.g - 0.5) + 0.10 * sin(wave + 0.7) + 0.29 * (wisps.r - 0.5);\n"
	"    light -= 0.31 * (1.0 - smoothstep(-0.39, -0.16, p.y));\n"
	"    light += 0.08 * streak;\n"
	"    vec3 rgb = mix(vec3(0.36, 0.43, 0.54), vec3(0.86, 0.90, 0.95), smoothstep(-0.23, 0.65, light));\n"
	"    rgb = mix(rgb, vec3(1.0, 0.995, 0.98), smoothstep(0.60, 0.97, light));\n"
	"    fragColor = dither(vec4(rgb, (0.91 + 0.06 * band) * opacity));\n"
	"}\n";
