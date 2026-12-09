// The stb libraries (public domain / MIT), compiled once for the Vulkan build:
// image files for textures, TrueType for fonts.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
