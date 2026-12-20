/*
 * ALTERED SOURCE VERSION. Adapted for the Wii U SDL_gpu/GX2 driver from SDL_gpu_examples/Examples/Common.c
 * (https://github.com/TheSpydog/SDL_gpu_examples). It is NOT the original file. The original's notice follows.
 *
 * Copyright (C) 2024 Caleb Cornett <caleb.cornett@outlook.com>
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
#include "Common.h"

#define STBI_NO_THREAD_LOCALS   /* elf2rpl no admite relocaciones TLS */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MALLOC SDL_malloc
#define STBI_REALLOC SDL_realloc
#define STBI_FREE SDL_free
#define STBI_ONLY_HDR
#include "stb_image.h"

int CommonInit(Context* context, SDL_WindowFlags windowFlags)
{
	SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
	context->Device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");

	if (context->Device == NULL)
	{
		SDL_Log("GPUCreateDevice failed");
		return -1;
	}

	context->Window = SDL_CreateWindow(context->ExampleName, 640, 480, windowFlags);
	if (context->Window == NULL)
	{
		SDL_Log("CreateWindow failed: %s", SDL_GetError());
		return -1;
	}

	if (!SDL_ClaimWindowForGPUDevice(context->Device, context->Window))
	{
		SDL_Log("GPUClaimWindow failed");
		return -1;
	}

	return 0;
}

void CommonQuit(Context* context)
{
	SDL_ReleaseWindowFromGPUDevice(context->Device, context->Window);
	SDL_DestroyWindow(context->Window);
	SDL_DestroyGPUDevice(context->Device);
}

const char* g_CurrentExample = "";
static const char* PairTable[][3] = {
	{"BasicTriangle", "RawTriangle.vert", "SolidColor.frag"},
	{"BasicVertexBuffer", "PositionColor.vert", "SolidColor.frag"},
	{"CullMode", "PositionColor.vert", "SolidColor.frag"},
	{"BasicStencil", "PositionColor.vert", "SolidColor.frag"},
	{"DrawIndirect", "PositionColor.vert", "SolidColor.frag"},
	{"InstancedIndexed", "PositionColorInstanced.vert", "SolidColor.frag"},
	{"TexturedQuad", "TexturedQuad.vert", "TexturedQuad.frag"},
	{"CopyConsistency", "TexturedQuad.vert", "TexturedQuad.frag"},
	{"UploadStride", "TexturedQuad.vert", "TexturedQuad.frag"},
	{"BasicCompute", "TexturedQuad.vert", "TexturedQuad.frag"},
	{"TexturedAnimatedQuad", "TexturedQuadWithMatrix.vert", "TexturedQuadWithMultiplyColor.frag"},
	{"Texture2DArray", "TexturedQuad.vert", "TexturedQuadArray.frag"},
	{"Blit2DArray", "TexturedQuad.vert", "TexturedQuadArray.frag"},
	{"Cubemap", "Skybox.vert", "Skybox.frag"},
	{"BlitCube", "Skybox.vert", "Skybox.frag"},
	{"CustomSampling", "TexturedQuad.vert", "CustomSampling.frag"},
	{"DepthSampler", "PositionColorTransform.vert", "SolidColorDepth.frag"},
	{"DepthSampler", "TexturedQuad.vert", "DepthOutline.frag"},
	{"DepthArray", "PositionColorTransform.vert", "Empty.frag"},
	{"DepthArray", "Fullscreen.vert", "DepthSample.frag"},
	{"Bloom", "Bloom.vert", "BloomDownsample.frag"},
	{"Bloom", "Bloom.vert", "BloomUpsample.frag"},
	{"Bloom", "Bloom.vert", "LerpBlend.frag"},
	{"WindowResize", "RawTriangle.vert", "SolidColor.frag"},
	{"TriangleMSAA", "RawTriangle.vert", "SolidColor.frag"},
	{"ToneMapping", "PositionColorTransform.vert", "SolidColor.frag"},
	{"PullSpriteBatch", "PullSpriteBatch.vert", "TexturedQuadColor.frag"},
	{"ComputeSpriteBatch", "TexturedQuadColorWithMatrix.vert", "TexturedQuadColor.frag"},
};

static const char* FindPair(const char* shader)
{
	static char buf[256];
	for (int i = 0; i < (int)SDL_arraysize(PairTable); i += 1)
	{
		if (SDL_strcmp(PairTable[i][0], g_CurrentExample) == 0 && (SDL_strcmp(PairTable[i][1], shader) == 0 || SDL_strcmp(PairTable[i][2], shader) == 0))
		{
			SDL_snprintf(buf, sizeof(buf), "%s+%s", PairTable[i][1], PairTable[i][2]);
			return buf;
		}
	}
	return NULL;
}

static const char* BasePath = NULL;
/* La carpeta de contenido (Content/Shaders/Compiled/GSH, Content/Images) puede estar junto al ejecutable, en
 * sd:/wiiu/apps/gpu_examples/ o en la raíz de la SD: se usa la primera que exista. */
const char* g_BasePath = NULL;
void InitializeAssetLoader()
{
	const char* candidates[3];
	int n = 0;
	const char* sdlBase = SDL_GetBasePath();
	if (sdlBase) candidates[n++] = sdlBase;
	candidates[n++] = "fs:/vol/external01/wiiu/apps/gpu_examples/";
	candidates[n++] = "fs:/vol/external01/";
	BasePath = candidates[0];
	for (int i = 0; i < n; i += 1)
	{
		char probe[300];
		SDL_PathInfo info;
		SDL_snprintf(probe, sizeof(probe), "%sContent/Shaders/Compiled/GSH", candidates[i]);
		if (SDL_GetPathInfo(probe, &info) && info.type == SDL_PATHTYPE_DIRECTORY)
		{
			BasePath = candidates[i];
			break;
		}
	}
	g_BasePath = BasePath;
	SDL_Log("Carpeta de contenido: %s", BasePath);
}

SDL_GPUShader* LoadShader(
	SDL_GPUDevice* device,
	const char* shaderFilename,
	Uint32 samplerCount,
	Uint32 uniformBufferCount,
	Uint32 storageBufferCount,
	Uint32 storageTextureCount
) {
	// Auto-detect the shader stage from the file name for convenience
	SDL_GPUShaderStage stage;
	if (SDL_strstr(shaderFilename, ".vert"))
	{
		stage = SDL_GPU_SHADERSTAGE_VERTEX;
	}
	else if (SDL_strstr(shaderFilename, ".frag"))
	{
		stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
	}
	else
	{
		SDL_Log("Invalid shader stage!");
		return NULL;
	}

	char fullPath[256];
	SDL_GPUShaderFormat backendFormats = SDL_GetGPUShaderFormats(device);
	SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_INVALID;
	const char *entrypoint;

	if (backendFormats & SDL_GPU_SHADERFORMAT_PRIVATE) {
		/* GX2: el .gsh contiene el par vertex+fragment; se busca el par del ejemplo actual que incluye este shader */
		const char* pair = FindPair(shaderFilename);
		if (pair == NULL)
		{
			SDL_Log("Failed to load shader: no hay par .gsh para %s en el ejemplo %s", shaderFilename, g_CurrentExample);
			return NULL;
		}
		SDL_snprintf(fullPath, sizeof(fullPath), "%sContent/Shaders/Compiled/GSH/%s.gsh", BasePath, pair);
		format = SDL_GPU_SHADERFORMAT_PRIVATE;
		entrypoint = "main";
	} else {
		SDL_Log("%s", "Unrecognized backend shader format!");
		return NULL;
	}

	size_t codeSize;
	void* code = SDL_LoadFile(fullPath, &codeSize);
	if (code == NULL)
	{
		SDL_Log("Failed to load shader from disk! %s", fullPath);
		return NULL;
	}

	SDL_GPUShaderCreateInfo shaderInfo = {
		.code = code,
		.code_size = codeSize,
		.entrypoint = entrypoint,
		.format = format,
		.stage = stage,
		.num_samplers = samplerCount,
		.num_uniform_buffers = uniformBufferCount,
		.num_storage_buffers = storageBufferCount,
		.num_storage_textures = storageTextureCount
	};
	SDL_GPUShader* shader = SDL_CreateGPUShader(device, &shaderInfo);
	if (shader == NULL)
	{
		SDL_Log("Failed to create shader! %s: %s", shaderFilename, SDL_GetError());
		SDL_free(code);
		return NULL;
	}

	SDL_free(code);
	return shader;
}

SDL_GPUComputePipeline* CreateComputePipelineFromShader(
	SDL_GPUDevice* device,
	const char* shaderFilename,
	SDL_GPUComputePipelineCreateInfo *createInfo
) {
	/* La Wii U no tiene compute en GX2: se invoca al driver con datos mínimos para que emita su mensaje de "no soportado". */
	SDL_GPUComputePipelineCreateInfo newCreateInfo = *createInfo;
	static const Uint8 dummy[4] = { 0 };
	newCreateInfo.code = dummy;
	newCreateInfo.code_size = sizeof(dummy);
	newCreateInfo.entrypoint = "main";
	newCreateInfo.format = SDL_GPU_SHADERFORMAT_PRIVATE;
	SDL_GPUComputePipeline* pipeline = SDL_CreateGPUComputePipeline(device, &newCreateInfo);
	if (pipeline == NULL)
	{
		SDL_Log("Failed to create compute pipeline %s: %s", shaderFilename, SDL_GetError());
	}
	return pipeline;
}

SDL_Surface* LoadImage(const char* imageFilename, int desiredChannels)
{
	char fullPath[256];
	SDL_Surface *result;
	SDL_PixelFormat format;

	SDL_snprintf(fullPath, sizeof(fullPath), "%sContent/Images/%s", BasePath, imageFilename);

	result = SDL_LoadBMP(fullPath);
	if (result == NULL)
	{
		SDL_Log("Failed to load BMP: %s", SDL_GetError());
		return NULL;
	}

	if (desiredChannels == 4)
	{
		format = SDL_PIXELFORMAT_ABGR8888;
	}
	else
	{
		SDL_assert(!"Unexpected desiredChannels");
		SDL_DestroySurface(result);
		return NULL;
	}
	if (result->format != format)
	{
		SDL_Surface *next = SDL_ConvertSurface(result, format);
		SDL_DestroySurface(result);
		result = next;
	}

	return result;
}

float* LoadHDRImage(const char* imageFilename, int* pWidth, int* pHeight, int* pChannels, int desiredChannels)
{
	char fullPath[256];
	SDL_snprintf(fullPath, sizeof(fullPath), "%sContent/Images/%s", BasePath, imageFilename);
	return stbi_loadf(fullPath, pWidth, pHeight, pChannels, desiredChannels);
}

typedef struct ASTCHeader
{
	Uint8 magic[4];
	Uint8 blockX;
	Uint8 blockY;
	Uint8 blockZ;
	Uint8 dimX[3];
	Uint8 dimY[3];
	Uint8 dimZ[3];
} ASTCHeader;

typedef struct DDS_PIXELFORMAT {
	int dwSize;
	int dwFlags;
	int dwFourCC;
	int dwRGBBitCount;
	int dwRBitMask;
	int dwGBitMask;
	int dwBBitMask;
	int dwABitMask;
} DDS_PIXELFORMAT;

typedef struct DDS_HEADER {
	int dwMagic;
	int dwSize;
	int dwFlags;
	int dwHeight;
	int dwWidth;
	int dwPitchOrLinearSize;
	int dwDepth;
	int dwMipMapCount;
	int dwReserved1[11];
	DDS_PIXELFORMAT ddspf;
	int dwCaps;
	int dwCaps2;
	int dwCaps3;
	int dwCaps4;
	int dwReserved2;
} DDS_HEADER;

typedef struct DDS_HEADER_DXT10 {
  int dxgiFormat;
  int resourceDimension;
  unsigned int miscFlag;
  unsigned int arraySize;
  unsigned int miscFlags2;
} DDS_HEADER_DXT10;

void* LoadASTCImage(const char* imageFilename, int* pWidth, int* pHeight, int* pImageDataLength)
{
	char fullPath[256];
	SDL_snprintf(fullPath, sizeof(fullPath), "%sContent/Images/%s", BasePath, imageFilename);

	size_t fileSize;
	void* fileContents = SDL_LoadFile(fullPath, &fileSize);
	if (fileContents == NULL)
	{
		SDL_assert(!"Could not load ASTC image!");
		return NULL;
	}

	ASTCHeader* header = (ASTCHeader*)fileContents;
	if (header->magic[0] != 0x13 || header->magic[1] != 0xAB || header->magic[2] != 0xA1 || header->magic[3] != 0x5C)
	{
		SDL_assert(!"Bad magic number!");
		return NULL;
	}

	// Get the image dimensions in texels
	*pWidth = header->dimX[0] + (header->dimX[1] << 8) + (header->dimX[2] << 16);
	*pHeight = header->dimY[0] + (header->dimY[1] << 8) + (header->dimY[2] << 16);

	// Get the size of the texture data
	unsigned int block_count_x = (*pWidth + header->blockX - 1) / header->blockX;
	unsigned int block_count_y = (*pHeight + header->blockY - 1) / header->blockY;
	*pImageDataLength = block_count_x * block_count_y * 16;

	void* data = SDL_malloc(*pImageDataLength);
	SDL_memcpy(data, (char*)fileContents + sizeof(ASTCHeader), *pImageDataLength);
	SDL_free(fileContents);

	return data;
}

void* LoadDDSImage(const char* imageFilename, SDL_GPUTextureFormat format, int* pWidth, int* pHeight, int* pImageDataLength)
{
	char fullPath[256];
	SDL_snprintf(fullPath, sizeof(fullPath), "%sContent/Images/%s", BasePath, imageFilename);

	size_t fileSize;
	void* fileContents = SDL_LoadFile(fullPath, &fileSize);
	if (fileContents == NULL)
	{
		SDL_assert(!"Could not load DDS image!");
		return NULL;
	}

	/* Los DDS son little-endian; la Wii U es big-endian: se copia la cabecera y se intercambian los campos. */
	DDS_HEADER hdr;
	SDL_memcpy(&hdr, fileContents, sizeof(hdr));
	int* words = (int*)&hdr;
	for (size_t w = 0; w < sizeof(hdr) / sizeof(int); w += 1)
	{
		words[w] = (int)SDL_Swap32LE((Uint32)words[w]);
	}
	DDS_HEADER* header = &hdr;
	if (header->dwMagic != 0x20534444)
	{
		SDL_assert(!"Bad magic number!");
		return NULL;
	}

	bool hasDX10Header = header->ddspf.dwFlags == 0x4 && header->ddspf.dwFourCC == 0x30315844;

	*pWidth = header->dwWidth;
	*pHeight = header->dwHeight;
	*pImageDataLength = header->dwPitchOrLinearSize;

	void* data = SDL_malloc(*pImageDataLength);
	SDL_memcpy(data, (char*)fileContents + sizeof(DDS_HEADER) + (hasDX10Header ? sizeof(DDS_HEADER_DXT10) : 0), *pImageDataLength);
	SDL_free(fileContents);

	return data;
}

// Matrix Math

Matrix4x4 Matrix4x4_Multiply(Matrix4x4 matrix1, Matrix4x4 matrix2)
{
	Matrix4x4 result;

	result.m11 = (
		(matrix1.m11 * matrix2.m11) +
		(matrix1.m12 * matrix2.m21) +
		(matrix1.m13 * matrix2.m31) +
		(matrix1.m14 * matrix2.m41)
	);
	result.m12 = (
		(matrix1.m11 * matrix2.m12) +
		(matrix1.m12 * matrix2.m22) +
		(matrix1.m13 * matrix2.m32) +
		(matrix1.m14 * matrix2.m42)
	);
	result.m13 = (
		(matrix1.m11 * matrix2.m13) +
		(matrix1.m12 * matrix2.m23) +
		(matrix1.m13 * matrix2.m33) +
		(matrix1.m14 * matrix2.m43)
	);
	result.m14 = (
		(matrix1.m11 * matrix2.m14) +
		(matrix1.m12 * matrix2.m24) +
		(matrix1.m13 * matrix2.m34) +
		(matrix1.m14 * matrix2.m44)
	);
	result.m21 = (
		(matrix1.m21 * matrix2.m11) +
		(matrix1.m22 * matrix2.m21) +
		(matrix1.m23 * matrix2.m31) +
		(matrix1.m24 * matrix2.m41)
	);
	result.m22 = (
		(matrix1.m21 * matrix2.m12) +
		(matrix1.m22 * matrix2.m22) +
		(matrix1.m23 * matrix2.m32) +
		(matrix1.m24 * matrix2.m42)
	);
	result.m23 = (
		(matrix1.m21 * matrix2.m13) +
		(matrix1.m22 * matrix2.m23) +
		(matrix1.m23 * matrix2.m33) +
		(matrix1.m24 * matrix2.m43)
	);
	result.m24 = (
		(matrix1.m21 * matrix2.m14) +
		(matrix1.m22 * matrix2.m24) +
		(matrix1.m23 * matrix2.m34) +
		(matrix1.m24 * matrix2.m44)
	);
	result.m31 = (
		(matrix1.m31 * matrix2.m11) +
		(matrix1.m32 * matrix2.m21) +
		(matrix1.m33 * matrix2.m31) +
		(matrix1.m34 * matrix2.m41)
	);
	result.m32 = (
		(matrix1.m31 * matrix2.m12) +
		(matrix1.m32 * matrix2.m22) +
		(matrix1.m33 * matrix2.m32) +
		(matrix1.m34 * matrix2.m42)
	);
	result.m33 = (
		(matrix1.m31 * matrix2.m13) +
		(matrix1.m32 * matrix2.m23) +
		(matrix1.m33 * matrix2.m33) +
		(matrix1.m34 * matrix2.m43)
	);
	result.m34 = (
		(matrix1.m31 * matrix2.m14) +
		(matrix1.m32 * matrix2.m24) +
		(matrix1.m33 * matrix2.m34) +
		(matrix1.m34 * matrix2.m44)
	);
	result.m41 = (
		(matrix1.m41 * matrix2.m11) +
		(matrix1.m42 * matrix2.m21) +
		(matrix1.m43 * matrix2.m31) +
		(matrix1.m44 * matrix2.m41)
	);
	result.m42 = (
		(matrix1.m41 * matrix2.m12) +
		(matrix1.m42 * matrix2.m22) +
		(matrix1.m43 * matrix2.m32) +
		(matrix1.m44 * matrix2.m42)
	);
	result.m43 = (
		(matrix1.m41 * matrix2.m13) +
		(matrix1.m42 * matrix2.m23) +
		(matrix1.m43 * matrix2.m33) +
		(matrix1.m44 * matrix2.m43)
	);
	result.m44 = (
		(matrix1.m41 * matrix2.m14) +
		(matrix1.m42 * matrix2.m24) +
		(matrix1.m43 * matrix2.m34) +
		(matrix1.m44 * matrix2.m44)
	);

	return result;
}

Matrix4x4 Matrix4x4_CreateRotationZ(float radians)
{
	return (Matrix4x4) {
		 SDL_cosf(radians), SDL_sinf(radians), 0, 0,
		-SDL_sinf(radians), SDL_cosf(radians), 0, 0,
						 0, 				0, 1, 0,
						 0,					0, 0, 1
	};
}

Matrix4x4 Matrix4x4_CreateTranslation(float x, float y, float z)
{
	return (Matrix4x4) {
		1, 0, 0, 0,
		0, 1, 0, 0,
		0, 0, 1, 0,
		x, y, z, 1
	};
}

Matrix4x4 Matrix4x4_CreateOrthographicOffCenter(
	float left,
	float right,
	float bottom,
	float top,
	float zNearPlane,
	float zFarPlane
) {
	return (Matrix4x4) {
		2.0f / (right - left), 0, 0, 0,
		0, 2.0f / (top - bottom), 0, 0,
		0, 0, 1.0f / (zNearPlane - zFarPlane), 0,
		(left + right) / (left - right), (top + bottom) / (bottom - top), zNearPlane / (zNearPlane - zFarPlane), 1
	};
}

Matrix4x4 Matrix4x4_CreatePerspectiveFieldOfView(
	float fieldOfView,
	float aspectRatio,
	float nearPlaneDistance,
	float farPlaneDistance
) {
	float num = 1.0f / ((float) SDL_tanf(fieldOfView * 0.5f));
	return (Matrix4x4) {
		num / aspectRatio, 0, 0, 0,
		0, num, 0, 0,
		0, 0, farPlaneDistance / (nearPlaneDistance - farPlaneDistance), -1,
		0, 0, (nearPlaneDistance * farPlaneDistance) / (nearPlaneDistance - farPlaneDistance), 0
	};
}

Matrix4x4 Matrix4x4_CreateLookAt(
	Vector3 cameraPosition,
	Vector3 cameraTarget,
	Vector3 cameraUpVector
) {
	Vector3 targetToPosition = {
		cameraPosition.x - cameraTarget.x,
		cameraPosition.y - cameraTarget.y,
		cameraPosition.z - cameraTarget.z
	};
	Vector3 vectorA = Vector3_Normalize(targetToPosition);
	Vector3 vectorB = Vector3_Normalize(Vector3_Cross(cameraUpVector, vectorA));
	Vector3 vectorC = Vector3_Cross(vectorA, vectorB);

	return (Matrix4x4) {
		vectorB.x, vectorC.x, vectorA.x, 0,
		vectorB.y, vectorC.y, vectorA.y, 0,
		vectorB.z, vectorC.z, vectorA.z, 0,
		-Vector3_Dot(vectorB, cameraPosition), -Vector3_Dot(vectorC, cameraPosition), -Vector3_Dot(vectorA, cameraPosition), 1
	};
}

Vector3 Vector3_Normalize(Vector3 vec)
{
	float magnitude = SDL_sqrtf((vec.x * vec.x) + (vec.y * vec.y) + (vec.z * vec.z));
	return (Vector3) {
		vec.x / magnitude,
		vec.y / magnitude,
		vec.z / magnitude
	};
}

float Vector3_Dot(Vector3 vecA, Vector3 vecB)
{
	return (vecA.x * vecB.x) + (vecA.y * vecB.y) + (vecA.z * vecB.z);
}

Vector3 Vector3_Cross(Vector3 vecA, Vector3 vecB)
{
	return (Vector3) {
		vecA.y * vecB.z - vecB.y * vecA.z,
		-(vecA.x * vecB.z - vecB.x * vecA.z),
		vecA.x * vecB.y - vecB.x * vecA.y
	};
}
