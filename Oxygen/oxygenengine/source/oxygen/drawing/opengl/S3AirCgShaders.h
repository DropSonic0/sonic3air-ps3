
#pragma once



static const char* s3air_simple_rect_colored_vs =
"void vmain(float2 position : POSITION,\n"
"           uniform float4 Transform,\n"
"           out float4 oPos : POSITION)\n"
"{\n"
"    float2 pos = float2(Transform.x + position.x * Transform.z,\n"
"                        Transform.y + position.y * Transform.w);\n"
"    // Intentionally using a z-value of 0.5\n"
"    oPos = float4(pos, 0.5, 1.0);\n"
"}\n";

static const char* s3air_simple_rect_colored_fs =
"float4 fmain(uniform float4 Color) : COLOR\n"
"{\n"
"    return Color;\n"
"}\n";



static const char* s3air_simple_rect_vertexcolor_vs =
"void vmain(float2 position : POSITION,\n"
"           float4 color    : COLOR0,\n"
"           uniform float4 Transform,\n"
"           out float4 oPos   : POSITION,\n"
"           out float4 oColor : TEXCOORD1)\n"
"{\n"
"    float2 pos = float2(Transform.x + position.x * Transform.z,\n"
"                        Transform.y + position.y * Transform.w);\n"
"    oPos = float4(pos, 0.5, 1.0);\n"
"    oColor = color;\n"
"}\n";

static const char* s3air_simple_rect_vertexcolor_fs =
"float4 fmain(float4 interpolatedColor : TEXCOORD1) : COLOR\n"
"{\n"
"    return interpolatedColor;\n"
"}\n";



static const char* s3air_simple_rect_textured_vs =
"void vmain(float2 position : POSITION,\n"
"           uniform float4 Transform,\n"
"           out float4 oPos : POSITION,\n"
"           out float2 oUV0 : TEXCOORD0)\n"
"{\n"
"    oUV0 = position;\n"
"    float2 pos = float2(Transform.x + position.x * Transform.z,\n"
"                        Transform.y + position.y * Transform.w);\n"
"    oPos = float4(pos, 0.0, 1.0);\n"
"}\n";

static const char* s3air_simple_rect_textured_fs =
"float4 fmain(float2 uv0 : TEXCOORD0,\n"
"             uniform sampler2D MainTexture : TEXUNIT0\n"
"#ifdef USE_TINT_COLOR\n"
"             , uniform float4 TintColor\n"
"             , uniform float4 AddedColor\n"
"#endif\n"
"             ) : COLOR\n"
"{\n"
"    float4 color = tex2D(MainTexture, uv0);\n"
"#ifdef USE_TINT_COLOR\n"
"    color = float4(AddedColor.rgb, 0.0) + color * TintColor;\n"
"#endif\n"
"#ifdef ALPHA_TEST\n"
"    if (color.a < 0.01)\n"
"        discard;\n"
"#endif\n"
"    return color;\n"
"}\n";



static const char* s3air_simple_rect_textured_uv_vs =
"void vmain(float2 position  : POSITION,\n"
"           float2 texcoords0 : TEXCOORD0,\n"
"           uniform float4 Transform,\n"
"           out float4 oPos : POSITION,\n"
"           out float2 oUV0 : TEXCOORD0)\n"
"{\n"
"    oUV0 = texcoords0;\n"
"    float2 pos = float2(Transform.x + position.x * Transform.z,\n"
"                        Transform.y + position.y * Transform.w);\n"
"    oPos = float4(pos, 0.0, 1.0);\n"
"}\n";

static const char* s3air_simple_rect_textured_uv_fs =
"float4 fmain(float2 uv0 : TEXCOORD0,\n"
"             uniform sampler2D MainTexture : TEXUNIT0\n"
"#ifdef USE_TINT_COLOR\n"
"             , uniform float4 TintColor\n"
"#endif\n"
"             ) : COLOR\n"
"{\n"
"    float4 color = tex2D(MainTexture, uv0);\n"
"#ifdef USE_TINT_COLOR\n"
"    color *= TintColor;\n"
"#endif\n"
"#ifdef ALPHA_TEST\n"
"    if (color.a < 0.01)\n"
"        discard;\n"
"#endif\n"
"    return color;\n"
"}\n";



static const char* s3air_simple_rect_indexed_vs =
"void vmain(float2 position : POSITION,\n"
"           uniform float4 Transform,\n"
"           uniform float2 Size,\n"
"           out float4 oPos : POSITION,\n"
"           out float2 oLocalOffset : TEXCOORD0)\n"
"{\n"
"    oLocalOffset = position * Size;\n"
"    float2 pos = float2(Transform.x + position.x * Transform.z,\n"
"                        Transform.y + position.y * Transform.w);\n"
"    oPos = float4(pos, 0.0, 1.0);\n"
"}\n";

static const char* s3air_simple_rect_indexed_fs =
"float4 getPaletteColor(sampler2D paletteTexture, float paletteIndex, float paletteOffsetY)\n"
"{\n"
"    float paletteY = floor(paletteIndex / 256.0);\n"
"    float paletteX = paletteIndex - paletteY * 256.0;\n"
"    float2 samplePosition = float2((paletteX + 0.5) / 256.0, (paletteY + 0.5) / 4.0 + paletteOffsetY);\n"
"    return tex2D(paletteTexture, samplePosition);\n"
"}\n"
"\n"
"float4 fmain(float2 LocalOffset : TEXCOORD0,\n"
"             uniform float2 Size,\n"
"             uniform sampler2D MainTexture    : TEXUNIT0,\n"
"             uniform sampler2D PaletteTexture : TEXUNIT1\n"
"#ifdef USE_TINT_COLOR\n"
"             , uniform float4 TintColor\n"
"             , uniform float4 AddedColor\n"
"#endif\n"
"             ) : COLOR\n"
"{\n"
"    float ix = floor(LocalOffset.x);\n"
"    float iy = floor(LocalOffset.y);\n"
"    // 8-bit normalized -> index; rounding instead of '* 256.0' + truncation (which turns 255 into 256)\n"
"    float paletteIndex = floor(tex2D(MainTexture, float2((ix + 0.5) / Size.x, (iy + 0.5) / Size.y)).x * 255.0 + 0.5);\n"
"\n"
"    float4 color = getPaletteColor(PaletteTexture, paletteIndex, 0.0);\n"
"#ifdef USE_TINT_COLOR\n"
"    color = float4(AddedColor.rgb, 0.0) + color * TintColor;\n"
"#endif\n"
"#ifdef ALPHA_TEST\n"
"    if (color.a < 0.01)\n"
"        discard;\n"
"#endif\n"
"    return color;\n"
"}\n";



static const char* s3air_simple_copy_screen_vs =
"void vmain(float2 position : POSITION,\n"
"           out float4 oPos : POSITION,\n"
"           out float2 oUV0 : TEXCOORD0)\n"
"{\n"
"    oUV0 = position;\n"
"    oPos = float4(position.x * 2.0 - 1.0, position.y * 2.0 - 1.0, 0.0, 1.0);\n"
"}\n";

static const char* s3air_simple_copy_screen_fs =
"float4 fmain(float2 uv0 : TEXCOORD0,\n"
"             uniform sampler2D MainTexture : TEXUNIT0) : COLOR\n"
"{\n"
"    return tex2D(MainTexture, uv0);\n"
"}\n";
